// One block of memory of a fixed size for all that tree-sitter keeps about one thing: a document,
// or the query of a language. When it is full, whatever was running is abandoned in the middle and
// the block is empty again, without visiting it.
//
// Inside there are two levels of lists of free chunks, the idea of TLSF, so that asking for memory
// and giving it back look at a fixed number of things.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TS_BLOCK_LEVELS 32U
#define TS_BLOCK_SHELVES 16U
#define TS_BLOCK_ALIGNMENT_BYTES 16U           // Of the block, and of all that is asked from it.
#define TS_BLOCK_STACK_LEFT_BYTES (32U << 10U) // Of the thread, for what does not look at it.
#define TS_BLOCK_BYTES_MIN 1024U
#define TS_BLOCK_BYTES_MAX (UINT32_MAX - 64U) // So that a size with its header fits in 32 bits.

typedef enum bk_ts_block_end {
    TS_BLOCK_DONE,
    TS_BLOCK_FULL,
    TS_BLOCK_TOO_DEEP, // It was using too much of the stack of the thread.
    TS_BLOCK_BROKEN,   // An assertion of tree-sitter did not hold.
} bk_ts_block_end;

typedef struct bk_ts_block {
    uint8_t *memory; // Of the app, aligned.
    uint32_t size_bytes;
    uint32_t stack_bytes_max;                         // That the work may use.
    uint32_t levels;                                  // A bit for each level with something free,
    uint32_t shelves[TS_BLOCK_LEVELS];                // and for each shelf of a level.
    uint32_t free[TS_BLOCK_LEVELS][TS_BLOCK_SHELVES]; // The first free chunk, or zero.
    uint32_t used_bytes;                              // With the headers.
    uint32_t used_bytes_peak;                         // Since it was empty.
    uint64_t calls;                                   // That ask for memory, since it was opened.
    uint64_t fails_at; // That call finds it full. Zero is never, and only tests write it.
    uintptr_t stack_end;
    bk_ts_block_end end;
    void *out; // Where to go when it is full. Only while something runs.
} bk_ts_block;

typedef void (*bk_ts_block_work)(void *context);

/// `size_bytes` is what the app gives, and nothing else is ever allocated.
void bk_ts_block_open(
    bk_ts_block *block, void *memory, uint32_t size_bytes, uint32_t stack_bytes_max);

/// Empties it. It costs the same with anything inside.
void bk_ts_block_drop(bk_ts_block *block);

/// Runs `work`, whose tree-sitter only sees this block. With anything but `TS_BLOCK_DONE` it was
/// abandoned in the middle and the block is empty, so `work` holds nothing that somebody else has
/// to give back. The thread needs `TS_BLOCK_STACK_LEFT_BYTES` more than `stack_bytes_max`.
bk_ts_block_end bk_ts_block_run(bk_ts_block *block, bk_ts_block_work work, void *context);

/// Up to where a work that starts at `now` may use the stack. No stack goes under the address zero,
/// so one that is told to use more than there is stops before that, and not never.
uintptr_t bk_ts_block_stack_end(uintptr_t now, uint32_t stack_bytes_max);

/// Walks all of it, and asserts that everything adds up. For tests.
void bk_ts_block_verify(const bk_ts_block *block);

// What tree-sitter and its grammars call, as `config.h` tells them. Only inside of
// `bk_ts_block_run`.
void *blk_ts_block_malloc(size_t size);
void *blk_ts_block_calloc(size_t count, size_t size);
void *blk_ts_block_realloc(void *memory, size_t size);
void blk_ts_block_free(void *memory);
void blk_ts_block_check_stack(void);
_Noreturn void blk_ts_block_broken(void);
