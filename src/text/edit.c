#include "text/edit.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/anchors.h"
#include "text/append.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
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
    blk_tree_run run;
    uint32_t tree;
} edit_removed;

// Changes ----------------------------------------------------------------------------------------

// Two changes in a row, as one that covers both.
static blk_change change_join(const blk_change *first, const blk_change *second) {
    blk_change joined = {.start = first->start};
    if (second->start.of[BLK_SUM_BYTES] < first->start.of[BLK_SUM_BYTES]) {
        joined.start = second->start;
    }
    // The text between both ends is the same at the two sides, so the place moves with it.
    const blk_tree_sums *middle_new = &first->end_new;
    const blk_tree_sums *middle_old = &second->end_old;
    BLK_ASSERT(joined.start.of[BLK_SUM_BYTES] <= middle_new->of[BLK_SUM_BYTES]);
    BLK_ASSERT(joined.start.of[BLK_SUM_BYTES] <= middle_old->of[BLK_SUM_BYTES]);
    joined.end_old = first->end_old;
    joined.end_new = second->end_new;
    if (middle_old->of[BLK_SUM_BYTES] > middle_new->of[BLK_SUM_BYTES]) {
        const blk_tree_sums rest = blk_tree_sums_subtract(middle_old, middle_new);
        joined.end_old = blk_tree_sums_add(&joined.end_old, &rest);
    } else {
        const blk_tree_sums rest = blk_tree_sums_subtract(middle_new, middle_old);
        joined.end_new = blk_tree_sums_add(&joined.end_new, &rest);
    }
    return joined;
}

static void change_add(blk_document *document, const blk_change *change) {
    const uint32_t count_max = document->limits.edits_max;
    BLK_ASSERT(document->changes_count <= count_max);
    BLK_ASSERT(change->start.of[BLK_SUM_BYTES] <= change->end_old.of[BLK_SUM_BYTES]);
    if (document->changes_count == count_max) {
        for (uint32_t index = 1; index < count_max; index += 1) {
            document->changes[0] = change_join(&document->changes[0], &document->changes[index]);
        }
        document->changes[0] = change_join(&document->changes[0], change);
        document->changes_count = 1;
        return;
    }
    document->changes[document->changes_count] = *change;
    document->changes_count += 1;
}

static void change_begin(blk_document *document) {
    BLK_ASSERT(document->changes != NULL);
    BLK_ASSERT(document->version < UINT64_MAX);
    document->changes_count = 0;
    document->version += 1;
}

// Records ----------------------------------------------------------------------------------------

// The only piece that was removed, if it fits in a record.
static bool removed_is_piece(
    const blk_document *document, const edit_removed *removed, blk_tree_item *piece) {
    BLK_ASSERT(removed->tree == BLK_TREE_NONE || removed->run.count == 0);
    if (removed->tree != BLK_TREE_NONE) {
        const blk_tree_node *root = blk_tree_node_at(&document->nodes, removed->tree);
        if (root->level > 0 || root->count > 1) return false;
        *piece = blk_tree_node_item(root, 0);
    } else {
        if (removed->run.count != 1) return false;
        *piece = removed->run.items[0];
    }
    BLK_ASSERT(piece->sums.of[BLK_SUM_BYTES] > 0);
    return piece->sums.of[BLK_SUM_BYTES] <= blk_record_piece_bytes_max(document);
}

// The record keeps what was removed. Its place and its flags do not change.
static void record_keep(blk_document *document, blk_record *record, const edit_removed *removed) {
    blk_tree_nodes *nodes = &document->nodes;
    blk_tree_item piece;
    BLK_ASSERT((record->flags & BLK_RECORD_NEWLINE) == 0);
    if (removed_is_piece(document, removed, &piece)) {
        blk_record_piece_set(record, &piece);
        blk_tree_release(nodes, removed->tree);
        return;
    }
    const uint32_t flags = record->flags;
    record->flags = (uint16_t)(flags & ~BLK_RECORD_TREE);
    record->removed_bytes = 0;
    record->slot = BLK_TREE_NONE;
    uint32_t tree = removed->tree;
    for (uint32_t index = 0; index < removed->run.count; index += 1) {
        const blk_tree_sums end = blk_tree_total(nodes, tree);
        const blk_tree_change change = {
            .start = end, .end = end, .item = &removed->run.items[index], .tree = BLK_TREE_NONE};
        blk_tree_run nothing;
        (void)blk_tree_replace(nodes, &tree, &change, &nothing);
        BLK_ASSERT(nothing.count == 0);
    }
    if (tree == BLK_TREE_NONE) return;
    record->flags |= BLK_RECORD_TREE;
    record->slot = tree;
    record->removed_bytes = blk_tree_total(nodes, tree).of[BLK_SUM_BYTES];
}

// Somebody who types, or who deletes one letter after the other, makes one record longer.
static bool record_continue(
    blk_document *document, const blk_change *change, const edit_removed *removed) {
    const blk_history *history = &document->history;
    BLK_ASSERT(history->redo_end == history->undo_count);
    if (history->undo_count == 0) return false;
    blk_record *last = blk_history_at(history, history->undo_count - 1U);
    if ((last->flags & (BLK_RECORD_TREE | BLK_RECORD_NEWLINE)) != 0) return false;

    const uint32_t start = change->start.of[BLK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BLK_SUM_BYTES];
    const uint32_t inserted = change->end_new.of[BLK_SUM_BYTES] - start;
    BLK_ASSERT(inserted > 0 || end_old > start);
    if (end_old == start) {
        if (start != last->at + last->inserted_bytes) return false;
        last->inserted_bytes += inserted;
        return true;
    }
    if (inserted > 0 || last->inserted_bytes > 0 || last->removed_bytes == 0) return false;
    blk_tree_item piece;
    if (end_old != last->at || !removed_is_piece(document, removed, &piece)) return false;
    const blk_tree_item rest = blk_record_piece(last);
    if (piece.slot + piece.sums.of[BLK_SUM_BYTES] != rest.slot) return false;
    piece.sums = blk_tree_sums_add(&piece.sums, &rest.sums);
    if (piece.sums.of[BLK_SUM_BYTES] > blk_record_piece_bytes_max(document)) return false;
    last->at = start;
    blk_record_piece_set(last, &piece);
    blk_tree_release(&document->nodes, removed->tree);
    return true;
}

// Edits ------------------------------------------------------------------------------------------

static bool edit_is_empty(const blk_edit *edit) {
    BLK_ASSERT(edit->start <= edit->end);
    BLK_ASSERT(edit->text != NULL || edit->text_bytes == 0);
    return edit->start == edit->end && edit->text_bytes == 0;
}

// Whether a place of the text before the command is the end of a line. The edits are done from the
// last one to the first one, so only what is after the last one done may be different by then.
typedef struct edit_line_end {
    uint64_t byte; // Where the last one done started, or UINT64_MAX.
    bool is_line_end;
} edit_line_end;

static bool line_ends_at(const blk_document *document, const edit_line_end *done, uint64_t byte) {
    BLK_ASSERT(byte <= done->byte);
    BLK_ASSERT(byte <= UINT32_MAX);
    if (byte == done->byte) return done->is_line_end;
    const blk_reader reader = blk_document_reader(document);
    const blk_chunk chunk = blk_reader_chunk_after(&reader, (blk_byte){(uint32_t)byte});
    return chunk.size_bytes == 0 || chunk.text[0] == '\n';
}

// What an edit writes. A `\r` before the end of a line is half of its `\r\n`, as servers of the LSP
// send it, and not one more line.
static uint64_t edit_text_bytes(
    const blk_document *document, const blk_edit *edit, const edit_line_end *done) {
    BLK_ASSERT(edit->text != NULL || edit->text_bytes == 0);
    if (!document->newline_is_pair || edit->text_bytes == 0) return edit->text_bytes;
    if (edit->text[edit->text_bytes - 1U] != '\r') return edit->text_bytes;
    BLK_ASSERT(edit->start <= edit->end);
    return edit->text_bytes - (line_ends_at(document, done, edit->end) ? 1U : 0U);
}

// Looks at everything that comes from outside. Answers how many edits change something, and how
// many bytes they write.
static blk_result batch_check(
    const blk_document *document, const blk_edit_batch *batch, uint32_t *count, uint64_t *bytes) {
    BLK_ASSERT(batch->edits != NULL || batch->count == 0);
    const blk_reader reader = blk_document_reader(document);
    const edit_line_end nothing_done = {.byte = UINT64_MAX};
    uint64_t end_before = 0;
    *count = 0;
    *bytes = 0;
    for (uint32_t index = 0; index < batch->count; index += 1) {
        const blk_edit *edit = &batch->edits[index];
        if (edit->text == NULL && edit->text_bytes > 0) return BLK_INVALID;
        if (edit->start < end_before || edit->end < edit->start) return BLK_INVALID;
        if (!blk_reader_is_place(&reader, edit->start)) return BLK_INVALID;
        if (edit->end > edit->start && !blk_reader_is_place(&reader, edit->end)) return BLK_INVALID;
        if (edit->text_bytes > UINT32_MAX) return BLK_LIMIT_REACHED;
        blk_edit clean = *edit;
        clean.text_bytes = edit_text_bytes(document, edit, &nothing_done);
        const blk_source source = blk_source_open(clean.text, clean.text_bytes);
        if (!source.is_valid) return BLK_INVALID;
        end_before = edit->end;
        *bytes += blk_source_count(&source);
        *count += edit_is_empty(&clean) ? 0U : 1U;
    }
    BLK_ASSERT(*count <= batch->count);
    if (*bytes > UINT32_MAX / 2U) return BLK_LIMIT_REACHED;
    return BLK_OK;
}

static blk_change edit_apply(blk_document *document, const blk_edit *edit, edit_removed *removed) {
    BLK_ASSERT(edit->end <= UINT32_MAX);
    const blk_reader reader = blk_document_reader(document);
    blk_change change = {.start = blk_reader_place(&reader, (blk_byte){(uint32_t)edit->start})};
    change.end_old = change.start;
    if (edit->end > edit->start)
        change.end_old = blk_reader_place(&reader, (blk_byte){(uint32_t)edit->end});

    blk_source source = blk_source_open(edit->text, edit->text_bytes);
    BLK_ASSERT(source.is_valid);
    const uint32_t added = blk_append(document, &source);
    const blk_tree_sums added_sums = blk_tree_total(&document->nodes, added);
    change.end_new = blk_tree_sums_add(&change.start, &added_sums);

    blk_tree_change tree_change = {
        .start = change.start, .end = change.end_old, .item = NULL, .tree = added};
    blk_tree_item piece;
    const blk_tree_node *root = added == BLK_TREE_NONE ? NULL
                                                       : blk_tree_node_at(&document->nodes, added);
    const bool is_piece = root != NULL && root->level == 0 && root->count == 1;
    if (is_piece) {
        // One piece enters without cutting the tree, which is much faster.
        piece = blk_tree_node_item(root, 0);
        tree_change.item = &piece;
        tree_change.tree = BLK_TREE_NONE;
        blk_tree_node_empty(&document->nodes, added);
    }
    blk_anchors_leave(document, &change, edit->moves_anchors);
    removed->tree = blk_tree_replace(
        &document->nodes, &document->root, &tree_change, &removed->run);
    blk_anchors_follow(document, &change);
    blk_recovery_follow(document, &change);
    change_add(document, &change);
    return change;
}

static void edit_record(blk_document *document, const blk_change *change,
    const edit_removed *removed, uint32_t flags, uint32_t tag) {
    BLK_ASSERT((flags & BLK_RECORD_TREE) == 0);
    const uint32_t start = change->start.of[BLK_SUM_BYTES];
    const uint32_t content_before = document->content;
    document->content = blk_document_content_next(document);
    if (flags == 0 && record_continue(document, change, removed)) return;

    blk_record *place = NULL;
    blk_history *history = &document->history;
    if (history->count > history->undo_count) {
        // A record of redo that was forgotten is still there.
        blk_record_drop(document, blk_history_at(history, history->undo_count));
    }
    place = blk_history_add(history);
    *place = (blk_record){
        .at = start,
        .inserted_bytes = change->end_new.of[BLK_SUM_BYTES] - start,
        .slot = BLK_TREE_NONE,
        .flags = (uint16_t)flags,
        .content = content_before,
        .tag = tag,
    };
    if (history->undo_count == 1) place->flags |= BLK_RECORD_OPENS;
    record_keep(document, place, removed);
    blk_recovery_follow_added(document, history->undo_count - 1U);
    BLK_ASSERT(place->removed_bytes ==
               change->end_old.of[BLK_SUM_BYTES] - change->start.of[BLK_SUM_BYTES]);
}

blk_result blk_document_edit(
    blk_document *document, const blk_edit_batch *batch, blk_answer *answer) {
    BLK_ASSERT(document != NULL);
    BLK_ASSERT(answer != NULL);
    *answer = (blk_answer){.missing_bytes = 0};
    uint32_t count = 0;
    uint64_t bytes = 0;
    const blk_result checked = batch_check(document, batch, &count, &bytes);
    if (checked != BLK_OK) return checked;
    if (count == 0) return BLK_OK;
    if (count > document->history.count_max) return BLK_LIMIT_REACHED;

    blk_room_tidy(document, count + ((uint32_t)bytes / TIDY_BYTES_PER_STEP));
    const blk_room room = {
        .text_bytes = (uint32_t)bytes,
        .changes = count,
        .forgets = batch->forgets,
    };
    const blk_result result = blk_room_make(document, &room, answer);
    if (result != BLK_OK) return result;

    // From here on nothing can fail.
    blk_history_forget_redo(&document->history);
    blk_room_make_records(document, count, answer);
    change_begin(document);
    uint32_t flags = batch->continues ? 0U : BLK_RECORD_OPENS;
    edit_line_end done = {.byte = UINT64_MAX};
    for (uint32_t step = batch->count; step > 0; step -= 1) {
        blk_edit edit = batch->edits[step - 1U];
        edit.text_bytes = edit_text_bytes(document, &edit, &done);
        if (edit_is_empty(&edit)) continue;
        if (step > 1 && document->newline_is_pair) {
            done.is_line_end = line_ends_at(document, &done, edit.start);
            done.byte = edit.start;
        }
        edit_removed removed;
        const blk_change change = edit_apply(document, &edit, &removed);
        edit_record(document, &change, &removed, flags, batch->tag);
        flags = 0;
    }
    answer->is_almost_full = blk_room_is_almost_full(document);
    return BLK_OK;
}

blk_result blk_document_newline_set(
    blk_document *document, bool is_pair, bool continues, blk_answer *answer) {
    BLK_ASSERT(document != NULL);
    BLK_ASSERT(answer != NULL);
    *answer = (blk_answer){.missing_bytes = 0};
    if (document->newline_is_pair == is_pair) return BLK_OK;
    blk_room_tidy(document, 1);
    blk_history_forget_redo(&document->history);
    blk_room_make_records(document, 1, answer);
    change_begin(document);
    blk_history *history = &document->history;
    if (history->count > history->undo_count) {
        blk_record_drop(document, blk_history_at(history, history->undo_count));
    }
    blk_record *record = blk_history_add(history);
    const bool opens = !continues || history->undo_count == 1;
    *record = (blk_record){
        .slot = document->newline_is_pair ? 1U : 0U,
        .flags = opens ? BLK_RECORD_NEWLINE | BLK_RECORD_OPENS : BLK_RECORD_NEWLINE,
        .content = document->content,
    };
    blk_recovery_follow_added(document, history->undo_count - 1U);
    document->content = blk_document_content_next(document);
    document->newline_is_pair = is_pair;
    return BLK_OK;
}

// Undo and redo ----------------------------------------------------------------------------------

// What the record has changes its place with what is in the text.
static void record_swap(blk_document *document, uint32_t index) {
    blk_record *record = blk_history_at(&document->history, index);
    const uint32_t content = document->content;
    document->content = record->content;
    record->content = content;
    if ((record->flags & BLK_RECORD_NEWLINE) != 0) {
        BLK_ASSERT(record->slot <= 1);
        const bool is_pair = document->newline_is_pair;
        document->newline_is_pair = record->slot == 1;
        record->slot = is_pair ? 1U : 0U;
        return;
    }
    const blk_reader reader = blk_document_reader(document);
    blk_change change = {.start = blk_reader_place(&reader, (blk_byte){record->at})};
    change.end_old = blk_reader_place(&reader, (blk_byte){record->at + record->inserted_bytes});
    blk_tree_change tree_change = {
        .start = change.start, .end = change.end_old, .item = NULL, .tree = BLK_TREE_NONE};
    blk_tree_item piece;
    blk_tree_sums entering = {.of = {0}};
    if ((record->flags & BLK_RECORD_TREE) != 0) {
        tree_change.tree = record->slot;
        entering = blk_tree_total(&document->nodes, record->slot);
    } else if (record->removed_bytes > 0) {
        piece = blk_record_piece(record);
        tree_change.item = &piece;
        entering = piece.sums;
    }
    BLK_ASSERT(entering.of[BLK_SUM_BYTES] == record->removed_bytes);
    change.end_new = blk_tree_sums_add(&change.start, &entering);
    edit_removed removed;
    blk_anchors_leave(document, &change, false);
    removed.tree = blk_tree_replace(&document->nodes, &document->root, &tree_change, &removed.run);
    record->inserted_bytes = record->removed_bytes;
    record_keep(document, record, &removed);
    blk_anchors_follow(document, &change);
    blk_recovery_follow_record(document, index, &change);
    change_add(document, &change);
}

static blk_result records_room(
    blk_document *document, uint32_t first, uint32_t count, blk_answer *answer) {
    BLK_ASSERT(count > 0);
    BLK_ASSERT(first + count <= document->history.redo_end);
    blk_room_tidy(document, count);
    const blk_room room = {.changes = count, .is_history = true, .record_first = first};
    return blk_room_make(document, &room, answer);
}

blk_result blk_document_undo(blk_document *document, blk_answer *answer) {
    BLK_ASSERT(document != NULL);
    BLK_ASSERT(answer != NULL);
    *answer = (blk_answer){.missing_bytes = 0};
    blk_history *history = &document->history;
    const uint32_t count = blk_history_undo_group(history);
    if (count == 0) return BLK_NOTHING_TO_DO;
    const blk_result result = records_room(document, history->undo_count - count, count, answer);
    if (result != BLK_OK) return result;
    change_begin(document);
    BLK_ASSERT(history->undo_count >= count);
    for (uint32_t step = 0; step < count; step += 1) {
        record_swap(document, history->undo_count - 1U);
        history->undo_count -= 1;
    }
    answer->tag = blk_history_at(history, history->undo_count)->tag;
    return BLK_OK;
}

blk_result blk_document_redo(blk_document *document, blk_answer *answer) {
    BLK_ASSERT(document != NULL);
    BLK_ASSERT(answer != NULL);
    *answer = (blk_answer){.missing_bytes = 0};
    blk_history *history = &document->history;
    const uint32_t count = blk_history_redo_group(history);
    if (count == 0) return BLK_NOTHING_TO_DO;
    const blk_result result = records_room(document, history->undo_count, count, answer);
    if (result != BLK_OK) return result;
    change_begin(document);
    BLK_ASSERT(history->undo_count + count <= history->redo_end);
    answer->tag = blk_history_at(history, history->undo_count)->tag;
    for (uint32_t step = 0; step < count; step += 1) {
        record_swap(document, history->undo_count);
        history->undo_count += 1;
    }
    return BLK_OK;
}
