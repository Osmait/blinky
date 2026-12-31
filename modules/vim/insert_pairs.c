#define BLK_UNSTABLE
#include "vim/insert_pairs.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/follow.h"
#include "vim/insert_parts.h"
#include "vim/lines.h"
#include "vim/operators.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool pairs_are_on(const bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return window->vim->closes_pairs && window->mode == BK_VIM_INSERT &&
           window->insert.block_count == 0 && !window->insert.is_pasting;
}

void bk_vim_pairs_hear(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->editor != NULL);
    // It costs nearly as much as a key, and in a block as much as its rows.
    if (blk_editor_pairs_count(window->editor) == 0) return;
    // The editor wrote what the last key did in the places of a snippet, so it knows it.
    if (window->keeps_selections) return;
    const uint32_t used = vim->scratch.used;
    const bool was_full = vim->scratch.is_full;
    bk_vim_show(window);
    bk_vim_scratch_return(&vim->scratch, used);
    vim->scratch.is_full = was_full; // It only shows less of a block then.
}

bool bk_vim_pair_type(bk_vim_window *window, bk_vim_text letter, bool *is_done) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(letter.size > 0);
    *is_done = false;
    if (!pairs_are_on(window)) return true;
    uint32_t does = BLK_PAIR_DOES_NOTHING;
    blk_piece close = {.text = NULL};
    const blk_piece typed = {.text = letter.bytes, .text_bytes = letter.size};
    // A line without colours yet closes nothing: a key does not wait for them.
    if (blk_editor_pair_typed(
            window->editor, window->cursor, typed, BLK_HOW_WITHOUT_TOKENS, &does, &close) != BLK_OK)
        return true;
    if (does == BLK_PAIR_DOES_NOTHING) return true;
    *is_done = true;
    if (does == BLK_PAIR_GOES_OVER) {
        window->insert.indent_row = BK_VIM_NOWHERE;
        window->cursor += letter.size;
        return true;
    }
    BK_ASSERT(does == BLK_PAIR_CLOSES);
    BK_ASSERT(close.text_bytes > 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, letter);
    bk_vim_build_add(
        &build, (bk_vim_text){.bytes = close.text, .size = (uint32_t)close.text_bytes});
    const bk_vim_text both = bk_vim_build_text(&build);
    if (!bk_vim_insert_break(window, letter.bytes[0])) return false;
    const uint32_t start = window->cursor;
    if (!bk_vim_change(window, start, start, both)) return false;
    window->insert.indent_row = BK_VIM_NOWHERE;
    window->cursor = start + letter.size;
    // The editor forgets a pair when its cursor is not inside, so it goes there now.
    bk_vim_show(window);
    const blk_range pair = {.start = start, .end = (uint64_t)start + both.size};
    (void)blk_editor_pair_closed(window->editor, window->cursor, pair);
    return true;
}

bool bk_vim_pair_delete(bk_vim_window *window, bool *is_done) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(is_done != NULL);
    *is_done = false;
    if (!pairs_are_on(window)) return true;
    blk_range pair = {.start = 0};
    if (blk_editor_pair_deleted(window->editor, window->cursor, &pair) != BLK_OK) return true;
    *is_done = true;
    const uint32_t start = (uint32_t)pair.start;
    if (!bk_vim_change(window, start, (uint32_t)pair.end, (bk_vim_text){0})) return false;
    window->cursor = start;
    return true;
}

uint32_t bk_vim_pair_break(const bk_vim_window *window, bk_vim_place at, bk_vim_build *build) {
    const bk_vim_buffer_options *options = &window->buffer->options;
    BK_ASSERT(build->scratch == &window->vim->scratch);
    BK_ASSERT(at.row <= bk_vim_row_last(window));
    if (build->scratch->is_full) return 0;
    if (!pairs_are_on(window) || !options->indents || !options->indents_smartly) return 0;
    blk_block_indent indent = {.inside = 0};
    if (blk_editor_new_block_indent(window->editor, bk_vim_byte_of(window, at),
            bk_vim_tab_size(window), bk_vim_shift_width(window), BLK_HOW_WITHOUT_TOKENS,
            &indent) != BLK_OK)
        return 0;
    bk_vim_indent_write(window, build, indent.inside);
    const uint32_t cursor = build->size;
    bk_vim_build_letter(build, '\n');
    bk_vim_indent_write(window, build, indent.after);
    BK_ASSERT(build->size >= cursor);
    return build->size - cursor;
}
