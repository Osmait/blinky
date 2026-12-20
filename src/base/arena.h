// One block of memory, shared out while an object is created and closed afterwards.
//
// The same function runs twice: first over an arena that only measures, and then over the block
// that the app gave. So the size that was asked for and the size that is used are always equal.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// The largest alignment that a piece can ask for, and the one that the block must have.
#define BK_ARENA_ALIGNMENT_BYTES_MAX 64U

typedef struct bk_arena {
    uint8_t *memory; // NULL while measuring.
    uint64_t size_bytes;
    uint64_t used_bytes;
    bool sealed;
} bk_arena;

/// An arena that only counts. Its pieces are `NULL`.
bk_arena bk_arena_measure(void);

/// The arena borrows the block, and whoever gave it releases it. `memory` is aligned to
/// `BK_ARENA_ALIGNMENT_BYTES_MAX`.
bk_arena bk_arena_open(void *memory, uint64_t size_bytes);

/// Gives a piece with undefined contents, or `NULL` while measuring. It cannot fail: asking for
/// more than what was measured is an error of ours.
void *bk_arena_take(bk_arena *arena, uint64_t size_bytes, uint32_t alignment_bytes);

/// Ends the creation of the object. Taking another piece stops the program.
void bk_arena_seal(bk_arena *arena);

/// Ends the life of the pieces. The owner of the block can then release it.
void bk_arena_close(bk_arena *arena);

bool bk_arena_is_measuring(const bk_arena *arena);
