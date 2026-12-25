// The part of `blinky.h` about growing the selections, over `src/language/grow.h`. The commands are
// in `editor.c`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/users.h"
#include "language/grow.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define GROWING_CURSORS_MAX (1U << 24U)

// One block of the allocator of the app: this, then the selections.
typedef struct api_growing {
    bk_grow inside;
    blk_allocator allocator;
    uint64_t size_bytes;
    bk_users users; // Editors.
} api_growing;

static api_growing *growing_of(blk_growing *growing) {
    BK_ASSERT(growing != NULL);
    api_growing *same = (api_growing *)growing;
    BK_ASSERT(same->size_bytes > sizeof(*same));
    return same;
}

bk_grow *bk_api_growing(blk_growing *growing) {
    api_growing *self = growing_of(growing);
    BK_ASSERT(self->inside.count_max > 0);
    // What it remembers may be of another editor.
    self->inside.count = 0;
    BK_ASSERT(self->inside.origins != NULL);
    return &self->inside;
}

bk_users *bk_api_growing_users(blk_growing *growing) {
    api_growing *self = growing_of(growing);
    BK_ASSERT(self->allocator.release != NULL);
    return &self->users;
}

static api_growing *growing_layout(bk_arena *arena, uint32_t cursors_max) {
    BK_ASSERT(cursors_max > 0);
    api_growing *self = bk_arena_take(arena, sizeof(api_growing), alignof(api_growing));
    const bk_grow inside = bk_grow_create(arena, cursors_max);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    if (self != NULL) self->inside = inside;
    return self;
}

blk_result blk_growing_create(
    const blk_allocator *allocator, uint32_t cursors_max, blk_growing **growing) {
    BK_ASSERT(allocator != NULL);
    BK_ASSERT(growing != NULL);
    if (cursors_max == 0 || cursors_max > GROWING_CURSORS_MAX) return BLK_INVALID;
    bk_arena arena = bk_arena_measure();
    (void)growing_layout(&arena, cursors_max);
    const bk_result taken = bk_app_memory_take(allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_growing *self = growing_layout(&arena, cursors_max);
    bk_arena_seal(&arena);
    BK_ASSERT(arena.used_bytes == arena.size_bytes);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = *allocator;
    self->size_bytes = arena.size_bytes;
    bk_users_open(&self->users);
    *growing = (blk_growing *)self;
    return BLK_OK;
}

void blk_growing_destroy(blk_growing *growing) {
    api_growing *self = growing_of(growing);
    BK_ASSERT(self->size_bytes > sizeof(*self));
    BK_ASSERT(!bk_users_has_any(&self->users)); // The editors leave it first.
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}
