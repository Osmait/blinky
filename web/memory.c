// Where the memory of the heap comes from in a module: after everything else, and never back.
#include "module.h"

#include "check.h"
#include "heap.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The next page that nobody has. The heap is the only one that asks for more.
static uint32_t page_next;

void *web_memory_base(void) {
    page_next = (uint32_t)__builtin_wasm_memory_size(0);
    const uintptr_t base = page_next * WEB_HEAP_PAGE_BYTES;
    // NOLINTNEXTLINE(performance-no-int-to-ptr): a module has no name for where its memory ends.
    return (void *)base;
}

bool web_memory_grow(void *context, uint64_t bytes) {
    (void)context;
    WEB_CHECK(bytes % WEB_HEAP_PAGE_BYTES == 0);
    const uint32_t pages = (uint32_t)(bytes / WEB_HEAP_PAGE_BYTES);
    const size_t before = __builtin_wasm_memory_grow(0, pages);
    if (before == SIZE_MAX) return false;
    WEB_CHECK(before == page_next);
    page_next += pages;
    return true;
}
