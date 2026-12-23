// The part of `blinky.h` that makes edits smaller, over `src/features/smaller_edits.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "features/letter_diff.h"
#include "features/smaller_edits.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SMALLER_LETTERS_MAX (1U << 24U)
#define SMALLER_ROUNDS_MAX 32767U

// One block of the allocator of the app.
typedef struct api_smaller {
    blk_allocator allocator;
    uint64_t size_bytes;
    bk_smaller inside;
} api_smaller;

static uint32_t smaller_or(uint32_t value, uint32_t usual) {
    BK_ASSERT(usual > 0);
    const uint32_t chosen = value == 0 ? usual : value;
    BK_ASSERT(chosen > 0);
    return chosen;
}

static api_smaller *smaller_layout(bk_arena *arena, const bk_smaller_limits *limits) {
    api_smaller *self = bk_arena_take(arena, sizeof(api_smaller), alignof(api_smaller));
    const bk_smaller inside = bk_smaller_create(arena, limits);
    BK_ASSERT(limits->edits_max > 0);
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    self->inside = inside;
    return self;
}

blk_result blk_smaller_create(const blk_smaller_options *options, blk_smaller **smaller) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(smaller != NULL);
    if (options->size != sizeof(*options) || options->reserved != 0) return BLK_INVALID;
    if (options->allocator.allocate == NULL || options->allocator.release == NULL) {
        return BLK_INVALID;
    }
    const bk_smaller_limits limits = {
        .letters = {.letters_max = smaller_or(options->letters_max, 100000),
            .rounds_max = smaller_or(options->rounds_max, 1447)},
        .edits_max = smaller_or(options->edits_max, 16384),
        .text_bytes_max = smaller_or(options->text_bytes_max, 1U << 20U)};
    if (limits.letters.letters_max > SMALLER_LETTERS_MAX) return BLK_LIMIT_REACHED;
    if (limits.letters.rounds_max > SMALLER_ROUNDS_MAX) return BLK_LIMIT_REACHED;
    bk_arena arena = bk_arena_measure();
    (void)smaller_layout(&arena, &limits);
    const uint64_t size_bytes = arena.used_bytes;
    if (size_bytes > SIZE_MAX) return BLK_OUT_OF_MEMORY;
    void *memory = options->allocator.allocate(
        options->allocator.context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size_bytes);
    api_smaller *self = smaller_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == memory);
    self->allocator = options->allocator;
    self->size_bytes = size_bytes;
    *smaller = (blk_smaller *)self;
    return BLK_OK;
}

void blk_smaller_destroy(blk_smaller *smaller) {
    BK_ASSERT(smaller != NULL);
    api_smaller *self = (api_smaller *)smaller;
    const blk_allocator allocator = self->allocator;
    const uint64_t size_bytes = self->size_bytes;
    BK_ASSERT(allocator.release != NULL);
    bk_memory_allow(self, size_bytes);
    allocator.release(allocator.context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

blk_result blk_smaller_run(blk_smaller *smaller, const blk_document *document,
    const blk_smaller_question *question, blk_smaller_answer *answer) {
    BK_ASSERT(smaller != NULL);
    BK_ASSERT(question != NULL);
    api_smaller *self = (api_smaller *)smaller;
    if (question->size != sizeof(*question) || answer->size != sizeof(*answer)) return BLK_INVALID;
    if ((question->flags & ~BLK_SMALLER_PRETTY) != 0) return BLK_INVALID;
    if (question->edits == NULL && question->count > 0) return BLK_INVALID;
    for (uint32_t index = 0; index < question->count; index += 1) {
        const blk_edit *edit = &question->edits[index];
        if ((edit->flags & ~BLK_EDIT_MOVES_ANCHORS) != 0 || edit->reserved != 0) return BLK_INVALID;
    }
    const uint64_t steps = question->steps_max == 0 ? UINT64_MAX : question->steps_max;
    const bk_result result = bk_smaller_run(&self->inside, bk_api_document_const(document),
        question->edits, question->count, question->flags == BLK_SMALLER_PRETTY, steps);
    if (result != BK_OK) return bk_api_result(result);
    *answer = (blk_smaller_answer){.size = sizeof(*answer),
        .count = self->inside.count,
        .edits = self->inside.edits,
        .is_coarse = self->inside.is_coarse ? 1U : 0U};
    return BLK_OK;
}
