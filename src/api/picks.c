// The part of `blinky.h` about what was accepted before. `src/features/completion_picks.h` does the
// work. What an app saved comes from a file, so it may say anything.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "features/completion_picks.h"
#include "rules/names.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PICKS_USUAL 300U
#define PICKS_TEXT_USUAL 16384U

_Static_assert(
    BLK_PICKS_RECENT_BY_PREFIX == (uint32_t)BK_COMPLETION_SELECT_RECENT_BY_PREFIX, "the same");

// One block of the allocator of the app: this, then the picks.
typedef struct api_picks {
    bk_completion_picks inside;
    blk_allocator allocator;
    uint64_t memory_bytes;
} api_picks;

static api_picks *picks_of(blk_picks *picks) {
    BK_ASSERT(picks != NULL);
    api_picks *same = (api_picks *)picks;
    BK_ASSERT(same->memory_bytes > sizeof(*same));
    return same;
}

bk_completion_picks *bk_api_picks(blk_picks *picks) {
    api_picks *self = picks_of(picks);
    BK_ASSERT(self->allocator.release != NULL);
    BK_ASSERT(self->inside.count <= self->inside.count_max);
    return &self->inside;
}

static bool saved_is_good(const blk_piece *piece) {
    BK_ASSERT(piece != NULL);
    if (piece->text_bytes > INT32_MAX) return false;
    BK_ASSERT(piece->text_bytes < UINT32_MAX);
    return bk_api_text_is_good(piece->text, piece->text_bytes);
}

static bk_name saved_name(const blk_piece *piece) {
    BK_ASSERT(piece != NULL);
    BK_ASSERT(piece->text_bytes <= UINT32_MAX);
    return (bk_name){.text = piece->text, .size = (uint32_t)piece->text_bytes};
}

static blk_piece saved_piece(bk_name name) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    BK_ASSERT(name.size < UINT32_MAX);
    return (blk_piece){.text = name.text, .text_bytes = name.size};
}

static api_picks *picks_layout(bk_arena *arena, uint32_t count_max, uint32_t texts_max) {
    api_picks *self = bk_arena_take(arena, sizeof(api_picks), alignof(api_picks));
    const bk_completion_picks inside = bk_completion_picks_create(arena, count_max, texts_max);
    BK_ASSERT(count_max > 0);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    if (self != NULL) self->inside = inside;
    return self;
}

blk_result blk_picks_create(const blk_picks_options *options, blk_picks **picks) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(picks != NULL);
    const blk_allocator *allocator = &options->allocator;
    if (options->size != sizeof(*options) || options->reserved != 0) return BLK_INVALID;
    if (allocator->allocate == NULL || allocator->release == NULL) return BLK_INVALID;
    if (options->selection > BLK_PICKS_RECENT_BY_PREFIX) return BLK_INVALID;
    if (options->picks_max > UINT16_MAX || options->text_bytes_max > INT32_MAX) return BLK_INVALID;
    const uint32_t count_max = options->picks_max > 0 ? options->picks_max : PICKS_USUAL;
    const uint32_t texts_max = options->text_bytes_max > 0 ? options->text_bytes_max
                                                           : PICKS_TEXT_USUAL;
    bk_arena arena = bk_arena_measure();
    (void)picks_layout(&arena, count_max, texts_max);
    const uint64_t size_bytes = arena.used_bytes;
    if (size_bytes > SIZE_MAX) return BLK_OUT_OF_MEMORY;
    void *memory = allocator->allocate(
        allocator->context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size_bytes);
    api_picks *self = picks_layout(&arena, count_max, texts_max);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == memory);
    self->allocator = *allocator;
    self->memory_bytes = size_bytes;
    bk_completion_picks_open(&self->inside, (bk_completion_selection)options->selection);
    *picks = (blk_picks *)self;
    return BLK_OK;
}

void blk_picks_destroy(blk_picks *picks) {
    api_picks *self = picks_of(picks);
    const blk_allocator allocator = self->allocator;
    const uint64_t size_bytes = self->memory_bytes;
    BK_ASSERT(allocator.release != NULL);
    BK_ASSERT(size_bytes > sizeof(*self));
    bk_memory_allow(self, size_bytes);
    allocator.release(allocator.context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

blk_result blk_picks_selection_set(blk_picks *picks, uint32_t selection) {
    api_picks *self = picks_of(picks);
    if (selection > BLK_PICKS_RECENT_BY_PREFIX) return BLK_INVALID;
    BK_ASSERT(self->allocator.release != NULL);
    bk_completion_picks_open(&self->inside, (bk_completion_selection)selection);
    BK_ASSERT(self->inside.selection == (bk_completion_selection)selection);
    return BLK_OK;
}

uint32_t blk_picks_count(const blk_picks *picks) {
    BK_ASSERT(picks != NULL);
    const api_picks *self = (const api_picks *)picks;
    BK_ASSERT(self->memory_bytes > sizeof(*self));
    BK_ASSERT(self->inside.count <= self->inside.count_max);
    return self->inside.count;
}

blk_result blk_picks_get(const blk_picks *picks, uint32_t at, blk_pick *pick) {
    BK_ASSERT(picks != NULL);
    BK_ASSERT(pick != NULL);
    const api_picks *self = (const api_picks *)picks;
    if (at >= self->inside.count) return BLK_INVALID;
    const bk_completion_pick inside = bk_completion_picks_at(&self->inside, at);
    *pick = (blk_pick){
        .key = saved_piece(inside.key), .insert = saved_piece(inside.insert), .kind = inside.kind};
    return BLK_OK;
}

blk_result blk_picks_restore(blk_picks *picks, const blk_pick *pick) {
    api_picks *self = picks_of(picks);
    BK_ASSERT(pick != NULL);
    if (pick->reserved != 0 || pick->kind >= BLK_PROPOSAL_KINDS) return BLK_INVALID;
    if (!saved_is_good(&pick->key) || !saved_is_good(&pick->insert)) return BLK_INVALID;
    const bk_completion_pick inside = {
        .key = saved_name(&pick->key), .insert = saved_name(&pick->insert), .kind = pick->kind};
    bk_completion_picks_restore(&self->inside, &inside);
    BK_ASSERT(self->inside.count <= self->inside.count_max);
    return BLK_OK;
}
