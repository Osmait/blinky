#include "text/edit.h"

#include "blinky.h"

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
    const uint32_t count_max = document->limits.edits_max;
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
    if (!document->is_gathered) document->changes_count = 0;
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
    if (removed_is_piece(document, removed, &piece)) {
        bk_record_piece_set(record, &piece);
        bk_tree_release(nodes, removed->tree);
        return;
    }
    const uint32_t flags = record->flags;
    record->flags = (uint16_t)(flags & ~BK_RECORD_TREE);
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
    record->flags |= BK_RECORD_TREE;
    record->slot = tree;
    record->removed_bytes = bk_tree_total(nodes, tree).of[BK_SUM_BYTES];
}

// Somebody who types, or who deletes one letter after the other, makes one record longer.
static bool record_continue(
    bk_document *document, const bk_change *change, const edit_removed *removed) {
    const bk_history *history = &document->history;
    BK_ASSERT(history->redo_end == history->undo_count);
    if (history->undo_count == 0) return false;
    bk_record *last = bk_history_at(history, history->undo_count - 1U);
    if ((last->flags & (BK_RECORD_TREE | BK_RECORD_NEWLINE)) != 0) return false;

    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t inserted = change->end_new.of[BK_SUM_BYTES] - start;
    BK_ASSERT(inserted > 0 || end_old > start);
    if (end_old == start) {
        if (start != last->at + last->inserted_bytes) return false;
        last->inserted_bytes += inserted;
        return true;
    }
    if (inserted > 0 || last->inserted_bytes > 0 || last->removed_bytes == 0) return false;
    bk_tree_item piece;
    if (end_old != last->at || !removed_is_piece(document, removed, &piece)) return false;
    const bk_tree_item rest = bk_record_piece(last);
    if (piece.slot + piece.sums.of[BK_SUM_BYTES] != rest.slot) return false;
    piece.sums = bk_tree_sums_add(&piece.sums, &rest.sums);
    if (piece.sums.of[BK_SUM_BYTES] > bk_record_piece_bytes_max(document)) return false;
    last->at = start;
    bk_record_piece_set(last, &piece);
    bk_tree_release(&document->nodes, removed->tree);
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
// send it, and not one more line.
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

// Looks at everything that comes from outside. Answers how many edits change something, and how
// many bytes they write.
static bk_result batch_check(
    const bk_document *document, const bk_edit_batch *batch, uint32_t *count, uint64_t *bytes) {
    BK_ASSERT(batch->edits != NULL || batch->count == 0);
    const bk_reader reader = bk_document_reader(document);
    const edit_line_end nothing_done = {.byte = UINT64_MAX};
    uint64_t end_before = 0;
    *count = 0;
    *bytes = 0;
    for (uint32_t index = 0; index < batch->count; index += 1) {
        const blk_edit *edit = &batch->edits[index];
        if (edit->text == NULL && edit->text_bytes > 0) return BK_INVALID;
        if (edit->start < end_before || edit->end < edit->start) return BK_INVALID;
        if (!bk_reader_is_place(&reader, edit->start)) return BK_INVALID;
        if (edit->end > edit->start && !bk_reader_is_place(&reader, edit->end)) return BK_INVALID;
        if (edit->text_bytes > UINT32_MAX) return BK_LIMIT_REACHED;
        blk_edit clean = *edit;
        if (!batch->is_clean) clean.text_bytes = edit_text_bytes(document, edit, &nothing_done);
        const bk_source source = bk_source_open(clean.text, clean.text_bytes);
        if (!source.is_valid) return BK_INVALID;
        end_before = edit->end;
        *bytes += bk_source_count(&source);
        *count += edit_is_empty(&clean) ? 0U : 1U;
    }
    BK_ASSERT(*count <= batch->count);
    if (*bytes > UINT32_MAX / 2U) return BK_LIMIT_REACHED;
    return BK_OK;
}

static bk_change edit_apply(bk_document *document, const blk_edit *edit, edit_removed *removed) {
    BK_ASSERT(edit->end <= UINT32_MAX);
    const bk_reader reader = bk_document_reader(document);
    bk_change change = {.start = bk_reader_place(&reader, (bk_byte){(uint32_t)edit->start})};
    change.end_old = change.start;
    if (edit->end > edit->start)
        change.end_old = bk_reader_place(&reader, (bk_byte){(uint32_t)edit->end});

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
    bk_anchors_leave(document, &change, moves_all);
    bk_followers_leave(document, &change, moves_all);
    removed->tree = bk_tree_replace(&document->nodes, &document->root, &tree_change, &removed->run);
    bk_anchors_follow(document, &change);
    bk_followers_follow(document, &change);
    bk_recovery_follow(document, &change);
    change_add(document, &change);
    return change;
}

static void edit_record(bk_document *document, const bk_change *change, const edit_removed *removed,
    uint32_t flags, uint32_t tag) {
    BK_ASSERT((flags & BK_RECORD_TREE) == 0);
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t content_before = document->content;
    document->content = bk_document_content_next(document);
    if (flags == 0 && record_continue(document, change, removed)) return;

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
        .flags = (uint16_t)flags,
        .content = content_before,
        .tag = tag,
    };
    if (history->undo_count == 1) place->flags |= BK_RECORD_OPENS;
    record_keep(document, place, removed);
    bk_recovery_follow_added(document, history->undo_count - 1U);
    BK_ASSERT(
        place->removed_bytes == change->end_old.of[BK_SUM_BYTES] - change->start.of[BK_SUM_BYTES]);
}

bk_result bk_document_edit(bk_document *document, const bk_edit_batch *batch, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    uint32_t count = 0;
    uint64_t bytes = 0;
    const bk_result checked = batch_check(document, batch, &count, &bytes);
    if (checked != BK_OK) return checked;
    if (count == 0) return BK_OK;
    const uint32_t kept = bk_room_kept(document);
    if (count > document->history.count_max - kept) return BK_LIMIT_REACHED;

    bk_room_tidy(document, count + ((uint32_t)bytes / TIDY_BYTES_PER_STEP));
    const bk_room room = {
        .text_bytes = (uint32_t)bytes,
        .changes = count,
        .forgets = batch->forgets,
    };
    const bk_result result = bk_room_make(document, &room, answer);
    if (result != BK_OK) return result;

    // From here on nothing can fail.
    bk_history_forget_redo(&document->history);
    bk_room_make_records(document, count, answer);
    change_begin(document);
    uint32_t flags = batch->continues ? 0U : BK_RECORD_OPENS;
    edit_line_end done = {.byte = UINT64_MAX};
    for (uint32_t step = batch->count; step > 0; step -= 1) {
        blk_edit edit = batch->edits[step - 1U];
        if (!batch->is_clean) edit.text_bytes = edit_text_bytes(document, &edit, &done);
        if (edit_is_empty(&edit)) continue;
        if (step > 1 && document->newline_is_pair) {
            done.is_line_end = line_ends_at(document, &done, edit.start);
            done.byte = edit.start;
        }
        edit_removed removed;
        const bk_change change = edit_apply(document, &edit, &removed);
        edit_record(document, &change, &removed, flags, batch->tag);
        flags = 0;
    }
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

bool bk_document_group_content(const bk_document *document, uint32_t *content) {
    BK_ASSERT(content != NULL);
    const bk_history *history = &document->history;
    const uint32_t count = bk_history_undo_group(history);
    BK_ASSERT(count <= history->undo_count);
    if (count == 0) return false;
    *content = bk_history_at(history, history->undo_count - count)->content;
    return true;
}

bk_result bk_document_newline_set(
    bk_document *document, bool is_pair, bool continues, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    if (document->newline_is_pair == is_pair) return BK_OK;
    bk_room_tidy(document, 1);
    bk_history_forget_redo(&document->history);
    bk_room_make_records(document, 1, answer);
    change_begin(document);
    bk_history *history = &document->history;
    if (history->count > history->undo_count) {
        bk_record_drop(document, bk_history_at(history, history->undo_count));
    }
    bk_record *record = bk_history_add(history);
    const bool opens = !continues || history->undo_count == 1;
    *record = (bk_record){
        .slot = document->newline_is_pair ? 1U : 0U,
        .flags = opens ? BK_RECORD_NEWLINE | BK_RECORD_OPENS : BK_RECORD_NEWLINE,
        .content = document->content,
    };
    bk_recovery_follow_added(document, history->undo_count - 1U);
    document->content = bk_document_content_next(document);
    document->newline_is_pair = is_pair;
    document->is_group_open = true;
    return BK_OK;
}

void bk_document_newline_apart(bk_document *document, bool is_pair) {
    BK_ASSERT(document != NULL);
    bk_history *history = &document->history;
    BK_ASSERT(history->undo_count <= history->count);
    if (document->newline_is_pair == is_pair) return;
    change_begin(document);
    document->content = bk_document_content_next(document);
    document->newline_is_pair = is_pair;
    for (uint32_t index = 0; index < history->count; index += 1) {
        bk_record *record = bk_history_at(history, index);
        if ((record->flags & BK_RECORD_NEWLINE) != 0) record->slot = is_pair ? 1U : 0U;
    }
    BK_ASSERT(document->changes_count == 0);
}

// Undo and redo ----------------------------------------------------------------------------------

// What the record has changes its place with what is in the text.
static void record_swap(bk_document *document, uint32_t index) {
    bk_record *record = bk_history_at(&document->history, index);
    const uint32_t content = document->content;
    document->content = record->content;
    record->content = content;
    if ((record->flags & BK_RECORD_NEWLINE) != 0) {
        BK_ASSERT(record->slot <= 1);
        const bool is_pair = document->newline_is_pair;
        document->newline_is_pair = record->slot == 1;
        record->slot = is_pair ? 1U : 0U;
        return;
    }
    const bk_reader reader = bk_document_reader(document);
    bk_change change = {.start = bk_reader_place(&reader, (bk_byte){record->at})};
    change.end_old = bk_reader_place(&reader, (bk_byte){record->at + record->inserted_bytes});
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
    bk_anchors_leave(document, &change, false);
    bk_followers_leave(document, &change, false);
    removed.tree = bk_tree_replace(&document->nodes, &document->root, &tree_change, &removed.run);
    record->inserted_bytes = record->removed_bytes;
    record_keep(document, record, &removed);
    bk_anchors_follow(document, &change);
    bk_followers_follow(document, &change);
    bk_recovery_follow_record(document, index, &change);
    change_add(document, &change);
}

static bk_result records_room(
    bk_document *document, uint32_t first, uint32_t count, bk_answer *answer) {
    BK_ASSERT(count > 0);
    BK_ASSERT(first + count <= document->history.redo_end);
    bk_room_tidy(document, count);
    const bk_room room = {.changes = count, .is_history = true, .record_first = first};
    return bk_room_make(document, &room, answer);
}

bk_result bk_document_undo(bk_document *document, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (document->is_locked) return BK_BUSY;
    bk_history *history = &document->history;
    const uint32_t count = bk_history_undo_group(history);
    if (count == 0) return BK_NOTHING_TO_DO;
    const bk_result result = records_room(document, history->undo_count - count, count, answer);
    if (result != BK_OK) return result;
    change_begin(document);
    BK_ASSERT(history->undo_count >= count);
    for (uint32_t step = 0; step < count; step += 1) {
        record_swap(document, history->undo_count - 1U);
        history->undo_count -= 1;
    }
    answer->tag = bk_history_at(history, history->undo_count)->tag;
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
    const bk_result result = records_room(document, history->undo_count, count, answer);
    if (result != BK_OK) return result;
    change_begin(document);
    BK_ASSERT(history->undo_count + count <= history->redo_end);
    answer->tag = bk_history_at(history, history->undo_count)->tag;
    for (uint32_t step = 0; step < count; step += 1) {
        record_swap(document, history->undo_count);
        history->undo_count += 1;
    }
    document->is_group_open = false;
    return BK_OK;
}
