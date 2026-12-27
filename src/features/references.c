#include "features/references.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/sort.h"
#include "base/utf8.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINE_WEIGHT 100U // Of a line against a letter: `nearestReference` of Monaco.

typedef struct references_sorted {
    blk_reference *references;
    uint32_t count;
} references_sorted;

static uint64_t bytes_shared(blk_piece one, blk_piece other) {
    BK_ASSERT(one.text != NULL || one.text_bytes == 0);
    BK_ASSERT(other.text != NULL || other.text_bytes == 0);
    // An app gives the same name to all the places of a file.
    if (one.text == other.text) {
        return one.text_bytes < other.text_bytes ? one.text_bytes : other.text_bytes;
    }
    uint64_t shared = 0;
    while (shared < one.text_bytes && shared < other.text_bytes &&
           one.text[shared] == other.text[shared]) {
        shared += 1;
    }
    return shared;
}

static bool starts_letter(blk_piece name, uint64_t at) {
    BK_ASSERT(name.text != NULL || name.text_bytes == 0);
    BK_ASSERT(at <= name.text_bytes);
    return at == name.text_bytes || !bk_utf8_is_tail(name.text[at]);
}

// The same, only of whole letters: two of them may start with the same byte.
static uint64_t letters_shared(blk_piece one, blk_piece other) {
    uint64_t shared = bytes_shared(one, other);
    BK_ASSERT(shared <= one.text_bytes);
    BK_ASSERT(shared <= other.text_bytes);
    while (shared > 0 && !(starts_letter(one, shared) && starts_letter(other, shared))) shared -= 1;
    return shared;
}

// Less than zero if the first one goes before, and zero if they are the same.
static int32_t files_compare(blk_piece one, blk_piece other) {
    const uint64_t shared = bytes_shared(one, other);
    BK_ASSERT(shared <= one.text_bytes);
    BK_ASSERT(shared <= other.text_bytes);
    if (shared == one.text_bytes) return shared == other.text_bytes ? 0 : -1;
    if (shared == other.text_bytes) return 1;
    return one.text[shared] < other.text[shared] ? -1 : 1;
}

static int32_t numbers_compare(uint32_t one, uint32_t other) {
    if (one == other) return 0;
    return one < other ? -1 : 1;
}

static int32_t references_compare(const blk_reference *one, const blk_reference *other) {
    BK_ASSERT(one != NULL);
    BK_ASSERT(other != NULL);
    int32_t order = files_compare(one->file, other->file);
    if (order == 0) order = numbers_compare(one->line, other->line);
    if (order == 0) order = numbers_compare(one->unit, other->unit);
    if (order == 0) order = numbers_compare(one->line_end, other->line_end);
    if (order == 0) order = numbers_compare(one->unit_end, other->unit_end);
    return order;
}

static bool references_is_after(const void *context, uint32_t a, uint32_t b) {
    const references_sorted *self = context;
    BK_ASSERT(a < self->count);
    BK_ASSERT(b < self->count);
    const blk_reference *one = &self->references[a];
    const blk_reference *other = &self->references[b];
    const int32_t order = references_compare(one, other);
    return order == 0 ? one->id > other->id : order > 0;
}

static void references_swap(void *context, uint32_t a, uint32_t b) {
    const references_sorted *self = context;
    BK_ASSERT(a < self->count);
    BK_ASSERT(b < self->count);
    const blk_reference kept = self->references[a];
    self->references[a] = self->references[b];
    self->references[b] = kept;
}

uint32_t bk_references_sort(blk_reference *references, uint32_t count) {
    BK_ASSERT(references != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    references_sorted self = {.references = references, .count = count};
    bk_sort(
        &(bk_sort_by){.is_after = references_is_after, .swap = references_swap, .context = &self},
        count);
    uint32_t left = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bool is_new = left == 0 ||
                            references_compare(&references[left - 1U], &references[index]) != 0;
        if (!is_new) continue;
        references[left] = references[index];
        left += 1;
    }
    BK_ASSERT(left <= count);
    return left;
}

static uint64_t gap_between(uint64_t one, uint64_t other) {
    BK_ASSERT(one <= UINT32_MAX);
    BK_ASSERT(other <= UINT32_MAX);
    return one > other ? one - other : other - one;
}

uint32_t bk_references_nearest(
    const blk_reference *references, uint32_t count, const blk_reference *place) {
    BK_ASSERT(references != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    uint32_t nearest = BK_INDEX_NONE;
    uint64_t nearest_shared = 0;
    uint64_t nearest_far = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_reference *one = &references[index];
        const uint64_t shared = letters_shared(one->file, place->file);
        const uint64_t far = (gap_between(one->line, place->line) * LINE_WEIGHT) +
                             gap_between(one->unit, place->unit);
        const bool is_nearer = nearest == BK_INDEX_NONE || shared > nearest_shared ||
                               (shared == nearest_shared && far < nearest_far);
        if (!is_nearer) continue;
        nearest = index;
        nearest_shared = shared;
        nearest_far = far;
    }
    BK_ASSERT((nearest == BK_INDEX_NONE) == (count == 0));
    return nearest;
}

uint32_t bk_references_next(
    const blk_reference *references, uint32_t count, uint32_t current, bool is_next) {
    BK_ASSERT(references != NULL);
    BK_ASSERT(current < count);
    // In order, the next one of the last of a file is the first of the next file.
    if (is_next) return current + 1U == count ? 0 : current + 1U;
    return current == 0 ? count - 1U : current - 1U;
}
