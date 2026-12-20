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

uint32_t ed_record_piece_bytes_max(const ed_document *document) {
    const uint32_t eighth = ed_blocks_room(&document->blocks) / 8U;
    ED_ASSERT(eighth > 0);
    ED_ASSERT(eighth <= UINT16_MAX);
    return eighth < ED_RECORD_PIECE_BYTES_MAX ? eighth : ED_RECORD_PIECE_BYTES_MAX;
}

// What a block holds at least, also if the last piece did not fit and went to another one.
static uint32_t recovery_block_useful(const ed_document *document) {
    const uint32_t room = ed_blocks_room(&document->blocks);
    const uint32_t useful = room - (room / 8U) - ED_UTF8_LETTER_BYTES_MAX;
    ED_ASSERT(useful > 0);
    ED_ASSERT(useful < room);
    return useful;
}

static uint32_t recovery_blocks_for(const ed_document *document, uint64_t bytes) {
    const uint32_t useful = recovery_block_useful(document);
    ED_ASSERT(bytes <= UINT32_MAX);
    ED_ASSERT(useful > 0);
    const uint32_t whole = (uint32_t)bytes / useful;
    return (uint32_t)bytes % useful == 0 ? whole : whole + 1U;
}

uint32_t ed_recovery_blocks_kept(const ed_document *document) {
    const ed_recovery *recovery = &document->recovery;
    const uint32_t leaving = document->blocks.count_leaving;
    if (recovery->phase == ED_RECOVERY_NONE) return recovery->blocks_spare;
    // When it ends there must be as many as before it, or the next one would do less each time.
    const uint32_t owed = recovery->blocks_spare > leaving ? recovery->blocks_spare - leaving : 0;
    ED_ASSERT(owed <= recovery->blocks_spare);
    ED_ASSERT(document->blocks.leaving_bytes <= document->blocks.live_bytes);
    return recovery_blocks_for(document, document->blocks.leaving_bytes) + owed + 1U;
}

static uint32_t nodes_used(const ed_document *document) {
    ED_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    ED_ASSERT(document->nodes.count_total > 0);
    return document->nodes.count_total - document->nodes.count_free;
}

static bool recovery_wants_joins(const ed_document *document) {
    const uint32_t used = nodes_used(document);
    const uint32_t total = document->nodes.count_total;
    ED_ASSERT(used <= total);
    ED_ASSERT(total >= ED_TREE_CHUNK_NODES);
    return used > total / 2U && used > document->recovery.nodes_after + (total / 8U);
}

bool ed_recovery_is_due(const ed_document *document) {
    ED_ASSERT(document->recovery.phase == ED_RECOVERY_NONE);
    if (recovery_wants_joins(document)) return true;
    const ed_blocks *blocks = &document->blocks;
    const uint32_t sixteenth = blocks->count_total / 16U;
    const uint32_t low = document->recovery.blocks_spare + (sixteenth > 2U ? sixteenth : 2U);
    ED_ASSERT(low > 0);
    return blocks->count_free < low &&
           ed_blocks_garbage(blocks) >= (uint64_t)ed_blocks_room(blocks) * 2U;
}

static uint32_t block_fullness(const ed_document *document, const ed_block *block) {
    const uint32_t room = ed_blocks_room(&document->blocks);
    ED_ASSERT(block->live_bytes <= room);
    ED_ASSERT(room <= UINT32_MAX / FULLNESS_LEVELS);
    return block->live_bytes * FULLNESS_LEVELS / room;
}

static bool block_can_leave(const ed_document *document, uint32_t index) {
    const ed_blocks *blocks = &document->blocks;
    const ed_block *block = &blocks->blocks[index];
    ED_ASSERT(index < blocks->count_total);
    ED_ASSERT(block->live_bytes <= block->written_bytes || block->state == ED_BLOCK_FREE);
    if (block->state != ED_BLOCK_USED || index == blocks->tail) return false;
    return block->live_bytes < ed_blocks_room(blocks);
}

// Leaves the emptiest blocks whose live text fits in `budget`, and answers how much there is to
// win.
static uint64_t blocks_choose(ed_document *document, uint64_t budget_bytes) {
    ed_blocks *blocks = &document->blocks;
    ED_ASSERT(budget_bytes > 0);
    uint64_t live_by_level[FULLNESS_LEVELS + 1U] = {0};
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        if (!block_can_leave(document, index)) continue;
        const ed_block *block = &blocks->blocks[index];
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
        const ed_block *block = &blocks->blocks[index];
        const uint32_t level = block_fullness(document, block);
        if (level > level_end) continue;
        if (level == level_end) {
            // This level does not fit whole, so each one takes what the others left.
            if (live_bytes + block->live_bytes > budget_bytes) continue;
            live_bytes += block->live_bytes;
        }
        won_bytes += ed_blocks_room(blocks) - block->live_bytes;
        ed_blocks_leave(blocks, index);
    }
    ED_ASSERT(blocks->leaving_bytes <= budget_bytes);
    return won_bytes;
}

bool ed_recovery_start(ed_document *document, bool joins_asked) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(recovery->phase == ED_RECOVERY_NONE);
    ED_ASSERT(document->blocks.count_leaving == 0);
    const uint32_t free = document->blocks.count_free;
    const uint32_t spare = free < recovery->blocks_spare ? free : recovery->blocks_spare;
    if (spare < 2) return false;
    const bool joins = joins_asked || recovery_wants_joins(document);
    const uint32_t won_min = ed_blocks_room(&document->blocks) / 8U;
    if (!joins && ed_blocks_garbage(&document->blocks) < won_min) return false;

    const uint64_t budget = (uint64_t)(spare - 1U) * recovery_block_useful(document);
    (void)blocks_choose(document, budget);
    if (document->blocks.count_leaving == 0 && !joins) return false;
    recovery->phase = ED_RECOVERY_RECORDS;
    recovery->joins = joins;
    recovery->record = 0;
    recovery->byte = 0;
    return true;
}

static void recovery_joins_end(ed_document *document) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(recovery->phase != ED_RECOVERY_NONE);
    ED_ASSERT(!recovery->is_cut || recovery->joins);
    if (!recovery->joins) return;
    // One that did not join everything has to go on soon.
    const bool is_whole = !recovery->is_cut && recovery->join_from == 0;
    recovery->nodes_after = is_whole ? nodes_used(document) : 0;
    recovery->join_from = recovery->is_cut ? recovery->join_next : 0;
    recovery->joins = false;
    recovery->is_cut = false;
}

static void recovery_finish(ed_document *document) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(recovery->phase != ED_RECOVERY_NONE);
    ED_ASSERT(document->blocks.leaving_bytes == 0);
    ed_blocks_leave_end(&document->blocks, document->age);
    recovery_joins_end(document);
    recovery->phase = ED_RECOVERY_NONE;
    recovery->cycles += 1;
}

static void removed_drop(ed_document *document, const ed_tree_run *removed, uint32_t tree) {
    ED_ASSERT(tree == ED_TREE_NONE || removed->count == 0);
    ED_ASSERT(removed->count <= ED_TREE_RUN_ITEMS_MAX);
    for (uint32_t index = 0; index < removed->count; index += 1) {
        ed_blocks_drop(&document->blocks, &removed->items[index], document->age);
    }
    if (tree != ED_TREE_NONE) ed_dying_add(document, tree);
}

// Copies some bytes of a tree to the last block, as one piece. Answers where it stopped.
static uint32_t range_move(
    ed_document *document, uint32_t *root, uint32_t from, uint32_t size_bytes) {
    ed_blocks *blocks = &document->blocks;
    ED_ASSERT(size_bytes > 0);
    if (ed_blocks_tail_room(blocks) < ED_UTF8_LETTER_BYTES_MAX) {
        ed_blocks_tail_next(blocks, document->age);
    }
    ed_reader reader = ed_document_reader(document);
    reader.root = *root;
    const uint32_t room = ed_blocks_tail_room(blocks);
    uint32_t moved = size_bytes < room ? size_bytes : room;
    uint8_t *to = ed_blocks_tail(blocks);
    const uint64_t copied = ed_reader_copy(&reader, (ed_byte){from}, to, moved);
    ED_ASSERT(copied == moved);
    for (uint32_t step = 1; step < ED_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (ed_reader_is_place(&reader, (uint64_t)from + moved)) break;
        moved -= 1;
    }
    ED_ASSERT(moved > 0);
    const ed_tree_sums start = ed_reader_place(&reader, (ed_byte){from});
    const ed_tree_item piece = ed_blocks_commit(blocks, moved);
    const ed_tree_change change = {
        .start = start,
        .end = ed_tree_sums_add(&start, &piece.sums),
        .item = &piece,
        .tree = ED_TREE_NONE,
    };
    ed_tree_run removed;
    const uint32_t tree = ed_tree_replace(&document->nodes, root, &change, &removed);
    document->recovery.trees_cut += tree == ED_TREE_NONE ? 0U : 1U;
    removed_drop(document, &removed, tree);
    return from + moved;
}

// How many bytes there are in the small pieces that follow one, if it is worth making one of them.
static uint32_t leaf_join_bytes(const ed_tree_node *leaf, uint32_t at, uint32_t bytes_max) {
    ED_ASSERT(leaf->level == 0);
    ED_ASSERT(at < leaf->count);
    uint32_t total = 0;
    uint32_t count = 0;
    while (at + count < leaf->count) {
        const uint32_t size_bytes = leaf->sums[ED_SUM_BYTES][at + count];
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
    ed_document *document, const ed_tree_node *leaf, uint32_t start, uint32_t byte, bool joins) {
    const ed_blocks *blocks = &document->blocks;
    const uint32_t half = ed_blocks_room(blocks) / 2U;
    const uint32_t copy_max = half < COPY_BYTES_MAX ? half : COPY_BYTES_MAX;
    ED_ASSERT(leaf->level == 0);
    ED_ASSERT(start <= byte);
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        const ed_tree_item piece = ed_tree_node_item(leaf, at);
        const uint32_t end = start + piece.sums.of[ED_SUM_BYTES];
        if (end > byte) {
            leaf_move move = {.from = start > byte ? start : byte};
            // Joining goes first: a letter that leaves its block alone would be as small as before.
            if (joins && move.from == start) move.size_bytes = leaf_join_bytes(leaf, at, copy_max);
            if (move.size_bytes == 0 && ed_blocks_is_leaving(blocks, piece.slot)) {
                move.size_bytes = end - move.from < copy_max ? end - move.from : copy_max;
            }
            if (move.size_bytes > 0) return move;
        }
        start = end;
    }
    ED_ASSERT(start > byte);
    return (leaf_move){.from = start, .size_bytes = 0};
}

// Joining is only a favour. With the blocks that somebody needs, it would stop the next key until
// the recovery ends. So it stops before, and the next one goes on from there.
static bool recovery_joins_at(ed_document *document, bool is_text, uint32_t byte) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(recovery->phase != ED_RECOVERY_NONE);
    ED_ASSERT(!recovery->is_cut || recovery->joins);
    if (!recovery->joins || recovery->is_cut) return false;
    if (is_text && byte < recovery->join_from) return false;
    if (document->blocks.count_free > ed_recovery_blocks_kept(document) + 1U) return true;
    recovery->is_cut = true;
    recovery->join_next = is_text ? byte : 0;
    return false;
}

// Moves the first thing that has to move after a byte, if it is in the next leaves.
static void recovery_sweep(
    ed_document *document, uint32_t *root, uint32_t size_bytes, uint32_t *byte) {
    ED_ASSERT(*byte < size_bytes);
    ED_ASSERT(*root != ED_TREE_NONE);
    for (uint32_t step = 0; step < LEAVES_PER_STEP && *byte < size_bytes; step += 1) {
        ed_tree_sums before;
        const ed_tree_node *leaf = ed_tree_leaf(&document->nodes, *root, *byte, &before);
        const bool joins = recovery_joins_at(document, root == &document->root, *byte);
        const leaf_move move = leaf_move_find(
            document, leaf, before.of[ED_SUM_BYTES], *byte, joins);
        *byte = move.from;
        if (move.size_bytes == 0) continue;
        *byte = range_move(document, root, move.from, move.size_bytes);
        return;
    }
}

static void record_move(ed_document *document, ed_record *record) {
    ed_blocks *blocks = &document->blocks;
    const ed_tree_item old = ed_record_piece(record);
    const uint32_t size_bytes = old.sums.of[ED_SUM_BYTES];
    ED_ASSERT(size_bytes <= ed_record_piece_bytes_max(document));
    if (ed_blocks_tail_room(blocks) < size_bytes) ed_blocks_tail_next(blocks, document->age);
    const ed_block_places places = ed_blocks_places(blocks);
    ed_memory_copy(ed_blocks_tail(blocks), ed_block_letters(&places, old.slot), size_bytes);
    const ed_tree_item piece = ed_blocks_commit(blocks, size_bytes);
    ED_ASSERT(piece.sums.of[ED_SUM_UNITS] == old.sums.of[ED_SUM_UNITS]);
    ed_record_piece_set(record, &piece);
    ed_blocks_drop(blocks, &old, document->age);
}

static bool recovery_has_nodes(const ed_document *document, uint32_t root) {
    const uint32_t needed = ed_tree_nodes_needed(&document->nodes, root, ED_TREE_NONE);
    ED_ASSERT(needed > 0);
    ED_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    return document->nodes.count_free >= needed;
}

// Goes over a few records, and moves what has to move.
static bool recovery_step_records(ed_document *document) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(recovery->phase == ED_RECOVERY_RECORDS);
    ED_ASSERT(recovery->record <= document->history.count_max);
    for (uint32_t step = 0; step < RECORDS_PER_STEP; step += 1) {
        if (recovery->record >= document->history.redo_end) {
            recovery->phase = ED_RECOVERY_TEXT;
            recovery->byte = 0;
            return true;
        }
        ed_record *record = ed_history_at(&document->history, recovery->record);
        if ((record->flags & ED_RECORD_TREE) != 0) {
            if (!recovery_has_nodes(document, record->slot)) return false;
            recovery_sweep(document, &record->slot, record->removed_bytes, &recovery->byte);
            if (recovery->byte < record->removed_bytes) return true;
            recovery->byte = 0;
            recovery->record += 1;
            return true;
        }
        const bool has_piece = (record->flags & ED_RECORD_NEWLINE) == 0 &&
                               record->removed_bytes > 0;
        if (has_piece && ed_blocks_is_leaving(&document->blocks, record->slot)) {
            record_move(document, record);
        }
        recovery->record += 1;
    }
    return true;
}

bool ed_recovery_step(ed_document *document) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(recovery->phase != ED_RECOVERY_NONE);
    if (document->blocks.leaving_bytes == 0 && !recovery->joins) {
        recovery_finish(document);
        return true;
    }
    if (recovery->phase == ED_RECOVERY_RECORDS) {
        return recovery_step_records(document);
    }
    const uint32_t size_bytes = ed_tree_total(&document->nodes, document->root).of[ED_SUM_BYTES];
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
    if (ed_dying_step(document)) return true;
    // Undo moved something between the text and a record that was already seen. Once more.
    recovery_joins_end(document);
    recovery->phase = ED_RECOVERY_RECORDS;
    recovery->record = 0;
    recovery->byte = 0;
    return true;
}

void ed_recovery_follow(ed_document *document, const ed_change *change) {
    ed_recovery *recovery = &document->recovery;
    const uint32_t start = change->start.of[ED_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[ED_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[ED_SUM_BYTES];
    ED_ASSERT(start <= end_old);
    ED_ASSERT(start <= end_new);
    if (recovery->phase != ED_RECOVERY_TEXT || recovery->byte <= start) return;
    recovery->byte = recovery->byte < end_old ? start : recovery->byte - end_old + end_new;
}

void ed_recovery_follow_record(ed_document *document, uint32_t record, const ed_change *change) {
    ed_recovery *recovery = &document->recovery;
    const uint32_t start = change->start.of[ED_SUM_BYTES];
    ED_ASSERT(start <= change->end_new.of[ED_SUM_BYTES]);
    ED_ASSERT(record < document->history.count);
    if (recovery->phase == ED_RECOVERY_TEXT && recovery->byte > start) recovery->byte = start;
    // Its tree is another one, so a place inside the old one means nothing.
    if (recovery->phase == ED_RECOVERY_RECORDS && recovery->record == record) recovery->byte = 0;
}

void ed_recovery_follow_added(ed_document *document, uint32_t record) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(record < document->history.count);
    ED_ASSERT(recovery->phase <= ED_RECOVERY_TEXT);
    if (recovery->phase != ED_RECOVERY_RECORDS || recovery->record < record) return;
    recovery->record = record;
    recovery->byte = 0;
}

void ed_recovery_follow_removed_first(ed_document *document) {
    ed_recovery *recovery = &document->recovery;
    ED_ASSERT(recovery->phase <= ED_RECOVERY_TEXT);
    ED_ASSERT(recovery->record <= document->history.count_max);
    if (recovery->phase != ED_RECOVERY_RECORDS) return;
    if (recovery->record > 0) {
        recovery->record -= 1;
    } else {
        recovery->byte = 0;
    }
}

void ed_dying_add(ed_document *document, uint32_t root) {
    ED_ASSERT(root != ED_TREE_NONE);
    ED_ASSERT(root != document->dying.root);
    ed_tree_node *node = ed_tree_node_at(&document->nodes, root);
    if (document->dying.root == ED_TREE_NONE) {
        node->next = ED_TREE_NONE;
        document->dying = (ed_dying){.root = root, .byte = 0};
        return;
    }
    // After the first one, which may be half done.
    ed_tree_node *first = ed_tree_node_at(&document->nodes, document->dying.root);
    node->next = first->next;
    first->next = root;
}

void ed_record_drop(ed_document *document, ed_record *record) {
    ED_ASSERT(document->regions_count > 0);
    ED_ASSERT(record != NULL);
    if ((record->flags & ED_RECORD_TREE) != 0) {
        ed_dying_add(document, record->slot);
    } else if ((record->flags & ED_RECORD_NEWLINE) == 0 && record->removed_bytes > 0) {
        const ed_tree_item piece = ed_record_piece(record);
        ed_blocks_drop(&document->blocks, &piece, document->age);
    }
    ed_memory_zero(record, sizeof(*record));
}

bool ed_dying_step(ed_document *document) {
    ed_history *history = &document->history;
    ED_ASSERT(history->redo_end <= history->count);
    const bool has_records = history->count > history->redo_end;
    for (uint32_t step = 0; step < DYING_RECORDS_PER_STEP; step += 1) {
        if (history->count == history->redo_end) break;
        ed_record_drop(document, ed_history_at(history, history->count - 1U));
        ed_history_remove_last(history);
    }
    ed_dying *dying = &document->dying;
    if (dying->root == ED_TREE_NONE) return has_records;

    ed_tree_sums before;
    const ed_tree_node *leaf = ed_tree_leaf(&document->nodes, dying->root, dying->byte, &before);
    ED_ASSERT(before.of[ED_SUM_BYTES] == dying->byte);
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        const ed_tree_item piece = ed_tree_node_item(leaf, at);
        ed_blocks_drop(&document->blocks, &piece, document->age);
        dying->byte += piece.sums.of[ED_SUM_BYTES];
    }
    if (dying->byte < ed_tree_total(&document->nodes, dying->root).of[ED_SUM_BYTES]) return true;
    const uint32_t root = dying->root;
    *dying = (ed_dying){.root = ed_tree_node_at(&document->nodes, root)->next, .byte = 0};
    ed_tree_release(&document->nodes, root);
    return true;
}
