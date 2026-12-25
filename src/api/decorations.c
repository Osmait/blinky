// The part of `blinky.h` about decorations: what marks a document. The places of the app are
// checked here, and `view/decorations.h` keeps them.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/users.h"
#include "text/marks.h"
#include "view/decorations.h"
#include "view/lanes.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The numbers of the app are the ones of the core.
_Static_assert(BLK_MARK_COLLAPSES == BK_MARK_COLLAPSES, "the same number");
_Static_assert(BLK_PAINT_MINIMAP == BK_PAINT_MINIMAP, "the same number");
_Static_assert(BK_PAINT_ALL == 2U * BLK_PAINT_MINIMAP - 1U, "every paint");
_Static_assert(BLK_DECORATION_KEEPS_LANE == BK_DECORATION_KEEPS_LANE, "the same number");
_Static_assert(BLK_DECORATION_FROM_LEFT == BK_DECORATION_FROM_LEFT, "the same number");
_Static_assert(BLK_DECORATION_FROM_RIGHT == BK_DECORATION_FROM_RIGHT, "the same number");
_Static_assert(BK_DECORATION_FLAGS == 2U * BLK_DECORATION_FROM_RIGHT - 1U, "every flag");

// One block of the allocator of the app: this, then the decorations.
typedef struct api_decorations {
    bk_decorations inside;
    bk_document *document;
    blk_allocator allocator;
    uint64_t size_bytes;
    bk_users users; // Views.
} api_decorations;

static api_decorations *decorations_of(blk_decorations *decorations) {
    BK_ASSERT(decorations != NULL);
    api_decorations *same = (api_decorations *)decorations;
    BK_ASSERT(same->document != NULL);
    return same;
}

bk_users *bk_api_decorations_users(blk_decorations *decorations) {
    api_decorations *self = decorations_of(decorations);
    BK_ASSERT(self->allocator.release != NULL);
    return &self->users;
}

static const api_decorations *decorations_const(const blk_decorations *decorations) {
    BK_ASSERT(decorations != NULL);
    const api_decorations *same = (const api_decorations *)decorations;
    BK_ASSERT(same->document != NULL);
    return same;
}

const bk_decorations *bk_api_decorations(
    const blk_decorations *decorations, const bk_document *document) {
    const api_decorations *self = decorations_const(decorations);
    BK_ASSERT(document != NULL);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    return self->document == document ? &self->inside : NULL;
}

static api_decorations *decorations_layout(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= BK_MARKS_MAX);
    api_decorations *self = bk_arena_take(arena, sizeof(api_decorations), alignof(api_decorations));
    const bk_decorations inside = bk_decorations_create(arena, count_max);
    if (bk_arena_is_measuring(arena)) return NULL;
    self->inside = inside;
    return self;
}

blk_result blk_decorations_create(const blk_allocator *allocator, blk_document *document,
    uint32_t count_max, blk_decorations **decorations) {
    BK_ASSERT(allocator != NULL);
    BK_ASSERT(decorations != NULL);
    if (document == NULL || count_max == 0 || count_max > BK_MARKS_MAX) return BLK_INVALID;
    bk_arena arena = bk_arena_measure();
    (void)decorations_layout(&arena, count_max);
    const bk_result taken = bk_app_memory_take(allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_decorations *self = decorations_layout(&arena, count_max);
    bk_arena_seal(&arena);
    BK_ASSERT(arena.used_bytes == arena.size_bytes);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = *allocator;
    self->size_bytes = arena.size_bytes;
    self->document = bk_api_document(document);
    bk_users_open(&self->users);
    const bk_result result = bk_decorations_attach(&self->inside, self->document);
    if (result != BK_OK) {
        bk_app_memory_release(allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    *decorations = (blk_decorations *)self;
    return BLK_OK;
}

void blk_decorations_destroy(blk_decorations *decorations) {
    api_decorations *self = decorations_of(decorations);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(!bk_users_has_any(&self->users)); // The views leave them first.
    bk_decorations_detach(&self->inside, self->document);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

static blk_result decoration_check(
    const api_decorations *self, const blk_decoration_options *options) {
    BK_ASSERT(self->document != NULL);
    BK_ASSERT(options != NULL);
    if (options->marks > BK_MARK_FLAGS) return BLK_UNSUPPORTED;
    if (options->decoration.paint > BK_PAINT_ALL) return BLK_UNSUPPORTED;
    if (options->decoration.flags > BK_DECORATION_FLAGS) return BLK_UNSUPPORTED;
    if (options->decoration.lane >= BK_LANES_MAX) return BLK_INVALID;
    return bk_api_range_is_good(self->document, options->start, options->end) ? BLK_OK
                                                                              : BLK_INVALID;
}

static bk_decoration_options decoration_inside(const blk_decoration_options *options) {
    BK_ASSERT(options->start <= options->end);
    BK_ASSERT(options->end <= UINT32_MAX);
    return (bk_decoration_options){
        .range = {.start = (uint32_t)options->start, .end = (uint32_t)options->end},
        .marks = options->marks,
        .decoration = options->decoration};
}

blk_result blk_decorations_add(
    blk_decorations *decorations, const blk_decoration_options *options, blk_mark *added) {
    api_decorations *self = decorations_of(decorations);
    BK_ASSERT(added != NULL);
    BK_ASSERT(options != NULL);
    blk_decoration_options own;
    blk_result known = bk_app_decoration_options_read(&own, options);
    if (known == BLK_OK) known = decoration_check(self, &own);
    if (known != BLK_OK) return known;
    const bk_decoration_options inside = decoration_inside(&own);
    return bk_api_result(bk_decorations_add(&self->inside, &inside, added));
}

blk_result blk_decorations_change(
    blk_decorations *decorations, blk_mark decoration, const blk_decoration_options *options) {
    api_decorations *self = decorations_of(decorations);
    BK_ASSERT(options != NULL);
    blk_decoration_options own;
    blk_result known = bk_app_decoration_options_read(&own, options);
    if (known == BLK_OK) known = decoration_check(self, &own);
    if (known != BLK_OK) return known;
    if (!bk_marks_is_used(&self->inside.marks, decoration)) return BLK_NOTHING_TO_DO;
    const bk_decoration_options inside = decoration_inside(&own);
    bk_decorations_change(&self->inside, decoration, &inside);
    BK_ASSERT(bk_marks_is_used(&self->inside.marks, decoration));
    return BLK_OK;
}

blk_result blk_decorations_remove(blk_decorations *decorations, blk_mark decoration) {
    api_decorations *self = decorations_of(decorations);
    if (!bk_marks_is_used(&self->inside.marks, decoration)) return BLK_NOTHING_TO_DO;
    BK_ASSERT(self->inside.marks.count > 0);
    bk_decorations_remove(&self->inside, decoration);
    BK_ASSERT(!bk_marks_is_used(&self->inside.marks, decoration));
    return BLK_OK;
}

void blk_decorations_clear(blk_decorations *decorations, uint32_t owner) {
    api_decorations *self = decorations_of(decorations);
    BK_ASSERT(self->inside.marks.count <= self->inside.marks.count_max);
    bk_decorations_clear(&self->inside, owner);
    BK_ASSERT(self->document != NULL);
}

blk_result blk_decorations_get(
    const blk_decorations *decorations, blk_mark decoration, blk_decoration_options *options) {
    const api_decorations *self = decorations_const(decorations);
    BK_ASSERT(options != NULL);
    const blk_result known = bk_app_decoration_options_fits(options);
    if (known != BLK_OK) return known;
    if (!bk_marks_is_used(&self->inside.marks, decoration)) return BLK_NOTHING_TO_DO;
    const bk_mark_range range = bk_marks_range(&self->inside.marks, decoration);
    const blk_decoration_options own = {.marks = bk_marks_flags(&self->inside.marks, decoration),
        .start = range.start,
        .end = range.end,
        .decoration = bk_decorations_get(&self->inside, decoration)};
    bk_app_decoration_options_write(options, &own);
    return BLK_OK;
}

uint32_t blk_decorations_find(const blk_decorations *decorations, uint64_t start, uint64_t end,
    blk_decoration_found *found, uint32_t found_max) {
    const api_decorations *self = decorations_const(decorations);
    BK_ASSERT(found != NULL || found_max == 0);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    if (start > end || start > UINT32_MAX) return 0;
    const bk_mark_range range = {
        .start = (uint32_t)start, .end = end < UINT32_MAX ? (uint32_t)end : UINT32_MAX};
    // Also the ones that paint nothing, which `bk_decorations_search` leaves out.
    bk_marks_walk walk = bk_marks_search(&self->inside.marks, range);
    uint32_t count = 0;
    bk_mark_found each;
    while (bk_marks_next(&self->inside.marks, &walk, &each)) {
        if (count < found_max) {
            found[count] = (blk_decoration_found){.mark = each.mark,
                .start = each.range.start,
                .end = each.range.end,
                .decoration = bk_decorations_get(&self->inside, each.mark)};
        }
        count += 1;
    }
    return count;
}
