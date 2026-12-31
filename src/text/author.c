#include "text/author.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "text/document.h"
#include "text/history.h"
#include "text/recovery.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_author_is_on(const bk_document *document) {
    BK_ASSERT(document != NULL);
    const bk_author *author = &document->authorship.author;
    BK_ASSERT((author->change == NULL) == (author->undo == NULL));
    return author->change != NULL;
}

// Any answer that is not known is a refusal. BLK_NOTHING_TO_DO too: a command that is refused would
// look as one that had nothing to change. Only an undo has another word for it.
static bk_result author_result(blk_result result) {
    BK_ASSERT((int32_t)BLK_OK == (int32_t)BK_OK);
    if (result == BLK_OK) return BK_OK;
    if (result == BLK_BUSY) return BK_BUSY;
    if (result == BLK_INVALID) return BK_INVALID;
    if (result == BLK_SNAPSHOT_HOLDS_MEMORY) return BK_SNAPSHOT_HOLDS_MEMORY;
    return BK_LIMIT_REACHED;
}

// All of the undo and the redo, with their texts.
static void author_history_clear(bk_document *document) {
    bk_history *history = &document->history;
    bk_history_forget_redo(history);
    while (history->count > history->undo_count) {
        bk_record_drop(document, bk_history_at(history, history->count - 1U));
        bk_history_remove_last(history);
    }
    while (history->undo_count > 0) {
        bk_record_drop(document, bk_history_at(history, 0));
        bk_history_remove_first(history);
        bk_recovery_follow_removed_first(document);
    }
    BK_ASSERT(history->count == 0);
    BK_ASSERT(history->trees == 0);
    document->is_group_open = false;
}

bk_result bk_author_set(bk_document *document, const bk_author *author) {
    BK_ASSERT(document != NULL);
    const bk_authorship *now = &document->authorship;
    if (document->is_locked || document->is_gathering || document->is_keeping) return BK_BUSY;
    if (now->is_undoing) return BK_BUSY;
    author_history_clear(document);
    document->edits_ready = 0;
    document->authorship = (bk_authorship){.versions = now->versions,
        .content = document->content,
        .content_first = document->content};
    if (author == NULL) return BK_OK;
    BK_ASSERT(author->fits != NULL);
    BK_ASSERT(author->change != NULL);
    BK_ASSERT(author->undo != NULL);
    document->authorship.author = *author;
    return BK_OK;
}

bk_result bk_author_fits(const bk_document *document, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted) {
    BK_ASSERT(bk_author_is_on(document));
    BK_ASSERT(edits != NULL || count == 0);
    const bk_author *author = &document->authorship.author;
    return author_result(
        author->fits(author->context, edits, count, more_edits, more_written, more_deleted));
}

uint32_t bk_author_records(const bk_document *document, bool continues) {
    const bk_history *history = &document->history;
    BK_ASSERT(bk_author_is_on(document));
    BK_ASSERT(history->undo_count <= history->count_max);
    if (!continues || !document->authorship.goes_on || history->undo_count == 0) return 1;
    const bk_record *last = bk_history_at(history, history->undo_count - 1U);
    return (last->flags & BK_RECORD_AUTHOR) != 0 ? 0 : 1U;
}

bool bk_author_change(
    bk_document *document, const blk_edit *edit, uint64_t written_bytes, bk_record opened) {
    bk_history *history = &document->history;
    const bk_author *author = &document->authorship.author;
    const uint64_t size = (edit->end - edit->start) + written_bytes;
    BK_ASSERT(size > 0);
    BK_ASSERT(size <= UINT32_MAX);
    const bool is_new = bk_author_records(document, (opened.flags & BK_RECORD_OPENS) == 0) > 0;
    const uint32_t first = author->change(
        author->context, edit->start, edit->end, written_bytes, is_new ? 1U : 0U);
    BK_ASSERT(first <= UINT32_MAX - size);
    const uint64_t content_before = document->content;
    document->content = bk_document_content_next(document);
    if (!is_new) {
        bk_record *last = bk_history_at(history, history->undo_count - 1U);
        BK_ASSERT(last->at + last->inserted_bytes == first);
        last->inserted_bytes += (uint32_t)size;
        return false;
    }
    if (history->count > history->undo_count) {
        // A record of redo that was forgotten is still there.
        bk_record_drop(document, bk_history_at(history, history->undo_count));
    }
    bk_record *record = bk_history_add(history);
    *record = (bk_record){
        .at = first,
        .inserted_bytes = (uint32_t)size,
        .slot = BK_TREE_NONE,
        .flags = (uint8_t)(opened.flags | BK_RECORD_AUTHOR),
        .tag = opened.tag,
    };
    bk_record_content_set(record, content_before);
    if (history->undo_count == 1) record->flags |= BK_RECORD_OPENS;
    bk_recovery_follow_added(document, history->undo_count - 1U);
    document->authorship.goes_on = true;
    return true;
}

void bk_author_others(bk_document *document) {
    bk_authorship *self = &document->authorship;
    BK_ASSERT(bk_author_is_on(document));
    BK_ASSERT(self->versions < document->version);
    document->content = bk_document_content_next(document);
    if (self->is_undoing) return;
    self->content = document->content;
    self->versions += 1;
}

void bk_author_others_unseen(bk_document *document) {
    bk_authorship *self = &document->authorship;
    BK_ASSERT(bk_author_is_on(document));
    BK_ASSERT(self->content <= document->content_count + 1U);
    // The number of now is good while nothing changes, and then it is an old one too.
    if (!self->is_undoing) self->content = document->content_count + 1U;
}

bool bk_author_forgets(const bk_document *document, uint64_t content) {
    BK_ASSERT(content <= document->content_count);
    BK_ASSERT(document->authorship.content <= document->content_count + 1U);
    return bk_author_is_on(document) && content < document->authorship.content;
}

bk_result bk_author_undo(
    bk_document *document, uint32_t count, uint32_t flags, uint64_t *missing_bytes) {
    const bk_history *history = &document->history;
    bk_authorship *self = &document->authorship;
    const bool is_redo = (flags & BK_AUTHOR_REDO) != 0;
    const uint32_t first = is_redo ? history->undo_count : history->undo_count - count;
    BK_ASSERT(first + count <= history->redo_end);
    BK_ASSERT(!self->is_undoing);
    // The last one of them that the author has is known before asking for it.
    uint32_t left = 0;
    for (uint32_t index = first; index < first + count; index += 1) {
        left += (bk_history_at(history, index)->flags & BK_RECORD_AUTHOR) != 0 ? 1U : 0U;
    }
    bk_result result = BK_OK;
    self->is_undoing = true;
    for (uint32_t step = 0; step < count && result == BK_OK; step += 1) {
        const uint32_t index = is_redo ? first + step : first + count - 1U - step;
        const bk_record *record = bk_history_at(history, index);
        if ((record->flags & BK_RECORD_AUTHOR) == 0) continue;
        left -= 1;
        const uint32_t end = record->at + record->inserted_bytes;
        const blk_result answer = self->author.undo(self->author.context, record->at, end,
            left == 0 ? flags | BK_AUTHOR_IS_LAST : flags, missing_bytes);
        result = answer == BLK_NOTHING_TO_DO ? BK_NOTHING_TO_DO : author_result(answer);
    }
    self->is_undoing = false;
    if (result == BK_NOTHING_TO_DO) *missing_bytes = 0;
    BK_ASSERT(result != BK_OK || left == 0);
    return result;
}
