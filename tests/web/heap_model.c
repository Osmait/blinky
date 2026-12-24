#include "web/heap_model.h"

#include "test.h"
#include "web/heap.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PAGES_MAX 8U
#define UNITS_MAX (PAGES_MAX * WEB_HEAP_PAGE_BYTES / WEB_HEAP_UNIT)
#define BLOCKS_MAX 63U

typedef struct block {
    uint8_t *memory; // NULL if it is not taken.
    uint64_t bytes;
} block;

typedef struct model {
    web_heap heap;
    uint64_t bytes; // That the memory has.
    block blocks[BLOCKS_MAX + 1U];
    uint8_t owners[UNITS_MAX]; // The block of each unit plus one, or zero.
} model;

static alignas(WEB_HEAP_UNIT) uint8_t memory[PAGES_MAX * WEB_HEAP_PAGE_BYTES];

static bool model_grow(void *context, uint64_t bytes) {
    model *self = context;
    TEST_CHECK(bytes > 0 && bytes % WEB_HEAP_PAGE_BYTES == 0);
    if (bytes > sizeof(memory) - self->bytes) return false;
    self->bytes += bytes;
    return true;
}

static uint32_t units_of(uint64_t bytes) {
    return (uint32_t)((bytes + WEB_HEAP_UNIT - 1U) / WEB_HEAP_UNIT);
}

// The first place with so many free units in a row, up to `end`, or `end` if there is none.
static uint32_t model_find(const model *self, uint32_t units, uint32_t end) {
    uint32_t free = 0;
    for (uint32_t at = 0; at < end; at += 1) {
        free = self->owners[at] == 0 ? free + 1U : 0U;
        if (free == units) return at + 1U - units;
    }
    return end;
}

static void model_take(model *self, uint32_t index, uint64_t bytes) {
    block *one = &self->blocks[index];
    const uint32_t units = units_of(bytes);
    const uint32_t before = (uint32_t)(self->bytes / WEB_HEAP_UNIT);
    const uint32_t expected = model_find(self, units, before);
    uint8_t *taken = web_heap_take(&self->heap, bytes);
    if (taken == NULL) {
        // Not even with all the pages that there may be.
        TEST_CHECK(expected == before && model_find(self, units, UNITS_MAX) == UNITS_MAX);
        return;
    }
    const uint32_t start = (uint32_t)((uint64_t)(taken - memory) / WEB_HEAP_UNIT);
    TEST_CHECK((uint64_t)(taken - memory) % WEB_HEAP_UNIT == 0);
    // The first hole where it fits. The memory only grows when there is none.
    TEST_CHECK(expected == before ? start == model_find(self, units, UNITS_MAX)
                                  : start == expected && self->bytes / WEB_HEAP_UNIT == before);
    TEST_CHECK(start + units <= self->bytes / WEB_HEAP_UNIT);
    for (uint32_t at = start; at < start + units; at += 1) {
        TEST_CHECK(self->owners[at] == 0);
        self->owners[at] = (uint8_t)(index + 1U);
    }
    *one = (block){.memory = taken, .bytes = bytes};
    memset(taken, (int)(index + 1U), (size_t)bytes);
}

static void model_give(model *self, uint32_t index) {
    block *one = &self->blocks[index];
    for (uint64_t at = 0; at < one->bytes; at += 1) {
        TEST_CHECK(one->memory[at] == index + 1U); // Nobody else wrote in it.
    }
    const uint32_t start = (uint32_t)((uint64_t)(one->memory - memory) / WEB_HEAP_UNIT);
    memset(&self->owners[start], 0, units_of(one->bytes));
    web_heap_give(&self->heap, one->memory, one->bytes);
    *one = (block){.memory = NULL};
}

static void model_check(const model *self) {
    uint64_t used = 0;
    for (uint32_t index = 0; index < BLOCKS_MAX; index += 1) {
        used += units_of(self->blocks[index].bytes) * (uint64_t)WEB_HEAP_UNIT;
    }
    TEST_CHECK(self->heap.used_bytes == used);
    TEST_CHECK(self->heap.size_bytes == self->bytes);
}

void web_heap_model_run(const uint8_t *actions, uint32_t count) {
    static model self;
    self = (model){.bytes = 0};
    self.heap = web_heap_open(memory, model_grow, &self);
    for (uint32_t at = 0; at + 1U < count; at += 2U) {
        const uint32_t index = actions[at] % BLOCKS_MAX;
        const uint32_t size = actions[at + 1U];
        if (self.blocks[index].memory != NULL) {
            model_give(&self, index);
        } else {
            // From one byte to a bit more than a page, and most of them small.
            model_take(&self, index, size < 200U ? size * 7U + 1U : (size - 199U) * 1201U);
        }
        model_check(&self);
    }
    for (uint32_t index = 0; index < BLOCKS_MAX; index += 1) {
        if (self.blocks[index].memory != NULL) model_give(&self, index);
    }
    model_check(&self);
    // All of it is one hole again.
    if (self.bytes > 0) TEST_CHECK(web_heap_take(&self.heap, self.bytes) == memory);
}
