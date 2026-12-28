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
#define STEPS_BEFORE_FORGETTING 512U // Less than two milliseconds.
#define FORGOTTEN_AT_ONCE_MAX 2048U
#define MISSING_BYTES_MIN 65536U
// Besides the tree: the new piece, and a small tree for what was removed.
#define RECORD_NODES 5U
// Except at the root, every node has 8 items at least. With the nodes above them, a tree of `n`
// items has `n / 7 + 1` nodes at most.
#define ITEMS_PER_NODE 7U
#define NODE_ITEMS_LEAST 8U
#define TURNS_MAX (UINT64_C(1) << 32U)
// Of what waits to be free, before a command that goes with a long group. It is less than what
// counting that group would cost, and each node waits only once.
#define WAITING_STEPS_MAX 64U

typedef struct room_search {
    bk_document *document;
    const bk_room *room;
    bk_answer *answer;
    uint32_t record_first; // With undo and redo. Forgetting moves them.
    uint32_t kept;         // The last ones of undo, that are not forgotten.
    bool may_forget;       // It is known that forgetting is enough.
    uint64_t cycles_end;   // A recovery that gives nothing back is not repeated for ever.
    uint64_t freed_most;
    uint32_t steps;     // Of the recovery, since something old was looked for.
    uint64_t steps_all; // All the turns that gave something back.
    uint64_t nodes;     // Free ones that it needs. They are less after joining pieces.
    uint64_t nodes_cycle;
} room_search;

void bk_room_tidy(bk_document *document, uint32_t steps) {
    BK_ASSERT(steps > 0);
    BK_ASSERT(steps <= UINT32_MAX / 8U);
    bk_recovery *recovery = &document->recovery;
    (void)bk_snapshots_collect(document);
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

// How many free blocks the new text needs, with the ones that the recovery keeps for itself.
static uint32_t room_blocks(const room_search *search) {
    const bk_document *document = search->document;
    const uint32_t needed = bk_append_blocks(document, search->room->text_bytes);
    const uint32_t kept = bk_recovery_blocks_kept(document);
    BK_ASSERT(kept > 0);
    BK_ASSERT(search->room->text_bytes > 0 || needed == 0);
    if (search->room->text_bytes == 0) return 0;
    if (needed > 0) return needed + kept;
    // While the recovery runs, what is left of the last block may be promised to it.
    return document->recovery.phase == BK_RECOVERY_NONE ? 0 : kept - 1U;
}

static bool room_has_blocks(const room_search *search) {
    const bk_blocks *blocks = &search->document->blocks;
    BK_ASSERT(blocks->count_free <= blocks->count_total);
    BK_ASSERT(blocks->count_total > 0);
    return blocks->count_free >= room_blocks(search);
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

// The items that some changes add. Each one leaves two sides of an item and what enters. What it
// takes out is one more if it is a tree, and if not its record has it.
static uint64_t room_items(uint32_t changes, uint32_t removed) {
    BK_ASSERT(removed <= changes);
    return (2U * (uint64_t)changes) + removed;
}

// The nodes of the trees after some changes: the text, and the ones of what they take out. While a
// change runs, its two cuts leave four edges, with one node that may have fewer items at each
// level, and four more roots and a piece.
static uint64_t room_again(uint64_t items, uint32_t changes, uint32_t removed) {
    BK_ASSERT(removed <= changes);
    BK_ASSERT(items <= UINT32_MAX);
    const uint64_t all = items + room_items(changes, removed);
    const uint64_t trees = 1U + (uint64_t)removed;
    const uint64_t passing = (4U * (uint64_t)room_height(all)) + 5U;
    return ((all + ITEMS_PER_NODE - 1U) / ITEMS_PER_NODE) + trees + passing;
}

static void counts_add(bk_tree_counts *counts, bk_tree_counts more) {
    BK_ASSERT(counts != NULL);
    BK_ASSERT(more.leaves <= more.nodes);
    counts->items += more.items;
    counts->nodes += more.nodes;
}

// Whether every node that is not free is of the text or of the last group of undo.
static bool room_is_all_group(const bk_document *document) {
    BK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    if (document->nodes.pending_first != BK_TREE_NONE) return false;
    if (document->dying.root != BK_TREE_NONE) return false;
    if (bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE) return false;
    return bk_history_trees_are_last(&document->history);
}

// Every node that is not free, which is a count that nobody has to make. It says something only
// when it is known whose they are.
static bk_tree_counts room_used(const bk_document *document) {
    const bk_tree_nodes *nodes = &document->nodes;
    BK_ASSERT(nodes->count_free <= nodes->count_total);
    BK_ASSERT(nodes->pending_first == BK_TREE_NONE);
    BK_ASSERT(document->dying.root == BK_TREE_NONE);
    BK_ASSERT(nodes->leaf_items <= (uint64_t)nodes->count_total * BK_TREE_NODE_ITEMS_MAX);
    const uint32_t used = nodes->count_total - nodes->count_free;
    return (bk_tree_counts){.items = nodes->leaf_items, .nodes = used, .own = used};
}

// The trees of some records.
static bk_tree_counts room_records(const bk_document *document, uint32_t first, uint32_t count) {
    BK_ASSERT(first <= document->history.count);
    BK_ASSERT(count <= document->history.count - first);
    bk_tree_counts counts = {.items = 0};
    if (document->history.trees == 0) return counts;
    for (uint32_t index = first; index < first + count; index += 1) {
        const bk_record *record = bk_history_at(&document->history, index);
        if ((record->flags & BK_RECORD_TREE) == 0) continue;
        counts_add(&counts, bk_tree_count(&document->nodes, record->slot));
    }
    return counts;
}

// The tree of the text. In a step of thousands of edits this is asked for each one of them.
static bk_tree_counts room_text(const bk_document *document) {
    BK_ASSERT(document->history.trees <= document->history.count);
    if (document->history.trees == 0 && room_is_all_group(document)) return room_used(document);
    const bk_tree_counts counts = bk_tree_count(&document->nodes, document->root);
    BK_ASSERT(counts.leaves <= counts.nodes);
    return counts;
}

// The records that are undone with the command, without its own.
static uint32_t room_group(const room_search *search, bool is_best) {
    const bk_document *document = search->document;
    BK_ASSERT(search->kept <= document->history.undo_count);
    if (is_best && search->room->forgets) return search->kept;
    if (!search->room->continues) return 0;
    BK_ASSERT(!search->room->is_history);
    return bk_history_undo_group(&document->history);
}

// The nodes that a command leaves in use, at most, over the ones of the text: the trees of what it
// takes out, and what the cuts split.
static uint64_t room_grown(const bk_tree_counts *text, uint64_t items, const bk_room *room) {
    const uint32_t changes = room->changes;
    BK_ASSERT(changes > 0);
    BK_ASSERT(items >= text->items);
    const uint64_t by_change = (uint64_t)changes * ((3U * room_height(items)) + 2U);
    const uint64_t all = room_again(items, changes, room->trees);
    const uint64_t by_all = all > text->nodes ? all - text->nodes : 0;
    return by_change < by_all ? by_change : by_all;
}

// Records of undo or redo that are played one after the other.
typedef struct room_play {
    uint32_t first;
    uint32_t count;
    bool is_undo;    // From the last one to the first one.
    uint32_t before; // The changes that are played before them.
    uint32_t trees;  // How many changes keep what they take out in a tree.
} room_play;

// The most nodes that the records need at any moment, over the ones of the text. A tree gives its
// nodes only when its own turn comes. If the text grows first and the trees come at the end, the
// middle needs more than the end. `counts` is the text before them, and gets their trees too.
static uint64_t room_played(
    const bk_document *document, const room_play *play, bk_tree_counts *counts) {
    BK_ASSERT(play->first <= document->history.count);
    BK_ASSERT(play->count <= document->history.count - play->first);
    uint64_t most = 0;
    // Without trees nothing is given, and each record needs more than the one before.
    const uint32_t start = document->history.trees == 0 && play->count > 0 ? play->count - 1U : 0;
    for (uint32_t step = start; step < play->count; step += 1) {
        const uint32_t index = play->first + (play->is_undo ? play->count - 1U - step : step);
        const bk_record *record = bk_history_at(&document->history, index);
        if ((record->flags & BK_RECORD_TREE) != 0) {
            counts_add(counts, bk_tree_count(&document->nodes, record->slot));
        }
        const uint32_t changes = play->before + step + 1U;
        const uint32_t trees = play->trees < changes ? play->trees : changes;
        const uint64_t again = room_again(counts->items, changes, trees);
        if (again > counts->nodes && again - counts->nodes > most) most = again - counts->nodes;
    }
    return most;
}

// The same without looking at the records, if all the nodes are of the text or of them. It may be
// more: a tree has a node for each 7 items and one more, so having it takes away one at most.
static uint64_t room_played_most(const bk_document *document, uint64_t items, uint32_t changes) {
    const bk_tree_counts used = room_used(document);
    BK_ASSERT(items >= used.items);
    BK_ASSERT(document->history.trees <= document->history.count);
    const uint64_t again = room_again(items, changes, 0) + document->history.trees;
    return again > used.nodes ? again - used.nodes : 0;
}

// What the recovery may add to the nodes that a command needs, if it fills so many blocks. A piece
// that does not fit at the end of one is split. The trees may get one level more too.
static uint64_t splits_nodes(uint32_t blocks) {
    const uint64_t level = bk_tree_nodes_needed_at(2) - bk_tree_nodes_needed_at(1);
    BK_ASSERT(blocks > 0);
    BK_ASSERT(level > 0);
    return (((uint64_t)blocks + ITEMS_PER_NODE - 1U) / ITEMS_PER_NODE) + (2U * level) + 1U;
}

static uint64_t room_splits(const bk_document *document) {
    BK_ASSERT(document->blocks.count_total > 0);
    BK_ASSERT(document->blocks.count_free <= document->blocks.count_total);
    return splits_nodes(document->blocks.count_total);
}

// The same for the undo of a command. The blocks without anything do not count: more memory would
// change the answer, and the room that somebody asked for would not be enough.
static uint64_t room_splits_used(const room_search *search) {
    const bk_blocks *blocks = &search->document->blocks;
    BK_ASSERT(blocks->count_free <= blocks->count_total);
    const uint32_t added = bk_append_blocks(search->document, search->room->text_bytes);
    BK_ASSERT(added == 0 || search->room->text_bytes > 0);
    return splits_nodes(blocks->count_total - blocks->count_free + added + 1U);
}

// What the undo of the command needs. A command that could not be undone is not done. With
// `edits_max` records or less there is always enough. It does not count what redo needs: if that
// has no place, undo goes back without it.
static uint64_t room_undo_nodes(
    const room_search *search, const bk_tree_counts *text, bool is_best) {
    const bk_document *document = search->document;
    const bk_history *history = &document->history;
    const bk_room *room = search->room;
    if (room->is_history) return 0;
    const uint32_t group = room_group(search, is_best);
    BK_ASSERT(room->records <= room->changes);
    const uint32_t changes = group + room->records;
    if (changes <= document->limits.edits_max) return 0;
    BK_ASSERT(group <= history->undo_count);
    const uint32_t pieces = bk_append_blocks(document, room->text_bytes);
    const uint64_t added = pieces + room_items(room->changes, room->trees);
    uint64_t items = (uint64_t)document->nodes.leaf_items + added;
    // Undo looks first for the room of its redo too, and that may split pieces and find nothing.
    const uint64_t splits = room_splits_used(search);
    uint64_t needed = UINT64_MAX - splits;
    // If all the nodes are of the text or of this group, nobody has to go over its records. Without
    // a group, the last one is of another step, and its nodes do not count.
    if (!is_best && group > 0 && room_is_all_group(document)) {
        BK_ASSERT(group == bk_history_undo_group(history));
        needed = room_played_most(document, items, changes);
    }
    if (needed + splits > document->nodes.count_free) {
        bk_tree_counts counts = {.items = text->items + (uint32_t)added, .nodes = text->nodes};
        const uint64_t own = room_again(counts.items, room->records, 0);
        const room_play play = {.first = history->undo_count - group,
            .count = group,
            .is_undo = true,
            .before = room->records};
        needed = room_played(document, &play, &counts);
        if (own > text->nodes && own - text->nodes > needed) needed = own - text->nodes;
        items = counts.items;
    }
    // Each change of undo has to find free all that one may need, also if they end with fewer.
    const uint64_t one = bk_tree_nodes_needed_at(room_height(items)) + RECORD_NODES;
    const uint64_t least = one + room_grown(text, text->items + pieces, room);
    return (needed > least ? needed : least) + splits;
}

// Whether there are so many free nodes that a command which goes with a long group fits, and its
// undo too, however its pieces are. It goes over nothing: with a group of thousands of edits, each
// one would look at all of the text and at all of its records.
static bool room_is_plenty(const room_search *search, uint64_t simple, uint32_t group) {
    const bk_document *document = search->document;
    const bk_tree_nodes *nodes = &document->nodes;
    const bk_room *room = search->room;
    BK_ASSERT(room->changes > 0);
    BK_ASSERT(nodes->count_free <= nodes->count_total);
    // The text and the records of the group have these items at most, and what they need grows with
    // them, also after taking out the nodes that they have for sure.
    const uint64_t items_now = nodes->leaf_items;
    uint64_t nodes_sure = items_now / BK_TREE_NODE_ITEMS_MAX;
    if (room_is_all_group(document)) {
        const uint64_t used = nodes->count_total - nodes->count_free;
        // As in `room_played_most`: the trees give their nodes late.
        BK_ASSERT(used >= document->history.trees);
        nodes_sure = used - document->history.trees;
    }
    const uint32_t pieces = bk_append_blocks(document, room->text_bytes);
    const uint64_t items = items_now + pieces + room_items(room->changes, room->trees);
    const uint64_t again = room_again(items, group + room->records, room->trees);
    const uint64_t one = bk_tree_nodes_needed_at(room_height(items)) + RECORD_NODES;
    const uint64_t needed = again + one + room_splits_used(search);
    return simple <= nodes->count_free && needed <= nodes->count_free + nodes_sure;
}

// The text, and the trees that enter in it.
static bk_tree_counts room_counts(const room_search *search) {
    const bk_document *document = search->document;
    bk_tree_counts counts = room_text(document);
    if (search->room->is_history) {
        const uint32_t changes = search->room->changes;
        counts_add(&counts, room_records(document, search->record_first, changes));
    }
    return counts;
}

// Free nodes to make all the trees again, if the text has some already.
static uint64_t room_least(const room_search *search, const bk_tree_counts *text, bool is_shared) {
    const bk_document *document = search->document;
    const bk_room *room = search->room;
    BK_ASSERT(room->changes > 0);
    BK_ASSERT(room->text_bytes == 0 || !room->is_history);
    bk_tree_counts counts = *text;
    uint64_t least = 0;
    if (room->is_history) {
        const room_play play = {.first = search->record_first,
            .count = room->changes,
            .is_undo = search->record_first < document->history.undo_count,
            .trees = room->trees};
        least = room_played(document, &play, &counts);
    }
    counts.items += bk_append_blocks(document, room->text_bytes);
    const uint64_t again = room_again(counts.items, room->changes, room->trees);
    if (is_shared) return again > text->nodes ? again - text->nodes : 0;
    if (room->is_history) return least;
    return again > counts.nodes ? again - counts.nodes : 0;
}

// What the last of several commands needs to find free, with what the ones before it take. By then
// the tree may be higher than now.
static uint64_t room_later(const room_search *search, const bk_tree_counts *text, uint32_t one) {
    const bk_room *room = search->room;
    BK_ASSERT(room->more > 0);
    if (room->changes == 1) return one;
    bk_room before = *room;
    before.changes -= 1U;
    if (before.trees > before.changes) before.trees = before.changes;
    const uint64_t pieces = bk_append_blocks(search->document, room->text_bytes);
    BK_ASSERT(before.changes > 0);
    return one + room_grown(text, text->items + pieces, &before);
}

// The nodes that a snapshot reads, and that some changes have to copy: two paths each one.
static uint64_t room_copied(const bk_tree_counts *text, uint32_t changes) {
    BK_ASSERT(changes > 0);
    BK_ASSERT(text->own <= text->nodes);
    const uint64_t paths = 2U * (uint64_t)changes * room_height(text->items);
    const uint32_t shared = text->nodes - text->own;
    return paths < shared ? paths : shared;
}

// The most nodes that one change may have to find free.
static uint32_t room_one(const room_search *search) {
    const bk_tree_nodes *nodes = &search->document->nodes;
    const bk_room *room = search->room;
    uint32_t one = 0;
    for (uint32_t change = 0; change < room->changes; change += 1) {
        const uint32_t needed = bk_tree_nodes_needed(
            nodes, search->document->root, room_entering(search, change));
        if (needed > one) one = needed;
        if (!room->is_history) break; // They are all equal.
    }
    if (room->more > 0) {
        const uint64_t items = (uint64_t)nodes->leaf_items + room_items(room->changes, room->trees);
        const uint32_t pieces = bk_append_blocks(search->document, room->text_bytes);
        const uint32_t last = bk_tree_nodes_needed_at(room_height(items + pieces));
        if (last > one) one = last;
    }
    BK_ASSERT(one > 0);
    return one + RECORD_NODES;
}

// Free nodes that the command may need, if it is as bad as it can be. `is_best` is after forgetting
// all that can be forgotten, and without snapshots.
static uint64_t room_nodes(const room_search *search, bool is_best) {
    const bk_document *document = search->document;
    const bk_tree_nodes *nodes = &document->nodes;
    const bk_room *room = search->room;
    const uint32_t changes = room->changes;
    BK_ASSERT(changes > 0);
    const uint32_t one = room_one(search);
    const uint32_t pieces = bk_append_blocks(document, room->text_bytes);
    const uint64_t simple = ((uint64_t)one * changes) + (pieces / ITEMS_PER_NODE);
    const uint32_t undone_changes = room_group(search, is_best) + room->records;
    const bool is_large = !room->is_history && undone_changes > document->limits.edits_max;
    if (!is_large && (changes == 1 || simple <= nodes->count_free)) return simple;
    // The usual case with thousands of cursors: there are so many that nobody has to count.
    const uint64_t undone = 2U * (uint64_t)one * undone_changes;
    if (simple + undone <= nodes->count_free) return simple;
    if (room_is_plenty(search, simple, room_group(search, is_best))) return simple;

    // Many changes in a small text share most of their nodes. So this is enough to make all of them
    // again. If no snapshot needs the old ones, they can be used too.
    const bk_tree_counts text = room_text(document);
    const bool is_shared = !is_best && bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE;
    bk_tree_counts free = text;
    if (is_shared) free.nodes = text.own;
    uint64_t least = room_least(search, &free, is_shared);
    if (least < one) least = one;
    if (room->more > 0) {
        const uint64_t later = room_later(search, &free, one);
        if (least < later) least = later;
    }
    if (simple < least) least = simple;
    uint64_t undo = room_undo_nodes(search, &text, is_best);
    if (undo > 0 && is_shared && room->more > 0) undo += room_copied(&text, changes);
    return undo > least ? undo : least;
}

// Whether so many nodes more than what the command needs are not there, also after forgetting all
// that can be forgotten and without snapshots.
static bool room_lacks(const room_search *search, uint64_t more) {
    const bk_document *document = search->document;
    const bk_history *history = &document->history;
    const bk_room *room = search->room;
    BK_ASSERT(room->changes > 0);
    uint64_t used = 0;
    if (room->is_history && room->forgets) {
        used = room_counts(search).nodes;
    } else {
        used = room_text(document).nodes;
        const uint32_t first = room->forgets ? history->undo_count - search->kept : 0;
        const uint32_t count = room->forgets ? search->kept : history->redo_end;
        used += room_records(document, first, count).nodes;
    }
    BK_ASSERT(used <= document->nodes.count_total);
    BK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    return room_nodes(search, true) + more > document->nodes.count_total - used;
}

static bool room_has_nodes(room_search *search) {
    const bk_document *document = search->document;
    BK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    if (search->nodes == 0 || search->nodes_cycle != document->recovery.cycles) {
        search->nodes = room_nodes(search, false);
        search->nodes_cycle = document->recovery.cycles;
    }
    BK_ASSERT(search->nodes > 0);
    return document->nodes.count_free >= search->nodes;
}

// The nodes are counted once in each cycle of the recovery, and its steps may split pieces after
// that. So the last word is of a count of now, or the command that comes next would not fit.
static bool room_has_nodes_now(room_search *search) {
    BK_ASSERT(search->room->changes > 0);
    if (!room_has_nodes(search)) return false;
    if (search->steps_all > 0) search->nodes = room_nodes(search, false);
    BK_ASSERT(search->nodes > 0);
    return search->document->nodes.count_free >= search->nodes;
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
        if ((record->flags & BK_RECORD_AUTHOR) != 0) {
            document->authorship.forgotten = record->at + record->inserted_bytes;
        }
        bk_record_drop(document, record);
        bk_history_remove_first(history);
        bk_recovery_follow_removed_first(document);
        answer->forgotten_records += 1;
    }
    BK_ASSERT(history->undo_count < count_before);
}

// Each reserve is a region of the document, and there are few. So it asks for something that grows
// with the document, if it fits.
static uint64_t room_growth(uint64_t limit) {
    const uint64_t half = limit / 2U;
    BK_ASSERT(limit > 0);
    BK_ASSERT(limit <= UINT32_MAX);
    return limit + half > UINT32_MAX / 5U * 4U ? 0 : half;
}

uint32_t bk_room_kept(const bk_document *document) {
    const uint32_t kept = document->is_keeping ? bk_history_undo_group(&document->history) : 0;
    BK_ASSERT(kept <= document->history.undo_count);
    BK_ASSERT(kept <= document->history.count_max);
    return kept;
}

// The records that making room for a command may not forget: all of the step of undo that it goes
// on with. Undo would not give the text back, and more memory is enough. Only a document that
// cannot grow any more forgets it.
static uint32_t room_kept(const bk_document *document, const bk_room *room) {
    const uint32_t kept = bk_room_kept(document);
    BK_ASSERT(document->regions_count <= BK_DOCUMENT_REGIONS_MAX);
    if (room->is_history || !room->continues) return kept;
    if (document->regions_count == BK_DOCUMENT_REGIONS_MAX) return kept;
    if (room_growth(document->limits.text_bytes_max) == 0) return kept;
    const uint32_t group = bk_history_undo_group(&document->history);
    BK_ASSERT(group >= kept);
    return group;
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
    if (!room->forgets) return false;
    if (!room->is_history) {
        if (history->redo_end > history->undo_count) {
            bk_history_forget_redo(history); // The edit forgets it anyway.
            return true;
        }
        if (history->undo_count <= search->kept) return false;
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

// How many of the oldest records of undo have the nodes that are missing, or zero.
static uint32_t room_old_records(room_search *search) {
    const bk_document *document = search->document;
    const bk_history *history = &document->history;
    BK_ASSERT(search->kept <= history->undo_count);
    BK_ASSERT(search->record_first <= history->undo_count);
    const uint32_t old = search->room->is_history ? search->record_first
                                                  : history->undo_count - search->kept;
    const uint32_t count = old < FORGOTTEN_AT_ONCE_MAX ? old : FORGOTTEN_AT_ONCE_MAX;
    if (room_has_nodes(search)) return 0;
    const uint64_t missing = search->nodes - document->nodes.count_free;
    uint64_t nodes = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        nodes += room_records(document, index, 1).nodes;
        if (nodes >= missing) return index + 1U;
    }
    return 0;
}

// What there must be over the count of the nodes before the first step is forgotten. After each one
// the recovery goes on and splits pieces, and with a long step of undo that count is all there is.
// With a snapshot nothing is forgotten here: `room_keep_promise` looks at it when it is released.
static uint64_t room_margin(const room_search *search) {
    const bk_document *document = search->document;
    const bk_room *room = search->room;
    BK_ASSERT(room->changes > 0);
    BK_ASSERT(search->kept <= document->history.undo_count);
    if (room->is_history || !room->forgets) return 0;
    if (search->kept + room->changes <= document->limits.edits_max) return 0;
    if (bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE) return 0;
    return room_splits(document);
}

// Forgets the oldest records if that gives the missing nodes back at once. The recovery would have
// to go over all of the text, maybe many times, and that is a pause that a person sees. With a
// snapshot their nodes stay, and it is of no use.
static bool room_forget_old(room_search *search) {
    const bk_document *document = search->document;
    if (!search->room->forgets) return false;
    if (bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE) return false;
    const uint32_t count = room_old_records(search);
    BK_ASSERT(!search->room->is_history || count <= search->record_first);
    BK_ASSERT(count <= document->history.undo_count);
    BK_ASSERT(count <= FORGOTTEN_AT_ONCE_MAX);
    if (count == 0 || room_lacks(search, room_margin(search))) return false;
    const uint32_t forgotten = search->answer->forgotten_records;
    while (search->answer->forgotten_records - forgotten < count) {
        if (!room_forget_one(search)) break;
    }
    return true;
}

// Things that cost little and change nothing that a person sees. False if there are none left.
static bool room_collect(const room_search *search) {
    bk_document *document = search->document;
    BK_ASSERT(document->history.redo_end <= document->history.count);
    if (bk_dying_step(document)) return true;
    if (document->nodes.pending_first != BK_TREE_NONE) {
        bk_tree_nodes_reclaim(&document->nodes, 64);
        return true;
    }
    return bk_blocks_collect(&document->blocks, bk_snapshots_oldest(document), 64);
}

// Whether the text alone, with nothing to undo but what is kept, leaves room for what is new. If it
// does not, forgetting is of no use.
static bool room_may_have_bytes(const room_search *search) {
    const bk_document *document = search->document;
    const uint64_t added = search->room->text_bytes;
    // The usual case, without going over a step that may have thousands of records.
    if (document->blocks.live_bytes + added <= document->limits.text_bytes_max) return true;
    const bk_reader reader = bk_document_reader(document);
    uint64_t text = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const bk_history *history = &document->history;
    for (uint32_t back = 1; back <= search->kept; back += 1) {
        text += bk_history_at(history, history->undo_count - back)->removed_bytes;
    }
    BK_ASSERT(text <= document->blocks.live_bytes);
    BK_ASSERT(!search->room->is_history || added == 0);
    return text + added <= document->limits.text_bytes_max;
}

// `BK_SNAPSHOT_HOLDS_MEMORY` promised that the command fits without the snapshot, and that is so if
// something is forgotten now. After a recovery, that may split more pieces than it joins, maybe
// not. False if there is nothing to do for it.
static bool room_keep_promise(room_search *search) {
    const bk_document *document = search->document;
    BK_ASSERT(search->room->changes > 0);
    BK_ASSERT(search->steps_all > 0);
    if (document->version != document->version_held) return false;
    if (search->steps_all > 1 && document->recovery.phase != BK_RECOVERY_NONE) return false;
    if (bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE) return false;
    if (!room_has_blocks(search) || room_lacks(search, 0)) return false;
    return room_lacks(search, room_splits(document)) && room_forget_one(search);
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

// While nodes wait to be free, nobody knows how many the text and the last group of undo have
// without counting both, and a command that goes with a long group would count all of it each time.
static void room_free_waiting(bk_document *document, const bk_room *room) {
    BK_ASSERT(room->changes > 0);
    BK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
    if (room->is_history || !room->continues) return;
    if (bk_history_undo_group(&document->history) <= document->limits.edits_max) return;
    for (uint32_t step = 0; step < WAITING_STEPS_MAX; step += 1) {
        if (!bk_dying_step(document)) break;
    }
    bk_tree_nodes_reclaim(&document->nodes, WAITING_STEPS_MAX);
    BK_ASSERT(document->nodes.count_free <= document->nodes.count_total);
}

// The bytes of the blocks that are missing while a snapshot is held. What only a snapshot holds is
// in no count of bytes, and it is not free either. Without one the recovery gives those blocks.
static uint64_t room_held(const room_search *search) {
    const bk_document *document = search->document;
    BK_ASSERT(search->room->changes > 0);
    BK_ASSERT(document->blocks.count_free <= document->blocks.count_total);
    if (bk_snapshots_oldest(document) == BK_SNAPSHOTS_NONE || room_has_blocks(search)) return 0;
    const uint32_t blocks = room_blocks(search) - document->blocks.count_free;
    return (uint64_t)blocks * bk_blocks_room(&document->blocks);
}

static void room_missing(room_search *search) {
    const bk_document *document = search->document;
    const uint64_t live = document->blocks.live_bytes;
    const uint64_t limit = document->limits.text_bytes_max;
    BK_ASSERT(search->answer != NULL);
    uint64_t missing = room_growth(limit);
    if (missing < MISSING_BYTES_MIN) missing = MISSING_BYTES_MIN;
    const uint64_t new_bytes = search->room->text_bytes;
    const uint64_t bytes = room_has_bytes(search) ? new_bytes : live + new_bytes - limit;
    if (bytes > missing) missing = bytes;
    const uint64_t held = room_held(search);
    if (held > missing) missing = held;
    // Undo of many edits in a small text needs few bytes and many nodes.
    if (!room_has_nodes(search)) {
        const uint64_t nodes = search->nodes - document->nodes.count_free;
        const uint64_t node_bytes = nodes * BK_DOCUMENT_NODE_BYTES;
        if (node_bytes > missing) missing = node_bytes;
    }
    BK_ASSERT(missing > 0);
    search->answer->missing_bytes = missing;
}

bk_result bk_room_make(bk_document *document, const bk_room *room, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(room->changes > 0);
    room_free_waiting(document, room);
    bk_room wanted = *room;
    room_search search = {.document = document,
        .room = &wanted,
        .answer = answer,
        .record_first = room->record_first,
        .kept = room_kept(document, room)};
    search_renew(&search);
    bk_result result = room_may_have_bytes(&search) ? BK_OK : BK_LIMIT_REACHED;
    // Every turn gives something back, so it ends. The number only stops a mistake of ours.
    for (uint64_t turn = 0; result == BK_OK; turn += 1) {
        BK_ASSERT(turn < TURNS_MAX);
        const bool has_bytes = room_has_bytes(&search);
        if (has_bytes && room_has_blocks(&search) && room_has_nodes_now(&search)) return BK_OK;
        search.steps_all += 1;
        // From here on text moves. Before that, a command that somebody asked about fits as it did.
        if (room->trees_moved > wanted.trees) wanted.trees = room->trees_moved;
        // Another thread may release one at any moment, and then there is more to look for.
        if (bk_snapshots_collect(document)) {
            search_renew(&search);
            continue;
        }
        if (room_collect(&search)) continue;
        if (has_bytes && room_keep_promise(&search)) continue;
        if (search.steps == STEPS_BEFORE_FORGETTING) {
            search.steps = 0;
            if (room_forget_old(&search)) continue;
        }
        if (has_bytes && room_recover(&search)) {
            search.steps += 1;
            continue;
        }
        // Nothing is forgotten, and nobody waits, if that is not going to be enough.
        if (!search.may_forget && room_lacks(&search, room_margin(&search))) {
            if (room_recover(&search)) continue;
            search.nodes = 0; // The last steps may have made it fit.
            if (has_bytes && room_has_blocks(&search) && room_has_nodes(&search)) return BK_OK;
            // A recovery that is in the middle lacks the nodes that a snapshot has. Without it, it
            // goes on, and the text may need fewer.
            const bool is_stopped = document->recovery.phase != BK_RECOVERY_NONE;
            const bool waits = bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE;
            result = is_stopped && waits ? BK_SNAPSHOT_HOLDS_MEMORY : BK_LIMIT_REACHED;
            break;
        }
        search.may_forget = true;
        const bool waits = bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE;
        if (has_bytes && waits) {
            result = BK_SNAPSHOT_HOLDS_MEMORY;
            break;
        }
        if (!room_forget_one(&search)) {
            result = BK_LIMIT_REACHED;
            break;
        }
        search_renew(&search);
    }
    search.nodes = room_nodes(&search, false);
    room_missing(&search);
    answer->limit = BK_LIMIT_TEXT;
    if (result == BK_SNAPSHOT_HOLDS_MEMORY) document->version_held = document->version;
    return result;
}
