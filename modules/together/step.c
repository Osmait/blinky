// Takes messages, and does what they say a little at a time.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/assert.h"
#include "together/app_structs.h"
#include "together/inbox.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WORK_USUAL 100U
#define WORK_LEAST 2U // One edit: to read it, and to do something of it.

_Static_assert(BLK_TOGETHER_MESSAGE_WRONG == BK_WIRE_WRONG, "the same numbers");
_Static_assert(BLK_TOGETHER_MESSAGE_EDITS == BK_WIRE_EDITS, "the same numbers");
_Static_assert(BLK_TOGETHER_MESSAGE_SEEN == BK_WIRE_SEEN, "the same numbers");
_Static_assert(BLK_TOGETHER_MESSAGE_CURSORS == BK_WIRE_CURSORS, "the same numbers");
_Static_assert(BLK_TOGETHER_MESSAGE_SAVING == BK_WIRE_SAVING, "the same numbers");

uint32_t blk_together_message_kind(
    const blk_together *together, const uint8_t *message, uint64_t message_bytes) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(message != NULL || message_bytes == 0);
    return bk_wire_check(message, message_bytes, together->session);
}

// A message that waits is looked at when its turn comes. The last ones that were looked at with
// nothing done are `idle`, and they are the ones just before `next`, going round.
static void step_add(
    blk_together *together, const uint8_t *message, uint32_t message_bytes, uint32_t tag) {
    bk_inbox *inbox = &together->inbox;
    BK_ASSERT(together->idle <= inbox->count);
    BK_ASSERT(together->next <= inbox->count);
    if (together->idle == inbox->count && !together->turn.is_on) {
        together->next = inbox->count; // Only the new one has something to say.
    } else if (together->idle > together->next) {
        together->idle = together->next; // It comes in among them.
    }
    bk_inbox_add(inbox, message, message_bytes, tag);
}

blk_result blk_together_receive(
    blk_together *together, const uint8_t *message, uint64_t message_bytes, uint32_t tag) {
    BK_ASSERT(together != NULL);
    if (message == NULL || message_bytes == 0) return BLK_INVALID;
    if (message[0] > BK_WIRE_VERSION) return BLK_UNSUPPORTED;
    const uint32_t kind = bk_wire_check(message, message_bytes, together->session);
    BK_ASSERT(kind == BK_WIRE_WRONG || message_bytes <= UINT32_MAX);
    const uint32_t size = (uint32_t)message_bytes;
    if (kind == BK_WIRE_CURSORS) return bk_present_take(together, message, size);
    if (kind == BK_WIRE_SAVING) return bk_saved_take(together, message, size);
    if (kind != BK_WIRE_EDITS) return BLK_INVALID;
    const blk_result look = bk_join_look(together, message, size);
    if (look != BLK_OK) return look;
    if (!bk_inbox_has_room(&together->inbox, size)) {
        const bool is_count = together->inbox.count == together->inbox.count_max;
        together->full = is_count ? BK_FULL_MESSAGES : BK_FULL_INBOX;
        return BLK_LIMIT_REACHED;
    }
    step_add(together, message, size, tag);
    return BLK_OK;
}

static void step_remove(blk_together *together) {
    BK_ASSERT(together->next < together->inbox.count);
    bk_inbox_remove(&together->inbox, together->next);
    if (together->next == together->inbox.count) together->next = 0;
    if (together->idle > together->inbox.count) together->idle = together->inbox.count;
}

// How the lines end, which is not of the text: it needs no room.
static blk_result step_saving(blk_together *together, blk_together_answer *answer) {
    bk_saved_look(together);
    const uint32_t newline = together->saving.newline;
    const blk_result result = bk_saved_show(together);
    BK_ASSERT(result == BLK_OK || result == BLK_BUSY);
    if (together->saving.newline != newline) answer->changed = 1;
    return result;
}

static uint64_t step_version(const blk_together *together) {
    BK_ASSERT(together->document != NULL);
    blk_document_info info = {.size = sizeof(info)};
    const blk_result result = blk_document_info_get(together->document, &info);
    BK_ASSERT(result == BLK_OK);
    return info.version;
}

// Writes what joined, and says whether something changed: a part may be written before the document
// refuses the next one, or nothing at all.
static blk_result step_show(blk_together *together, blk_together_answer *answer) {
    if (bk_show_is_done(together)) {
        const blk_result told = bk_show_untold(together);
        return told == BLK_OK ? bk_show(together, false, false) : told;
    }
    const uint64_t before = step_version(together);
    BK_ASSERT(together->letters.runs.count > 0);
    const blk_result result = bk_show(together, false, false);
    if (step_version(together) != before) answer->changed = 1;
    BK_ASSERT(result == BLK_OK || !bk_show_is_done(together));
    if (result == BLK_OK) together->has_untold = false; // The last command was after all of it.
    // An editor that is in the middle of something is not a lack of room.
    if (result != BLK_OK && result != BLK_BUSY) {
        answer->full = together->full;
        answer->missing_bytes = together->missing_bytes;
    }
    return result;
}

// Goes on with the next message. BLK_OK if there may be others to look at.
static blk_result step_message(
    blk_together *together, uint32_t *work, blk_together_answer *answer) {
    bk_message *message = &together->inbox.messages[together->next];
    const uint64_t added = together->edits.added;
    const bk_joined joined = bk_join(together, message, work);
    const bool is_added = together->edits.added != added;
    if (is_added) together->idle = 0;
    // One that stops may have done a part of an edit.
    const bool stops = joined != BK_JOINED_ALL && joined != BK_JOINED_EARLY;
    if (is_added || stops) together->has_untold = true;
    if (joined == BK_JOINED_ALL) {
        step_remove(together);
    } else if (joined == BK_JOINED_WRONG) {
        answer->tag = message->tag;
        step_remove(together);
        return BLK_INVALID;
    } else if (joined == BK_JOINED_EARLY) {
        together->idle += 1;
        together->next += 1;
        if (together->next == together->inbox.count) together->next = 0;
    } else if (joined == BK_JOINED_FULL) {
        answer->full = together->full;
        return BLK_LIMIT_REACHED;
    } else if (joined == BK_JOINED_FRESH) {
        return step_show(together, answer);
    }
    BK_ASSERT(together->idle <= together->inbox.count);
    return BLK_OK;
}

blk_result blk_together_step(blk_together *together, uint32_t work, blk_together_answer *answer) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(!together->own.is_undoing);
    blk_together_answer given = {.size = sizeof(given)};
    if (answer != NULL) {
        const blk_result known = bk_app_together_answer_fits(answer);
        if (known != BLK_OK) return known;
    }
    uint32_t left = work == 0 ? WORK_USUAL : work;
    if (left < WORK_LEAST) left = WORK_LEAST;
    // What was left without room goes first.
    blk_result result = step_saving(together, &given);
    if (result == BLK_OK) result = step_show(together, &given);
    while (result == BLK_OK && left > 0 && together->idle < together->inbox.count) {
        result = step_message(together, &left, &given);
    }
    if (result == BLK_OK || given.full != BK_FULL_DOCUMENT) {
        const blk_result shown = step_show(together, &given);
        if (shown != BLK_OK) result = shown;
    }
    given.is_more = together->idle < together->inbox.count ? 1U : 0U;
    given.waiting = together->idle;
    if (answer != NULL) bk_app_together_answer_write(answer, &given);
    return result;
}

void blk_together_forget_waiting(blk_together *together) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(together->next <= together->inbox.count);
    // One that is half done stays.
    const bool has_turn = together->turn.is_on;
    uint32_t index = together->inbox.count;
    while (index > 0) {
        index -= 1;
        if (has_turn && index == together->next) continue;
        bk_inbox_remove(&together->inbox, index);
        if (index < together->next) together->next -= 1;
    }
    BK_ASSERT(together->inbox.count == (has_turn ? 1U : 0U));
    if (!has_turn) together->next = 0;
    together->idle = 0;
}
