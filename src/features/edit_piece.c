#include "features/edit_piece.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/units.h"
#include "features/suggestions.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_edit_piece bk_edit_piece_make(const bk_reader *reader, const bk_suggestion_edit *edit) {
    const bk_suggestion_edit small = bk_suggestion_trim(reader, edit);
    BK_ASSERT(edit->start.at <= small.start.at);
    BK_ASSERT(small.end.at <= edit->end.at);
    return (bk_edit_piece){.edit = *edit,
        .prefix = small.start.at - edit->start.at,
        .suffix = edit->end.at - small.end.at};
}

// What is still to be written, without what the text has already.
static bk_name piece_left(const bk_edit_piece *self) {
    const bk_name *text = &self->edit.text;
    BK_ASSERT(self->prefix + self->suffix <= text->size);
    BK_ASSERT(text->text != NULL || text->size == 0);
    if (text->size == 0) return *text;
    return (bk_name){
        .text = &text->text[self->prefix], .size = text->size - self->prefix - self->suffix};
}

// Whether what a change wrote is the start of a text.
static bool change_starts(const bk_reader *reader, uint32_t start, uint32_t size, bk_name text) {
    BK_ASSERT(start + size <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (size > text.size) return false;
    for (uint32_t same = 0; same < size;) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){start + same});
        BK_ASSERT(chunk.size_bytes > 0);
        const uint32_t left = size - same;
        const uint32_t part = chunk.size_bytes < left ? chunk.size_bytes : left;
        if (!bk_memory_is_equal(chunk.text, &text.text[same], part)) return false;
        same += part;
    }
    return true;
}

bool bk_edit_piece_is_done(const bk_edit_piece *self) {
    const uint32_t start = self->edit.start.at + self->prefix;
    BK_ASSERT(self->edit.start.at <= self->edit.end.at);
    BK_ASSERT(start + self->suffix <= self->edit.end.at);
    return piece_left(self).size == 0 && start + self->suffix == self->edit.end.at;
}

// Letters that go in where the piece writes, and that are the next ones of it.
static bool piece_types(
    bk_edit_piece *self, const bk_reader *reader, uint32_t start, uint32_t written) {
    BK_ASSERT(written > 0);
    BK_ASSERT(self->edit.start.at <= self->edit.end.at);
    if (start != self->edit.start.at + self->prefix) return false;
    if (!change_starts(reader, start, written, piece_left(self))) return false;
    self->edit.end.at += written;
    if (self->prefix > 0 || self->suffix > 0) {
        self->prefix += written;
        return true;
    }
    self->edit.start.at += written;
    self->edit.text.text = &self->edit.text.text[written];
    self->edit.text.size -= written;
    return true;
}

bk_edit_piece_fate bk_edit_piece_follow(
    bk_edit_piece *self, const bk_reader *reader, const bk_change *change) {
    bk_suggestion_edit *edit = &self->edit;
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t written = change->end_new.of[BK_SUM_BYTES] - start;
    const uint32_t removed = end_old - start;
    BK_ASSERT(start <= end_old);
    BK_ASSERT(edit->start.at <= edit->end.at);
    if (written == 0 && removed == 0) return BK_EDIT_PIECE_AWAY;
    if (removed == 0 && piece_types(self, reader, start, written)) return BK_EDIT_PIECE_NEARER;
    const bool is_inside = start >= edit->start.at + self->prefix &&
                           end_old + self->suffix <= edit->end.at;
    if (written == 0 && is_inside) {
        edit->end.at -= removed;
        return BK_EDIT_PIECE_NEARER;
    }
    const bool is_all = start == edit->start.at && end_old == edit->end.at &&
                        written == edit->text.size;
    if (is_all && change_starts(reader, start, written, edit->text)) {
        const bk_byte end = {start + written};
        *self = (bk_edit_piece){.edit = {.start = end, .end = end}};
        return BK_EDIT_PIECE_NEARER;
    }
    if (start > edit->end.at) return BK_EDIT_PIECE_AWAY;
    if (end_old >= edit->start.at) return BK_EDIT_PIECE_LOST;
    edit->start.at = edit->start.at - removed + written;
    edit->end.at = edit->end.at - removed + written;
    return BK_EDIT_PIECE_AWAY;
}
