// The part of `blinky.h` about documents: creating them, changing them, anchors and snapshots.
#include "blinky.h"

#include "api/convert.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/users.h"
#include "text/anchors.h"
#include "text/author.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/history.h"
#include "text/room.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UNDO_STEPS_USUAL (1U << 16U)
#define EDITS_USUAL 1000U
#define CHANGES_USUAL 16384U // As the edits of an editor. They take 48 bytes, and nothing else.
#define COMMAND_FLAGS (BLK_COMMAND_CONTINUES | BLK_COMMAND_FORGETS | BLK_COMMAND_OF_OTHERS)
#define ANCHORS_USUAL (1U << 17U) // The 10,000 cursors of an editor, with what they close.

static uint32_t limit_or(uint32_t limit, uint32_t usual) {
    BK_ASSERT(usual > 0);
    BK_ASSERT(usual <= ANCHORS_USUAL);
    return limit == 0 ? usual : limit;
}

blk_result blk_document_create(const blk_document_options *options, blk_document **document) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(document != NULL);
    blk_document_options own;
    const blk_result known = bk_app_document_options_read(&own, options);
    if (known != BLK_OK) return known;
    if ((own.flags & ~(BLK_DOCUMENT_REPLACES_INVALID | BLK_DOCUMENT_REFUSES_UNDO)) != 0)
        return BLK_UNSUPPORTED;
    if (own.reserved != 0) return BLK_UNSUPPORTED;
    if (own.text == NULL && own.text_bytes > 0) return BLK_INVALID;
    const bk_document_options inside = {
        .allocator = own.allocator,
        .limits = {.text_bytes_max = own.text_bytes_max,
            .undo_records_max = limit_or(own.undo_steps_max, UNDO_STEPS_USUAL),
            .edits_max = limit_or(own.edits_max, EDITS_USUAL),
            .changes_max = limit_or(own.edits_max, CHANGES_USUAL),
            .anchors_max = limit_or(own.anchors_max, ANCHORS_USUAL)},
        .text = own.text,
        .text_bytes = own.text_bytes,
        .replaces_invalid = (own.flags & BLK_DOCUMENT_REPLACES_INVALID) != 0,
        .refuses_undo = (own.flags & BLK_DOCUMENT_REFUSES_UNDO) != 0,
    };
    bk_document *created = NULL;
    const bk_result result = bk_document_create(&inside, &created);
    BK_ASSERT((result == BK_OK) == (created != NULL));
    if (result == BK_OK) *document = (blk_document *)created;
    return bk_api_result(result);
}

blk_result blk_document_destroy(blk_document *document) {
    BK_ASSERT(document != NULL);
    return bk_api_result(bk_document_destroy(bk_api_document(document)));
}

void blk_document_use_start(blk_document *document) {
    BK_ASSERT(document != NULL);
    bk_users *users = &bk_api_document(document)->users;
    bk_users *used = NULL;
    bk_users_use(&used, users);
    BK_ASSERT(bk_users_has_any(users));
}

void blk_document_use_end(blk_document *document) {
    BK_ASSERT(document != NULL);
    bk_users *used = &bk_api_document(document)->users;
    BK_ASSERT(bk_users_has_any(used));
    bk_users_use(&used, NULL);
}

blk_result blk_document_reserve(blk_document *document, uint64_t text_bytes) {
    BK_ASSERT(document != NULL);
    if (text_bytes == 0) return BLK_OK;
    bk_document *inside = bk_api_document(document);
    const uint64_t before = inside->limits.text_bytes_max;
    const bk_result result = bk_document_reserve(inside, text_bytes);
    BK_ASSERT(result != BK_OK || inside->limits.text_bytes_max - before == text_bytes);
    return bk_api_result(result);
}

blk_result blk_document_info_get(const blk_document *document, blk_document_info *info) {
    BK_ASSERT(document != NULL);
    const bk_document *inside = bk_api_document_const(document);
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_document_info_fits(info);
    if (known != BLK_OK) return known;
    BK_ASSERT(inside->content <= inside->content_count);
    const blk_document_info own = {
        .newline = inside->newline_is_pair ? BLK_NEWLINE_CRLF : BLK_NEWLINE_LF,
        .version = inside->version,
        // The header says what an app sees after the last one.
        .content = (uint32_t)inside->content,
        .has_mark = inside->has_mark ? 1U : 0U,
        .newline_mixed = inside->newline_is_mixed ? 1U : 0U,
        .can_undo = !inside->refuses_undo && bk_history_has_undo(&inside->history) ? 1U : 0U,
        .can_redo = !inside->refuses_undo && bk_history_has_redo(&inside->history) ? 1U : 0U,
        .reserved_bytes = bk_document_reserved_bytes(inside),
    };
    bk_app_document_info_write(info, &own);
    return BLK_OK;
}

// Edits ------------------------------------------------------------------------------------------

static blk_result answer_check(const blk_answer *answer) {
    return answer == NULL ? BLK_OK : bk_app_answer_fits(answer);
}

static blk_result answer_give(bk_result result, const bk_answer *inside, blk_answer *answer) {
    BK_ASSERT(inside != NULL);
    BK_ASSERT(result != BK_OK || inside->missing_bytes == 0);
    BK_ASSERT(result == BK_OK || !inside->is_almost_full);
    if (answer != NULL) {
        const blk_answer own = {
            .undo_forgotten = inside->forgotten_records,
            .missing_bytes = inside->missing_bytes,
            .tag = inside->tag,
            .is_almost_full = inside->is_almost_full ? 1U : 0U,
        };
        bk_app_answer_write(answer, &own);
    }
    return bk_api_result(result);
}

static blk_result command_edits_check(const blk_command *command) {
    BK_ASSERT(command != NULL);
    BK_ASSERT((command->flags & ~COMMAND_FLAGS) == 0);
    if (command->edits == NULL && command->count > 0) return BLK_INVALID;
    for (uint32_t index = 0; index < command->count; index += 1) {
        const blk_edit *edit = &command->edits[index];
        if ((edit->flags & ~BLK_EDIT_MOVES_ANCHORS) != 0 || edit->reserved != 0)
            return BLK_UNSUPPORTED;
    }
    return BLK_OK;
}

static blk_result command_read(const blk_command *command, bk_edit_batch *batch) {
    BK_ASSERT(command != NULL);
    BK_ASSERT(batch != NULL);
    blk_command own;
    const blk_result known = bk_app_command_read(&own, command);
    if (known != BLK_OK) return known;
    if ((own.flags & ~COMMAND_FLAGS) != 0) return BLK_UNSUPPORTED;
    *batch = (bk_edit_batch){
        .edits = own.edits,
        .count = own.count,
        .tag = own.tag,
        .continues = (own.flags & BLK_COMMAND_CONTINUES) != 0,
        .forgets = (own.flags & BLK_COMMAND_FORGETS) != 0,
        .of_others = (own.flags & BLK_COMMAND_OF_OTHERS) != 0,
    };
    return command_edits_check(&own);
}

blk_result blk_document_edit(
    blk_document *document, const blk_command *command, blk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(command != NULL);
    bk_edit_batch batch;
    blk_result known = command_read(command, &batch);
    if (known == BLK_OK) known = answer_check(answer);
    if (known != BLK_OK) return known;
    bk_answer given = {.missing_bytes = 0};
    const bk_result result = bk_document_edit(bk_api_document(document), &batch, &given);
    return answer_give(result, &given, answer);
}

// More than this is not a few edits after a command.
#define MORE_EDITS_MAX 65535U
#define MORE_BYTES_MAX (UINT32_MAX / 4U)

blk_result blk_document_edit_room(blk_document *document, const blk_command *command,
    uint32_t more_edits, uint64_t more_bytes, blk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(command != NULL);
    bk_edit_batch batch;
    blk_result known = command_read(command, &batch);
    if (known == BLK_OK) known = answer_check(answer);
    if (known != BLK_OK) return known;
    if (more_edits > MORE_EDITS_MAX || more_bytes > MORE_BYTES_MAX) return BLK_INVALID;
    bk_answer given = {.missing_bytes = 0};
    const bk_result result = bk_document_edit_room(
        bk_api_document(document), &batch, more_edits, (uint32_t)more_bytes, &given);
    return answer_give(result, &given, answer);
}

blk_result blk_document_undo_room(blk_document *document, uint32_t is_redo, blk_answer *answer) {
    BK_ASSERT(document != NULL);
    const blk_result known = answer_check(answer);
    if (known != BLK_OK) return known;
    if (bk_api_document(document)->refuses_undo) return BLK_NOTHING_TO_DO;
    bk_answer given = {.missing_bytes = 0};
    const bk_result result = bk_document_undo_room(bk_api_document(document), is_redo != 0, &given);
    BK_ASSERT(result != BK_OK || given.missing_bytes == 0);
    return answer_give(result, &given, answer);
}

_Static_assert(BLK_AUTHOR_REDO == BK_AUTHOR_REDO, "the same numbers");
_Static_assert(BLK_AUTHOR_IS_LAST == BK_AUTHOR_IS_LAST, "the same numbers");
_Static_assert(BLK_AUTHOR_ONLY_ROOM == BK_AUTHOR_ONLY_ROOM, "the same numbers");

blk_result blk_document_author_set(blk_document *document, const blk_author *author) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    if (author == NULL) return bk_api_result(bk_author_set(inside, NULL));
    blk_author own;
    const blk_result known = bk_app_author_read(&own, author);
    if (known != BLK_OK) return known;
    if (own.reserved != 0) return BLK_UNSUPPORTED;
    if (own.fits == NULL || own.change == NULL || own.undo == NULL) return BLK_INVALID;
    const bk_author made = {
        .context = own.context, .fits = own.fits, .change = own.change, .undo = own.undo};
    const bk_result result = bk_author_set(inside, &made);
    BK_ASSERT(result != BK_OK || bk_author_is_on(inside));
    return bk_api_result(result);
}

blk_result blk_document_newline_set(
    blk_document *document, uint32_t newline, uint32_t flags, blk_answer *answer) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    if (newline > BLK_NEWLINE_CRLF) return BLK_UNSUPPORTED;
    const blk_result known = answer_check(answer);
    if (known != BLK_OK) return known;
    const bool is_of_others = flags == BLK_COMMAND_OF_OTHERS;
    if (!is_of_others && (flags & ~BLK_COMMAND_CONTINUES) != 0) return BLK_UNSUPPORTED;
    const bool is_pair = newline == BLK_NEWLINE_CRLF;
    bk_answer given = {.missing_bytes = 0};
    const bk_result result = is_of_others ? bk_document_newline_of_others(inside, is_pair)
                                          : bk_document_newline_set(inside, is_pair,
                                                flags == BLK_COMMAND_CONTINUES, &given);
    BK_ASSERT(result != BK_INVALID || is_of_others);
    BK_ASSERT(result != BK_OK || inside->newline_is_pair == (newline == BLK_NEWLINE_CRLF));
    return answer_give(result, &given, answer);
}

blk_result blk_document_undo(blk_document *document, blk_answer *answer) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    const blk_result known = answer_check(answer);
    if (known != BLK_OK) return known;
    if (bk_api_document(document)->refuses_undo) return BLK_NOTHING_TO_DO;
    bk_answer given = {.missing_bytes = 0};
    const bk_result result = bk_document_undo(inside, &given);
    // Without room to keep what it takes out, the text comes back and there is no redo.
    const bool is_kept = bk_history_has_redo(&inside->history);
    BK_ASSERT(result != BK_OK || is_kept || given.forgotten_records > 0);
    return answer_give(result, &given, answer);
}

blk_result blk_document_undo_tag(const blk_document *document, uint32_t is_redo, uint32_t *tag) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(tag != NULL);
    if (bk_api_document_const(document)->refuses_undo) return BLK_NOTHING_TO_DO;
    const bk_history *history = &((const bk_document *)document)->history;
    uint32_t first = history->undo_count;
    if (is_redo != 0) {
        if (!bk_history_has_redo(history)) return BLK_NOTHING_TO_DO;
    } else {
        const uint32_t count = bk_history_undo_group(history);
        if (count == 0) return BLK_NOTHING_TO_DO;
        first -= count;
    }
    *tag = bk_history_at(history, first)->tag;
    return BLK_OK;
}

blk_result blk_document_undo_step(
    const blk_document *document, uint32_t is_redo, uint32_t *place, uint32_t *tag) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(place != NULL);
    BK_ASSERT(tag != NULL);
    if (bk_api_document_const(document)->refuses_undo) return BLK_NOTHING_TO_DO;
    const bk_history *history = &((const bk_document *)document)->history;
    const uint32_t most = is_redo != 0 ? history->redo_end - history->undo_count
                                       : history->undo_count;
    if (*place > most) return BLK_INVALID;
    const uint32_t size = bk_history_group_after(history, is_redo != 0, *place);
    if (size == 0) return BLK_NOTHING_TO_DO;
    // The first record of a group has the tag of its command.
    const uint32_t first = is_redo != 0 ? history->undo_count + *place
                                        : history->undo_count - *place - size;
    *tag = bk_history_at(history, first)->tag;
    *place += size;
    return BLK_OK;
}

blk_result blk_document_redo(blk_document *document, blk_answer *answer) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    const blk_result known = answer_check(answer);
    if (known != BLK_OK) return known;
    if (bk_api_document(document)->refuses_undo) return BLK_NOTHING_TO_DO;
    bk_answer given = {.missing_bytes = 0};
    const bk_result result = bk_document_redo(inside, &given);
    BK_ASSERT(result != BK_OK || bk_history_has_undo(&inside->history));
    return answer_give(result, &given, answer);
}

uint32_t blk_document_changes_from(
    const blk_document *document, uint32_t first, blk_change *changes, uint32_t changes_max) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(changes != NULL || changes_max == 0);
    const bk_document *inside = bk_api_document_const(document);
    BK_ASSERT(inside->changes_count <= inside->limits.changes_max + 1U);
    const uint32_t count = inside->changes_count;
    if (first >= count) return count;
    BK_ASSERT(inside->changes != NULL);
    for (uint32_t index = 0; index < count - first && index < changes_max; index += 1) {
        const bk_change *change = &inside->changes[first + index];
        changes[index] = (blk_change){
            .start = bk_api_place(&change->start),
            .end_old = bk_api_place(&change->end_old),
            .end_new = bk_api_place(&change->end_new),
        };
    }
    return count;
}

uint32_t blk_document_changes(
    const blk_document *document, blk_change *changes, uint32_t changes_max) {
    BK_ASSERT(document != NULL);
    return blk_document_changes_from(document, 0, changes, changes == NULL ? 0 : changes_max);
}

uint64_t blk_document_changes_since(const blk_document *document) {
    BK_ASSERT(document != NULL);
    const bk_document *inside = bk_api_document_const(document);
    BK_ASSERT(inside->changes_since <= inside->version);
    return inside->changes_since;
}

// Anchors ----------------------------------------------------------------------------------------

blk_result blk_anchor_add(
    blk_document *document, uint64_t byte, uint32_t side, blk_anchor *anchor) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    BK_ASSERT(anchor != NULL);
    if (side > BLK_SIDE_AFTER) return BLK_UNSUPPORTED;
    bk_anchor added = {.index = 0};
    const bk_side where = side == BLK_SIDE_BEFORE ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
    const bk_result result = bk_anchor_add(inside, byte, where, &added);
    if (result == BK_OK) *anchor = (blk_anchor){.index = added.index, .age = added.age};
    return bk_api_result(result);
}

blk_result blk_anchor_remove(blk_document *document, blk_anchor anchor) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    const bk_anchor same = {.index = anchor.index, .age = anchor.age};
    if (!bk_anchor_is_used(inside, same)) return BLK_INVALID;
    bk_anchor_remove(inside, same);
    return BLK_OK;
}

blk_result blk_anchor_place(const blk_document *document, blk_anchor anchor, uint64_t *byte) {
    BK_ASSERT(document != NULL);
    const bk_document *inside = bk_api_document_const(document);
    BK_ASSERT(byte != NULL);
    const bk_anchor same = {.index = anchor.index, .age = anchor.age};
    if (!bk_anchor_is_used(inside, same)) return BLK_INVALID;
    *byte = bk_anchor_place(inside, same).at;
    return BLK_OK;
}

// Snapshots --------------------------------------------------------------------------------------

const blk_text *blk_document_text(blk_document *document) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    inside->shown = bk_document_reader(inside);
    BK_ASSERT(inside->shown.nodes == &inside->nodes);
    return (const blk_text *)&inside->shown;
}

blk_result blk_snapshot_take(blk_document *document, blk_snapshot **snapshot) {
    BK_ASSERT(document != NULL);
    bk_document *inside = bk_api_document(document);
    BK_ASSERT(snapshot != NULL);
    bk_snapshot *taken = bk_snapshot_take(inside);
    if (taken == NULL) return BLK_LIMIT_REACHED;
    BK_ASSERT(taken->document == inside);
    *snapshot = (blk_snapshot *)taken;
    return BLK_OK;
}

void blk_snapshot_release(blk_snapshot *snapshot) {
    BK_ASSERT(snapshot != NULL);
    bk_snapshot_release((bk_snapshot *)snapshot);
}

const blk_text *blk_snapshot_text(const blk_snapshot *snapshot) {
    BK_ASSERT(snapshot != NULL);
    return (const blk_text *)bk_snapshot_reader((const bk_snapshot *)snapshot);
}
