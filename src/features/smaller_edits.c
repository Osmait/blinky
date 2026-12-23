#include "features/smaller_edits.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/units.h"
#include "base/utf8.h"
#include "features/letter_diff.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/source.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PIECE_BYTES 256U

bk_smaller bk_smaller_create(bk_arena *arena, const bk_smaller_limits *limits) {
    BK_ASSERT(limits->edits_max > 0);
    BK_ASSERT(limits->text_bytes_max > 0);
    const uint64_t edits = limits->edits_max;
    // `\r\n` is one letter with two bytes, so four are enough for any.
    const uint32_t raw = limits->letters.letters_max * BK_UTF8_LETTER_BYTES_MAX;
    bk_smaller self = {.limits = *limits,
        .diff = bk_letter_diff_create(arena, &limits->letters),
        .raw_bytes_max = raw};
    self.given = bk_arena_take(arena, edits * sizeof(blk_edit), alignof(blk_edit));
    self.order = bk_arena_take(arena, edits * sizeof(uint32_t), alignof(uint32_t));
    self.edits = bk_arena_take(arena, edits * sizeof(blk_edit), alignof(blk_edit));
    self.raw = bk_arena_take(arena, raw, 1);
    self.text = bk_arena_take(arena, limits->text_bytes_max, 1);
    return self;
}

// The order --------------------------------------------------------------------------------------

static bool smaller_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_smaller *self = context;
    BK_ASSERT(a < self->limits.edits_max);
    BK_ASSERT(b < self->limits.edits_max);
    const blk_edit *first = &self->given[a];
    const blk_edit *second = &self->given[b];
    if (first->start != second->start) return first->start > second->start;
    if (first->end != second->end) return first->end > second->end;
    return self->order[a] > self->order[b];
}

static void smaller_swap(void *context, uint32_t a, uint32_t b) {
    bk_smaller *self = context;
    BK_ASSERT(a < self->limits.edits_max);
    BK_ASSERT(b < self->limits.edits_max);
    const blk_edit edit = self->given[a];
    self->given[a] = self->given[b];
    self->given[b] = edit;
    const uint32_t order = self->order[a];
    self->order[a] = self->order[b];
    self->order[b] = order;
}

static bk_result given_read(
    bk_smaller *self, const bk_document *document, const blk_edit *edits, uint32_t count) {
    BK_ASSERT(edits != NULL || count == 0);
    BK_ASSERT(count <= self->limits.edits_max);
    bool is_sorted = true;
    for (uint32_t index = 0; index < count; index += 1) {
        self->given[index] = edits[index];
        self->order[index] = index;
        if (index > 0 && smaller_is_after(self, index - 1U, index)) is_sorted = false;
    }
    const bk_sort_by by = {.is_after = smaller_is_after, .swap = smaller_swap, .context = self};
    if (!is_sorted) bk_sort(&by, count);
    const bk_reader reader = bk_document_reader(document);
    uint64_t end = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_edit *edit = &self->given[index];
        if (edit->text == NULL && edit->text_bytes > 0) return BK_INVALID;
        if (edit->start < end || edit->end < edit->start) return BK_INVALID;
        if (!bk_reader_is_place(&reader, edit->start)) return BK_INVALID;
        if (!bk_reader_is_place(&reader, edit->end)) return BK_INVALID;
        if (!bk_utf8_is_valid(edit->text, edit->text_bytes)) return BK_INVALID;
        end = edit->end;
    }
    return BK_OK;
}

// The letters ------------------------------------------------------------------------------------

// The letters of the text of the document. False if there are too many.
static bool smaller_letters_out(
    bk_smaller *self, const bk_document *document, const blk_edit *edit) {
    const bk_reader reader = bk_document_reader(document);
    uint32_t *letters = self->diff.letters[0];
    uint32_t count = 0;
    uint32_t at = (uint32_t)edit->start;
    BK_ASSERT(edit->start <= edit->end);
    BK_ASSERT(edit->end <= UINT32_MAX);
    while (at < edit->end) {
        uint8_t piece[PIECE_BYTES];
        const uint32_t left = (uint32_t)edit->end - at;
        const uint32_t size = left < PIECE_BYTES ? left : PIECE_BYTES;
        const uint32_t read = (uint32_t)bk_reader_copy(&reader, (bk_byte){at}, piece, size);
        BK_ASSERT(read == size);
        uint32_t used = 0;
        while (used < size) {
            // The last letter may be cut, and then it is the first one of the next piece.
            const uint32_t bytes = bk_utf8_letter_bytes(&piece[used], size - used);
            if (bytes == 0) break;
            if (count == self->diff.limits.letters_max) return false;
            letters[count] = bk_utf8_point(&piece[used]);
            count += 1;
            used += bytes;
        }
        BK_ASSERT(used > 0);
        at += used;
    }
    self->diff.counts[0] = count;
    return true;
}

// The letters that an edit writes, as the document has them.
static bool smaller_letters_in(bk_smaller *self, const blk_edit *edit) {
    bk_source source = bk_source_open(edit->text, edit->text_bytes);
    uint32_t *letters = self->diff.letters[1];
    uint32_t count = 0;
    BK_ASSERT(source.is_valid);
    while (!bk_source_is_done(&source)) {
        uint8_t piece[PIECE_BYTES];
        const uint32_t size = bk_source_write(&source, piece, PIECE_BYTES);
        BK_ASSERT(size > 0);
        for (uint32_t used = 0; used < size;) {
            if (count == self->diff.limits.letters_max) return false;
            letters[count] = bk_utf8_point(&piece[used]);
            count += 1;
            used += bk_utf8_letter_bytes(&piece[used], size - used);
        }
    }
    self->diff.counts[1] = count;
    return true;
}

// Whether a large edit writes what there is already.
static bool edit_is_same(const bk_document *document, const blk_edit *edit) {
    bk_source source = bk_source_open(edit->text, edit->text_bytes);
    const bk_reader reader = bk_document_reader(document);
    BK_ASSERT(source.is_valid);
    BK_ASSERT(edit->start <= edit->end);
    uint32_t at = (uint32_t)edit->start;
    while (!bk_source_is_done(&source)) {
        uint8_t written[PIECE_BYTES];
        uint8_t there[PIECE_BYTES];
        const uint32_t size = bk_source_write(&source, written, PIECE_BYTES);
        if (size > edit->end - at) return false;
        if (bk_reader_copy(&reader, (bk_byte){at}, there, size) != size) return false;
        if (!bk_memory_is_equal(written, there, size)) return false;
        at += size;
    }
    return at == edit->end;
}

// The answer -------------------------------------------------------------------------------------

static uint32_t point_write(uint32_t point, uint8_t *to) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point < 0xD800U || point > 0xDFFFU);
    if (point < 0x80U) {
        to[0] = (uint8_t)point;
        return 1;
    }
    const uint32_t bytes = point < 0x800U ? 2U : point < 0x10000U ? 3U : 4U;
    for (uint32_t index = bytes - 1U; index > 0; index -= 1) {
        to[index] = (uint8_t)(0x80U | (point & 0x3FU));
        point >>= 6U;
    }
    // As many ones at the start as bytes, and then a zero.
    to[0] = (uint8_t)((0xF00U >> bytes) | point);
    return bytes;
}

static uint32_t point_bytes(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point < 0xD800U || point > 0xDFFFU);
    return point < 0x80U ? 1U : point < 0x800U ? 2U : point < 0x10000U ? 3U : 4U;
}

static void answer_add(bk_smaller *self, const blk_edit *edit) {
    BK_ASSERT(self->count < self->limits.edits_max);
    BK_ASSERT(self->count == 0 || self->edits[self->count - 1U].end <= edit->start);
    self->edits[self->count] = *edit;
    self->count += 1;
}

// Writes what the difference says, if there is room for all of it.
static bool answer_write(bk_smaller *self, const blk_edit *edit, uint32_t edits_max) {
    const bk_letter_diff *diff = &self->diff;
    if (diff->changes_count > edits_max) return false;
    uint32_t bytes = 0;
    for (uint32_t index = 0; index < diff->changes_count; index += 1) {
        const bk_letter_change *change = &diff->changes[index];
        for (uint32_t at = 0; at < change->count[1]; at += 1) {
            bytes += point_bytes(diff->letters[1][change->start[1] + at]);
        }
    }
    if (bytes > self->limits.text_bytes_max - self->text_bytes) return false;
    uint32_t letter = 0;
    uint64_t place = edit->start;
    for (uint32_t index = 0; index < diff->changes_count; index += 1) {
        const bk_letter_change *change = &diff->changes[index];
        blk_edit small = {.flags = edit->flags, .text = &self->text[self->text_bytes]};
        for (; letter < change->start[0]; letter += 1)
            place += point_bytes(diff->letters[0][letter]);
        small.start = place;
        const uint32_t end = change->start[0] + change->count[0];
        for (; letter < end; letter += 1) place += point_bytes(diff->letters[0][letter]);
        small.end = place;
        for (uint32_t at = 0; at < change->count[1]; at += 1) {
            const uint32_t point = diff->letters[1][change->start[1] + at];
            small.text_bytes += point_write(
                point, &self->text[self->text_bytes + small.text_bytes]);
        }
        self->text_bytes += (uint32_t)small.text_bytes;
        answer_add(self, &small);
    }
    BK_ASSERT(place <= edit->end);
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes_max);
    return true;
}

// How many edits from `first` on touch the one before, and so are one.
static uint32_t given_run(const bk_smaller *self, uint32_t first, uint32_t count) {
    BK_ASSERT(first < count);
    BK_ASSERT(count <= self->limits.edits_max);
    uint32_t next = first + 1U;
    while (next < count && self->given[next].start == self->given[next - 1U].end) next += 1;
    return next - first;
}

// One edit with the texts of all the ones of a run. False if they do not fit.
static bool given_join(bk_smaller *self, uint32_t first, uint32_t run, blk_edit *edit) {
    BK_ASSERT(run > 0);
    BK_ASSERT(first < self->limits.edits_max);
    *edit = self->given[first];
    if (run == 1U) return true;
    uint64_t bytes = 0;
    for (uint32_t index = first; index < first + run; index += 1) {
        const blk_edit *one = &self->given[index];
        if (one->text_bytes > self->raw_bytes_max - bytes) return false;
        if (one->text_bytes > 0) bk_memory_copy(&self->raw[bytes], one->text, one->text_bytes);
        bytes += one->text_bytes;
        edit->end = one->end;
        edit->flags |= one->flags;
    }
    edit->text = self->raw;
    edit->text_bytes = bytes;
    return true;
}

// Leaves the smaller edits of one, or false if it stays as it is.
static bool edit_shrink(bk_smaller *self, const bk_document *document, blk_edit *edit,
    uint32_t edits_max, bool is_pretty, uint64_t steps_max) {
    BK_ASSERT(edit->start <= edit->end);
    BK_ASSERT(edits_max > 0);
    bk_edits_clean(document, edit, 1);
    if (!smaller_letters_out(self, document, edit) || !smaller_letters_in(self, edit)) {
        return edit_is_same(document, edit);
    }
    if (!bk_letter_diff_run(&self->diff, is_pretty, steps_max)) return false;
    return answer_write(self, edit, edits_max);
}

bk_result bk_smaller_run(bk_smaller *self, const bk_document *document, const blk_edit *edits,
    uint32_t count, bool is_pretty, uint64_t steps_max) {
    BK_ASSERT(self->raw_bytes_max > 0);
    BK_ASSERT(edits != NULL || count == 0);
    self->count = 0;
    self->text_bytes = 0;
    self->is_coarse = false;
    if (count > self->limits.edits_max) return BK_LIMIT_REACHED;
    const bk_result result = given_read(self, document, edits, count);
    if (result != BK_OK) return result;
    uint32_t first = 0;
    while (first < count) {
        const uint32_t run = given_run(self, first, count);
        const uint32_t next = first + run;
        // The ones that are left always have room to stay as they are.
        const uint32_t room = self->limits.edits_max - self->count - (count - next);
        blk_edit edit;
        const bool is_small = given_join(self, first, run, &edit) &&
                              edit_shrink(self, document, &edit, room, is_pretty, steps_max);
        if (!is_small) {
            self->is_coarse = true;
            for (uint32_t index = first; index < next; index += 1) {
                answer_add(self, &self->given[index]);
            }
        }
        first = next;
    }
    BK_ASSERT(self->count <= self->limits.edits_max);
    return BK_OK;
}
