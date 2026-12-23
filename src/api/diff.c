// The part of `blinky.h` about the difference of two texts, over `src/features/diff.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "features/diff.h"
#include "features/diff_lines.h"
#include "features/diff_moves.h"
#include "features/diff_side.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIFF_FLAGS_ALL (BLK_DIFF_IGNORES_BLANKS | BLK_DIFF_WORD_PARTS | BLK_DIFF_MOVES)

// One block of the allocator of the app: this, then the memory of the work and of the answer.
typedef struct api_diff {
    blk_allocator allocator;
    uint64_t size_bytes;
    bool is_open;  // It had two texts some time.
    bool is_ended; // They have an answer.
    bk_diff inside;
} api_diff;

static api_diff *diff_of(blk_diff *diff) {
    BK_ASSERT(diff != NULL);
    api_diff *same = (api_diff *)diff;
    BK_ASSERT(same->size_bytes > sizeof(*same));
    return same;
}

static const api_diff *diff_of_const(const blk_diff *diff) {
    BK_ASSERT(diff != NULL);
    const api_diff *same = (const api_diff *)diff;
    BK_ASSERT(same->size_bytes > sizeof(*same));
    return same;
}

static api_diff *diff_layout(bk_arena *arena, const bk_diff_limits *limits) {
    BK_ASSERT(limits->lines_max > 0);
    api_diff *self = bk_arena_take(arena, sizeof(api_diff), alignof(api_diff));
    const bk_diff inside = bk_diff_create(arena, limits);
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    self->inside = inside;
    self->is_open = false;
    self->is_ended = false;
    return self;
}

static bool diff_options_are_good(const blk_diff_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(BK_DIFF_LINES_MAX > 0);
    if (options->size != sizeof(*options)) return false;
    if (options->allocator.allocate == NULL || options->allocator.release == NULL) return false;
    if (options->lines_max == 0 || options->lines_max > BK_DIFF_LINES_MAX) return false;
    return options->text_bytes_max < UINT32_MAX;
}

blk_result blk_diff_create(const blk_diff_options *options, blk_diff **diff) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(diff != NULL);
    if (!diff_options_are_good(options)) return BLK_INVALID;
    const bk_diff_limits limits = bk_diff_usual_limits(
        options->lines_max, (uint32_t)options->text_bytes_max);
    bk_arena arena = bk_arena_measure();
    (void)diff_layout(&arena, &limits);
    const uint64_t size_bytes = arena.used_bytes;
    if (size_bytes > SIZE_MAX) return BLK_OUT_OF_MEMORY;
    void *memory = options->allocator.allocate(
        options->allocator.context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size_bytes);
    api_diff *self = diff_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == memory);
    self->allocator = options->allocator;
    self->size_bytes = size_bytes;
    *diff = (blk_diff *)self;
    return BLK_OK;
}

void blk_diff_destroy(blk_diff *diff) {
    api_diff *self = diff_of(diff);
    const blk_allocator allocator = self->allocator;
    const uint64_t size_bytes = self->size_bytes;
    BK_ASSERT(allocator.release != NULL);
    BK_ASSERT(size_bytes >= sizeof(*self));
    bk_memory_allow(self, size_bytes);
    allocator.release(allocator.context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

blk_result blk_diff_open(blk_diff *diff, const blk_diff_question *question) {
    api_diff *self = diff_of(diff);
    BK_ASSERT(question != NULL);
    if (question->size != sizeof(*question) || question->flags > DIFF_FLAGS_ALL) return BLK_INVALID;
    if (question->original == NULL || question->modified == NULL) return BLK_INVALID;
    const bk_diff_options options = {
        .ignores_blanks = (question->flags & BLK_DIFF_IGNORES_BLANKS) != 0,
        .has_parts = (question->flags & BLK_DIFF_WORD_PARTS) != 0,
        .has_moves = (question->flags & BLK_DIFF_MOVES) != 0,
        .steps_max = question->steps_max};
    self->is_open = false;
    self->is_ended = false;
    const bk_result result = bk_diff_open(&self->inside, bk_api_reader(question->original),
        bk_api_reader(question->modified), &options);
    BK_ASSERT(result == BK_OK || result == BK_LIMIT_REACHED);
    if (result != BK_OK) return bk_api_result(result);
    self->is_open = true;
    return BLK_OK;
}

uint32_t blk_diff_run(blk_diff *diff, uint32_t work) {
    api_diff *self = diff_of(diff);
    BK_ASSERT(!self->is_ended || self->is_open);
    // Without texts there is nothing to do, and an app that waits for the end has to see one.
    if (!self->is_open || self->is_ended) return 1;
    self->is_ended = bk_diff_run(&self->inside, work == 0 ? 1U : work);
    return self->is_ended ? 1U : 0U;
}

blk_result blk_diff_info_get(const blk_diff *diff, blk_diff_info *info) {
    const api_diff *self = diff_of_const(diff);
    BK_ASSERT(info != NULL);
    if (info->size != sizeof(*info)) return BLK_INVALID;
    if (!self->is_open) return BLK_INVALID;
    if (!self->is_ended) return BLK_BUSY;
    const bk_diff_result result = bk_diff_get(&self->inside);
    BK_ASSERT(result.changes_count <= self->inside.changes_count);
    *info = (blk_diff_info){.size = sizeof(*info),
        .changes_count = result.changes_count,
        .moves_count = result.moves_count,
        .is_late = result.is_late ? 1U : 0U,
        .is_coarse = result.is_coarse ? 1U : 0U,
        .lacks_moves = result.lacks_moves ? 1U : 0U};
    return BLK_OK;
}

static blk_diff_lines diff_lines_of(const bk_diff_pair *pair) {
    BK_ASSERT(pair->of[0].start <= pair->of[0].end);
    BK_ASSERT(pair->of[1].start <= pair->of[1].end);
    return (blk_diff_lines){.original = {.start = pair->of[0].start, .end = pair->of[0].end},
        .modified = {.start = pair->of[1].start, .end = pair->of[1].end}};
}

// How many of a list go in the room of the app, from one of them on.
static uint32_t diff_count(uint32_t first, uint32_t count, uint32_t room) {
    if (first >= count) return 0;
    const uint32_t left = count - first;
    BK_ASSERT(left > 0);
    BK_ASSERT(left <= count);
    return left < room ? left : room;
}

uint32_t blk_diff_changes(
    const blk_diff *diff, uint32_t first, blk_diff_change *changes, uint32_t changes_max) {
    const api_diff *self = diff_of_const(diff);
    BK_ASSERT(changes != NULL || changes_max == 0);
    if (!self->is_ended) return 0;
    BK_ASSERT(self->is_open);
    const uint32_t count = diff_count(first, self->inside.changes_count, changes_max);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_diff_change *change = &self->inside.changes[first + index];
        changes[index] = (blk_diff_change){.lines = diff_lines_of(&change->lines),
            .parts_first = change->parts_first,
            .parts_count = change->parts_count};
    }
    return count;
}

uint32_t blk_diff_parts(
    const blk_diff *diff, uint32_t first, blk_diff_part *parts, uint32_t parts_max) {
    const api_diff *self = diff_of_const(diff);
    BK_ASSERT(parts != NULL || parts_max == 0);
    if (!self->is_ended) return 0;
    BK_ASSERT(self->is_open);
    const uint32_t count = diff_count(first, self->inside.parts_count, parts_max);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_diff_part *part = &self->inside.parts[first + index];
        parts[index] = (blk_diff_part){
            .original = {.start = part->start[0].at, .end = part->end[0].at},
            .modified = {.start = part->start[1].at, .end = part->end[1].at}};
    }
    return count;
}

uint32_t blk_diff_moves(
    const blk_diff *diff, uint32_t first, blk_diff_move *moves, uint32_t moves_max) {
    const api_diff *self = diff_of_const(diff);
    BK_ASSERT(moves != NULL || moves_max == 0);
    if (!self->is_ended) return 0;
    BK_ASSERT(self->is_open);
    const bk_diff_result result = bk_diff_get(&self->inside);
    const uint32_t count = diff_count(first, result.moves_count, moves_max);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_diff_move *move = &result.moves[first + index];
        moves[index] = (blk_diff_move){.lines = diff_lines_of(&move->lines),
            .changes_first = move->changes_first,
            .changes_count = move->changes_count};
    }
    return count;
}
