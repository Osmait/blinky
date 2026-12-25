#include "heap.h"

#include "check.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__SANITIZE_ADDRESS__)
#define WEB_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define WEB_ASAN 1
#endif
#endif
#ifdef WEB_ASAN
#include <sanitizer/asan_interface.h>
#endif
#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#include <sanitizer/msan_interface.h>
#define WEB_MSAN 1
#endif
#endif

// The memory of the heap is one array for AddressSanitizer, so a build with it is told which bytes
// nobody has. Only the start of each hole is used, by the heap.
static void bytes_forbid(const uint8_t *bytes, uint64_t count) {
#ifdef WEB_ASAN
    __asan_poison_memory_region(bytes, (size_t)count);
#else
    (void)bytes;
    (void)count;
#endif
}

static void bytes_allow(const uint8_t *bytes, uint64_t count) {
#ifdef WEB_ASAN
    __asan_unpoison_memory_region(bytes, (size_t)count);
#else
    (void)bytes;
    (void)count;
#endif
}

// Nobody has written these bytes since they were given, which MemorySanitizer cannot know.
static void bytes_undefined(const uint8_t *bytes, uint64_t count) {
#ifdef WEB_MSAN
    __msan_allocated_memory(bytes, (size_t)count);
#else
    (void)bytes;
    (void)count;
#endif
}

// A stretch that nobody has. The holes go by address, and no two of them touch.
typedef struct hole {
    uint64_t bytes;
    uint64_t next; // Where the next one starts, or the size of the heap.
} hole;

static hole *hole_at(const web_heap *heap, uint64_t start) {
    WEB_CHECK(start % WEB_HEAP_UNIT == 0);
    WEB_CHECK(start < heap->size_bytes);
    return (hole *)(void *)&heap->base[start];
}

static uint64_t rounded(uint64_t bytes, uint64_t unit) {
    WEB_CHECK(unit > 0);
    WEB_CHECK(bytes <= UINT64_MAX - unit);
    return (bytes + unit - 1U) / unit * unit;
}

web_heap web_heap_open(void *base, web_heap_grow grow, void *context) {
    WEB_CHECK((uintptr_t)base % WEB_HEAP_UNIT == 0);
    WEB_CHECK(grow != NULL);
    return (web_heap){.base = base, .grow = grow, .context = context};
}

// Puts a hole after `before`, or first if there is none, and joins it with the ones at its sides.
static void hole_add(web_heap *heap, uint64_t before, uint64_t start, uint64_t bytes) {
    const bool is_first = before == heap->size_bytes;
    const uint64_t next = is_first ? heap->first : hole_at(heap, before)->next;
    WEB_CHECK(start + bytes <= next);
    hole *made = hole_at(heap, start);
    bytes_forbid(&heap->base[start], bytes);
    bytes_allow(&heap->base[start], sizeof(*made));
    *made = (hole){.bytes = bytes, .next = next};
    if (next < heap->size_bytes && start + bytes == next) {
        const hole joined = *hole_at(heap, next);
        bytes_forbid(&heap->base[next], sizeof(joined));
        made->bytes += joined.bytes;
        made->next = joined.next;
    }
    if (is_first) {
        heap->first = start;
        return;
    }
    hole *last = hole_at(heap, before);
    WEB_CHECK(before + last->bytes <= start);
    last->next = start;
    if (before + last->bytes == start) {
        last->bytes += made->bytes;
        last->next = made->next;
        bytes_forbid(&heap->base[start], sizeof(*made));
    }
}

// The last hole that starts before a place, or the size of the heap if there is none.
static uint64_t hole_before(const web_heap *heap, uint64_t place) {
    uint64_t before = heap->size_bytes;
    for (uint64_t at = heap->first; at < place && at < heap->size_bytes;) {
        before = at;
        at = hole_at(heap, at)->next;
    }
    return before;
}

// Makes the memory long enough for one more block at its end.
static bool heap_grow(web_heap *heap, uint64_t bytes) {
    const uint64_t size = heap->size_bytes;
    const uint64_t last = hole_before(heap, size);
    const bool is_at_end = last < size && last + hole_at(heap, last)->bytes == size;
    const uint64_t left = is_at_end ? hole_at(heap, last)->bytes : 0;
    WEB_CHECK(left < bytes);
    const uint64_t more = rounded(bytes - left, WEB_HEAP_PAGE_BYTES);
    if (!heap->grow(heap->context, more)) return false;
    // The size is also what says that there is no hole after one.
    if (last < size) hole_at(heap, last)->next = size + more;
    if (heap->first == size) heap->first = size + more;
    heap->size_bytes = size + more;
    hole_add(heap, last < size ? last : heap->size_bytes, size, more);
    return true;
}

void *web_heap_take(web_heap *heap, uint64_t bytes) {
    WEB_CHECK(bytes > 0);
    if (bytes > UINT32_MAX) return NULL;
    const uint64_t size = rounded(bytes, WEB_HEAP_UNIT);
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        uint64_t before = heap->size_bytes;
        for (uint64_t at = heap->first; at < heap->size_bytes;) {
            const hole found = *hole_at(heap, at);
            if (found.bytes < size) {
                before = at;
                at = found.next;
                continue;
            }
            uint64_t next = found.next;
            if (found.bytes > size) {
                next = at + size;
                bytes_allow(&heap->base[next], sizeof(found));
                *hole_at(heap, next) = (hole){.bytes = found.bytes - size, .next = found.next};
            }
            if (before == heap->size_bytes) {
                heap->first = next;
            } else {
                hole_at(heap, before)->next = next;
            }
            heap->used_bytes += size;
            // What is left of its last unit is of nobody.
            bytes_forbid(&heap->base[at], size);
            bytes_allow(&heap->base[at], bytes);
            bytes_undefined(&heap->base[at], bytes);
            return &heap->base[at];
        }
        if (turn == 0 && !heap_grow(heap, size)) return NULL;
    }
    WEB_CHECK(false); // It grew, and the block has to fit.
    return NULL;
}

void web_heap_give(web_heap *heap, void *block, uint64_t bytes) {
    WEB_CHECK(block != NULL && bytes > 0);
    const uint64_t start = (uint64_t)((uintptr_t)block - (uintptr_t)heap->base);
    const uint64_t size = rounded(bytes, WEB_HEAP_UNIT);
    WEB_CHECK(start <= heap->size_bytes && size <= heap->size_bytes - start);
    WEB_CHECK(size <= heap->used_bytes);
    hole_add(heap, hole_before(heap, start), start, size);
    heap->used_bytes -= size;
}
