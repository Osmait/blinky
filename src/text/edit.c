#include "text/edit.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/anchors.h"
#include "text/append.h"
#include "text/author.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/history.h"
#include "text/reader.h"
#include "text/recovery.h"
#include "text/room.h"
#include "text/source.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TIDY_BYTES_PER_STEP 1024U

// What an edit took out of the text.
typedef struct edit_removed {
    bk_tree_run run;
    uint32_t tree;
} edit_removed;

// Changes ----------------------------------------------------------------------------------------

// Two changes in a row, as one that covers both.
static bk_change change_join(const bk_change *first, const bk_change *second) {
    bk_change joined = {.start = first->start};
    if (second->start.of[BK_SUM_BYTES] < first->start.of[BK_SUM_BYTES]) {
        joined.start = second->start;
    }
    // The text between both ends is the same at the two sides, so the place moves with it.
    const bk_tree_sums *middle_new = &first->end_new;
    const bk_tree_sums *middle_old = &second->end_old;
    BK_ASSERT(joined.start.of[BK_SUM_BYTES] <= middle_new->of[BK_SUM_BYTES]);
    BK_ASSERT(joined.start.of[BK_SUM_BYTES] <= middle_old->of[BK_SUM_BYTES]);
    joined.end_old = first->end_old;
    joined.end_new = second->end_new;
    if (middle_old->of[BK_SUM_BYTES] > middle_new->of[BK_SUM_BYTES]) {
        const bk_tree_sums rest = bk_tree_sums_subtract(middle_old, middle_new);
        joined.end_old = bk_tree_sums_add(&joined.end_old, &rest);
    } else {
        const bk_tree_sums rest = bk_tree_sums_subtract(middle_new, middle_old);
        joined.end_new = bk_tree_sums_add(&joined.end_new, &rest);
    }
    return joined;
}

// Some changes in a row, at least one, as one.
static bk_change changes_join(const bk_change *changes, uint32_t count) {
    BK_ASSERT(changes != NULL);
    BK_ASSERT(count > 0);
    bk_change joined = changes[0];
    for (uint32_t index = 1; index < count; index += 1) {
        joined = change_join(&joined, &changes[index]);
    }
    return joined;
}

// The ones of the last edit are never joined with the ones before: who follows the text knows the
// others already.
static void change_add(bk_document *document, const bk_change *change) {
    const uint32_t count_max = document->limits.changes_max;
    bk_change *changes = document->changes;
    BK_ASSERT(document->changes_first <= document->changes_count);
    BK_ASSERT(document->changes_count - document->changes_first <= count_max);
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_old.of[BK_SUM_BYTES]);
    if (document->changes_count == count_max + 1U && document->changes_first > 1) {
        const uint32_t first = document->changes_first;
        changes[0] = changes_join(changes, first);
        for (uint32_t index = first; index < document->changes_count; index += 1) {
            changes[index - first + 1U] = changes[index];
        }
        document->changes_count -= first - 1U;
        document->changes_first = 1;
    }
    if (document->changes_count - document->changes_first == count_max) {
        const uint32_t first = document->changes_first;
        const bk_change joined = changes_join(&changes[first], count_max);
        changes[first] = change_join(&joined, change);
        document->changes_count = first + 1U;
        return;
    }
    changes[document->changes_count] = *change;
    document->changes_count += 1;
    BK_ASSERT(document->changes_count <= count_max + 1U);
}

static void change_begin(bk_document *document) {
    BK_ASSERT(document->changes != NULL);
    BK_ASSERT(document->version < UINT64_MAX);
    BK_ASSERT(document->is_gathering || !document->is_gathered);
    if (!document->is_gathered) {
        document->changes_count = 0;
        document->changes_since = document->version;
    }
    BK_ASSERT(document->changes_since <= document->version);
    document->changes_first = document->changes_count;
    document->is_gathered = document->is_gathering;
    document->version += 1;
}

void bk_document_gather(bk_document *document, bool is_gathering) {
    BK_ASSERT(document->changes != NULL);
    BK_ASSERT(document->is_gathering != is_gathering);
    document->is_gathering = is_gathering;
    document->is_gathered = false;
}

// Records ----------------------------------------------------------------------------------------

// What was removed goes away for good, and its nodes are free for the next change.
static void removed_forget(bk_document *document, const edit_removed *removed) {
    bk_tree_nodes *nodes = &document->nodes;
    BK_ASSERT(removed->tree == BK_TREE_NONE || removed->run.count == 0);
    bk_removed_drop(document, &removed->run, removed->tree);
    while (document->dying.root != BK_TREE_NONE) (void)bk_dying_step(document);
    while (nodes->pending_first != BK_TREE_NONE) bk_tree_nodes_reclaim(nodes, 64);
    BK_ASSERT(nodes->count_free <= nodes->count_total);
}

// The only piece that was removed, if it fits in a record.
static bool removed_is_piece(
    const bk_document *document, const edit_removed *removed, bk_tree_item *piece) {
    BK_ASSERT(removed->tree == BK_TREE_NONE || removed->run.count == 0);
    if (removed->tree != BK_TREE_NONE) {
        const bk_tree_node *root = bk_tree_node_at(&document->nodes, removed->tree);
        if (root->level > 0 || root->count > 1) return false;
        *piece = bk_tree_node_item(root, 0);
    } else {
        if (removed->run.count != 1) return false;
        *piece = removed->run.items[0];
    }
    BK_ASSERT(piece->sums.of[BK_SUM_BYTES] > 0);
    return piece->sums.of[BK_SUM_BYTES] <= bk_record_piece_bytes_max(document);
}

// The record keeps what was removed. Its place and its flags do not change.
static void record_keep(bk_document *document, bk_record *record, const edit_removed *removed) {
    bk_tree_nodes *nodes = &document->nodes;
    bk_tree_item piece;
    BK_ASSERT((record->flags & BK_RECORD_NEWLINE) == 0);
    bk_history_tree_clear(&document->history, record);
    if (removed_is_piece(document, removed, &piece)) {
        bk_record_piece_set(record, &piece);
        if (removed->tree != BK_TREE_NONE) bk_tree_node_empty(nodes, removed->tree);
        return;
    }
    record->removed_bytes = 0;
    record->slot = BK_TREE_NONE;
    uint32_t tree = removed->tree;
    for (uint32_t index = 0; index < removed->run.count; index += 1) {
        const bk_tree_sums end = bk_tree_total(nodes, tree);
        const bk_tree_change change = {
            .start = end, .end = end, .item = &removed->run.items[index], .tree = BK_TREE_NONE};
        bk_tree_run nothing;
        (void)bk_tree_replace(nodes, &tree, &change, &nothing);
        BK_ASSERT(nothing.count == 0);
    }
    if (tree == BK_TREE_NONE) return;
    bk_history_tree_set(&document->history, record, tree);
    record->removed_bytes = bk_tree_total(nodes, tree).of[BK_SUM_BYTES];
}

// Which records the edits of a command may make longer: the last one, or with several cursors the
// ones of the command before. Those go from the last place of the text to the first one, as the
// edits.
typedef struct record_joins {
    uint32_t record; // The one of the next edit.
    uint32_t left;   // How many there are after it.
    int64_t shift;   // What those moved its place.
} record_joins;

static int64_t record_growth(const bk_record *record) {
    BK_ASSERT(record != NULL);
    BK_ASSERT((record->flags & BK_RECORD_NEWLINE) == 0);
    return (int64_t)record->inserted_bytes - (int64_t)record->removed_bytes;
}

static record_joins joins_of_last(const bk_history *history) {
    BK_ASSERT(history->undo_count <= history->count);
    BK_ASSERT(history->redo_end >= history->undo_count);
    return (record_joins){.record = history->undo_count == 0 ? 0 : history->undo_count - 1U};
}

// False if the last records are not the ones of a command with so many edits.
static bool joins_of_command(const bk_history *history, uint32_t count, record_joins *joins) {
    BK_ASSERT(count > 0);
    BK_ASSERT(history->undo_count <= history->count);
    if (count == 1 || count > history->undo_count) return false;
    *joins = (record_joins){.record = history->undo_count - count, .left = count - 1U};
    const bk_record *before = bk_history_at(history, joins->record);
    if ((before->flags & (BK_RECORD_TREE | BK_RECORD_NEWLINE)) != 0) return false;
    for (uint32_t index = joins->record + 1U; index < history->undo_count; index += 1) {
        const bk_record *record = bk_history_at(history, index);
        if (record->flags != 0) return false;
        if (record->at + record->removed_bytes > before->at) return false;
        joins->shift += record_growth(record);
        before = record;
    }
    return true;
}

static record_joins joins_open(const bk_history *history, uint32_t count) {
    record_joins joins;
    BK_ASSERT(count > 0);
    const bool is_command = joins_of_command(history, count, &joins);
    BK_ASSERT(!is_command || joins.left == count - 1U);
    return is_command ? joins : joins_of_last(history);
}

static void joins_next(const bk_history *history, record_joins *joins) {
    BK_ASSERT(joins->record < history->undo_count);
    if (joins->left == 0) return;
    joins->record += 1U;
    joins->left -= 1U;
    // It has not changed yet.
    joins->shift -= record_growth(bk_history_at(history, joins->record));
    BK_ASSERT(joins->record < history->undo_count);
}

// Whether some bytes that go out are next to the ones of a record in memory too: just after them,
// as with Delete, or just before them, as with Backspace.
static bool slots_meet(const bk_tree_item *rest, uint32_t slot, uint32_t size, bool is_after) {
    BK_ASSERT(size > 0);
    BK_ASSERT(rest->sums.of[BK_SUM_BYTES] > 0);
    if (is_after) return rest->slot + rest->sums.of[BK_SUM_BYTES] == slot;
    return slot + size == rest->slot;
}

// Somebody who types, or who deletes one letter after the other, makes one record longer.
static bool record_continue(bk_document *document, record_joins *joins, const bk_change *change,
    const edit_removed *removed) {
    const bk_history *history = &document->history;
    BK_ASSERT(history->redo_end == history->undo_count);
    if (history->undo_count == 0) return false;
    bk_record *last = bk_history_at(history, joins->record);
    if ((last->flags & (BK_RECORD_TREE | BK_RECORD_NEWLINE)) != 0) return false;

    // As they were just after that record.
    const int64_t start = (int64_t)change->start.of[BK_SUM_BYTES] - joins->shift;
    const int64_t end_old = (int64_t)change->end_old.of[BK_SUM_BYTES] - joins->shift;
    const uint32_t inserted = change->end_new.of[BK_SUM_BYTES] - change->start.of[BK_SUM_BYTES];
    BK_ASSERT(inserted > 0 || end_old > start);
    if (end_old == start) {
        if (start != (int64_t)last->at + last->inserted_bytes) return false;
        last->inserted_bytes += inserted;
        joins_next(history, joins);
        return true;
    }
    if (inserted > 0 || last->inserted_bytes > 0 || last->removed_bytes == 0) return false;
    bk_tree_item piece;
    if (end_old != last->at && start != last->at) return false;
    if (!removed_is_piece(document, removed, &piece)) return false;
    if (joins->left > 0) {
        const bk_record *next = bk_history_at(history, joins->record + 1U);
        if (start < (int64_t)next->at + next->removed_bytes) return false;
    }
    const bk_tree_item rest = bk_record_piece(last);
    if (!slots_meet(&rest, piece.slot, piece.sums.of[BK_SUM_BYTES], start == last->at)) {
        return false;
    }
    if (start == last->at) piece.slot = rest.slot;
    piece.sums = bk_tree_sums_add(&piece.sums, &rest.sums);
    if (piece.sums.of[BK_SUM_BYTES] > bk_record_piece_bytes_max(document)) return false;
    last->at = (uint32_t)start;
    bk_record_piece_set(last, &piece);
    if (removed->tree != BK_TREE_NONE) bk_tree_node_empty(&document->nodes, removed->tree);
    joins_next(history, joins);
    return true;
}

// Edits ------------------------------------------------------------------------------------------

static bool edit_is_empty(const blk_edit *edit) {
    BK_ASSERT(edit->start <= edit->end);
    BK_ASSERT(edit->text != NULL || edit->text_bytes == 0);
    return edit->start == edit->end && edit->text_bytes == 0;
}

// Whether a place of the text before the command is the end of a line. The edits are done from the
// last one to the first one, so only what is after the last one done may be different by then.
typedef struct edit_line_end {
    uint64_t byte; // Where the last one done started, or UINT64_MAX.
    bool is_line_end;
} edit_line_end;

static bool line_ends_at(const bk_document *document, const edit_line_end *done, uint64_t byte) {
    BK_ASSERT(byte <= done->byte);
    BK_ASSERT(byte <= UINT32_MAX);
    if (byte == done->byte) return done->is_line_end;
    const bk_reader reader = bk_document_reader(document);
    const bk_chunk chunk = bk_reader_chunk_after(&reader, (bk_byte){(uint32_t)byte});
    return chunk.size_bytes == 0 || chunk.text[0] == '\n';
}

// What an edit writes. A `\r` before the end of a line is half of its `\r\n`, as servers of the LSP
// send it, and not one more line. Monaco does it with every edit, also of who types, and at the end
// of the text, where there is no other half: the sessions `lines breaks` of `cursor.jsonl`.
static uint64_t edit_text_bytes(
    const bk_document *document, const blk_edit *edit, const edit_line_end *done) {
    BK_ASSERT(edit->text != NULL || edit->text_bytes == 0);
    if (!document->newline_is_pair || edit->text_bytes == 0) return edit->text_bytes;
    if (edit->text[edit->text_bytes - 1U] != '\r') return edit->text_bytes;
    BK_ASSERT(edit->start <= edit->end);
    return edit->text_bytes - (line_ends_at(document, done, edit->end) ? 1U : 0U);
}

void bk_edits_clean(const bk_document *document, blk_edit *edits, uint32_t count) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(edits != NULL || count == 0);
    const edit_line_end nothing_done = {.byte = UINT64_MAX};
    for (uint32_t index = 0; index < count; index += 1) {
        edits[index].text_bytes = edit_text_bytes(document, &edits[index], &nothing_done);
    }
}

bool bk_document_has_text(const bk_document *document, const uint8_t *text, uint64_t text_bytes) {
    BK_ASSERT(document->regions_count > 0);
    BK_ASSERT(document->regions_count <= BK_DOCUMENT_REGIONS_MAX);
    for (uint32_t index = 0; index < document->regions_count; index += 1) {
        const bk_region *region = &document->regions[index];
        if (bk_memory_has(region->memory, region->size_bytes, text, text_bytes)) return true;
    }
    return false;
}

// Looks at everything that comes from outside. Answers how many edits change something, and what
// they need.
static bk_result batch_check(
    const bk_document *document, const bk_edit_batch *batch, bk_room *room) {
    BK_ASSERT(batch->edits != NULL || batch->count == 0);
    const bk_reader reader = bk_document_reader(document);
    const edit_line_end nothing_done = {.byte = UINT64_MAX};
    bk_reader_near near = {.start = 0};
    uint64_t end_before = 0;
    uint64_t bytes = 0;
    for (uint32_t index = 0; index < batch->count; index += 1) {
        const blk_edit *edit = &batch->edits[index];
        if (edit->text == NULL && edit->text_bytes > 0) return BK_INVALID;
        if (bk_document_has_text(document, edit->text, edit->text_bytes)) return BK_INVALID;
        if (edit->start < end_before || edit->end < edit->start) return BK_INVALID;
        if (!bk_reader_is_place_near(&reader, edit->start, &near)) return BK_INVALID;
        if (!bk_reader_is_place_near(&reader, edit->end, &near)) return BK_INVALID;
        if (edit->text_bytes > UINT32_MAX) return BK_LIMIT_REACHED;
        blk_edit clean = *edit;
        if (!batch->is_clean) clean.text_bytes = edit_text_bytes(document, edit, &nothing_done);
        const bk_source source = bk_source_open(clean.text, clean.text_bytes);
        if (!source.is_valid) return BK_INVALID;
        end_before = edit->end;
        bytes += bk_source_count(&source);
        room->deleted_bytes += edit->end - edit->start;
        room->changes += edit_is_empty(&clean) ? 0U : 1U;
    }
    BK_ASSERT(room->changes <= batch->count);
    if (bytes > UINT32_MAX / 2U) return BK_LIMIT_REACHED;
    room->text_bytes = (uint32_t)bytes;
    return BK_OK;
}

// `known` is a place of the text of now: where the last edit starts, as that did not move.
static bk_change edit_apply(
    bk_document *document, const blk_edit *edit, const bk_tree_sums *known, edit_removed *removed) {
    BK_ASSERT(edit->end <= UINT32_MAX);
    const bk_reader reader = bk_document_reader(document);
    bk_change change = {
        .start = bk_reader_place_from(&reader, (bk_byte){(uint32_t)edit->start}, known)};
    change.end_old = bk_reader_place_from(&reader, (bk_byte){(uint32_t)edit->end}, &change.start);

    bk_source source = bk_source_open(edit->text, edit->text_bytes);
    BK_ASSERT(source.is_valid);
    const uint32_t added = bk_append(document, &source);
    const bk_tree_sums added_sums = bk_tree_total(&document->nodes, added);
    change.end_new = bk_tree_sums_add(&change.start, &added_sums);

    bk_tree_change tree_change = {
        .start = change.start, .end = change.end_old, .item = NULL, .tree = added};
    bk_tree_item piece;
    const bk_tree_node *root = added == BK_TREE_NONE ? NULL
                                                     : bk_tree_node_at(&document->nodes, added);
    const bool is_piece = root != NULL && root->level == 0 && root->count == 1;
    if (is_piece) {
        // One piece enters without cutting the tree, which is much faster.
        piece = bk_tree_node_item(root, 0);
        tree_change.item = &piece;
        tree_change.tree = BK_TREE_NONE;
        bk_tree_node_empty(&document->nodes, added);
    }
    const bool moves_all = (edit->flags & BLK_EDIT_MOVES_ANCHORS) != 0;
    bk_followers_leave(document, &change, moves_all);
    bk_anchors_leave(document, &change, moves_all);
    removed->tree = bk_tree_replace(&document->nodes, &document->root, &tree_change, &removed->run);
    bk_anchors_follow(document, &change);
    bk_followers_follow(document, &change);
    bk_recovery_follow(document, &change);
    change_add(document, &change);
    return change;
}

static void edit_record(bk_document *document, record_joins *joins, const bk_change *change,
    const edit_removed *removed, bk_record opened) {
    const uint32_t flags = opened.flags;
    BK_ASSERT((flags & BK_RECORD_TREE) == 0);
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint64_t content_before = document->content;
    document->content = bk_document_content_next(document);
    if (flags == 0 && record_continue(document, joins, change, removed)) return;

    bk_record *place = NULL;
    bk_history *history = &document->history;
    if (history->count > history->undo_count) {
        // A record of redo that was forgotten is still there.
        bk_record_drop(document, bk_history_at(history, history->undo_count));
    }
    place = bk_history_add(history);
    *place = (bk_record){
        .at = start,
        .inserted_bytes = change->end_new.of[BK_SUM_BYTES] - start,
        .slot = BK_TREE_NONE,
        .flags = (uint8_t)flags,
        .tag = opened.tag,
    };
    bk_record_content_set(place, content_before);
    *joins = joins_of_last(history);
    if (history->undo_count == 1) place->flags |= BK_RECORD_OPENS;
    record_keep(document, place, removed);
    bk_recovery_follow_added(document, history->undo_count - 1U);
    BK_ASSERT(
        place->removed_bytes == change->end_old.of[BK_SUM_BYTES] - change->start.of[BK_SUM_BYTES]);
}

// Whether a record that somebody deleted before gets longer with an edit that only deletes, as
// `record_continue` does it. `next` is the record of the next edit, or NULL.
static bool removal_continues(const bk_document *document, const blk_edit *edit,
    const bk_record *last, const bk_record *next, int64_t shift) {
    const int64_t start = (int64_t)edit->start - shift;
    const uint64_t size = edit->end - edit->start;
    BK_ASSERT(size > 0);
    BK_ASSERT((last->flags & (BK_RECORD_TREE | BK_RECORD_NEWLINE)) == 0);
    if (edit->text_bytes > 0 || last->inserted_bytes > 0 || last->removed_bytes == 0) return false;
    const bool is_after = start == last->at;
    if (!is_after && (int64_t)edit->end - shift != last->at) return false;
    if (next != NULL && start < (int64_t)next->at + next->removed_bytes) return false;
    if (size + last->removed_bytes > bk_record_piece_bytes_max(document)) return false;
    const bk_reader reader = bk_document_reader(document);
    bk_reader_near near = {.leaf = NULL};
    const bk_byte place = {(uint32_t)edit->start};
    if (bk_reader_chunk_near(&reader, place, &near).size_bytes < size) return false;
    const uint32_t slot = near.leaf->slots[near.at] + (place.at - near.start);
    const bk_tree_item rest = bk_record_piece(last);
    return slots_meet(&rest, slot, (uint32_t)size, is_after);
}

// How many new records the command needs: none if each edit goes on from one of the command before.
static uint32_t batch_records(
    const bk_document *document, const bk_edit_batch *batch, uint32_t count) {
    const bk_history *history = &document->history;
    BK_ASSERT(count > 0);
    if (!batch->continues || count == 1) return count;
    record_joins joins = joins_open(history, count);
    if (joins.left == 0) return count;
    BK_ASSERT(joins.record + joins.left < history->undo_count);
    for (uint32_t step = batch->count; step > 0; step -= 1) {
        const blk_edit *edit = &batch->edits[step - 1U];
        if (edit_is_empty(edit)) continue;
        const bk_record *record = bk_history_at(history, joins.record);
        const bk_record *next = joins.left == 0 ? NULL : bk_history_at(history, joins.record + 1U);
        const int64_t end = (int64_t)record->at + record->inserted_bytes + joins.shift;
        if (edit->start != edit->end) {
            if (!removal_continues(document, edit, record, next, joins.shift)) return count;
        } else if ((int64_t)edit->start != end) {
            return count;
        }
        if (edit->text_bytes == 1 && edit->text[0] == '\r') return count; // It may write nothing.
        joins_next(history, &joins);
    }
    return 0;
}

// Whether some bytes are of one piece, which a record keeps without a tree.
static bool bytes_are_piece(
    const bk_document *document, uint32_t start, uint32_t size, bk_reader_near *near) {
    BK_ASSERT(size > 0);
    if (size > bk_record_piece_bytes_max(document)) return false;
    const bk_reader reader = bk_document_reader(document);
    const uint32_t left = bk_reader_chunk_near(&reader, (bk_byte){start}, near).size_bytes;
    BK_ASSERT(left > 0);
    return left >= size;
}

// How many changes take out more than one piece, and how many could if every piece is split.
typedef struct trees_count {
    uint32_t now;
    uint32_t most;
} trees_count;

static void trees_add(trees_count *trees, bool is_piece) {
    BK_ASSERT(trees->now <= trees->most);
    trees->now += is_piece ? 0U : 1U;
    trees->most += 1;
    BK_ASSERT(trees->most > 0);
}

// The trees after making room. That moves text, and it splits a piece at the end of a block. More
// memory does not change the answer, or the room that somebody asked for would not be enough.
static uint32_t trees_moved(const bk_document *document, trees_count trees) {
    const uint32_t splits = document->blocks.count_total - document->blocks.count_free + 1U;
    BK_ASSERT(trees.now <= trees.most);
    BK_ASSERT(splits > 0);
    return trees.most - trees.now < splits ? trees.most : trees.now + splits;
}

// Other edits of the batch do not cut the bytes that one takes out.
static trees_count edits_trees(const bk_document *document, const blk_edit *edits, uint32_t count) {
    BK_ASSERT(edits != NULL || count == 0);
    bk_reader_near near = {.leaf = NULL};
    trees_count trees = {.now = 0};
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_edit *edit = &edits[index];
        const uint32_t size = (uint32_t)(edit->end - edit->start);
        if (size <= 1U) continue;
        trees_add(&trees, bytes_are_piece(document, (uint32_t)edit->start, size, &near));
    }
    BK_ASSERT(trees.most <= count);
    return trees;
}

// How many of the last records a command may not forget. One that goes on with a step of undo would
// take away the start of its own step, and undo would leave a text that nobody wrote.
static uint32_t records_kept(const bk_document *document, bool continues, bool forgets) {
    const bk_history *history = &document->history;
    BK_ASSERT(history->undo_count <= history->count_max);
    if (continues && !forgets) return bk_history_undo_group(history);
    const uint32_t kept = bk_room_kept(document);
    BK_ASSERT(kept <= history->undo_count);
    return kept;
}

// With an author, what goes out of the text is not kept here, so nothing is forgotten to have room.
// `room` has all that the command writes, and what comes after it.
static bk_result author_room(bk_document *document, const bk_edit_batch *batch, const bk_room *room,
    const bk_room *more, bk_answer *answer) {
    BK_ASSERT(room->changes > 0);
    BK_ASSERT(more->changes <= room->changes);
    if (!batch->of_others) {
        const bk_result result = bk_author_fits(document, batch->edits, batch->count, more->changes,
            more->text_bytes, more->deleted_bytes);
        if (result != BK_OK) {
            answer->limit = BK_LIMIT_AUTHOR;
            return result;
        }
        const bool is_empty = room->changes == more->changes;
        uint32_t records = is_empty ? 0U : bk_author_records(document, batch->continues);
        // The ones that come next forget nothing either.
        if (!batch->forgets) records += more->changes;
        const uint32_t kept = records_kept(document, batch->continues, batch->forgets);
        if (records > document->history.count_max - kept) {
            answer->limit = BK_LIMIT_UNDO_STEPS;
            return BK_LIMIT_REACHED;
        }
    }
    const bk_room needed = {
        .text_bytes = room->text_bytes, .changes = room->changes, .more = room->more};
    return bk_room_make(document, &needed, answer);
}

// Makes room for the command, and for what `room` already has. `count` is how many of its edits
// change something, and without any there is nothing to do.
static bk_result batch_room(bk_document *document, const bk_edit_batch *batch, bk_room *room,
    uint32_t *count, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    *count = 0;
    if (document->is_locked) return BK_BUSY;
    if (batch->of_others && !bk_author_is_on(document)) return BK_INVALID;
    const bk_room more = *room;
    *room = (bk_room){.more = more.more, .continues = batch->continues, .forgets = batch->forgets};
    const bk_result checked = batch_check(document, batch, room);
    if (checked != BK_OK) return checked;
    *count = room->changes;
    if (room->changes + more.changes == 0) return BK_OK;
    // It is not done again for an edit that somebody asked about: what it moves takes room.
    if (document->edits_ready == 0) {
        const uint32_t steps = *count > 0 ? *count : 1U;
        bk_room_tidy(document, steps + (room->text_bytes / TIDY_BYTES_PER_STEP));
    } else {
        document->edits_ready -= 1;
    }
    room->changes += more.changes;
    room->text_bytes += more.text_bytes;
    if (bk_author_is_on(document)) return author_room(document, batch, room, &more, answer);
    // Making room moves what was deleted, and then a record may not go on where it did.
    const uint32_t kept = records_kept(document, batch->continues, batch->forgets);
    // The ones that come next forget nothing either.
    const uint32_t records_next = batch->forgets ? 0U : more.changes;
    uint32_t records = 0;
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        records = *count == 0 ? 0U : batch_records(document, batch, *count);
        const trees_count trees = edits_trees(document, batch->edits, batch->count);
        const bool has_trees = trees.now + more.trees <= room->trees_moved;
        if (turn > 0 && records + more.changes <= room->records && has_trees) break;
        // More memory does not help, and the answer has no missing bytes.
        if (records + records_next > document->history.count_max - kept) {
            answer->limit = BK_LIMIT_UNDO_STEPS;
            return BK_LIMIT_REACHED;
        }
        room->records = records + more.changes;
        room->trees = (turn > 0 ? trees.most : trees.now) + more.trees;
        room->trees_moved = trees_moved(document, trees) + more.trees;
        const bk_result result = bk_room_make(document, room, answer);
        if (result != BK_OK) return result;
    }
    return BK_OK;
}

bk_result bk_document_edit_room(bk_document *document, const bk_edit_batch *batch,
    uint32_t more_edits, uint32_t more_bytes, bk_answer *answer) {
    BK_ASSERT(more_edits <= UINT16_MAX);
    BK_ASSERT(more_bytes <= UINT32_MAX / 4U);
    bk_room room = {
        .changes = more_edits, .trees = more_edits, .more = more_edits, .text_bytes = more_bytes};
    uint32_t count = 0;
    document->edits_ready = 0;
    const bk_result result = batch_room(document, batch, &room, &count, answer);
    if (result == BK_OK) answer->is_almost_full = bk_room_is_almost_full(document);
    if (result == BK_OK) document->edits_ready = (count > 0 ? 1U : 0U) + more_edits;
    return result;
}

void bk_document_edits_count(
    const bk_document *document, const blk_edit *edits, uint32_t count, bk_room *all) {
    BK_ASSERT(!all->is_history);
    BK_ASSERT(all->changes <= UINT32_MAX - count);
    const trees_count trees = edits_trees(document, edits, count);
    for (uint32_t index = 0; index < count; index += 1) {
        all->deleted_bytes += edits[index].end - edits[index].start;
    }
    all->changes += count;
    all->records += count;
    all->trees += trees.now;
    all->trees_moved += trees.most;
}

bk_result bk_document_edits_room(bk_document *document, const bk_room *all, bk_answer *answer) {
    BK_ASSERT(all->changes > 0);
    BK_ASSERT(all->records <= all->changes);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    // More memory does not help, and the answer has no missing bytes.
    if (all->records > document->history.count_max - bk_room_kept(document)) {
        BK_SEEN(UNDO_FULL);
        answer->limit = BK_LIMIT_UNDO_STEPS;
        return BK_LIMIT_REACHED;
    }
    document->edits_ready = 0;
    bk_room room = *all;
    room.trees_moved = trees_moved(
        document, (trees_count){.now = all->trees, .most = all->trees_moved});
    if (bk_author_is_on(document)) {
        const bk_result fits = bk_author_fits(
            document, NULL, 0, all->changes, all->text_bytes, all->deleted_bytes);
        if (fits != BK_OK) {
            BK_SEEN(AUTHOR_FULL);
            answer->limit = BK_LIMIT_AUTHOR;
            return fits;
        }
        room = (bk_room){.text_bytes = all->text_bytes, .changes = all->changes, .more = all->more};
    }
    const bk_result result = bk_room_make(document, &room, answer);
    if (result == BK_OK) document->edits_ready = all->more + 1U;
    return result;
}

// The same as below with an author, who keeps what goes out. Nothing can fail.
static void author_edit(bk_document *document, const bk_edit_batch *batch, bk_answer *answer) {
    BK_ASSERT(bk_author_is_on(document));
    BK_ASSERT(batch->count > 0);
    if (!batch->of_others) {
        bk_history_forget_redo(&document->history);
        bk_room_make_records(document, bk_author_records(document, batch->continues), answer);
    }
    change_begin(document);
    document->authorship.is_of_others = batch->of_others && !document->authorship.is_undoing;
    bk_record opened = {.tag = batch->tag};
    if (!batch->continues) opened.flags = BK_RECORD_OPENS;
    edit_line_end done = {.byte = UINT64_MAX};
    bk_tree_sums known = {.of = {0}};
    for (uint32_t step = batch->count; step > 0; step -= 1) {
        blk_edit edit = batch->edits[step - 1U];
        if (!batch->is_clean) edit.text_bytes = edit_text_bytes(document, &edit, &done);
        if (edit_is_empty(&edit)) continue;
        if (step > 1 && document->newline_is_pair) {
            done.is_line_end = line_ends_at(document, &done, edit.start);
            done.byte = edit.start;
        }
        if (!batch->of_others) {
            const bk_source source = bk_source_open(edit.text, edit.text_bytes);
            bk_author_change(document, &edit, bk_source_count(&source), opened);
            opened.flags = 0;
        }
        edit_removed removed;
        known = edit_apply(document, &edit, &known, &removed).start;
        removed_forget(document, &removed);
    }
    bk_followers_finish(document);
    document->authorship.is_of_others = false;
    if (batch->of_others) bk_author_others(document);
    if (!batch->of_others) document->is_group_open = true;
}

bk_result bk_document_edit(bk_document *document, const bk_edit_batch *batch, bk_answer *answer) {
    bk_room room = {.changes = 0};
    uint32_t count = 0;
    const bk_result result = batch_room(document, batch, &room, &count, answer);
    BK_ASSERT(count <= batch->count);
    if (result == BK_OK && count == 0 && batch->of_others) bk_author_others_unseen(document);
    if (result != BK_OK || count == 0) return result;
    BK_ASSERT(room.changes == count);

    // From here on nothing can fail.
    if (bk_author_is_on(document)) {
        author_edit(document, batch, answer);
        answer->is_almost_full = bk_room_is_almost_full(document);
        return BK_OK;
    }
    bk_history_forget_redo(&document->history);
    bk_room_make_records(document, batch_records(document, batch, count), answer);
    change_begin(document);
    record_joins joins = joins_open(&document->history, batch->continues ? count : 1U);
    bk_record opened = {.tag = batch->tag};
    if (!batch->continues) opened.flags = BK_RECORD_OPENS;
    edit_line_end done = {.byte = UINT64_MAX};
    bk_tree_sums known = {.of = {0}};
    for (uint32_t step = batch->count; step > 0; step -= 1) {
        blk_edit edit = batch->edits[step - 1U];
        if (!batch->is_clean) edit.text_bytes = edit_text_bytes(document, &edit, &done);
        if (edit_is_empty(&edit)) continue;
        if (step > 1 && document->newline_is_pair) {
            done.is_line_end = line_ends_at(document, &done, edit.start);
            done.byte = edit.start;
        }
        edit_removed removed;
        const bk_change change = edit_apply(document, &edit, &known, &removed);
        known = change.start;
        edit_record(document, &joins, &change, &removed, opened);
        opened.flags = 0;
    }
    bk_followers_finish(document);
    document->is_group_open = true;
    answer->is_almost_full = bk_room_is_almost_full(document);
    return BK_OK;
}

void bk_document_keep(bk_document *document, bool is_keeping) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->is_keeping != is_keeping);
    document->is_keeping = is_keeping;
}

void bk_document_redo_forget(bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(!document->is_locked);
    bk_history_forget_redo(&document->history);
}

bool bk_document_group_is_open(const bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->history.undo_count <= document->history.redo_end);
    return document->is_group_open;
}

void bk_document_group_close(bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->history.undo_count <= document->history.redo_end);
    document->is_group_open = false;
}

void bk_document_group_open(bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->history.undo_count <= document->history.redo_end);
    if (document->history.undo_count > 0) document->is_group_open = true;
}

bool bk_document_group_content(const bk_document *document, uint64_t *content) {
    BK_ASSERT(content != NULL);
    const bk_history *history = &document->history;
    const uint32_t count = bk_history_undo_group(history);
    BK_ASSERT(count <= history->undo_count);
    if (count == 0) return false;
    *content = bk_record_content(bk_history_at(history, history->undo_count - count));
    return true;
}

// The last record of undo over the content of a number, or NULL. The numbers go down from the last
// one, so it ends where they are less.
static bk_record *record_over(const bk_document *document, uint64_t content) {
    const bk_history *history = &document->history;
    BK_ASSERT(content <= document->content_count);
    BK_ASSERT(history->undo_count <= history->count);
    for (uint32_t index = history->undo_count; index > 0; index -= 1) {
        bk_record *record = bk_history_at(history, index - 1U);
        if (bk_record_content(record) == content) return record;
        if (bk_record_content(record) < content) return NULL;
    }
    return NULL;
}

// The same with the oldest ones too, which are in the order of their numbers. The ones of an author
// are in the order of its counts, also when redo gave another number to one, and between them there
// may be line endings, which have no count.
static const bk_record *record_find(const bk_history *history, uint64_t wanted, bool is_of_author) {
    uint32_t first = 0;
    uint32_t end = history->undo_count;
    BK_ASSERT(end <= history->count);
    while (first < end) {
        const uint32_t middle = first + ((end - first) / 2U);
        uint32_t at = middle;
        const bk_record *record = bk_history_at(history, at);
        while (is_of_author && at > first && (record->flags & BK_RECORD_AUTHOR) == 0) {
            at -= 1;
            record = bk_history_at(history, at);
        }
        const bool has_count = (record->flags & BK_RECORD_AUTHOR) != 0;
        const uint64_t number = is_of_author ? record->at : bk_record_content(record);
        if ((has_count || !is_of_author) && number == wanted) return record;
        if ((!has_count && is_of_author) || number < wanted) {
            first = middle + 1U;
        } else {
            end = at;
        }
    }
    BK_ASSERT(first == end);
    return NULL;
}

bk_step bk_document_step(bk_document *document, uint64_t content, uint8_t mark) {
    bk_step step = {.content = content, .mark = mark};
    BK_ASSERT(mark != 0);
    BK_ASSERT(content <= document->content);
    if (content == document->content) return step;
    bk_record *record = record_over(document, content);
    if (record == NULL || (record->flags & BK_RECORD_NEWLINE) != 0) return step;
    record->flags |= mark;
    step.has_record = true;
    step.is_of_author = (record->flags & BK_RECORD_AUTHOR) != 0;
    if (step.is_of_author) step.count = record->at;
    return step;
}

bool bk_document_is_taken_back(const bk_document *document, const bk_step *step) {
    const bk_history *history = &document->history;
    const bk_authorship *authorship = &document->authorship;
    BK_ASSERT(step->mark != 0);
    BK_ASSERT(step->content <= document->content_count);
    if (document->content == step->content) return true;
    // Nobody can take back what is of before the author came or left.
    if (!step->has_record || step->content < authorship->content_first) return false;
    if (step->is_of_author) {
        // Its counts only go up, and undo leaves them in their records.
        if (step->count < authorship->forgotten) return false;
        return record_find(history, step->count, true) == NULL;
    }
    if (bk_author_is_on(document)) return true; // It was already, when the author came.
    const bk_record *record = record_find(history, step->content, false);
    if (record != NULL) return (record->flags & step->mark) == 0;
    // The oldest ones may have been forgotten, and then nothing goes back to before them.
    if (document->content < step->content) return true;
    return history->undo_count > 0 && bk_record_content(bk_history_at(history, 0)) < step->content;
}

bool bk_document_is_last_step(const bk_document *document, const bk_step *step) {
    const bk_history *history = &document->history;
    BK_ASSERT(step->mark != 0);
    BK_ASSERT(step->content <= document->content_count);
    uint64_t first = 0; // Of the last step, which may have several records.
    if (!step->has_record || !bk_document_group_content(document, &first)) return false;
    const bk_record *record = step->is_of_author ? record_find(history, step->count, true)
                                                 : record_find(history, step->content, false);
    return record != NULL && bk_record_content(record) >= first;
}

bk_result bk_document_newline_set(
    bk_document *document, bool is_pair, bool continues, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    if (document->newline_is_pair == is_pair) return BK_OK;
    bk_history *history = &document->history;
    if (records_kept(document, continues, false) == history->count_max) {
        answer->limit = BK_LIMIT_UNDO_STEPS;
        return BK_LIMIT_REACHED;
    }
    bk_room_tidy(document, 1);
    bk_history_forget_redo(history);
    bk_room_make_records(document, 1, answer);
    change_begin(document);
    if (history->count > history->undo_count) {
        bk_record_drop(document, bk_history_at(history, history->undo_count));
    }
    bk_record *record = bk_history_add(history);
    const bool opens = !continues || history->undo_count == 1;
    *record = (bk_record){
        .slot = document->newline_is_pair ? 1U : 0U,
        .flags = opens ? BK_RECORD_NEWLINE | BK_RECORD_OPENS : BK_RECORD_NEWLINE,
    };
    bk_record_content_set(record, document->content);
    bk_recovery_follow_added(document, history->undo_count - 1U);
    document->content = bk_document_content_next(document);
    document->newline_is_pair = is_pair;
    document->is_group_open = true;
    return BK_OK;
}

bk_result bk_document_newline_of_others(bk_document *document, bool is_pair) {
    BK_ASSERT(document != NULL);
    if (document->is_locked) return BK_BUSY;
    if (!bk_author_is_on(document)) return BK_INVALID;
    if (document->newline_is_pair == is_pair) return BK_OK;
    change_begin(document);
    document->newline_is_pair = is_pair;
    bk_author_others(document);
    BK_ASSERT(document->changes_count == document->changes_first); // The text is the same.
    return BK_OK;
}

// Undo and redo ----------------------------------------------------------------------------------

// What the record has changes its place with what is in the text. If it does not keep that, the
// record is of no use any more. `known` is where the last one starts, as in `edit_apply`.
static void record_swap(bk_document *document, uint32_t index, bool keeps, bk_tree_sums *known) {
    bk_record *record = bk_history_at(&document->history, index);
    const uint64_t content = document->content;
    document->content = bk_record_content(record);
    bk_record_content_set(record, content);
    if ((record->flags & BK_RECORD_NEWLINE) != 0) {
        BK_ASSERT(record->slot <= 1);
        const bool is_pair = document->newline_is_pair;
        document->newline_is_pair = record->slot == 1;
        record->slot = is_pair ? 1U : 0U;
        return;
    }
    if ((record->flags & BK_RECORD_AUTHOR) != 0) return; // Somebody else did it already.
    const bk_reader reader = bk_document_reader(document);
    bk_change change = {.start = bk_reader_place_from(&reader, (bk_byte){record->at}, known)};
    const bk_byte end = {record->at + record->inserted_bytes};
    change.end_old = bk_reader_place_from(&reader, end, &change.start);
    *known = change.start;
    bk_tree_change tree_change = {
        .start = change.start, .end = change.end_old, .item = NULL, .tree = BK_TREE_NONE};
    bk_tree_item piece;
    bk_tree_sums entering = {.of = {0}};
    if ((record->flags & BK_RECORD_TREE) != 0) {
        tree_change.tree = record->slot;
        entering = bk_tree_total(&document->nodes, record->slot);
    } else if (record->removed_bytes > 0) {
        piece = bk_record_piece(record);
        tree_change.item = &piece;
        entering = piece.sums;
    }
    BK_ASSERT(entering.of[BK_SUM_BYTES] == record->removed_bytes);
    change.end_new = bk_tree_sums_add(&change.start, &entering);
    edit_removed removed;
    bk_followers_leave(document, &change, false);
    bk_anchors_leave(document, &change, false);
    removed.tree = bk_tree_replace(&document->nodes, &document->root, &tree_change, &removed.run);
    record->inserted_bytes = record->removed_bytes;
    if (keeps) {
        record_keep(document, record, &removed);
    } else {
        removed_forget(document, &removed);
        bk_history_tree_clear(&document->history, record);
        record->removed_bytes = 0;
        record->slot = BK_TREE_NONE;
    }
    bk_anchors_follow(document, &change);
    bk_followers_follow(document, &change);
    bk_recovery_follow_record(document, index, &change);
    change_add(document, &change);
}

// What undo and redo may give up to have room.
typedef struct records_may {
    bool keep;   // What they take out, to go the other way.
    bool forget; // The oldest undo.
} records_may;

// Records of undo or redo, played one after the other without changing the text, to know where each
// one is in the text of now. What was played goes in runs, and each run is at the left of the one
// before it: so are the lines that a command changes one by one, with some edits in each line. In a
// run, each record is at the right of the one before it.
typedef struct records_walk {
    int64_t end;   // Of the run, after it was played.
    int64_t limit; // Where what was played before the run starts.
    int64_t start; // Of the run.
    int64_t shift; // From a place between `end` and `limit` to where it is now.
} records_walk;

// Where what a record takes out starts in the text of now, or `UINT32_MAX` if nobody knows.
static uint32_t records_walk_next(records_walk *walk, const bk_record *record) {
    const int64_t at = record->at;
    const int64_t end_out = at + record->inserted_bytes;
    const int64_t end_in = at + record->removed_bytes;
    BK_ASSERT(walk->start <= walk->end);
    BK_ASSERT(walk->end <= walk->limit);
    int64_t now = at;
    if (at >= walk->end && end_out <= walk->limit) {
        now += walk->shift;
    } else if (end_out <= walk->start) {
        *walk = (records_walk){.limit = walk->start, .start = at};
    } else {
        return UINT32_MAX;
    }
    walk->end = end_in;
    walk->limit += end_in - end_out;
    walk->shift += end_out - end_in;
    BK_ASSERT(now >= 0);
    return (uint32_t)now;
}

// The same for records, and the ones of undo are played from the last one.
static trees_count records_trees(const bk_document *document, uint32_t first, uint32_t count) {
    const bk_history *history = &document->history;
    const bool is_undo = first < history->undo_count;
    BK_ASSERT(first + count <= history->redo_end);
    BK_ASSERT(!is_undo || first + count == history->undo_count);
    bk_reader_near near = {.leaf = NULL};
    const int64_t after_all = INT64_C(1) << 33U; // So that the first record starts a run.
    records_walk walk = {.end = after_all, .limit = after_all, .start = after_all};
    bool is_known = true;
    trees_count trees = {.now = 0};
    for (uint32_t step = 0; step < count; step += 1) {
        const uint32_t index = is_undo ? first + count - 1U - step : first + step;
        const bk_record *record = bk_history_at(history, index);
        if ((record->flags & BK_RECORD_NEWLINE) != 0) continue;
        const uint32_t start = is_known ? records_walk_next(&walk, record) : UINT32_MAX;
        is_known = start != UINT32_MAX;
        const uint32_t size = record->inserted_bytes;
        if (size <= 1U) continue;
        trees_add(&trees, is_known && bytes_are_piece(document, start, size, &near));
    }
    BK_ASSERT(trees.most <= count);
    return trees;
}

static bk_result records_room(
    bk_document *document, uint32_t first, uint32_t count, records_may may, bk_answer *answer) {
    BK_ASSERT(count > 0);
    BK_ASSERT(first + count <= document->history.redo_end);
    if (document->edits_ready == 0) bk_room_tidy(document, count);
    document->edits_ready = 0;
    bk_room room = {.changes = count,
        .records = count,
        .is_history = true,
        .record_first = first,
        .forgets = may.forget};
    if (!may.keep) return bk_room_make(document, &room, answer);
    const bool is_undo = first < document->history.undo_count;
    const trees_count before = records_trees(document, first, count);
    room.trees = before.now;
    room.trees_moved = trees_moved(document, before);
    const bk_result result = bk_room_make(document, &room, answer);
    if (result != BK_OK) return result;
    // Older ones may be gone, and these are still the last ones of undo or the first ones of redo.
    room.record_first = document->history.undo_count - (is_undo ? count : 0U);
    const trees_count trees = records_trees(document, room.record_first, count);
    if (trees.now <= room.trees_moved) return BK_OK;
    room.trees = trees.most;
    return bk_room_make(document, &room, answer);
}

// The author has no room to undo, or the text of the document has not.
static bk_limit author_limit(bk_result result, const bk_answer *answer) {
    BK_ASSERT(result != BK_OK);
    if (result == BK_NOTHING_TO_DO) return BK_LIMIT_NONE;
    return answer->missing_bytes > 0 ? BK_LIMIT_TEXT : BK_LIMIT_AUTHOR;
}

// Undo and redo with an author, who writes them with commands of their own.
static bk_result author_go(
    bk_document *document, uint32_t count, uint32_t flags, bk_answer *answer) {
    bk_history *history = &document->history;
    const bool is_redo = (flags & BK_AUTHOR_REDO) != 0;
    const uint64_t content = document->content;
    const uint64_t version = document->version;
    BK_ASSERT(count > 0);
    const bool gathers = !document->is_gathering;
    if (gathers) bk_document_gather(document, true);
    const bk_result result = bk_author_undo(document, count, flags, &answer->missing_bytes);
    // It is one more version, also if the others left nothing to change in the text.
    if (result == BK_OK && document->version == version) change_begin(document);
    if (gathers) bk_document_gather(document, false);
    if (result != BK_OK) {
        BK_ASSERT(document->version == version);
        answer->limit = author_limit(result, answer);
        return result;
    }
    answer->missing_bytes = 0;
    document->content = content;
    if (is_redo) answer->tag = bk_history_at(history, history->undo_count)->tag;
    bk_tree_sums known = {.of = {0}};
    for (uint32_t step = 0; step < count; step += 1) {
        const uint32_t index = is_redo ? history->undo_count : history->undo_count - 1U;
        record_swap(document, index, true, &known);
        if (is_redo) bk_history_go_on(history);
        if (!is_redo) bk_history_go_back(history);
    }
    if (!is_redo) answer->tag = bk_history_at(history, history->undo_count)->tag;
    // The text of that number did not have what the others wrote since then.
    if (bk_author_forgets(document, document->content)) {
        document->content = bk_document_content_next(document);
    }
    document->authorship.goes_on = false;
    document->is_group_open = false;
    return BK_OK;
}

bk_result bk_document_undo_room(bk_document *document, bool is_redo, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    const bk_history *history = &document->history;
    const uint32_t count = is_redo ? bk_history_redo_group(history)
                                   : bk_history_undo_group(history);
    if (count == 0) return BK_NOTHING_TO_DO;
    if (bk_author_is_on(document)) {
        const uint32_t flags = BK_AUTHOR_ONLY_ROOM | (is_redo ? BK_AUTHOR_REDO : 0U);
        const bk_result asked = bk_author_undo(document, count, flags, &answer->missing_bytes);
        if (asked == BK_OK) answer->missing_bytes = 0;
        if (asked != BK_OK) answer->limit = author_limit(asked, answer);
        return asked;
    }
    const uint32_t first = is_redo ? history->undo_count : history->undo_count - count;
    document->edits_ready = 0;
    // Undo that has to forget something to be redone goes back without redo, and that is not room.
    const records_may may = {.keep = true, .forget = is_redo};
    const bk_result result = records_room(document, first, count, may, answer);
    if (result == BK_OK) answer->is_almost_full = bk_room_is_almost_full(document);
    if (result == BK_OK) document->edits_ready = 1;
    return result;
}

bk_result bk_document_undo(bk_document *document, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    bk_history *history = &document->history;
    const uint32_t count = bk_history_undo_group(history);
    if (count == 0) return BK_NOTHING_TO_DO;
    if (bk_author_is_on(document)) return author_go(document, count, 0, answer);
    // The older steps are worth more than being able to redo this one. And the text of before is
    // worth more than all of them.
    static const records_may turns[] = {{.keep = true}, {.keep = false}, {.forget = true}};
    bk_result result = BK_LIMIT_REACHED;
    uint64_t missing_bytes = 0;
    bool keeps = false;
    for (uint32_t turn = 0; turn < 3 && result == BK_LIMIT_REACHED; turn += 1) {
        keeps = turns[turn].keep;
        // It goes on being the last group, also if older ones go away.
        result = records_room(document, history->undo_count - count, count, turns[turn], answer);
        if (answer->missing_bytes > missing_bytes) missing_bytes = answer->missing_bytes;
    }
    // Once the document grows, the first turn may be the one that only a snapshot stops, and the
    // others are not tried. So what goes out is enough for each one that was tried.
    answer->missing_bytes = missing_bytes;
    if (result != BK_OK) return result;
    answer->missing_bytes = 0;
    change_begin(document);
    BK_ASSERT(history->undo_count >= count);
    bk_tree_sums known = {.of = {0}};
    for (uint32_t step = 0; step < count; step += 1) {
        record_swap(document, history->undo_count - 1U, keeps, &known);
        bk_history_go_back(history);
    }
    bk_followers_finish(document);
    answer->tag = bk_history_at(history, history->undo_count)->tag;
    if (!keeps) {
        answer->forgotten_records += history->redo_end - history->undo_count;
        BK_SEEN(UNDO_FORGETS_REDO);
        bk_history_forget_redo(history);
    }
    document->is_group_open = false;
    return BK_OK;
}

bk_result bk_document_redo(bk_document *document, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    bk_history *history = &document->history;
    const uint32_t count = bk_history_redo_group(history);
    if (count == 0) return BK_NOTHING_TO_DO;
    if (bk_author_is_on(document)) return author_go(document, count, BK_AUTHOR_REDO, answer);
    const records_may may = {.keep = true, .forget = true};
    const bk_result result = records_room(document, history->undo_count, count, may, answer);
    if (result != BK_OK) return result;
    change_begin(document);
    BK_ASSERT(history->undo_count + count <= history->redo_end);
    answer->tag = bk_history_at(history, history->undo_count)->tag;
    bk_tree_sums known = {.of = {0}};
    for (uint32_t step = 0; step < count; step += 1) {
        record_swap(document, history->undo_count, true, &known);
        bk_history_go_on(history);
    }
    bk_followers_finish(document);
    document->is_group_open = false;
    return BK_OK;
}
