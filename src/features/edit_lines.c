#include "features/edit_lines.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/units.h"
#include "features/edit_piece.h"
#include "features/suggestions.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_edit_lines bk_edit_lines_create(bk_arena *arena, const bk_edit_lines_limits *limits) {
    BK_ASSERT(limits->pieces > 0);
    BK_ASSERT(limits->lines > 0);
    bk_edit_lines self = {.limits = *limits};
    self.text = bk_arena_take(arena, limits->text_bytes, 1);
    // The first line and the last one may be taken out after they are found.
    self.starts = bk_arena_take(
        arena, ((uint64_t)limits->lines + 3U) * sizeof(uint32_t), alignof(uint32_t));
    self.changes = bk_arena_take(
        arena, (uint64_t)limits->pieces * sizeof(bk_edit_span), alignof(bk_edit_span));
    return self;
}

// Some of the text that stays.
static bool new_lines_keep(
    bk_edit_lines *self, const bk_reader *reader, uint32_t from, uint32_t to) {
    BK_ASSERT(from <= to);
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes);
    if (to - from > self->limits.text_bytes - self->text_bytes) return false;
    const uint64_t copied = bk_reader_copy(
        reader, (bk_byte){from}, &self->text[self->text_bytes], to - from);
    BK_ASSERT(copied == to - from);
    self->text_bytes += to - from;
    return true;
}

static bool new_lines_write(bk_edit_lines *self, bk_name text) {
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (text.size > self->limits.text_bytes - self->text_bytes) return false;
    if (text.size > 0) bk_memory_copy(&self->text[self->text_bytes], text.text, text.size);
    self->text_bytes += text.size;
    return true;
}

// Where each line starts, also the ones that will be taken out.
static bool lines_split(bk_edit_lines *self) {
    BK_ASSERT(self->new_count == 0);
    self->starts[0] = 0;
    uint32_t count = 1;
    for (uint32_t at = 0; at < self->text_bytes; at += 1) {
        if (self->text[at] != '\n') continue;
        if (count == self->limits.lines + 2U) return false;
        self->starts[count] = at + 1U;
        count += 1U;
    }
    self->starts[count] = self->text_bytes + 1U;
    self->new_count = count;
    BK_ASSERT(count <= self->limits.lines + 2U);
    return true;
}

static void lines_drop_first(bk_edit_lines *self) {
    BK_ASSERT(self->new_count > 0);
    BK_ASSERT(self->old_count > 0);
    for (uint32_t line = 0; line < self->new_count; line += 1) {
        self->starts[line] = self->starts[line + 1U];
    }
    self->new_count -= 1U;
    self->old_count -= 1U;
    self->first += 1U;
}

// `fromSingleTextEdit`: a line whose text all stays is not one of the lines that change.
static void lines_trim(
    bk_edit_lines *self, const bk_line_bytes *top, const bk_line_bytes *bottom, bk_edit_span out) {
    const uint32_t before = out.start - top->start;
    const uint32_t after = bottom->end - out.end;
    BK_ASSERT(self->new_count > 0);
    BK_ASSERT(top->start <= out.start);
    BK_ASSERT(out.end <= bottom->end);
    const bool has_whole_top = out.start == top->end;
    if (has_whole_top && bk_edit_lines_get(self, 0).size == before) lines_drop_first(self);
    if (self->new_count == 0 || self->old_count == 0) return;
    if (out.end != bottom->start) return;
    if (bk_edit_lines_get(self, self->new_count - 1U).size != after) return;
    self->new_count -= 1U;
    self->old_count -= 1U;
}

static bool lines_make(
    bk_edit_lines *self, const bk_reader *reader, const bk_edit_piece *pieces, uint32_t count) {
    const bk_edit_span out = {pieces[0].edit.start.at, pieces[count - 1U].edit.end.at};
    const uint32_t first = bk_reader_place(reader, (bk_byte){out.start}).of[BK_SUM_BREAKS];
    const uint32_t last = bk_reader_place(reader, (bk_byte){out.end}).of[BK_SUM_BREAKS];
    const bk_line_bytes top = bk_reader_line(reader, (bk_line){first});
    const bk_line_bytes bottom = bk_reader_line(reader, (bk_line){last});
    BK_ASSERT(first <= last);
    BK_ASSERT(count <= self->limits.pieces);
    uint32_t from = top.start;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_suggestion_edit *edit = &pieces[index].edit;
        if (!new_lines_keep(self, reader, from, edit->start.at)) return false;
        self->changes[index].start = self->text_bytes;
        if (!new_lines_write(self, edit->text)) return false;
        self->changes[index].end = self->text_bytes;
        from = edit->end.at;
    }
    if (!new_lines_keep(self, reader, from, bottom.end)) return false;
    if (!lines_split(self)) return false;
    self->first = first;
    self->old_count = last - first + 1U;
    lines_trim(self, &top, &bottom, out);
    return self->new_count <= self->limits.lines;
}

bool bk_edit_lines_set(
    bk_edit_lines *self, const bk_reader *reader, const bk_edit_piece *pieces, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(pieces != NULL);
    self->first = 0;
    self->old_count = 0;
    self->new_count = 0;
    self->text_bytes = 0;
    if (lines_make(self, reader, pieces, count)) return true;
    self->old_count = 0;
    self->new_count = 0;
    return false;
}

bk_name bk_edit_lines_get(const bk_edit_lines *self, uint32_t line) {
    BK_ASSERT(line < self->new_count);
    const uint32_t start = self->starts[line];
    BK_ASSERT(start < self->starts[line + 1U]);
    return (bk_name){.text = &self->text[start], .size = self->starts[line + 1U] - 1U - start};
}
