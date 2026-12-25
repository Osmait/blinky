// The room that an object of `blinky.h` gets when its document grows: one block, apart from the one
// where the object is. The next growth asks for another one and gives this one back.
#pragma once

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "text/document.h"
#include "text/growers.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct api_growth {
    bk_grower grower;
    bk_document *document; // Where it is told.
    void *memory;          // What the object uses now. NULL while it has its first room.
    uint64_t memory_bytes;
    void *next; // Between the two steps of a growth.
    uint64_t next_bytes;
    uint32_t next_max; // The limit that it has room for.
} api_growth;

/// `grower` without `next`. The object does not move from now on.
void bk_api_growth_open(api_growth *self, bk_document *document, bk_grower grower);
void bk_api_growth_close(api_growth *self, const blk_allocator *allocator);

/// A limit that grows by `more`, over the one that there was or over what is used, if that is more.
/// Up to `max`.
uint32_t bk_api_growth_limit(uint32_t limit, uint32_t used, uint32_t more, uint32_t max);

/// The first step, with an arena that measured the new room for `limit`.
bk_result bk_api_growth_take(
    api_growth *self, const blk_allocator *allocator, bk_arena *arena, uint32_t limit);

/// The second one: whether there is a new room, and then an arena over it.
bool bk_api_growth_is_ready(const api_growth *self);
bk_arena bk_api_growth_arena(const api_growth *self);

/// The end of it: the object uses the new room, or it goes back.
void bk_api_growth_end(api_growth *self, const blk_allocator *allocator, bool is_good);
