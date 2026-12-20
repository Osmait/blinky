// The bytes of a document, in blocks of one size. What is written never changes or moves, until
// nobody points to its block any more.
//
// A piece is an item of a tree whose `slot` is an address: the block, and the place inside of it.
// Only the thread of the writer changes the blocks. A snapshot reads through `blk_block_places`.
#pragma once

#include "base/arena.h"
#include "base/tree_nodes.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stdint.h>

#define BLK_BLOCK_NONE UINT32_MAX
#define BLK_BLOCK_LOG2_MIN 10U
#define BLK_BLOCK_LOG2_MAX 16U
#define BLK_BLOCK_MARK_BYTES 256U

// What each sum of a tree of text means.
#define BLK_SUM_BYTES 0U
#define BLK_SUM_BREAKS 1U
#define BLK_SUM_POINTS 2U
#define BLK_SUM_UNITS 3U

/// The sums of a block before one of its marks.
typedef struct blk_block_mark {
    uint16_t breaks;
    uint16_t points;
    uint16_t units;
} blk_block_mark;

typedef struct blk_block_place {
    uint8_t *text;
    blk_block_mark *marks;
} blk_block_place;

/// All that a reader needs. The table does not change: when there are more blocks, there is
/// another.
typedef struct blk_block_places {
    const blk_block_place *of;
    uint32_t block_log2;
} blk_block_places;

typedef enum blk_block_state {
    BLK_BLOCK_FREE,
    BLK_BLOCK_USED,
    BLK_BLOCK_LEAVING, // The recovery is taking out what is still alive in it.
    BLK_BLOCK_WAITING, // Only an old snapshot may still read it.
} blk_block_state;

typedef struct blk_block {
    uint32_t written_bytes;
    uint32_t live_bytes; // The text or the undo of now point to them.
    blk_block_state state;
    uint32_t next;
    uint64_t age; // Of the document, when it started to wait.
} blk_block;

typedef struct blk_blocks {
    blk_block_place *places;
    blk_block *blocks;
    uint32_t block_log2;
    uint32_t count_total;
    uint32_t count_free;
    uint32_t count_leaving;
    uint32_t free_first;
    uint32_t waiting_first;
    uint32_t waiting_last;
    uint32_t tail; // Where new text goes.
    blk_utf8_counts tail_counts;
    uint64_t written_bytes; // In the blocks that are not free.
    uint64_t live_bytes;
    uint64_t waiting_bytes; // Written in blocks that wait.
    uint64_t leaving_bytes; // Alive in blocks that are being left.
    uint64_t freed_bytes;   // Ever.
} blk_blocks;

blk_blocks blk_blocks_empty(uint32_t block_log2);

/// Adds blocks. The pieces of earlier arenas stay in use. While the arena measures, nothing is
/// added.
void blk_blocks_add(blk_blocks *blocks, blk_arena *arena, uint32_t count);

blk_block_places blk_blocks_places(const blk_blocks *blocks);

/// How many bytes fit in an empty block.
uint32_t blk_blocks_room(const blk_blocks *blocks);

/// How many bytes still fit in the last block.
uint32_t blk_blocks_tail_room(const blk_blocks *blocks);

/// Starts to write in another block. There has to be a free one.
void blk_blocks_tail_next(blk_blocks *blocks, uint64_t age);

/// Where to write the next `blk_blocks_tail_room` bytes. `blk_blocks_commit` keeps them.
uint8_t *blk_blocks_tail(blk_blocks *blocks);

/// Keeps bytes that were written in the tail, with whole letters, and makes a piece of them.
blk_tree_item blk_blocks_commit(blk_blocks *blocks, uint32_t size_bytes);

/// The text and the undo of now do not point to this piece any more.
void blk_blocks_drop(blk_blocks *blocks, const blk_tree_item *piece, uint64_t age);

/// Makes free up to `steps` of the blocks that wait, if they are older than any snapshot.
bool blk_blocks_collect(blk_blocks *blocks, uint64_t age_oldest, uint32_t steps);

/// The recovery will take out what is alive in this block.
void blk_blocks_leave(blk_blocks *blocks, uint32_t index);

/// Nothing is alive in the blocks that were left.
void blk_blocks_leave_end(blk_blocks *blocks, uint64_t age);

bool blk_blocks_is_leaving(const blk_blocks *blocks, uint32_t address);

/// Bytes that nobody needs, and that only the recovery can give back.
uint64_t blk_blocks_garbage(const blk_blocks *blocks);

/// The letters at an address. They are valid until the end of their piece.
const uint8_t *blk_block_letters(const blk_block_places *places, uint32_t address);

/// The sums of some bytes of one block.
blk_tree_sums blk_block_sums(const blk_block_places *places, uint32_t address, uint32_t size_bytes);

/// The last place inside a piece, between two letters, with up to `goal` of one sum before it. With
/// breaks, the first of those places: where the line starts.
uint32_t blk_block_locate(
    const blk_block_places *places, const blk_tree_item *piece, uint32_t sum, uint32_t goal);
