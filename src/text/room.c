#include "text/room.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "text/append.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/history.h"
#include "text/recovery.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WAIT_EDITS 256U // After a recovery that found nothing. Looking goes over every block.
#define HURRY 4U        // Times as many steps when there is little left.
#define VAIN_CYCLES_MAX 16U
#define MISSING_BYTES_MIN 65536U
// Besides the tree: the new piece, and a small tree for what was removed.
#define RECORD_NODES 5U
// Except at the root, every node has 8 items at least.
#define ITEMS_PER_NODE 7U
#define TURNS_MAX (UINT64_C(1) << 32U)

typedef struct room_search {
    blk_document *document;
    const blk_room *room;
    blk_answer *answer;
    uint32_t record_first; // With undo and redo. Forgetting moves them.
    uint64_t cycles_end;   // A recovery that gives nothing back is not repeated for ever.
    uint64_t freed_most;
    uint64_t nodes; // Free ones that it needs. They are less after joining pieces.
    uint64_t nodes_cycle;
} room_search;

void blk_room_tidy(blk_document *document, uint32_t steps) {
    BLK_ASSERT(steps > 0);
    BLK_ASSERT(steps <= UINT32_MAX / 8U);
    blk_recovery *recovery = &document->recovery;
    blk_snapshots_collect(document);
    blk_tree_nodes_reclaim(&document->nodes, 8U + steps);
    (void)blk_dying_step(document);
    (void)blk_blocks_collect(&document->blocks, blk_snapshots_oldest(document), 4);
    if (recovery->phase == BLK_RECOVERY_NONE) {
        if (recovery->edits_wait > 0) recovery->edits_wait -= 1;
        if (recovery->edits_wait > 0 || !blk_recovery_is_due(document)) return;
        if (!blk_recovery_start(document, false)) {
            recovery->edits_wait = WAIT_EDITS;
            return;
        }
    }
    const blk_tree_nodes *nodes = &document->nodes;
    const bool is_late = document->blocks.count_free <= blk_recovery_blocks_kept(document) + 1U ||
                         nodes->count_free < nodes->count_total / 4U;
    const uint32_t steps_now = is_late ? steps * HURRY : steps;
    // In a hurry, the moves that cost the most are still few, or a person would notice that key.
    const uint64_t trees_cut_max = recovery->trees_cut + (HURRY / 2U * (uint64_t)steps);
    for (uint32_t step = 0; step < steps_now; step += 1) {
        if (recovery->trees_cut == trees_cut_max) return;
        if (recovery->phase == BLK_RECOVERY_NONE) return;
        if (!blk_recovery_step(document)) return;
    }
}

bool blk_room_is_almost_full(const blk_document *document) {
    const uint64_t live = document->blocks.live_bytes;
    BLK_ASSERT(live <= document->blocks.written_bytes);
    BLK_ASSERT(document->limits.text_bytes_max > 0);
    return live * 4U > document->limits.text_bytes_max * 3U;
}

static bool room_has_bytes(const room_search *search) {
    const uint64_t live = search->document->blocks.live_bytes;
    const uint64_t limit = search->document->limits.text_bytes_max;
    BLK_ASSERT(live <= UINT32_MAX);
    BLK_ASSERT(limit <= UINT32_MAX);
    return live + search->room->text_bytes <= limit;
}

static bool room_has_blocks(const room_search *search) {
    const blk_document *document = search->document;
    const uint32_t free = document->blocks.count_free;
    const uint32_t needed = blk_append_blocks(document, search->room->text_bytes);
    const uint32_t kept = blk_recovery_blocks_kept(document);
    BLK_ASSERT(free <= document->blocks.count_total);
    BLK_ASSERT(kept > 0);
    if (search->room->text_bytes == 0) return true;
    if (needed > 0) return free >= needed + kept;
    // While the recovery runs, what is left of the last block may be promised to it.
    return document->recovery.phase == BLK_RECOVERY_NONE || free + 1U >= kept;
}

// The tree that enters the text with one of the changes, or `BLK_TREE_NONE`.
static uint32_t room_entering(const room_search *search, uint32_t change) {
    const blk_room *room = search->room;
    BLK_ASSERT(change < room->changes);
    if (!room->is_history) return BLK_TREE_NONE;
    const blk_record *record = blk_history_at(
        &search->document->history, search->record_first + change);
    BLK_ASSERT((record->flags & BLK_RECORD_TREE) == 0 || record->removed_bytes > 0);
    return (record->flags & BLK_RECORD_TREE) != 0 ? record->slot : BLK_TREE_NONE;
}

// Free nodes that the command may need, if it is as bad as it can be.
static uint64_t room_nodes(const room_search *search) {
    const blk_document *document = search->document;
    const blk_tree_nodes *nodes = &document->nodes;
    const uint32_t changes = search->room->changes;
    BLK_ASSERT(changes > 0);
    uint32_t one = 0;
    for (uint32_t change = 0; change < changes; change += 1) {
        const uint32_t needed = blk_tree_nodes_needed(
            nodes, document->root, room_entering(search, change));
        if (needed > one) one = needed;
        if (!search->room->is_history) break; // They are all equal.
    }
    one += RECORD_NODES;
    const uint32_t pieces = blk_append_blocks(document, search->room->text_bytes);
    const uint64_t simple = ((uint64_t)one * changes) + (pieces / ITEMS_PER_NODE);
    if (changes == 1 || simple <= nodes->count_free) return simple;

    // Many changes in a small text share most of their nodes. So this is enough to make all of them
    // again. If no snapshot needs the old ones, they can be used too.
    blk_tree_counts counts = blk_tree_count(nodes, document->root);
    for (uint32_t change = 0; change < changes; change += 1) {
        const blk_tree_counts part = blk_tree_count(nodes, room_entering(search, change));
        counts.items += part.items;
        counts.leaves += part.leaves;
    }
    const bool is_shared = blk_snapshots_oldest(document) != BLK_SNAPSHOTS_NONE;
    const uint64_t items = counts.items + pieces + (3U * (uint64_t)changes);
    const uint64_t again = (items / ITEMS_PER_NODE) + changes + one;
    BLK_ASSERT(again > counts.leaves / 4U);
    uint64_t least = again;
    if (!is_shared) least = again > counts.leaves ? again - counts.leaves : 0;
    if (least < one) least = one;
    return least < simple ? least : simple;
}

static bool room_has_nodes(room_search *search) {
    const blk_document *document = search->document;
    BLK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    if (search->nodes == 0 || search->nodes_cycle != document->recovery.cycles) {
        search->nodes = room_nodes(search);
        search->nodes_cycle = document->recovery.cycles;
    }
    BLK_ASSERT(search->nodes > 0);
    return document->nodes.count_free >= search->nodes;
}

// The oldest group of undo goes away. It is never left without its first half.
static void room_forget(blk_document *document, blk_answer *answer) {
    blk_history *history = &document->history;
    BLK_ASSERT(history->undo_count <= history->count);
    BLK_ASSERT(history->undo_count > 0);
    const uint32_t count_before = history->undo_count;
    while (history->undo_count > 0) {
        blk_record *record = blk_history_at(history, 0);
        const bool opens = (record->flags & BLK_RECORD_OPENS) != 0;
        if (opens && history->undo_count < count_before) break;
        blk_record_drop(document, record);
        blk_history_remove_first(history);
        blk_recovery_follow_removed_first(document);
        answer->forgotten_records += 1;
    }
    BLK_ASSERT(history->undo_count < count_before);
}

void blk_room_make_records(blk_document *document, uint32_t count, blk_answer *answer) {
    blk_history *history = &document->history;
    BLK_ASSERT(count <= history->count_max);
    BLK_ASSERT(history->redo_end == history->undo_count);
    while (history->undo_count + count > history->count_max) room_forget(document, answer);
}

// Something old goes away: first of undo, and then of redo. False if there is nothing else.
static bool room_forget_one(room_search *search) {
    blk_document *document = search->document;
    blk_history *history = &document->history;
    const blk_room *room = search->room;
    BLK_ASSERT(history->undo_count <= history->count);
    BLK_ASSERT(history->count <= history->count_max);
    if (!room->is_history) {
        if (!room->forgets || history->undo_count == 0) return false;
        room_forget(document, search->answer);
        return true;
    }
    if (search->record_first > 0) {
        const uint32_t count_before = history->undo_count;
        room_forget(document, search->answer);
        search->record_first -= count_before - history->undo_count;
        return true;
    }
    if (history->redo_end <= search->record_first + room->changes) return false;
    if (history->redo_end == history->undo_count) return false;
    search->answer->forgotten_records += blk_history_forget_redo_last(history);
    return true;
}

// Things that cost little and change nothing that a person sees. False if there are none left.
static bool room_collect(const room_search *search) {
    blk_document *document = search->document;
    BLK_ASSERT(document->history.redo_end <= document->history.count);
    if (blk_dying_step(document)) return true;
    if (search->room->forgets && document->history.redo_end > document->history.undo_count) {
        blk_history_forget_redo(&document->history); // The edit forgets it anyway.
        return true;
    }
    blk_snapshots_collect(document);
    if (document->nodes.pending_first != BLK_TREE_NONE) {
        blk_tree_nodes_reclaim(&document->nodes, 64);
        return true;
    }
    return blk_blocks_collect(&document->blocks, blk_snapshots_oldest(document), 64);
}

static uint64_t room_freed(const blk_document *document) {
    BLK_ASSERT(document->blocks.count_free <= document->blocks.count_total);
    BLK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    return (uint64_t)document->blocks.count_free + document->nodes.count_free;
}

static void search_renew(room_search *search) {
    const bool waits = blk_snapshots_oldest(search->document) != BLK_SNAPSHOTS_NONE;
    BLK_ASSERT(search->document->recovery.cycles <= UINT64_MAX - VAIN_CYCLES_MAX);
    BLK_ASSERT(search->room != NULL);
    // With a snapshot alive, only its thread can help.
    search->cycles_end = search->document->recovery.cycles + (waits ? 1U : VAIN_CYCLES_MAX);
    search->freed_most = room_freed(search->document);
}

// One step of the recovery, also if it was not due yet. False if it cannot help.
static bool room_recover(room_search *search) {
    blk_document *document = search->document;
    blk_recovery *recovery = &document->recovery;
    BLK_ASSERT(search->cycles_end > 0);
    if (recovery->phase != BLK_RECOVERY_NONE) return blk_recovery_step(document);
    if (room_freed(document) > search->freed_most) search_renew(search);
    if (recovery->cycles >= search->cycles_end) return false;
    BLK_ASSERT(recovery->phase == BLK_RECOVERY_NONE);
    return blk_recovery_start(document, !room_has_nodes(search));
}

static blk_result room_refuse(const room_search *search) {
    const blk_document *document = search->document;
    const uint64_t live = document->blocks.live_bytes;
    const uint64_t limit = document->limits.text_bytes_max;
    BLK_ASSERT(search->answer != NULL);
    uint64_t missing = MISSING_BYTES_MIN;
    if (!room_has_bytes(search)) {
        missing = live + search->room->text_bytes - limit;
    } else if (search->room->text_bytes > missing) {
        missing = search->room->text_bytes;
    }
    BLK_ASSERT(missing > 0);
    search->answer->missing_bytes = missing;
    return BLK_LIMIT_REACHED;
}

blk_result blk_room_make(blk_document *document, const blk_room *room, blk_answer *answer) {
    BLK_ASSERT(document != NULL);
    BLK_ASSERT(room->changes > 0);
    room_search search = {
        .document = document, .room = room, .answer = answer, .record_first = room->record_first};
    search_renew(&search);
    // Every turn gives something back, so it ends. The number only stops a mistake of ours.
    for (uint64_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const bool has_bytes = room_has_bytes(&search);
        if (has_bytes && room_has_blocks(&search) && room_has_nodes(&search)) return BLK_OK;
        if (room_collect(&search)) continue;
        if (has_bytes && room_recover(&search)) continue;
        const bool waits = blk_snapshots_oldest(document) != BLK_SNAPSHOTS_NONE;
        if (has_bytes && waits) return BLK_SNAPSHOT_HOLDS_MEMORY;
        if (!room_forget_one(&search)) return room_refuse(&search);
        search_renew(&search);
    }
    BLK_ASSERT(false);
    return BLK_LIMIT_REACHED;
}
