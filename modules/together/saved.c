// How the text is saved: how its lines end, and whether it has a byte order mark. Each one is of
// who changed it last.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/assert.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/people.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_NEWLINE_LF == 0, "what a session has if nobody said it");
_Static_assert(BLK_NEWLINE_CRLF == 1, "the other one");
_Static_assert(
    BLK_TOGETHER_MESSAGE_BYTES_MIN >= BK_WIRE_HEAD_BYTES + 1U + (8U * BK_WIRE_SAVING_COUNT) +
                                          (3U * BK_WIRE_NUMBER_BYTES_MAX * BK_WIRE_SAVING_COUNT),
    "it always fits");

static blk_document_info saving_document(const blk_together *together) {
    BK_ASSERT(together->document != NULL);
    blk_document_info info = {.size = sizeof(info)};
    const blk_result result = blk_document_info_get(together->document, &info);
    BK_ASSERT(result == BLK_OK);
    return info;
}

// This person changes something. False if the count has no end: then it stays as it was.
static bool saving_change(blk_together *together, uint32_t what, uint32_t value) {
    bk_saved *saved = &together->saving.all[what];
    BK_ASSERT(what < BK_WIRE_SAVING_COUNT);
    BK_ASSERT(value <= 1U);
    if (saved->count == UINT32_MAX) return false;
    *saved = (bk_saved){.person = together->people.numbers[together->me],
        .count = saved->count + 1U,
        .value = value};
    together->saving.is_unsent = true;
    return true;
}

void bk_saved_open(blk_together *together, bool starts) {
    bk_saved_all *saving = &together->saving;
    const blk_document_info info = saving_document(together);
    BK_ASSERT(saving->all[BK_WIRE_SAVING_NEWLINE].count == 0);
    saving->newline = info.newline;
    if (!starts) {
        const blk_result result = bk_saved_show(together);
        BK_ASSERT(result == BLK_OK);
        return;
    }
    // What is as in any session is not said, so its messages are the ones that all versions know.
    if (info.newline != 0) (void)saving_change(together, BK_WIRE_SAVING_NEWLINE, info.newline);
    if (info.has_mark != 0) (void)saving_change(together, BK_WIRE_SAVING_MARK, 1);
}

void bk_saved_look(blk_together *together) {
    bk_saved_all *saving = &together->saving;
    const uint32_t newline = saving_document(together).newline;
    BK_ASSERT(newline <= 1U);
    if (newline == saving->newline) return;
    saving->newline = newline;
    // If it could not be said, the next step gives back the one of the others.
    (void)saving_change(together, BK_WIRE_SAVING_NEWLINE, newline);
}

bool bk_saved_is_unsent(const blk_together *together) {
    const bk_saved_all *saving = &together->saving;
    BK_ASSERT(saving->newline <= 1U);
    return saving->is_unsent || saving_document(together).newline != saving->newline;
}

bool bk_saved_is_shown(const blk_together *together) {
    const bk_saved_all *saving = &together->saving;
    BK_ASSERT(saving->newline <= 1U);
    // What this person has just changed is newer than what waits.
    if (saving_document(together).newline != saving->newline) return true;
    return saving->newline == saving->all[BK_WIRE_SAVING_NEWLINE].value;
}

blk_result bk_saved_show(blk_together *together) {
    bk_saved_all *saving = &together->saving;
    const uint32_t newline = saving->all[BK_WIRE_SAVING_NEWLINE].value;
    BK_ASSERT(saving_document(together).newline == saving->newline); // Somebody looked at it.
    if (saving->newline == newline) return BLK_OK;
    const blk_result result = blk_document_newline_set(
        together->document, newline, BLK_COMMAND_OF_OTHERS, NULL);
    BK_ASSERT(result == BLK_OK || result == BLK_BUSY);
    if (result == BLK_OK) saving->newline = newline;
    return result;
}

blk_result blk_together_mark_set(blk_together *together, uint32_t has_mark) {
    BK_ASSERT(together != NULL);
    if (has_mark > 1U) return BLK_INVALID;
    if (together->saving.all[BK_WIRE_SAVING_MARK].value == has_mark) return BLK_NOTHING_TO_DO;
    if (saving_change(together, BK_WIRE_SAVING_MARK, has_mark)) return BLK_OK;
    together->full = BK_FULL_COUNT;
    return BLK_LIMIT_REACHED;
}

uint32_t bk_saved_write(blk_together *together, uint8_t *message, uint32_t message_max) {
    bk_saved_look(together);
    const bk_saved_all *saving = &together->saving;
    BK_ASSERT(message_max >= BLK_TOGETHER_MESSAGE_BYTES_MIN);
    uint32_t people = 0;
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        people += saving->all[what].count > 0 ? 1U : 0U;
    }
    if (people == 0) return 0;
    bk_wire_writer writer = {.bytes = message, .size = message_max};
    bk_wire_write_head(&writer, BK_WIRE_SAVING, together->session);
    bk_wire_write(&writer, people);
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        if (saving->all[what].count > 0) bk_wire_write_long(&writer, saving->all[what].person);
    }
    uint32_t person = 0;
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        const bk_saved *saved = &saving->all[what];
        const bool is_there = saved->count > 0;
        bk_wire_write_saving(
            &writer, &(bk_wire_saving){.person = is_there ? person : BK_WIRE_NOBODY,
                         .count = saved->count,
                         .value = saved->value});
        person += is_there ? 1U : 0U;
    }
    BK_ASSERT(person == people);
    return writer.at;
}

blk_result bk_saved_take(blk_together *together, const uint8_t *bytes, uint32_t size) {
    const bk_wire_head head = bk_wire_head_read(bytes, size);
    BK_ASSERT(head.kind == BK_WIRE_SAVING);
    bk_saved_look(together);
    const uint64_t me = together->people.numbers[together->me];
    bk_saved newer[BK_WIRE_SAVING_COUNT];
    blk_result result = BLK_NOTHING_TO_DO;
    bk_wire_reader reader = {.bytes = bytes, .size = size, .at = head.body_at};
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        const bk_wire_saving said = bk_wire_read_saving(&reader);
        const bk_saved *now = &together->saving.all[what];
        newer[what] = *now;
        if (said.person == BK_WIRE_NOBODY || said.count < now->count) continue;
        const uint64_t person = bk_wire_person(bytes, &head, said.person);
        if (said.count == now->count && person <= now->person) continue;
        if (person == me) return BLK_INVALID; // This person did not do it.
        newer[what] = (bk_saved){.person = person, .count = said.count, .value = said.value};
        result = BLK_OK;
    }
    BK_ASSERT(!reader.is_wrong);
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        together->saving.all[what] = newer[what];
    }
    return result;
}
