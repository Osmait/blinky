#define BLK_UNSTABLE
#include "vim/last_line.h"

#include "base/assert.h"
#include "base/seen.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include "blinky.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Copies the line of a row. One that is too large is only known by its row.
static void last_line_read(bk_vim_window *window, uint32_t row, uint32_t column) {
    bk_vim_last_line *last = &window->buffer->last_line;
    blk_document *document = window->buffer->document;
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t size = bk_vim_line_size(window, row);
    last->row = row;
    last->column = column;
    last->version = bk_vim_version(window);
    last->is_known = true;
    last->is_too_long = size > BK_VIM_LAST_LINE_BYTES;
    last->size = last->is_too_long ? 0U : size;
    if (last->size == 0) return;
    uint64_t copied = 0;
    const blk_result read = blk_text_read(
        blk_document_text(document), start, last->bytes, size, &copied);
    BK_ASSERT(read == BLK_OK);
    BK_ASSERT(copied == size);
}

/// How many lines an edit adds, or takes away.
static int64_t last_line_added(const bk_vim_window *window, const blk_edit *edit) {
    const bk_vim_text text = {.bytes = edit->text, .size = (uint32_t)edit->text_bytes};
    BK_ASSERT(edit->text_bytes < BK_VIM_NOWHERE);
    const int64_t gone = (int64_t)bk_vim_place_of(window, (uint32_t)edit->end).row -
                         (int64_t)bk_vim_place_of(window, (uint32_t)edit->start).row;
    BK_ASSERT(gone >= 0);
    return (int64_t)bk_vim_text_count(text, '\n') - gone;
}

/// Where a line is after the edits up to its first one. Vim writes the lines of a replacement one
/// by one, and what `U` has is the line that is left at the end.
static uint32_t last_line_after(
    const bk_vim_window *window, const bk_vim_edits *edits, uint32_t row) {
    const uint32_t start = bk_vim_line_start(window, row);
    int64_t after = row;
    BK_ASSERT(edits->count > 0);
    for (uint32_t index = 0; index < edits->count; index += 1) {
        const int64_t added = last_line_added(window, &edits->all[index]);
        const bool is_there = edits->all[index].start >= start;
        // One that joins it to the next line leaves it where it is.
        if (!is_there || added > 0) after += added;
        if (is_there) break;
    }
    BK_ASSERT(after < BK_VIM_NOWHERE);
    return after > 0 ? (uint32_t)after : 0U;
}

void bk_vim_last_line_keep(bk_vim_window *window, const bk_vim_edits *edits) {
    const bk_vim_last_line *last = &window->buffer->last_line;
    BK_ASSERT(edits->count > 0);
    if (edits->line == BK_VIM_EDITS_OF_NONE || edits->are_lines) return;
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    if (inserts) {
        // What is typed keeps a line once, and then only after a cursor key.
        if (window->insert.has_kept_line) return;
        window->insert.has_kept_line = true;
    }
    const blk_edit *end = &edits->all[edits->count - 1U];
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    const bool is_one = edits->line == BK_VIM_EDITS_OF_ONE;
    // The line where somebody types, also if Backspace joins it to the one before.
    const uint32_t first = is_one && inserts
                               ? cursor.row
                               : bk_vim_place_of(window, (uint32_t)edits->all[0].start).row;
    const uint32_t last_row = bk_vim_place_of(window, (uint32_t)end->end).row;
    if (is_one && !inserts && first != last_row) return;
    const uint32_t row = edits->line == BK_VIM_EDITS_OF_LAST
                             ? bk_vim_place_of(window, (uint32_t)end->start).row
                             : first;
    const uint32_t after = is_one ? row : last_line_after(window, edits, row);
    // With more than one, Vim kept another line just before this one.
    if (last->is_known && last->row == after && row == first) return;
    uint32_t column = cursor.column;
    if (edits->is_region) column = bk_vim_place_of(window, (uint32_t)edits->all[0].start).column;
    // A substitution goes to the start of its line first, and a block to its other rows.
    if (!is_one && (!inserts || cursor.row != row)) column = 0;
    last_line_read(window, row, column);
    window->buffer->last_line.row = after;
    BK_ASSERT(last->is_known);
}

void bk_vim_last_line_here(bk_vim_window *window, bk_vim_place place) {
    const bk_vim_last_line *last = &window->buffer->last_line;
    BK_ASSERT(place.row <= bk_vim_row_last(window));
    if (last->is_known && last->row == place.row) return;
    last_line_read(window, place.row, place.column);
    BK_ASSERT(last->is_known);
}

void bk_vim_last_line_wrote(bk_vim_window *window, uint64_t before) {
    bk_vim_last_line *last = &window->buffer->last_line;
    BK_ASSERT(before <= bk_vim_version(window));
    // If not, there is something in between that nobody looked at yet.
    if (last->version == before) last->version = bk_vim_version(window);
}

/// Whether the last changes of the document leave the line as it was, and with the same number.
static bool last_line_is_apart(const bk_vim_window *window, bool is_accepted) {
    const blk_document *document = window->buffer->document;
    const uint32_t row = window->buffer->last_line.row;
    const uint32_t count = blk_document_changes(document, NULL, 0);
    BK_ASSERT(window->buffer->last_line.is_known);
    for (uint32_t index = 0; index < count; index += 1) {
        blk_change change = {0};
        (void)blk_document_changes_from(document, index, &change, 1);
        BK_ASSERT(change.start.line <= change.end_old.line);
        if (change.start.line != change.end_old.line) return false;
        if (change.start.line != change.end_new.line) return false;
        if (change.start.line != row || is_accepted) continue;
        BK_SEEN(VIM_LINE_OF_OTHERS);
        return false;
    }
    return true;
}

void bk_vim_last_line_follow(bk_vim_window *window, bool is_accepted) {
    bk_vim_last_line *last = &window->buffer->last_line;
    const uint64_t version = bk_vim_version(window);
    BK_ASSERT(last->is_known);
    BK_ASSERT(last->version < version);
    const bool knows_all = blk_document_changes_since(window->buffer->document) == last->version;
    last->version = version;
    if (!knows_all || !last_line_is_apart(window, is_accepted)) bk_vim_last_line_forget(window);
}

void bk_vim_last_line_forget(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->buffer->windows > 0);
    window->buffer->last_line.is_known = false;
}

/// Whether a text may be cut there: not in the middle of a letter.
static bool last_line_may_cut(bk_vim_text text, uint32_t at) {
    BK_ASSERT(at <= text.size);
    return at == text.size || (text.bytes[at] & 0xC0U) != 0x80U;
}

/// What is different in two lines: the first ends in `start` and `end` have what is the same. What
/// others wrote or deleted in the part that is the same is not of `U`, also when `u` takes it back.
static void last_line_same(bk_vim_text now, bk_vim_text kept, uint32_t *start, uint32_t *end) {
    const uint32_t shorter = now.size < kept.size ? now.size : kept.size;
    uint32_t before = 0;
    uint32_t after = 0;
    while (before < shorter && now.bytes[before] == kept.bytes[before]) before += 1;
    while (!last_line_may_cut(now, before) || !last_line_may_cut(kept, before)) before -= 1;
    while (after < shorter - before &&
           now.bytes[now.size - after - 1U] == kept.bytes[kept.size - after - 1U]) {
        after += 1;
    }
    while (!last_line_may_cut(now, now.size - after)) after -= 1;
    BK_ASSERT(before + after <= shorter);
    const bool is_same = before + after == now.size && now.size == kept.size;
    if (is_same && now.size > 0) {
        // As in Vim, one with nothing different is a step too: it writes the first letter again.
        uint32_t letter = 1;
        while (!last_line_may_cut(now, letter)) letter += 1;
        before = 0;
        after = now.size - letter;
    }
    *start = before;
    *end = after;
}

/// The line of now takes the place of the one that was kept, and this one goes to the text.
static bool last_line_swap(bk_vim_window *window) {
    const bk_vim_last_line *last = &window->buffer->last_line;
    const uint32_t row = last->row;
    const uint32_t column = last->column;
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t end = bk_vim_line_end(window, row);
    const bk_vim_text old = {.bytes = last->bytes, .size = last->size};
    const bk_vim_text kept = bk_vim_text_keep(&window->vim->scratch, old);
    if (!bk_vim_change_fits(window, start, end, kept)) return false;
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    last_line_read(window, row, cursor.row == row ? cursor.column : column);
    uint32_t before = 0;
    uint32_t after = 0;
    const bk_vim_text now = {.bytes = last->bytes, .size = last->size};
    if (!last->is_too_long) last_line_same(now, kept, &before, &after);
    const bk_vim_text text = bk_vim_text_part(kept, before, kept.size - after);
    bk_vim_change_at(window, start);
    if (!bk_vim_change(window, start + before, end - after, text)) return false;
    window->cursor = bk_vim_byte_on_letter(window, (bk_vim_place){.row = row, .column = column});
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(last->row == row);
    return true;
}

bool bk_vim_last_line_back(bk_vim_window *window) {
    bk_vim_last_line *last = &window->buffer->last_line;
    if (!last->is_known || last->row > bk_vim_row_last(window)) return false;
    if (last->is_too_long) {
        BK_SEEN(VIM_LINE_LONG);
        bk_vim_fail(window, BK_VIM_TEXT("The line is too long for U"), (bk_vim_text){0});
        return false;
    }
    bk_vim_change_begin(window);
    const bool is_done = last_line_swap(window);
    bk_vim_change_end(window);
    return is_done;
}
