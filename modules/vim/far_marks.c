#define BLK_UNSTABLE
#include "vim/far_marks.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/seen.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/calls.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/jumps.h"
#include "vim/lines.h"
#include "vim/normal.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_vim_far_is(uint32_t letter) {
    _Static_assert(BK_VIM_MARKS - BK_VIM_MARKS_SMALL == BK_VIM_MARKS_FAR, "one for each letter");
    return letter >= 'A' && letter <= 'Z';
}

static bk_vim_text far_name(const bk_vim_file *file) {
    BK_ASSERT(file != NULL);
    BK_ASSERT(file->size <= BK_VIM_FILE_BYTES);
    return (bk_vim_text){.bytes = file->bytes, .size = file->size};
}

static void far_name_keep(bk_vim_file *file, bk_vim_text name) {
    BK_ASSERT(name.size <= BK_VIM_FILE_BYTES);
    BK_ASSERT(name.bytes != NULL || name.size == 0);
    if (name.size > 0) bk_memory_copy(file->bytes, name.bytes, name.size);
    file->size = name.size;
}

/// Where a mark of a document is. The window is any one of that document.
static bk_vim_far_place far_place_of(const bk_vim_window *window, const bk_vim_mark *mark) {
    const bk_vim_place at = bk_vim_place_of(window, bk_vim_mark_place(window, mark));
    BK_ASSERT(mark->is_set);
    BK_ASSERT(at.row <= bk_vim_row_last(window));
    return (bk_vim_far_place){.row = at.row,
        .column = at.column,
        .column_first = bk_vim_first_column(window, at.row),
        .file = far_name(&window->buffer->file)};
}

bool bk_vim_far_find(const bk_vim_window *window, uint32_t letter, bk_vim_far_place *place) {
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(bk_vim_far_is(letter));
    BK_ASSERT(place != NULL);
    const uint32_t index = letter - 'A';
    for (uint32_t at = 0; at < vim->windows_max; at += 1) {
        const bk_vim_window *other = &vim->windows[at];
        if (other->buffer == NULL || other->buffer == window->buffer) continue;
        const bk_vim_mark *mark = &other->buffer->marks[BK_VIM_MARKS_SMALL + index];
        if (!mark->is_set) continue;
        *place = far_place_of(other, mark);
        BK_SEEN(VIM_MARK_ELSEWHERE);
        return true;
    }
    const bk_vim_far_mark *far = &vim->far_marks[index];
    if (!far->is_set) return false;
    *place = (bk_vim_far_place){.row = far->row,
        .column = far->column,
        .column_first = far->column_first,
        .file = far_name(&far->file)};
    return true;
}

void bk_vim_far_forget(struct blk_vim *vim, uint32_t letter) {
    BK_ASSERT(vim != NULL);
    BK_ASSERT(bk_vim_far_is(letter));
    const uint32_t index = letter - 'A';
    vim->far_marks[index].is_set = false;
    for (uint32_t at = 0; at < vim->windows_max; at += 1) {
        const bk_vim_window *other = &vim->windows[at];
        if (other->buffer == NULL) continue;
        bk_vim_mark_clear(other, &other->buffer->marks[BK_VIM_MARKS_SMALL + index]);
    }
    // An undo in the document where it was does not bring it back.
    vim->stamp_last += 1U;
    for (uint32_t at = 0; at < vim->windows_max; at += 1) {
        vim->buffers[at].mark_stamps[BK_VIM_MARKS_SMALL + index] = vim->stamp_last;
    }
}

static bool far_fail(bk_vim_window *window, bk_vim_text text) {
    BK_ASSERT(text.size > 0);
    bk_vim_fail(window, text, (bk_vim_text){0});
    BK_ASSERT(window->message.size > 0);
    return false;
}

bool bk_vim_far_go(bk_vim_window *window, uint32_t letter, bool is_line) {
    bk_vim_far_place place = {0};
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    // Neovim 0.13 would delete in the other file, from where the cursor was in this one.
    if (window->pending.op != BK_VIM_OP_NONE || !bk_vim_far_find(window, letter, &place)) {
        return far_fail(window, BK_VIM_TEXT("E20: Mark not set"));
    }
    if (place.file.size == 0) return far_fail(window, BK_VIM_TEXT("E141: No file name for buffer"));
    if (window->pending.prefix != 'g') bk_vim_jump_add(window, window->cursor);
    if (bk_vim_is_visual(window->mode)) bk_vim_visual_close(window);
    const bk_vim_ex_where open = {.file = place.file,
        .line = place.row + 1U,
        .column = is_line ? place.column_first : place.column,
        .has_column = true};
    return bk_vim_ended(window, bk_vim_ex_ask_for(window, BK_VIM_TEXT("edit"), &open));
}

void bk_vim_far_leave(const bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    const bk_vim_text name = far_name(&window->buffer->file);
    BK_ASSERT(window->buffer->document != NULL);
    if (name.size == 0) return; // Nobody could ask for it.
    for (uint32_t index = 0; index < BK_VIM_MARKS_FAR; index += 1) {
        const bk_vim_mark *mark = &window->buffer->marks[BK_VIM_MARKS_SMALL + index];
        if (!mark->is_set) continue;
        const bk_vim_far_place place = far_place_of(window, mark);
        bk_vim_far_mark *far = &vim->far_marks[index];
        BK_ASSERT(!far->is_set); // It is only in one place.
        far->is_set = true;
        far->row = place.row;
        far->column = place.column;
        far->column_first = place.column_first;
        far_name_keep(&far->file, name);
    }
}

/// The marks of the file go to its document. The file may have fewer lines now.
static void far_come(const bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    const uint32_t last = bk_vim_row_last(window);
    const bk_vim_text name = far_name(&window->buffer->file);
    BK_ASSERT(name.size > 0);
    for (uint32_t index = 0; index < BK_VIM_MARKS_FAR; index += 1) {
        bk_vim_far_mark *far = &vim->far_marks[index];
        if (!far->is_set || !bk_vim_text_is(far_name(&far->file), name)) continue;
        bk_vim_mark *mark = &window->buffer->marks[BK_VIM_MARKS_SMALL + index];
        const uint32_t row = far->row < last ? far->row : last;
        const bk_vim_place place = {.row = row, .column = far->column};
        BK_ASSERT(!mark->is_set);
        bk_vim_mark_set(window, mark, bk_vim_byte_of(window, bk_vim_in_line(window, place)));
        // Without room for its anchor it stays here.
        if (mark->is_set) far->is_set = false;
    }
}

blk_result blk_vim_window_name(blk_vim *vim, uint32_t window_number, blk_piece name) {
    const bk_vim_window *window = bk_vim_call_window(vim, window_number);
    bk_vim_text text = {0};
    if (window == NULL) return BLK_INVALID;
    if (name.text_bytes > BK_VIM_FILE_BYTES) return BLK_LIMIT_REACHED;
    if (!bk_vim_call_text(name, BK_VIM_FILE_BYTES, &text)) return BLK_INVALID;
    BK_ASSERT(window->buffer != NULL);
    far_name_keep(&window->buffer->file, text);
    if (text.size > 0) far_come(window);
    BK_ASSERT(window->buffer->file.size == text.size);
    return BLK_OK;
}
