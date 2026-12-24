// The memory that the app gives to an object, in one block, and how it goes back.
//
// Every object is made in the same way: its layout runs over an arena that measures, the app gives
// a block of that size, and the layout runs again over the block.
//
//     bk_arena arena = bk_arena_measure();
//     (void)thing_layout(&arena, &limits);
//     const bk_result given = bk_app_memory_take(&options->allocator, &arena);
//     if (given != BK_OK) return bk_api_result(given);
//     thing *self = thing_layout(&arena, &limits);
//     bk_arena_seal(&arena);
#pragma once

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"

#include <stdbool.h>
#include <stdint.h>

/// Whether it has its two functions.
bool bk_app_allocator_is_good(const blk_allocator *allocator);

/// `arena` has measured, and from now on it is open over a block of the app of that size.
/// `BK_INVALID` if the allocator has no functions, and `BK_OUT_OF_MEMORY` if it gives nothing. Then
/// the arena is as it was.
bk_result bk_app_memory_take(const blk_allocator *allocator, bk_arena *arena);

/// Gives a block back. The allocator may be inside of it.
void bk_app_memory_release(const blk_allocator *allocator, void *memory, uint64_t size_bytes);
