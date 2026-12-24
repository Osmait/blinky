// The blocks of memory of the module. The core says the size of a block again when it gives it
// back, so there is nothing before each one, and a hole keeps what is known of it inside.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// Every block starts in a multiple of this and takes a multiple of it.
#define WEB_HEAP_UNIT 64U

/// The memory grows in steps of this.
#define WEB_HEAP_PAGE_BYTES 65536U

/// Makes the memory longer by so many bytes, just after its end. False if there are no more.
typedef bool (*web_heap_grow)(void *context, uint64_t bytes);

typedef struct web_heap {
    uint8_t *base; // A multiple of WEB_HEAP_UNIT.
    uint64_t size_bytes;
    uint64_t used_bytes;
    uint64_t first; // Where the first hole starts, or `size_bytes` if there is none.
    web_heap_grow grow;
    void *context;
} web_heap;

/// Over a memory that has nothing yet: it asks for its first bytes with the first block.
web_heap web_heap_open(void *base, web_heap_grow grow, void *context);

/// NULL if there is no memory. What is in it is anything.
void *web_heap_take(web_heap *heap, uint64_t bytes);

/// With the same size as when it was taken.
void web_heap_give(web_heap *heap, void *block, uint64_t bytes);
