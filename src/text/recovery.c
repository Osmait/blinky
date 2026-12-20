#include "text/recovery.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/history.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COPY_BYTES_MAX 4096U // In one step.
#define RECORDS_PER_STEP 64U
#define LEAVES_PER_STEP 4U // Without anything to move.
#define DYING_RECORDS_PER_STEP 8U
#define JOIN_PIECE_BYTES_MAX 512U // On average, to be worth a copy.
#define FULLNESS_LEVELS 64U

uint32_t blk_record_piece_bytes_max(const blk_document *document) {
    const uint32_t eighth = blk_blocks_room(&document->blocks) / 8U;
    BLK_ASSERT(eighth > 0);
    BLK_ASSERT(eighth <= UINT16_MAX);
    return eighth < BLK_RECORD_PIECE_BYTES_MAX ? eighth : BLK_RECORD_PIECE_BYTES_MAX;
}

// What a block holds at least, also if the last piece did not fit and went to another one.
static uint32_t recovery_block_useful(const blk_document *document) {
    const uint32_t room = blk_blocks_room(&document->blocks);
    const uint32_t useful = room - (room / 8U) - BLK_UTF8_LETTER_BYTES_MAX;
    BLK_ASSERT(useful > 0);
    BLK_ASSERT(useful < room);
    return useful;
}

static uint32_t recovery_blocks_for(const blk_document *document, uint64_t bytes) {
    const uint32_t useful = recovery_block_useful(document);
    BLK_ASSERT(bytes <= UINT32_MAX);
    BLK_ASSERT(useful > 0);
    const uint32_t whole = (uint32_t)bytes / useful;
    return (uint32_t)bytes % useful == 0 ? whole : whole + 1U;
}

uint32_t blk_recovery_blocks_kept(const blk_document *document) {
    const blk_recovery *recovery = &document->recovery;
    const uint32_t leaving = document->blocks.count_leaving;
    if (recovery->phase == BLK_RECOVERY_NONE) return recovery->blocks_spare;
    // When it ends there must be as many as before it, or the next one would do less each time.
    const uint32_t owed = recovery->blocks_spare > leaving ? recovery->blocks_spare - leaving : 0;
    BLK_ASSERT(owed <= recovery->blocks_spare);
    BLK_ASSERT(document->blocks.leaving_bytes <= document->blocks.live_bytes);
    return recovery_blocks_for(document, document->blocks.leaving_bytes) + owed + 1U;
}

static uint32_t nodes_used(const blk_document *document) {
    BLK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    BLK_ASSERT(document->nodes.count_total > 0);
    return document->nodes.count_total - document->nodes.count_free;
}

static bool recovery_wants_joins(const blk_document *document) {
    const uint32_t used = nodes_used(document);
    const uint32_t total = document->nodes.count_total;
    BLK_ASSERT(used <= total);
    BLK_ASSERT(total >= BLK_TREE_CHUNK_NODES);
    return used > total / 2U && used > document->recovery.nodes_after + (total / 8U);
}

bool blk_recovery_is_due(const blk_document *document) {
    BLK_ASSERT(document->recovery.phase == BLK_RECOVERY_NONE);
    if (recovery_wants_joins(document)) return true;
    const blk_blocks *blocks = &document->blocks;
    const uint32_t sixteenth = blocks->count_total / 16U;
    const uint32_t low = document->recovery.blocks_spare + (sixteenth > 2U ? sixteenth : 2U);
    BLK_ASSERT(low > 0);
    return blocks->count_free < low &&
           blk_blocks_garbage(blocks) >= (uint64_t)blk_blocks_room(blocks) * 2U;
}

static uint32_t block_fullness(const blk_document *document, const blk_block *block) {
    const uint32_t room = blk_blocks_room(&document->blocks);
    BLK_ASSERT(block->live_bytes <= room);
    BLK_ASSERT(room <= UINT32_MAX / FULLNESS_LEVELS);
    return block->live_bytes * FULLNESS_LEVELS / room;
}

static bool block_can_leave(const blk_document *document, uint32_t index) {
    const blk_blocks *blocks = &document->blocks;
    const blk_block *block = &blocks->blocks[index];
    BLK_ASSERT(index < blocks->count_total);
    BLK_ASSERT(block->live_bytes <= block->written_bytes || block->state == BLK_BLOCK_FREE);
    if (block->state != BLK_BLOCK_USED || index == blocks->tail) return false;
    return block->live_bytes < blk_blocks_room(blocks);
}

// Leaves the emptiest blocks whose live text fits in `budget`, and answers how much there is to
// win.
static uint64_t blocks_choose(blk_document *document, uint64_t budget_bytes) {
    blk_blocks *blocks = &document->blocks;
    BLK_ASSERT(budget_bytes > 0);
    uint64_t live_by_level[FULLNESS_LEVELS + 1U] = {0};
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        if (!block_can_leave(document, index)) continue;
        const blk_block *block = &blocks->blocks[index];
        live_by_level[block_fullness(document, block)] += block->live_bytes;
    }
    uint32_t level_end = 0;
    uint64_t live_bytes = 0;
    while (level_end <= FULLNESS_LEVELS) {
        if (live_bytes + live_by_level[level_end] > budget_bytes) break;
        live_bytes += live_by_level[level_end];
        level_end += 1;
    }
    uint64_t won_bytes = 0;
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        if (!block_can_leave(document, index)) continue;
        const blk_block *block = &blocks->blocks[index];
        const uint32_t level = block_fullness(document, block);
        if (level > level_end) continue;
        if (level == level_end) {
            // This level does not fit whole, so each one takes what the others left.
            if (live_bytes + block->live_bytes > budget_bytes) continue;
            live_bytes += block->live_bytes;
        }
        won_bytes += blk_blocks_room(blocks) - block->live_bytes;
        blk_blocks_leave(blocks, index);
    }
    BLK_ASSERT(blocks->leaving_bytes <= budget_bytes);
    return won_bytes;
}

bool blk_recovery_start(blk_document *document, bool joins_asked) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(recovery->phase == BLK_RECOVERY_NONE);
    BLK_ASSERT(document->blocks.count_leaving == 0);
    const uint32_t free = document->blocks.count_free;
    const uint32_t spare = free < recovery->blocks_spare ? free : recovery->blocks_spare;
    if (spare < 2) return false;
    const bool joins = joins_asked || recovery_wants_joins(document);
    const uint32_t won_min = blk_blocks_room(&document->blocks) / 8U;
    if (!joins && blk_blocks_garbage(&document->blocks) < won_min) return false;

    const uint64_t budget = (uint64_t)(spare - 1U) * recovery_block_useful(document);
    (void)blocks_choose(document, budget);
    if (document->blocks.count_leaving == 0 && !joins) return false;
    recovery->phase = BLK_RECOVERY_RECORDS;
    recovery->joins = joins;
    recovery->record = 0;
    recovery->byte = 0;
    return true;
}

static void recovery_joins_end(blk_document *document) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(recovery->phase != BLK_RECOVERY_NONE);
    BLK_ASSERT(!recovery->is_cut || recovery->joins);
    if (!recovery->joins) return;
    // One that did not join everything has to go on soon.
    const bool is_whole = !recovery->is_cut && recovery->join_from == 0;
    recovery->nodes_after = is_whole ? nodes_used(document) : 0;
    recovery->join_from = recovery->is_cut ? recovery->join_next : 0;
    recovery->joins = false;
    recovery->is_cut = false;
}

static void recovery_finish(blk_document *document) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(recovery->phase != BLK_RECOVERY_NONE);
    BLK_ASSERT(document->blocks.leaving_bytes == 0);
    blk_blocks_leave_end(&document->blocks, document->age);
    recovery_joins_end(document);
    recovery->phase = BLK_RECOVERY_NONE;
    recovery->cycles += 1;
}

static void removed_drop(blk_document *document, const blk_tree_run *removed, uint32_t tree) {
    BLK_ASSERT(tree == BLK_TREE_NONE || removed->count == 0);
    BLK_ASSERT(removed->count <= BLK_TREE_RUN_ITEMS_MAX);
    for (uint32_t index = 0; index < removed->count; index += 1) {
        blk_blocks_drop(&document->blocks, &removed->items[index], document->age);
    }
    if (tree != BLK_TREE_NONE) blk_dying_add(document, tree);
}

// Copies some bytes of a tree to the last block, as one piece. Answers where it stopped.
static uint32_t range_move(
    blk_document *document, uint32_t *root, uint32_t from, uint32_t size_bytes) {
    blk_blocks *blocks = &document->blocks;
    BLK_ASSERT(size_bytes > 0);
    if (blk_blocks_tail_room(blocks) < BLK_UTF8_LETTER_BYTES_MAX) {
        blk_blocks_tail_next(blocks, document->age);
    }
    blk_reader reader = blk_document_reader(document);
    reader.root = *root;
    const uint32_t room = blk_blocks_tail_room(blocks);
    uint32_t moved = size_bytes < room ? size_bytes : room;
    uint8_t *to = blk_blocks_tail(blocks);
    const uint64_t copied = blk_reader_copy(&reader, (blk_byte){from}, to, moved);
    BLK_ASSERT(copied == moved);
    for (uint32_t step = 1; step < BLK_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (blk_reader_is_place(&reader, (uint64_t)from + moved)) break;
        moved -= 1;
    }
    BLK_ASSERT(moved > 0);
    const blk_tree_sums start = blk_reader_place(&reader, (blk_byte){from});
    const blk_tree_item piece = blk_blocks_commit(blocks, moved);
    const blk_tree_change change = {
        .start = start,
        .end = blk_tree_sums_add(&start, &piece.sums),
        .item = &piece,
        .tree = BLK_TREE_NONE,
    };
    blk_tree_run removed;
    const uint32_t tree = blk_tree_replace(&document->nodes, root, &change, &removed);
    document->recovery.trees_cut += tree == BLK_TREE_NONE ? 0U : 1U;
    removed_drop(document, &removed, tree);
    return from + moved;
}

// How many bytes there are in the small pieces that follow one, if it is worth making one of them.
static uint32_t leaf_join_bytes(const blk_tree_node *leaf, uint32_t at, uint32_t bytes_max) {
    BLK_ASSERT(leaf->level == 0);
    BLK_ASSERT(at < leaf->count);
    uint32_t total = 0;
    uint32_t count = 0;
    while (at + count < leaf->count) {
        const uint32_t size_bytes = leaf->sums[BLK_SUM_BYTES][at + count];
        if (size_bytes > bytes_max - total) break;
        total += size_bytes;
        count += 1;
    }
    if (count < 2 || total / count >= JOIN_PIECE_BYTES_MAX) return 0;
    return total;
}

// What has to be copied in one leaf. Without bytes, there is nothing after `from`.
typedef struct leaf_move {
    uint32_t from;
    uint32_t size_bytes;
} leaf_move;

// The first thing of a leaf that has to move, from a byte on. The leaf starts at `start`.
static leaf_move leaf_move_find(
    blk_document *document, const blk_tree_node *leaf, uint32_t start, uint32_t byte, bool joins) {
    const blk_blocks *blocks = &document->blocks;
    const uint32_t half = blk_blocks_room(blocks) / 2U;
    const uint32_t copy_max = half < COPY_BYTES_MAX ? half : COPY_BYTES_MAX;
    BLK_ASSERT(leaf->level == 0);
    BLK_ASSERT(start <= byte);
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        const blk_tree_item piece = blk_tree_node_item(leaf, at);
        const uint32_t end = start + piece.sums.of[BLK_SUM_BYTES];
        if (end > byte) {
            leaf_move move = {.from = start > byte ? start : byte};
            // Joining goes first: a letter that leaves its block alone would be as small as before.
            if (joins && move.from == start) move.size_bytes = leaf_join_bytes(leaf, at, copy_max);
            if (move.size_bytes == 0 && blk_blocks_is_leaving(blocks, piece.slot)) {
                move.size_bytes = end - move.from < copy_max ? end - move.from : copy_max;
            }
            if (move.size_bytes > 0) return move;
        }
        start = end;
    }
    BLK_ASSERT(start > byte);
    return (leaf_move){.from = start, .size_bytes = 0};
}

// Joining is only a favour. With the blocks that somebody needs, it would stop the next key until
// the recovery ends. So it stops before, and the next one goes on from there.
static bool recovery_joins_at(blk_document *document, bool is_text, uint32_t byte) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(recovery->phase != BLK_RECOVERY_NONE);
    BLK_ASSERT(!recovery->is_cut || recovery->joins);
    if (!recovery->joins || recovery->is_cut) return false;
    if (is_text && byte < recovery->join_from) return false;
    if (document->blocks.count_free > blk_recovery_blocks_kept(document) + 1U) return true;
    recovery->is_cut = true;
    recovery->join_next = is_text ? byte : 0;
    return false;
}

// Moves the first thing that has to move after a byte, if it is in the next leaves.
static void recovery_sweep(
    blk_document *document, uint32_t *root, uint32_t size_bytes, uint32_t *byte) {
    BLK_ASSERT(*byte < size_bytes);
    BLK_ASSERT(*root != BLK_TREE_NONE);
    for (uint32_t step = 0; step < LEAVES_PER_STEP && *byte < size_bytes; step += 1) {
        blk_tree_sums before;
        const blk_tree_node *leaf = blk_tree_leaf(&document->nodes, *root, *byte, &before);
        const bool joins = recovery_joins_at(document, root == &document->root, *byte);
        const leaf_move move = leaf_move_find(
            document, leaf, before.of[BLK_SUM_BYTES], *byte, joins);
        *byte = move.from;
        if (move.size_bytes == 0) continue;
        *byte = range_move(document, root, move.from, move.size_bytes);
        return;
    }
}

static void record_move(blk_document *document, blk_record *record) {
    blk_blocks *blocks = &document->blocks;
    const blk_tree_item old = blk_record_piece(record);
    const uint32_t size_bytes = old.sums.of[BLK_SUM_BYTES];
    BLK_ASSERT(size_bytes <= blk_record_piece_bytes_max(document));
    if (blk_blocks_tail_room(blocks) < size_bytes) blk_blocks_tail_next(blocks, document->age);
    const blk_block_places places = blk_blocks_places(blocks);
    blk_memory_copy(blk_blocks_tail(blocks), blk_block_letters(&places, old.slot), size_bytes);
    const blk_tree_item piece = blk_blocks_commit(blocks, size_bytes);
    BLK_ASSERT(piece.sums.of[BLK_SUM_UNITS] == old.sums.of[BLK_SUM_UNITS]);
    blk_record_piece_set(record, &piece);
    blk_blocks_drop(blocks, &old, document->age);
}

static bool recovery_has_nodes(const blk_document *document, uint32_t root) {
    const uint32_t needed = blk_tree_nodes_needed(&document->nodes, root, BLK_TREE_NONE);
    BLK_ASSERT(needed > 0);
    BLK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    return document->nodes.count_free >= needed;
}

// Goes over a few records, and moves what has to move.
static bool recovery_step_records(blk_document *document) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(recovery->phase == BLK_RECOVERY_RECORDS);
    BLK_ASSERT(recovery->record <= document->history.count_max);
    for (uint32_t step = 0; step < RECORDS_PER_STEP; step += 1) {
        if (recovery->record >= document->history.redo_end) {
            recovery->phase = BLK_RECOVERY_TEXT;
            recovery->byte = 0;
            return true;
        }
        blk_record *record = blk_history_at(&document->history, recovery->record);
        if ((record->flags & BLK_RECORD_TREE) != 0) {
            if (!recovery_has_nodes(document, record->slot)) return false;
            recovery_sweep(document, &record->slot, record->removed_bytes, &recovery->byte);
            if (recovery->byte < record->removed_bytes) return true;
            recovery->byte = 0;
            recovery->record += 1;
            return true;
        }
        const bool has_piece = (record->flags & BLK_RECORD_NEWLINE) == 0 &&
                               record->removed_bytes > 0;
        if (has_piece && blk_blocks_is_leaving(&document->blocks, record->slot)) {
            record_move(document, record);
        }
        recovery->record += 1;
    }
    return true;
}

bool blk_recovery_step(blk_document *document) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(recovery->phase != BLK_RECOVERY_NONE);
    if (document->blocks.leaving_bytes == 0 && !recovery->joins) {
        recovery_finish(document);
        return true;
    }
    if (recovery->phase == BLK_RECOVERY_RECORDS) {
        return recovery_step_records(document);
    }
    const uint32_t size_bytes = blk_tree_total(&document->nodes, document->root).of[BLK_SUM_BYTES];
    if (recovery->byte < size_bytes) {
        if (!recovery_has_nodes(document, document->root)) return false;
        recovery_sweep(document, &document->root, size_bytes, &recovery->byte);
        return true;
    }
    if (document->blocks.leaving_bytes == 0) {
        recovery_finish(document);
        return true;
    }
    // What was forgotten is still alive in those blocks, or else going round would never end.
    if (blk_dying_step(document)) return true;
    // Undo moved something between the text and a record that was already seen. Once more.
    recovery_joins_end(document);
    recovery->phase = BLK_RECOVERY_RECORDS;
    recovery->record = 0;
    recovery->byte = 0;
    return true;
}

void blk_recovery_follow(blk_document *document, const blk_change *change) {
    blk_recovery *recovery = &document->recovery;
    const uint32_t start = change->start.of[BLK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BLK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BLK_SUM_BYTES];
    BLK_ASSERT(start <= end_old);
    BLK_ASSERT(start <= end_new);
    if (recovery->phase != BLK_RECOVERY_TEXT || recovery->byte <= start) return;
    recovery->byte = recovery->byte < end_old ? start : recovery->byte - end_old + end_new;
}

void blk_recovery_follow_record(blk_document *document, uint32_t record, const blk_change *change) {
    blk_recovery *recovery = &document->recovery;
    const uint32_t start = change->start.of[BLK_SUM_BYTES];
    BLK_ASSERT(start <= change->end_new.of[BLK_SUM_BYTES]);
    BLK_ASSERT(record < document->history.count);
    if (recovery->phase == BLK_RECOVERY_TEXT && recovery->byte > start) recovery->byte = start;
    // Its tree is another one, so a place inside the old one means nothing.
    if (recovery->phase == BLK_RECOVERY_RECORDS && recovery->record == record) recovery->byte = 0;
}

void blk_recovery_follow_added(blk_document *document, uint32_t record) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(record < document->history.count);
    BLK_ASSERT(recovery->phase <= BLK_RECOVERY_TEXT);
    if (recovery->phase != BLK_RECOVERY_RECORDS || recovery->record < record) return;
    recovery->record = record;
    recovery->byte = 0;
}

void blk_recovery_follow_removed_first(blk_document *document) {
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(recovery->phase <= BLK_RECOVERY_TEXT);
    BLK_ASSERT(recovery->record <= document->history.count_max);
    if (recovery->phase != BLK_RECOVERY_RECORDS) return;
    if (recovery->record > 0) {
        recovery->record -= 1;
    } else {
        recovery->byte = 0;
    }
}

void blk_dying_add(blk_document *document, uint32_t root) {
    BLK_ASSERT(root != BLK_TREE_NONE);
    BLK_ASSERT(root != document->dying.root);
    blk_tree_node *node = blk_tree_node_at(&document->nodes, root);
    if (document->dying.root == BLK_TREE_NONE) {
        node->next = BLK_TREE_NONE;
        document->dying = (blk_dying){.root = root, .byte = 0};
        return;
    }
    // After the first one, which may be half done.
    blk_tree_node *first = blk_tree_node_at(&document->nodes, document->dying.root);
    node->next = first->next;
    first->next = root;
}

void blk_record_drop(blk_document *document, blk_record *record) {
    BLK_ASSERT(document->regions_count > 0);
    BLK_ASSERT(record != NULL);
    if ((record->flags & BLK_RECORD_TREE) != 0) {
        blk_dying_add(document, record->slot);
    } else if ((record->flags & BLK_RECORD_NEWLINE) == 0 && record->removed_bytes > 0) {
        const blk_tree_item piece = blk_record_piece(record);
        blk_blocks_drop(&document->blocks, &piece, document->age);
    }
    blk_memory_zero(record, sizeof(*record));
}

bool blk_dying_step(blk_document *document) {
    blk_history *history = &document->history;
    BLK_ASSERT(history->redo_end <= history->count);
    const bool has_records = history->count > history->redo_end;
    for (uint32_t step = 0; step < DYING_RECORDS_PER_STEP; step += 1) {
        if (history->count == history->redo_end) break;
        blk_record_drop(document, blk_history_at(history, history->count - 1U));
        blk_history_remove_last(history);
    }
    blk_dying *dying = &document->dying;
    if (dying->root == BLK_TREE_NONE) return has_records;

    blk_tree_sums before;
    const blk_tree_node *leaf = blk_tree_leaf(&document->nodes, dying->root, dying->byte, &before);
    BLK_ASSERT(before.of[BLK_SUM_BYTES] == dying->byte);
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        const blk_tree_item piece = blk_tree_node_item(leaf, at);
        blk_blocks_drop(&document->blocks, &piece, document->age);
        dying->byte += piece.sums.of[BLK_SUM_BYTES];
    }
    if (dying->byte < blk_tree_total(&document->nodes, dying->root).of[BLK_SUM_BYTES]) return true;
    const uint32_t root = dying->root;
    *dying = (blk_dying){.root = blk_tree_node_at(&document->nodes, root)->next, .byte = 0};
    blk_tree_release(&document->nodes, root);
    return true;
}
