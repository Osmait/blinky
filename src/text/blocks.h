// The bytes of a document, in blocks of one size. What is written never changes or moves, until
// nobody points to its block any more.
//
// A piece is an item of a tree whose `slot` is an address: the block, and the place inside of it.
// Only the thread of the writer changes the blocks. A snapshot reads through `bk_block_places`.
#pragma once

#include "base/arena.h"
#include "base/tree_nodes.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BLOCK_NONE UINT32_MAX
#define BK_BLOCK_LOG2_MIN 10U
#define BK_BLOCK_LOG2_MAX 16U
#define BK_BLOCK_MARK_BYTES 256U

// What each sum of a tree of text means.
#define BK_SUM_BYTES 0U
#define BK_SUM_BREAKS 1U
#define BK_SUM_POINTS 2U
#define BK_SUM_UNITS 3U

/// The sums of a block before one of its marks.
typedef struct bk_block_mark {
    uint16_t breaks;
    uint16_t points;
    uint16_t units;
} bk_block_mark;

typedef struct bk_block_place {
    uint8_t *text;
    bk_block_mark *marks;
} bk_block_place;

/// All that a reader needs. The table does not change: when there are more blocks, there is
/// another.
typedef struct bk_block_places {
    const bk_block_place *of;
    uint32_t block_log2;
} bk_block_places;

typedef enum bk_block_state {
    BK_BLOCK_FREE,
    BK_BLOCK_USED,
    BK_BLOCK_LEAVING, // The recovery is taking out what is still alive in it.
    BK_BLOCK_WAITING, // Only an old snapshot may still read it.
} bk_block_state;

typedef struct bk_block {
    uint32_t written_bytes;
    uint32_t live_bytes; // The text or the undo of now point to them.
    bk_block_state state;
    uint32_t next;
    uint64_t age; // Of the document, when it started to wait.
} bk_block;

typedef struct bk_blocks {
    bk_block_place *places;
    bk_block *blocks;
    uint32_t block_log2;
    uint32_t count_total;
    uint32_t count_free;
    uint32_t count_leaving;
    uint32_t free_first;
    uint32_t waiting_first;
    uint32_t waiting_last;
    uint32_t tail; // Where new text goes.
    bk_utf8_counts tail_counts;
    uint64_t written_bytes; // In the blocks that are not free.
    uint64_t live_bytes;
    uint64_t waiting_bytes; // Written in blocks that wait.
    uint64_t leaving_bytes; // Alive in blocks that are being left.
    uint64_t freed_bytes;   // Ever.
} bk_blocks;

bk_blocks bk_blocks_empty(uint32_t block_log2);

/// Adds blocks. The pieces of earlier arenas stay in use. While the arena measures, nothing is
/// added.
void bk_blocks_add(bk_blocks *blocks, bk_arena *arena, uint32_t count);

bk_block_places bk_blocks_places(const bk_blocks *blocks);

/// How many bytes fit in an empty block.
uint32_t bk_blocks_room(const bk_blocks *blocks);

/// How many bytes still fit in the last block.
uint32_t bk_blocks_tail_room(const bk_blocks *blocks);

/// Starts to write in another block. There has to be a free one.
void bk_blocks_tail_next(bk_blocks *blocks, uint64_t age);

/// Where to write the next `bk_blocks_tail_room` bytes. `bk_blocks_commit` keeps them.
uint8_t *bk_blocks_tail(bk_blocks *blocks);

/// Keeps bytes that were written in the tail, with whole letters, and makes a piece of them.
bk_tree_item bk_blocks_commit(bk_blocks *blocks, uint32_t size_bytes);

/// The text and the undo of now do not point to this piece any more.
void bk_blocks_drop(bk_blocks *blocks, const bk_tree_item *piece, uint64_t age);

/// Makes free up to `steps` of the blocks that wait, if they are older than any snapshot.
bool bk_blocks_collect(bk_blocks *blocks, uint64_t age_oldest, uint32_t steps);

/// The recovery will take out what is alive in this block.
void bk_blocks_leave(bk_blocks *blocks, uint32_t index);

/// Nothing is alive in the blocks that were left.
void bk_blocks_leave_end(bk_blocks *blocks, uint64_t age);

bool bk_blocks_is_leaving(const bk_blocks *blocks, uint32_t address);

/// Bytes that nobody needs, and that only the recovery can give back.
uint64_t bk_blocks_garbage(const bk_blocks *blocks);

/// The letters at an address. They are valid until the end of their piece.
const uint8_t *bk_block_letters(const bk_block_places *places, uint32_t address);

/// The sums of some bytes of one block.
bk_tree_sums bk_block_sums(const bk_block_places *places, uint32_t address, uint32_t size_bytes);

/// The last place inside a piece, between two letters, with up to `goal` of one sum before it. With
/// breaks, the first of those places: where the line starts.
uint32_t bk_block_locate(
    const bk_block_places *places, const bk_tree_item *piece, uint32_t sum, uint32_t goal);
