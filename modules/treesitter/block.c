// A chunk is its size and whether it is in use, 4 bytes, the size of the one before, 4 more, and
// what was asked. A free one keeps its place in the list where the data was. At the end there is a
// chunk of size zero that is always in use. The sizes are multiples of 16 and the first chunk is at
// 8, so what is asked is always at a multiple of 16, as the one of `malloc` in every computer.
#include "treesitter/block.h"

#include "base/assert.h"
#include "base/memory.h"

#include <setjmp.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define HEADER_BYTES 8U
#define CHUNK_BYTES_MIN 16U
#define IN_USE 1U
#define SIZE_MASK (~(TS_BLOCK_ALIGNMENT_BYTES - 1U))
#define SHELF_BITS 4U
#define NEAR_TRIES_MAX 8U

#if defined(__SANITIZE_ADDRESS__)
#define BLOCK_ADDRESS_CHECKED
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BLOCK_ADDRESS_CHECKED
#endif
#endif

#if defined(__SANITIZE_THREAD__)
#define BLOCK_THREADS_CHECKED
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BLOCK_THREADS_CHECKED
#endif
#endif

#ifdef BLOCK_THREADS_CHECKED
// With glibc 2.44, ThreadSanitizer stops any program that uses `longjmp`. Only there, the ones of
// the compiler do the same. It does not hear of them, so its list of the functions that are open
// keeps the ones that were left: what it says of a race after that may name too many of them.
#undef setjmp
#define setjmp(place) __builtin_setjmp((void **)(void *)(place))
#define longjmp(place, value) __builtin_longjmp((void **)(void *)(place), value)
#endif

#ifdef BLOCK_ADDRESS_CHECKED
#include <sanitizer/asan_interface.h>
// The headers are poisoned, so that tree-sitter cannot touch them, and only this file may.
#define UNCHECKED __attribute__((no_sanitize("address")))
#else
#define ASAN_POISON_MEMORY_REGION(memory, size) ((void)(memory), (void)(size))
#define ASAN_UNPOISON_MEMORY_REGION(memory, size) ((void)(memory), (void)(size))
#define UNCHECKED
#endif

_Static_assert(alignof(max_align_t) <= TS_BLOCK_ALIGNMENT_BYTES, "any type may go in a chunk");

typedef struct chunk {
    uint32_t size_and_use;
    uint32_t before; // The size of the one before, or zero in the first one.
    uint32_t next;   // Of the same shelf. Only in a free one, as the next field.
    uint32_t previous;
} chunk;

// tree-sitter calls its allocator without saying for whom, so each thread has the block that is
// running in it. The library has no other state of this kind.
static _Thread_local bk_ts_block *running;

static inline chunk *chunk_at(const bk_ts_block *block, uint32_t place) {
    return (chunk *)(void *)(block->memory + place);
}

typedef struct shelf_place {
    uint32_t level;
    uint32_t shelf;
} shelf_place;

static uint32_t highest_bit(uint32_t size) {
    BK_ASSERT(size > 0);
    return 31U - (uint32_t)__builtin_clz(size);
}

static shelf_place shelf_of(uint32_t size) {
    BK_ASSERT(size >= CHUNK_BYTES_MIN);
    const uint32_t level = highest_bit(size);
    BK_ASSERT(level >= SHELF_BITS);
    return (shelf_place){
        .level = level, .shelf = (size >> (level - SHELF_BITS)) & (TS_BLOCK_SHELVES - 1U)};
}

UNCHECKED static void list_add(bk_ts_block *block, uint32_t place, uint32_t size) {
    BK_ASSERT((size & ~SIZE_MASK) == 0);
    BK_ASSERT(place >= HEADER_BYTES);
    const shelf_place where = shelf_of(size);
    uint32_t *first = &block->free[where.level][where.shelf];
    chunk *own = chunk_at(block, place);
    own->size_and_use = size;
    own->next = *first;
    own->previous = 0;
    if (own->next != 0) chunk_at(block, own->next)->previous = place;
    *first = place;
    block->shelves[where.level] |= 1U << where.shelf;
    block->levels |= 1U << where.level;
}

UNCHECKED static void list_remove(bk_ts_block *block, uint32_t place) {
    const chunk *own = chunk_at(block, place);
    BK_ASSERT((own->size_and_use & IN_USE) == 0);
    const shelf_place where = shelf_of(own->size_and_use);
    if (own->next != 0) chunk_at(block, own->next)->previous = own->previous;
    if (own->previous != 0) {
        chunk_at(block, own->previous)->next = own->next;
        return;
    }
    BK_ASSERT(block->free[where.level][where.shelf] == place);
    block->free[where.level][where.shelf] = own->next;
    if (own->next == 0) block->shelves[where.level] &= ~(1U << where.shelf);
    if (block->shelves[where.level] == 0) block->levels &= ~(1U << where.level);
}

// A free chunk in a shelf where any of them is large enough, or zero.
static uint32_t list_find_sure(const bk_ts_block *block, uint32_t size) {
    BK_ASSERT(size >= CHUNK_BYTES_MIN);
    const uint64_t rounded = (uint64_t)size + (1U << (highest_bit(size) - SHELF_BITS)) - 1U;
    if (rounded > UINT32_MAX) return 0;
    const shelf_place where = shelf_of((uint32_t)rounded);
    uint32_t level = where.level;
    uint32_t shelves = block->shelves[level] & (UINT32_MAX << where.shelf);
    if (shelves == 0) {
        if (level + 1U == TS_BLOCK_LEVELS) return 0;
        const uint32_t above = block->levels & (UINT32_MAX << (level + 1U));
        if (above == 0) return 0;
        level = (uint32_t)__builtin_ctz(above);
        shelves = block->shelves[level];
    }
    BK_ASSERT(shelves != 0);
    return block->free[level][__builtin_ctz(shelves)];
}

UNCHECKED static uint32_t list_find(const bk_ts_block *block, uint32_t size) {
    const uint32_t sure = list_find_sure(block, size);
    if (sure != 0) return sure;
    // Almost full. One in its own shelf may still be enough.
    const shelf_place where = shelf_of(size);
    uint32_t place = block->free[where.level][where.shelf];
    for (uint32_t tries = 0; tries < NEAR_TRIES_MAX && place != 0; tries += 1) {
        const chunk *own = chunk_at(block, place);
        BK_ASSERT((own->size_and_use & IN_USE) == 0);
        if (own->size_and_use >= size) return place;
        place = own->next;
    }
    return 0;
}

UNCHECKED void bk_ts_block_drop(bk_ts_block *block) {
    BK_ASSERT(block->memory != NULL);
    BK_ASSERT(block->size_bytes >= TS_BLOCK_BYTES_MIN);
    memset(block->shelves, 0, sizeof(block->shelves));
    memset(block->free, 0, sizeof(block->free));
    block->levels = 0;
    block->used_bytes = 0;
    block->used_bytes_peak = 0;
    ASAN_POISON_MEMORY_REGION(block->memory, block->size_bytes);
    // The first 8 bytes stay empty, so that no chunk is at zero, and what is after its header is at
    // 16.
    const uint32_t first = HEADER_BYTES;
    const uint32_t last = block->size_bytes - HEADER_BYTES;
    chunk_at(block, first)->before = 0;
    list_add(block, first, last - first);
    chunk_at(block, last)->size_and_use = IN_USE;
    chunk_at(block, last)->before = last - first;
}

void bk_ts_block_open(
    bk_ts_block *block, void *memory, uint32_t size_bytes, uint32_t stack_bytes_max) {
    BK_ASSERT((uintptr_t)memory % TS_BLOCK_ALIGNMENT_BYTES == 0);
    BK_ASSERT(size_bytes >= TS_BLOCK_BYTES_MIN);
    BK_ASSERT(size_bytes <= TS_BLOCK_BYTES_MAX);
    *block = (bk_ts_block){
        .memory = memory, .size_bytes = size_bytes & SIZE_MASK, .stack_bytes_max = stack_bytes_max};
    bk_ts_block_drop(block);
}

// ------------------------------------------------------------------ What tree-sitter calls

_Noreturn static void block_leave(bk_ts_block *block, bk_ts_block_end end) {
    BK_ASSERT(block->out != NULL);
    BK_ASSERT(end != TS_BLOCK_DONE);
    block->end = end;
    longjmp(*(jmp_buf *)block->out, 1); // NOLINT(cert-err52-cpp): the only way out of tree-sitter.
}

UNCHECKED void blk_ts_block_check_stack(void) {
    BK_ASSERT(running != NULL);
    BK_ASSERT(running->stack_bytes_max > 0);
    // The stack goes down in every computer that this is for.
    const void *frame = __builtin_frame_address(0);
    if ((uintptr_t)frame >= running->stack_end) return;
    block_leave(running, TS_BLOCK_TOO_DEEP);
}

_Noreturn void blk_ts_block_broken(void) {
    BK_ASSERT(running != NULL);
    BK_ASSERT(running->out != NULL);
    block_leave(running, TS_BLOCK_BROKEN);
}

// With its header, or it leaves if it could never fit.
static uint32_t chunk_bytes(bk_ts_block *block, size_t size) {
    BK_ASSERT(block->size_bytes <= TS_BLOCK_BYTES_MAX);
    if (size >= block->size_bytes) block_leave(block, TS_BLOCK_FULL);
    const uint32_t whole = ((uint32_t)size + HEADER_BYTES + TS_BLOCK_ALIGNMENT_BYTES - 1U) &
                           SIZE_MASK;
    BK_ASSERT(whole > size);
    return whole < CHUNK_BYTES_MIN ? CHUNK_BYTES_MIN : whole;
}

static void block_count_call(bk_ts_block *block) {
    BK_ASSERT(block->out != NULL);
    BK_ASSERT(block->calls < UINT64_MAX);
    block->calls += 1;
    if (block->calls == block->fails_at) block_leave(block, TS_BLOCK_FULL);
}

// Leaves `size` bytes in use at `place`, which has `has` of them, and frees the rest.
UNCHECKED static void chunk_cut(bk_ts_block *block, uint32_t place, uint32_t has, uint32_t size) {
    BK_ASSERT(has >= size);
    BK_ASSERT(size >= CHUNK_BYTES_MIN);
    uint32_t used = has;
    if (has - size >= CHUNK_BYTES_MIN) {
        uint32_t rest = has - size;
        uint32_t after = place + has;
        const uint32_t more = chunk_at(block, after)->size_and_use;
        if ((more & IN_USE) == 0) { // Only when a chunk in use gets smaller.
            list_remove(block, after);
            rest += more;
            after += more;
        }
        chunk_at(block, place + size)->before = size;
        list_add(block, place + size, rest);
        chunk_at(block, after)->before = rest;
        used = size;
    }
    chunk_at(block, place)->size_and_use = used | IN_USE;
    block->used_bytes += used;
    if (block->used_bytes > block->used_bytes_peak) block->used_bytes_peak = block->used_bytes;
}

UNCHECKED void *blk_ts_block_malloc(size_t size) {
    bk_ts_block *block = running;
    BK_ASSERT(block != NULL); // tree-sitter was called outside of `bk_ts_block_run`.
    block_count_call(block);
    const uint32_t need = chunk_bytes(block, size);
    const uint32_t place = list_find(block, need);
    if (place == 0) block_leave(block, TS_BLOCK_FULL);
    const uint32_t has = chunk_at(block, place)->size_and_use;
    BK_ASSERT(has >= need);
    list_remove(block, place);
    chunk_cut(block, place, has, need);
    void *memory = block->memory + place + HEADER_BYTES;
    ASAN_UNPOISON_MEMORY_REGION(memory, size);
    // All of the chunk, as growing it in its place gives what is after `size` too.
    bk_memory_undefined(memory, (chunk_at(block, place)->size_and_use & SIZE_MASK) - HEADER_BYTES);
    return memory;
}

// The chunk of some memory, which has to be of this block and in use.
UNCHECKED static uint32_t chunk_of(const bk_ts_block *block, const void *memory) {
    const uintptr_t from = (uintptr_t)memory - (uintptr_t)block->memory;
    BK_ASSERT(from >= (uintptr_t)2 * HEADER_BYTES);
    BK_ASSERT(from < block->size_bytes);
    BK_ASSERT(from % TS_BLOCK_ALIGNMENT_BYTES == 0);
    const uint32_t place = (uint32_t)from - HEADER_BYTES;
    BK_ASSERT((chunk_at(block, place)->size_and_use & IN_USE) != 0);
    return place;
}

UNCHECKED void blk_ts_block_free(void *memory) {
    bk_ts_block *block = running;
    BK_ASSERT(block != NULL);
    if (memory == NULL) return;
    uint32_t place = chunk_of(block, memory);
    uint32_t size = chunk_at(block, place)->size_and_use & SIZE_MASK;
    BK_ASSERT(block->used_bytes >= size);
    block->used_bytes -= size;
    ASAN_POISON_MEMORY_REGION(memory, size - HEADER_BYTES);
    const uint32_t more = chunk_at(block, place + size)->size_and_use;
    if ((more & IN_USE) == 0) {
        list_remove(block, place + size);
        size += more;
    }
    const uint32_t before = chunk_at(block, place)->before;
    if (before != 0 && (chunk_at(block, place - before)->size_and_use & IN_USE) == 0) {
        place -= before;
        list_remove(block, place);
        size += before;
    }
    list_add(block, place, size);
    chunk_at(block, place + size)->before = size;
}

void *blk_ts_block_calloc(size_t count, size_t size) {
    bk_ts_block *block = running;
    BK_ASSERT(block != NULL);
    BK_ASSERT(block->out != NULL);
    if (size != 0 && count > SIZE_MAX / size) block_leave(block, TS_BLOCK_FULL);
    void *memory = blk_ts_block_malloc(count * size);
    memset(memory, 0, count * size);
    return memory;
}

UNCHECKED void *blk_ts_block_realloc(void *memory, size_t size) {
    if (memory == NULL) return blk_ts_block_malloc(size);
    bk_ts_block *block = running;
    BK_ASSERT(block != NULL);
    const uint32_t need = chunk_bytes(block, size);
    const uint32_t place = chunk_of(block, memory);
    const uint32_t has = chunk_at(block, place)->size_and_use & SIZE_MASK;
    const uint32_t more = chunk_at(block, place + has)->size_and_use;
    const bool grows = need > has && (more & IN_USE) == 0 && more >= need - has;
    if (need > has && !grows) {
        void *moved = blk_ts_block_malloc(size);
        const uint32_t old_bytes = has - HEADER_BYTES;
        BK_ASSERT(old_bytes < size);
        ASAN_UNPOISON_MEMORY_REGION(memory, old_bytes);
        memcpy(moved, memory, old_bytes);
        blk_ts_block_free(memory);
        return moved;
    }
    block_count_call(block);
    uint32_t whole = has;
    if (grows) { // Over the free one that follows.
        list_remove(block, place + has);
        whole += more;
        chunk_at(block, place + whole)->before = whole;
    }
    block->used_bytes -= has;
    // All that it does not keep is new for whoever has it next, also the header of what is cut.
    const uint32_t old_bytes = has - HEADER_BYTES;
    const uint32_t kept = size < old_bytes ? (uint32_t)size : old_bytes;
    bk_memory_undefined((uint8_t *)memory + kept, whole - HEADER_BYTES - kept);
    chunk_cut(block, place, whole, need);
    ASAN_POISON_MEMORY_REGION(memory, old_bytes);
    ASAN_UNPOISON_MEMORY_REGION(memory, size);
    return memory;
}

// ------------------------------------------------------------------------------- Running

uintptr_t bk_ts_block_stack_end(uintptr_t now, uint32_t stack_bytes_max) {
    BK_ASSERT(now > 0);
    BK_ASSERT(stack_bytes_max > 0);
    const uintptr_t end = now > stack_bytes_max ? now - stack_bytes_max : 0;
    return end < TS_BLOCK_STACK_LEFT_BYTES ? TS_BLOCK_STACK_LEFT_BYTES : end;
}

// What `longjmp` leaves is only in the block, and not in variables of this function.
bk_ts_block_end bk_ts_block_run(bk_ts_block *block, bk_ts_block_work work, void *context) {
    BK_ASSERT(block->out == NULL);
    BK_ASSERT(running == NULL); // Nobody runs inside of another one.
    BK_ASSERT(block->stack_bytes_max > 0);
    jmp_buf out;
    block->out = &out;
    block->end = TS_BLOCK_DONE;
    const void *frame = __builtin_frame_address(0);
    block->stack_end = bk_ts_block_stack_end((uintptr_t)frame, block->stack_bytes_max);
    running = block;
    if (setjmp(out) == 0) { // NOLINT(cert-err52-cpp): the only way out of tree-sitter.
        work(context);
    }
    bk_ts_block *left = running;
    running = NULL;
    left->out = NULL;
    if (left->end != TS_BLOCK_DONE) bk_ts_block_drop(left);
    return left->end;
}

UNCHECKED void bk_ts_block_verify(const bk_ts_block *block) {
    const uint32_t last = block->size_bytes - HEADER_BYTES;
    uint32_t place = HEADER_BYTES;
    uint32_t before = 0;
    uint32_t used = 0;
    uint32_t free = 0;
    while (place < last) {
        const chunk *own = chunk_at(block, place);
        const uint32_t size = own->size_and_use & SIZE_MASK;
        BK_ASSERT(size >= CHUNK_BYTES_MIN);
        BK_ASSERT(own->before == before);
        if ((own->size_and_use & IN_USE) != 0) used += size;
        if ((own->size_and_use & IN_USE) == 0) free += size;
        before = size;
        place += size;
    }
    BK_ASSERT(place == last);
    BK_ASSERT(chunk_at(block, last)->before == before);
    BK_ASSERT(used == block->used_bytes);
    uint32_t listed = 0;
    for (uint32_t at = 0; at < TS_BLOCK_LEVELS * TS_BLOCK_SHELVES; at += 1) {
        const uint32_t level = at / TS_BLOCK_SHELVES;
        const uint32_t shelf = at % TS_BLOCK_SHELVES;
        uint32_t own = block->free[level][shelf];
        BK_ASSERT((own != 0) == ((block->shelves[level] >> shelf & 1U) != 0));
        for (; own != 0; own = chunk_at(block, own)->next) {
            listed += chunk_at(block, own)->size_and_use;
        }
    }
    BK_ASSERT(listed == free);
}
