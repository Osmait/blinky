#include "text/room.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "text/append.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/history.h"
#include "text/reader.h"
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
// Except at the root, every node has 8 items at least. With the nodes above them, a tree of `n`
// items has `n / 7 + 1` nodes at most.
#define ITEMS_PER_NODE 7U
#define NODE_ITEMS_LEAST 8U
#define TURNS_MAX (UINT64_C(1) << 32U)

typedef struct room_search {
    bk_document *document;
    const bk_room *room;
    bk_answer *answer;
    uint32_t record_first; // With undo and redo. Forgetting moves them.
    uint32_t kept;         // The last ones of undo, that are not forgotten.
    uint64_t cycles_end;   // A recovery that gives nothing back is not repeated for ever.
    uint64_t freed_most;
    uint64_t nodes; // Free ones that it needs. They are less after joining pieces.
    uint64_t nodes_cycle;
} room_search;

void bk_room_tidy(bk_document *document, uint32_t steps) {
    BK_ASSERT(steps > 0);
    BK_ASSERT(steps <= UINT32_MAX / 8U);
    bk_recovery *recovery = &document->recovery;
    bk_snapshots_collect(document);
    bk_tree_nodes_reclaim(&document->nodes, 8U + steps);
    (void)bk_dying_step(document);
    (void)bk_blocks_collect(&document->blocks, bk_snapshots_oldest(document), 4);
    if (recovery->phase == BK_RECOVERY_NONE) {
        if (recovery->edits_wait > 0) recovery->edits_wait -= 1;
        if (recovery->edits_wait > 0 || !bk_recovery_is_due(document)) return;
        if (!bk_recovery_start(document, false)) {
            recovery->edits_wait = WAIT_EDITS;
            return;
        }
    }
    const bk_tree_nodes *nodes = &document->nodes;
    const bool is_late = document->blocks.count_free <= bk_recovery_blocks_kept(document) + 1U ||
                         nodes->count_free < nodes->count_total / 4U;
    const uint32_t steps_now = is_late ? steps * HURRY : steps;
    // In a hurry, the moves that cost the most are still few, or a person would notice that key.
    const uint64_t trees_cut_max = recovery->trees_cut + (HURRY / 2U * (uint64_t)steps);
    for (uint32_t step = 0; step < steps_now; step += 1) {
        if (recovery->trees_cut == trees_cut_max) return;
        if (recovery->phase == BK_RECOVERY_NONE) return;
        if (!bk_recovery_step(document)) return;
    }
}

bool bk_room_is_almost_full(const bk_document *document) {
    const uint64_t live = document->blocks.live_bytes;
    BK_ASSERT(live <= document->blocks.written_bytes);
    BK_ASSERT(document->limits.text_bytes_max > 0);
    return live * 4U > document->limits.text_bytes_max * 3U;
}

static bool room_has_bytes(const room_search *search) {
    const uint64_t live = search->document->blocks.live_bytes;
    const uint64_t limit = search->document->limits.text_bytes_max;
    BK_ASSERT(live <= UINT32_MAX);
    BK_ASSERT(limit <= UINT32_MAX);
    return live + search->room->text_bytes <= limit;
}

static bool room_has_blocks(const room_search *search) {
    const bk_document *document = search->document;
    const uint32_t free = document->blocks.count_free;
    const uint32_t needed = bk_append_blocks(document, search->room->text_bytes);
    const uint32_t kept = bk_recovery_blocks_kept(document);
    BK_ASSERT(free <= document->blocks.count_total);
    BK_ASSERT(kept > 0);
    if (search->room->text_bytes == 0) return true;
    if (needed > 0) return free >= needed + kept;
    // While the recovery runs, what is left of the last block may be promised to it.
    return document->recovery.phase == BK_RECOVERY_NONE || free + 1U >= kept;
}

// The tree that enters the text with one of the changes, or `BK_TREE_NONE`.
static uint32_t room_entering(const room_search *search, uint32_t change) {
    const bk_room *room = search->room;
    BK_ASSERT(change < room->changes);
    if (!room->is_history) return BK_TREE_NONE;
    const bk_record *record = bk_history_at(
        &search->document->history, search->record_first + change);
    BK_ASSERT((record->flags & BK_RECORD_TREE) == 0 || record->removed_bytes > 0);
    return (record->flags & BK_RECORD_TREE) != 0 ? record->slot : BK_TREE_NONE;
}

// The height that a tree of `items` can have.
static uint32_t room_height(uint64_t items) {
    uint32_t height = 1;
    // A tree of two levels has two nodes of 8 items at least, and each level more has 8 times as
    // many.
    uint64_t reach = (uint64_t)2U * NODE_ITEMS_LEAST;
    while (items >= reach) {
        height += 1;
        reach *= NODE_ITEMS_LEAST;
    }
    BK_ASSERT(height <= BK_TREE_HEIGHT_MAX);
    BK_ASSERT(height >= 1);
    return height;
}

// The nodes of the trees after some changes: the text, and one tree for each change. Each cut
// splits an item, and what enters may be one more. While a change runs, its two cuts leave four
// edges, with one node that may have fewer items at each level, and four more roots and a piece.
static uint64_t room_again(uint64_t items, uint32_t changes) {
    BK_ASSERT(changes > 0);
    BK_ASSERT(items <= UINT32_MAX);
    const uint64_t all = items + (3U * (uint64_t)changes);
    const uint64_t trees = 1U + (uint64_t)changes;
    const uint64_t passing = (4U * (uint64_t)room_height(all)) + 5U;
    return ((all + ITEMS_PER_NODE - 1U) / ITEMS_PER_NODE) + trees + passing;
}

// Free nodes that the command may need, if it is as bad as it can be.
static uint64_t room_nodes(const room_search *search) {
    const bk_document *document = search->document;
    const bk_tree_nodes *nodes = &document->nodes;
    const uint32_t changes = search->room->changes;
    BK_ASSERT(changes > 0);
    uint32_t one = 0;
    for (uint32_t change = 0; change < changes; change += 1) {
        const uint32_t needed = bk_tree_nodes_needed(
            nodes, document->root, room_entering(search, change));
        if (needed > one) one = needed;
        if (!search->room->is_history) break; // They are all equal.
    }
    one += RECORD_NODES;
    const uint32_t pieces = bk_append_blocks(document, search->room->text_bytes);
    const uint64_t simple = ((uint64_t)one * changes) + (pieces / ITEMS_PER_NODE);
    if (changes == 1 || simple <= nodes->count_free) return simple;

    // Many changes in a small text share most of their nodes. So this is enough to make all of them
    // again. If no snapshot needs the old ones, they can be used too.
    bk_tree_counts counts = bk_tree_count(nodes, document->root);
    for (uint32_t change = 0; change < changes; change += 1) {
        const bk_tree_counts part = bk_tree_count(nodes, room_entering(search, change));
        counts.items += part.items;
        counts.nodes += part.nodes;
    }
    const bool is_shared = bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE;
    const uint64_t again = room_again(counts.items + pieces, changes);
    BK_ASSERT(again > counts.nodes / 4U);
    uint64_t least = again;
    if (!is_shared) least = again > counts.nodes ? again - counts.nodes : 0;
    if (least < one) least = one;
    return least < simple ? least : simple;
}

static bool room_has_nodes(room_search *search) {
    const bk_document *document = search->document;
    BK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    if (search->nodes == 0 || search->nodes_cycle != document->recovery.cycles) {
        search->nodes = room_nodes(search);
        search->nodes_cycle = document->recovery.cycles;
    }
    BK_ASSERT(search->nodes > 0);
    return document->nodes.count_free >= search->nodes;
}

// The oldest group of undo goes away. It is never left without its first half.
static void room_forget(bk_document *document, bk_answer *answer) {
    bk_history *history = &document->history;
    BK_ASSERT(history->undo_count <= history->count);
    BK_ASSERT(history->undo_count > 0);
    const uint32_t count_before = history->undo_count;
    while (history->undo_count > 0) {
        bk_record *record = bk_history_at(history, 0);
        const bool opens = (record->flags & BK_RECORD_OPENS) != 0;
        if (opens && history->undo_count < count_before) break;
        bk_record_drop(document, record);
        bk_history_remove_first(history);
        bk_recovery_follow_removed_first(document);
        answer->forgotten_records += 1;
    }
    BK_ASSERT(history->undo_count < count_before);
}

uint32_t bk_room_kept(const bk_document *document) {
    const uint32_t kept = document->is_keeping ? bk_history_undo_group(&document->history) : 0;
    BK_ASSERT(kept <= document->history.undo_count);
    BK_ASSERT(kept <= document->history.count_max);
    return kept;
}

void bk_room_make_records(bk_document *document, uint32_t count, bk_answer *answer) {
    bk_history *history = &document->history;
    BK_ASSERT(count <= history->count_max);
    BK_ASSERT(history->redo_end == history->undo_count);
    while (history->undo_count + count > history->count_max) room_forget(document, answer);
}

// Something old goes away: first of undo, and then of redo. False if there is nothing else.
static bool room_forget_one(room_search *search) {
    bk_document *document = search->document;
    bk_history *history = &document->history;
    const bk_room *room = search->room;
    BK_ASSERT(history->undo_count <= history->count);
    BK_ASSERT(history->count <= history->count_max);
    if (!room->is_history) {
        if (!room->forgets || history->undo_count <= search->kept) return false;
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
    search->answer->forgotten_records += bk_history_forget_redo_last(history);
    return true;
}

// Things that cost little and change nothing that a person sees. False if there are none left.
static bool room_collect(const room_search *search) {
    bk_document *document = search->document;
    BK_ASSERT(document->history.redo_end <= document->history.count);
    if (bk_dying_step(document)) return true;
    if (search->room->forgets && document->history.redo_end > document->history.undo_count) {
        bk_history_forget_redo(&document->history); // The edit forgets it anyway.
        return true;
    }
    bk_snapshots_collect(document);
    if (document->nodes.pending_first != BK_TREE_NONE) {
        bk_tree_nodes_reclaim(&document->nodes, 64);
        return true;
    }
    return bk_blocks_collect(&document->blocks, bk_snapshots_oldest(document), 64);
}

// Whether the text alone, without anything to undo, leaves room for what is new. If it does not,
// forgetting is of no use.
static bool room_may_have_bytes(const room_search *search) {
    const bk_document *document = search->document;
    const bk_reader reader = bk_document_reader(document);
    const uint64_t text = bk_reader_end(&reader).of[BK_SUM_BYTES];
    BK_ASSERT(text <= document->blocks.live_bytes);
    BK_ASSERT(!search->room->is_history || search->room->text_bytes == 0);
    return text + search->room->text_bytes <= document->limits.text_bytes_max;
}

static uint64_t room_freed(const bk_document *document) {
    BK_ASSERT(document->blocks.count_free <= document->blocks.count_total);
    BK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    return (uint64_t)document->blocks.count_free + document->nodes.count_free;
}

static void search_renew(room_search *search) {
    const bool waits = bk_snapshots_oldest(search->document) != BK_SNAPSHOTS_NONE;
    BK_ASSERT(search->document->recovery.cycles <= UINT64_MAX - VAIN_CYCLES_MAX);
    BK_ASSERT(search->room != NULL);
    // With a snapshot alive, only its thread can help.
    search->cycles_end = search->document->recovery.cycles + (waits ? 1U : VAIN_CYCLES_MAX);
    search->freed_most = room_freed(search->document);
}

// One step of the recovery, also if it was not due yet. False if it cannot help.
static bool room_recover(room_search *search) {
    bk_document *document = search->document;
    bk_recovery *recovery = &document->recovery;
    BK_ASSERT(search->cycles_end > 0);
    if (recovery->phase != BK_RECOVERY_NONE) return bk_recovery_step(document);
    if (room_freed(document) > search->freed_most) search_renew(search);
    if (recovery->cycles >= search->cycles_end) return false;
    BK_ASSERT(recovery->phase == BK_RECOVERY_NONE);
    return bk_recovery_start(document, !room_has_nodes(search));
}

static bk_result room_refuse(room_search *search) {
    const bk_document *document = search->document;
    const uint64_t live = document->blocks.live_bytes;
    const uint64_t limit = document->limits.text_bytes_max;
    BK_ASSERT(search->answer != NULL);
    uint64_t missing = MISSING_BYTES_MIN;
    if (!room_has_bytes(search)) {
        missing = live + search->room->text_bytes - limit;
    } else if (search->room->text_bytes > missing) {
        missing = search->room->text_bytes;
    }
    // Undo of many edits in a small text needs few bytes and many nodes.
    if (!room_has_nodes(search)) {
        const uint64_t nodes = search->nodes - document->nodes.count_free;
        const uint64_t bytes = nodes * BK_DOCUMENT_NODE_BYTES;
        if (bytes > missing) missing = bytes;
    }
    BK_ASSERT(missing > 0);
    search->answer->missing_bytes = missing;
    return BK_LIMIT_REACHED;
}

bk_result bk_room_make(bk_document *document, const bk_room *room, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(room->changes > 0);
    room_search search = {.document = document,
        .room = room,
        .answer = answer,
        .record_first = room->record_first,
        .kept = bk_room_kept(document)};
    search_renew(&search);
    if (!room_may_have_bytes(&search)) return room_refuse(&search);
    // Every turn gives something back, so it ends. The number only stops a mistake of ours.
    for (uint64_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const bool has_bytes = room_has_bytes(&search);
        if (has_bytes && room_has_blocks(&search) && room_has_nodes(&search)) return BK_OK;
        if (room_collect(&search)) continue;
        if (has_bytes && room_recover(&search)) continue;
        const bool waits = bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE;
        if (has_bytes && waits) return BK_SNAPSHOT_HOLDS_MEMORY;
        if (!room_forget_one(&search)) return room_refuse(&search);
        search_renew(&search);
    }
    BK_ASSERT(false);
    return BK_LIMIT_REACHED;
}
