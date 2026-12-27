#include "features/next_edit.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "features/diff.h"
#include "features/diff_side.h"
#include "features/edit_piece.h"
#include "features/suggestions.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIFF_WORK (1U << 16U) // In each call: nobody else runs between them.

bk_next_edit bk_next_edit_create(bk_arena *arena, const bk_next_edit_limits *limits) {
    BK_ASSERT(limits->pieces > 0);
    BK_ASSERT(limits->lines > 0);
    const bk_diff_limits diff = bk_diff_usual_limits(limits->lines, limits->text_bytes);
    bk_next_edit self = {.limits = *limits, .diff = bk_diff_create(arena, &diff)};
    self.pieces = bk_arena_take(
        arena, (uint64_t)limits->pieces * sizeof(bk_edit_piece), alignof(bk_edit_piece));
    // One more, for a line break that goes from the end to the start.
    self.text = bk_arena_take(arena, (uint64_t)limits->text_bytes + 1U, 1);
    return self;
}

void bk_next_edit_clear(bk_next_edit *self) {
    BK_ASSERT(self->count <= self->limits.pieces);
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes + 1U);
    self->count = 0;
    self->text_bytes = 0;
    self->is_typed = false;
    self->is_lost = false;
}

static bool ends_in_break(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(text.size < UINT32_MAX);
    return text.size > 0 && text.text[text.size - 1U] == '\n';
}

// `reshapeMultiLineInsertion`: whole lines that go in before a line with text are better said as
// lines after the one before.
static bk_suggestion_edit lines_shape(
    const bk_reader *reader, const bk_suggestion_edit *edit, uint8_t *before) {
    const bk_line line = {bk_reader_place(reader, edit->start).of[BK_SUM_BREAKS]};
    const bk_line_bytes bytes = bk_reader_line(reader, line);
    BK_ASSERT(edit->start.at == edit->end.at);
    BK_ASSERT(before + 1U == edit->text.text);
    if (bytes.start == bytes.end || line.at == 0 || edit->start.at != bytes.start) return *edit;
    if (!ends_in_break(edit->text) || edit->text.text[0] == '\n') return *edit;
    *before = '\n';
    const bk_byte place = {edit->start.at - 1U};
    return (bk_suggestion_edit){
        .start = place, .end = place, .text = {.text = before, .size = edit->text.size}};
}

// Takes out the line breaks that both sides start with: they are of lines that do not change.
// Monaco has none, as there what goes out and what comes in are two pieces. Here two that touch are
// one.
static uint32_t breaks_skip(const bk_reader *reader, bk_suggestion_edit *edit) {
    const uint32_t start = edit->start.at;
    BK_ASSERT(edit->start.at <= edit->end.at);
    while (edit->start.at < edit->end.at && edit->text.size > 0 && edit->text.text[0] == '\n') {
        if (bk_reader_chunk_after(reader, edit->start).text[0] != '\n') break;
        edit->start.at += 1U;
        edit->text.text += 1U;
        edit->text.size -= 1U;
    }
    BK_ASSERT(edit->start.at <= edit->end.at);
    return edit->start.at - start;
}

// `reshapeInlineEdit`. Of the only piece, `before` is the free byte before its text, and of one of
// several it is NULL.
static bk_suggestion_edit edit_shape(
    const bk_reader *reader, const bk_suggestion_edit *edit, uint8_t *before) {
    bk_suggestion_edit shaped = *edit;
    BK_ASSERT(shaped.start.at <= shaped.end.at);
    BK_ASSERT(before == NULL || before + 1U == edit->text.text);
    if (shaped.start.at < shaped.end.at && ends_in_break(shaped.text)) {
        const bk_chunk last = bk_reader_chunk_after(reader, (bk_byte){shaped.end.at - 1U});
        BK_ASSERT(last.size_bytes > 0);
        if (last.text[0] == '\n') {
            shaped.end.at -= 1U;
            shaped.text.size -= 1U;
        }
    }
    const uint32_t skipped = breaks_skip(reader, &shaped);
    const bk_suggestion_edit *whole = &shaped;
    if (before == NULL) return *whole;
    // Still the free byte before its text.
    if (shaped.start.at == shaped.end.at) return lines_shape(reader, &shaped, &before[skipped]);
    // The changes are whole words, but letters that only go in or only go out are said so.
    const bk_suggestion_edit small = bk_suggestion_trim(reader, &shaped);
    const bool is_small = small.start.at == small.end.at || small.text.size == 0;
    return is_small ? small : *whole;
}

static bool parts_touch(const bk_diff_part *part, const bk_diff_part *next) {
    BK_ASSERT(part->end[BK_DIFF_ORIGINAL].at <= next->start[BK_DIFF_ORIGINAL].at);
    BK_ASSERT(part->end[BK_DIFF_MODIFIED].at <= next->start[BK_DIFF_MODIFIED].at);
    return part->end[BK_DIFF_ORIGINAL].at == next->start[BK_DIFF_ORIGINAL].at &&
           part->end[BK_DIFF_MODIFIED].at == next->start[BK_DIFF_MODIFIED].at;
}

static bool next_add(bk_next_edit *self, const bk_next_edit_question *question,
    const bk_diff_part *part, bool is_alone) {
    const uint32_t from = part->start[BK_DIFF_MODIFIED].at;
    const uint32_t size = part->end[BK_DIFF_MODIFIED].at - from;
    BK_ASSERT(from <= part->end[BK_DIFF_MODIFIED].at);
    if (self->count == self->limits.pieces) return false;
    // A letter is left before the text of a piece that is alone.
    const uint32_t room = is_alone ? 1U : 0U;
    const uint32_t left = self->limits.text_bytes + 1U - self->text_bytes;
    if (size > left || room > left - size) return false;
    uint8_t *text = &self->text[self->text_bytes + room];
    const uint64_t copied = bk_reader_copy(question->modified, (bk_byte){from}, text, size);
    BK_ASSERT(copied == size);
    bk_suggestion_edit edit = {.start = {question->start.at + part->start[BK_DIFF_ORIGINAL].at},
        .end = {question->start.at + part->end[BK_DIFF_ORIGINAL].at},
        .text = {.text = text, .size = size}};
    edit = edit_shape(question->reader, &edit, is_alone ? &self->text[0] : NULL);
    self->text_bytes += room + size;
    const bk_edit_piece piece = bk_edit_piece_make(question->reader, &edit);
    if (bk_edit_piece_is_done(&piece)) return true;
    self->pieces[self->count] = piece;
    self->count += 1U;
    return true;
}

bool bk_next_edit_set(bk_next_edit *self, const bk_next_edit_question *question) {
    const uint32_t original = bk_reader_end(question->original).of[BK_SUM_BYTES];
    const uint32_t modified = bk_reader_end(question->modified).of[BK_SUM_BYTES];
    bk_next_edit_clear(self);
    self->version = question->version;
    self->version_typed = question->version;
    if (original > self->limits.text_bytes || modified > self->limits.text_bytes) return false;
    const bk_diff_options options = {.has_parts = true, .steps_max = question->steps_max};
    const bk_result opened = bk_diff_open(
        &self->diff, question->original, question->modified, &options);
    BK_ASSERT(opened == BK_OK || opened == BK_LIMIT_REACHED);
    if (opened != BK_OK) return false;
    while (!bk_diff_run(&self->diff, DIFF_WORK)) {
    }
    const bk_diff_result result = bk_diff_get(&self->diff);
    uint32_t parts = 0;
    for (uint32_t index = 0; index < result.changes_count; index += 1) {
        parts += result.changes[index].parts_count;
    }
    BK_ASSERT(parts <= self->diff.parts_count);
    for (uint32_t index = 0; index < parts;) {
        const uint32_t first = index;
        bk_diff_part part = result.parts[index];
        index += 1;
        // Two that touch are one: what is typed for one of them would drop the other.
        while (index < parts && parts_touch(&part, &result.parts[index])) {
            part.end[BK_DIFF_ORIGINAL] = result.parts[index].end[BK_DIFF_ORIGINAL];
            part.end[BK_DIFF_MODIFIED] = result.parts[index].end[BK_DIFF_MODIFIED];
            index += 1;
        }
        if (next_add(self, question, &part, first == 0 && index == parts)) continue;
        bk_next_edit_clear(self);
        return false;
    }
    return true;
}

// Takes out the pieces that are done.
static void pieces_clean(bk_next_edit *self) {
    uint32_t count = 0;
    BK_ASSERT(self->count <= self->limits.pieces);
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (bk_edit_piece_is_done(&self->pieces[index])) continue;
        self->pieces[count] = self->pieces[index];
        count += 1U;
    }
    BK_ASSERT(count <= self->count);
    self->count = count;
}

void bk_next_edit_follow(
    bk_next_edit *self, const bk_reader *reader, const bk_change *change, uint64_t version) {
    BK_ASSERT(self->version <= version);
    BK_ASSERT(self->version_typed <= version);
    if (self->count == 0) return;
    if (self->version != version) self->is_typed = false;
    self->version = version;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const bk_edit_piece_fate fate = bk_edit_piece_follow(&self->pieces[index], reader, change);
        if (fate == BK_EDIT_PIECE_LOST) {
            bk_next_edit_clear(self);
            self->is_lost = true;
            return;
        }
        if (fate == BK_EDIT_PIECE_NEARER) self->is_typed = true;
    }
    if (self->is_typed) self->version_typed = version;
    if (version - self->version_typed > BK_NEXT_EDIT_COMMANDS_MAX) {
        bk_next_edit_clear(self);
        return;
    }
    pieces_clean(self);
}
