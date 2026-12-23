#include "lsp/pieces.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stdint.h>

static void piece_shift(bk_lsp_piece *piece, uint32_t end_old, uint32_t end_new) {
    BK_ASSERT(piece->start_new > end_old);
    BK_ASSERT(piece->end_new >= piece->start_new);
    piece->start_new = piece->start_new - end_old + end_new;
    piece->end_new = piece->end_new - end_old + end_new;
}

bool bk_lsp_pieces_add(bk_lsp_pieces *self, uint32_t start, uint32_t end_old, uint32_t end_new) {
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    // The ones after it only move. A command changes its text in order, so there are few.
    uint32_t last = self->count;
    while (last > 0 && self->list[last - 1U].start_new > end_old) {
        last -= 1;
        piece_shift(&self->list[last], end_old, end_new);
    }
    uint32_t first = last;
    while (first > 0 && self->list[first - 1U].end_new >= start) first -= 1;

    bk_lsp_piece whole = {.start_new = start, .end_new = end_new};
    if (first == last) {
        if (self->count == self->list_max) return false;
        const bk_lsp_piece *before = first > 0 ? &self->list[first - 1U] : &(bk_lsp_piece){0};
        whole.start_old = start - before->end_new + before->end_old;
        whole.end_old = whole.start_old + (end_old - start);
    } else {
        // What was there and is not of the change goes with it, on both sides.
        const bk_lsp_piece *one = &self->list[first];
        const bk_lsp_piece *other = &self->list[last - 1U];
        whole.start_old = one->start_old;
        whole.end_old = other->end_old;
        if (one->start_new < start) whole.start_new = one->start_new;
        if (one->start_new > start) whole.start_old -= one->start_new - start;
        if (other->end_new > end_old) whole.end_new += other->end_new - end_old;
        if (other->end_new < end_old) whole.end_old += end_old - other->end_new;
    }
    BK_ASSERT(whole.start_old <= whole.end_old);
    BK_ASSERT(whole.start_new <= whole.end_new);
    const uint64_t after = self->count - last;
    bk_memory_move(&self->list[first + 1U], &self->list[last], after * sizeof(self->list[0]));
    self->list[first] = whole;
    self->count = first + 1U + (uint32_t)after;
    return true;
}
