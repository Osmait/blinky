#include "api/growth.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "blinky.h"
#include "text/document.h"
#include "text/growers.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_api_growth_open(api_growth *self, bk_document *document, bk_grower grower) {
    BK_ASSERT(grower.context != NULL);
    BK_ASSERT(grower.next == NULL);
    *self = (api_growth){.grower = grower, .document = document};
    bk_growers_add(document, &self->grower);
}

void bk_api_growth_close(api_growth *self, const blk_allocator *allocator) {
    BK_ASSERT(self->next == NULL);
    BK_ASSERT((self->memory == NULL) == (self->memory_bytes == 0));
    bk_growers_remove(self->document, &self->grower);
    if (self->memory != NULL) bk_app_memory_release(allocator, self->memory, self->memory_bytes);
    self->memory = NULL;
}

uint32_t bk_api_growth_limit(uint32_t limit, uint32_t used, uint32_t more, uint32_t max) {
    BK_ASSERT(limit <= max);
    BK_ASSERT(limit > 0);
    const uint32_t from = used > limit ? used : limit;
    if (from >= max) return max;
    return more < max - from ? from + more : max;
}

bk_result bk_api_growth_take(
    api_growth *self, const blk_allocator *allocator, bk_arena *arena, uint32_t limit) {
    BK_ASSERT(self->next == NULL);
    BK_ASSERT(limit > 0);
    const bk_result result = bk_app_memory_take(allocator, arena);
    if (result != BK_OK) return result;
    self->next = arena->memory;
    self->next_bytes = arena->size_bytes;
    self->next_max = limit;
    return BK_OK;
}

bool bk_api_growth_is_ready(const api_growth *self) {
    BK_ASSERT((self->next == NULL) == (self->next_bytes == 0));
    BK_ASSERT(self->next == NULL || self->next != self->memory);
    return self->next != NULL;
}

bk_arena bk_api_growth_arena(const api_growth *self) {
    BK_ASSERT(bk_api_growth_is_ready(self));
    BK_ASSERT(self->next_max > 0);
    return bk_arena_open(self->next, self->next_bytes);
}

void bk_api_growth_end(api_growth *self, const blk_allocator *allocator, bool is_good) {
    BK_ASSERT(bk_api_growth_is_ready(self));
    BK_ASSERT(allocator->release != NULL);
    void *old = is_good ? self->memory : self->next;
    const uint64_t old_bytes = is_good ? self->memory_bytes : self->next_bytes;
    if (is_good) {
        self->memory = self->next;
        self->memory_bytes = self->next_bytes;
    }
    self->next = NULL;
    self->next_bytes = 0;
    if (old != NULL) bk_app_memory_release(allocator, old, old_bytes);
}
