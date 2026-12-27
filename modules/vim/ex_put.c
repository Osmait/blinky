// `:put` and `:iput`: a register in lines of its own.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/put.h"
#include "vim/registers.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// The register, or zero if none is written. False, with a message, if there is something else.
static bool ex_put_read(bk_vim_window *window, bk_vim_text argument, uint32_t *reg) {
    BK_ASSERT(argument.bytes != NULL || argument.size == 0);
    BK_ASSERT(window->buffer != NULL);
    *reg = 0;
    if (argument.size > 0 && argument.bytes[0] == '=') { // There is no language of expressions.
        bk_vim_fail(window, BK_VIM_TEXT("E15: Invalid expression: "),
            bk_vim_text_trim(bk_vim_text_part(argument, 1, argument.size)));
        return false;
    }
    // What comes after a quote says nothing, so `""` cannot be asked for.
    const bk_vim_text text = bk_vim_text_trim(
        bk_vim_text_part(argument, 0, bk_vim_text_find(argument, 0, '"')));
    const uint8_t first = text.size > 0 ? text.bytes[0] : 0;
    const bool has_register = first != 0 && first < 0x80U && bk_vim_register_is_name(first);
    if (has_register) *reg = first;
    return bk_vim_ex_nothing(window, bk_vim_text_part(text, has_register ? 1U : 0U, text.size));
}

bool bk_vim_ex_put_opens(bk_vim_window *window, const bk_vim_ex_command *command, uint32_t *reg) {
    BK_ASSERT(command->id == BK_VIM_EX_PUT || command->id == BK_VIM_EX_PUT_INDENTED);
    BK_ASSERT(reg != NULL);
    if (!ex_put_read(window, command->argument, reg)) return false;
    const uint32_t clipboard = bk_vim_register_clipboard(window->vim, *reg);
    return clipboard == 0 || bk_vim_room_has_clipboard(window, clipboard);
}

/// `".` is what was typed in the last insert, so it is typed again, in an empty line. The cursor
/// ends in the first line of it.
static bool ex_put_typed(bk_vim_window *window, const bk_vim_put_how *how) {
    struct blk_vim *vim = window->vim;
    const bk_vim_text last = bk_vim_kept_text(&vim->insert_last);
    const bk_vim_register_text empty = {.kind = BK_VIM_CHARS};
    BK_ASSERT(how->as_lines);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    if (!vim->has_insert_last) {
        bk_vim_ex_go(window, bk_vim_place_of(window, window->cursor).row);
        bk_vim_fail(window, BK_VIM_TEXT("E29: No inserted text yet"), (bk_vim_text){0});
        return false;
    }
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    bk_vim_keys_add(&keys, 'i');
    bk_vim_raw_read(last, &keys);
    bk_vim_keys_add(&keys, BK_VIM_KEY_ESCAPE);
    bk_vim_keys_add(&keys, 'g');
    bk_vim_keys_add(&keys, '\'');
    bk_vim_keys_add(&keys, '[');
    if (vim->scratch.is_full) return false; // Before the line is put.
    const bk_vim_put_how own = {.count = 1, .is_before = how->is_before, .as_lines = true};
    return bk_vim_put_text(window, &empty, &own) && bk_vim_ex_type_keys(window, &keys);
}

/// Puts it next to the row of the cursor, and goes to the last line of it.
static bool ex_put_do(bk_vim_window *window, const bk_vim_put_how *how) {
    bk_vim_register_text text = {0};
    BK_ASSERT(how->count == 1);
    BK_ASSERT(window->change_depth > 0);
    if (how->reg == '.') return ex_put_typed(window, how);
    // One that was written with nothing is an empty line, and so is `"_`.
    const bool is_there = how->reg == '_' ||
                          bk_vim_register_is_written(&window->vim->registers, how->reg);
    const bool is_clipboard = bk_vim_register_clipboard(window->vim, how->reg) != 0;
    const bk_vim_source source = bk_vim_register_source(window, how->reg, &text);
    BK_ASSERT(source != BK_VIM_SOURCE_WAITS); // `bk_vim_ex_put_opens` asked for it.
    if (source == BK_VIM_SOURCE_NONE && (is_clipboard || !is_there)) {
        return bk_vim_put_nothing(window, how->reg);
    }
    if (!bk_vim_put_text(window, &text, how)) return false;
    const uint32_t end = bk_vim_mark_place(window, &window->buffer->specials[BK_VIM_MARK_END]);
    if (end != BK_VIM_NOWHERE) bk_vim_ex_go(window, bk_vim_place_of(window, end).row);
    return true;
}

bool bk_vim_ex_put(bk_vim_window *window, const bk_vim_ex_command *command, uint32_t reg) {
    const bk_vim_put_how how = {.reg = reg,
        .count = 1,
        .is_before = command->has_bang || command->range.is_zero,
        .indents = command->id == BK_VIM_EX_PUT_INDENTED,
        .as_lines = true};
    BK_ASSERT(command->id == BK_VIM_EX_PUT || command->id == BK_VIM_EX_PUT_INDENTED);
    BK_ASSERT(command->range.last <= bk_vim_row_last(window));
    bk_vim_change_begin(window); // Before the cursor moves, as undo goes back there.
    bk_vim_ex_go_same(window, command->range.last);
    const bool is_done = ex_put_do(window, &how);
    bk_vim_change_end(window);
    return is_done;
}
