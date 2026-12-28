// Writes messages with what was done, and with how much of it is here.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/assert.h"
#include "base/memory.h"
#include "together/edits.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/people.h"
#include "together/runs.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The room of one letter at least.
#define TEXT_BYTES_MIN 4U
// In `from` of `blk_together_missing`: how the text is saved went already.
#define FROM_SAVING_WENT (UINT64_C(1) << 63U)

_Static_assert(BLK_TOGETHER_MESSAGE_BYTES_MIN >=
                   BK_WIRE_HEAD_BYTES_MAX + BK_WIRE_EDIT_BYTES_MAX + TEXT_BYTES_MIN,
    "an edit always fits");

// A message of edits. Its edits are written where they are if it names as many people as it can,
// and at the end they go next to its head.
typedef struct send_message {
    bk_wire_writer body;
    uint32_t people_count;
    uint16_t people[BK_WIRE_PEOPLE_MAX];
} send_message;

// Nobody takes a longer message.
static uint32_t send_room(uint64_t message_max) {
    BK_ASSERT(message_max >= BLK_TOGETHER_MESSAGE_BYTES_MIN);
    return message_max > UINT32_MAX / 2U ? UINT32_MAX / 2U : (uint32_t)message_max;
}

static send_message send_open(uint8_t *message, uint64_t message_max) {
    BK_ASSERT(message != NULL);
    return (send_message){.body = {
                              .bytes = message,
                              .size = send_room(message_max),
                              .at = BK_WIRE_HEAD_BYTES_MAX,
                          }};
}

// The place of a person in the message. BK_WIRE_NOBODY if there is none left.
static uint32_t send_person(send_message *message, uint16_t person) {
    BK_ASSERT(person != BK_PERSON_NONE);
    BK_ASSERT(message->people_count <= BK_WIRE_PEOPLE_MAX);
    for (uint32_t index = 0; index < message->people_count; index += 1) {
        if (message->people[index] == person) return index;
    }
    if (message->people_count == BK_WIRE_PEOPLE_MAX) return BK_WIRE_NOBODY;
    message->people[message->people_count] = person;
    message->people_count += 1;
    return message->people_count - 1U;
}

static uint32_t send_close(const blk_together *together, send_message *message) {
    uint8_t *bytes = message->body.bytes;
    BK_ASSERT(message->people_count > 0);
    BK_ASSERT(message->body.at > BK_WIRE_HEAD_BYTES_MAX);
    bk_wire_writer head = {.bytes = bytes, .size = BK_WIRE_HEAD_BYTES_MAX};
    bk_wire_write_head(&head, BK_WIRE_EDITS, together->session);
    bk_wire_write(&head, message->people_count);
    for (uint32_t index = 0; index < message->people_count; index += 1) {
        bk_wire_write_long(&head, together->people.numbers[message->people[index]]);
    }
    const uint32_t size = message->body.at - BK_WIRE_HEAD_BYTES_MAX;
    bk_memory_move(&bytes[head.at], &bytes[BK_WIRE_HEAD_BYTES_MAX], size);
    return head.at + size;
}

// How much of a text, from one count, has its keys in a row, and the first one of them.
static uint32_t send_text_size(
    const blk_together *together, uint16_t person, uint32_t count, uint32_t size, uint32_t *key) {
    const bk_runs *runs = &together->letters.runs;
    uint32_t run = bk_runs_find(runs, person, count);
    BK_ASSERT(run != BK_RUN_NONE);
    BK_ASSERT(size > 0);
    *key = runs->all[run].key + (count - runs->all[run].count);
    uint32_t done = 0;
    while (done < size) {
        const bk_run *self = &runs->all[run];
        const uint32_t inside = count + done - self->count;
        if (self->key + inside != *key + done) break;
        done += self->size - inside;
        run = bk_runs_next(runs, BK_RUNS_NAMES, run);
    }
    return done < size ? done : size;
}

static void send_text(const blk_together *together, bk_wire_writer *body, uint16_t person,
    uint32_t count, uint32_t size) {
    const bk_written *letters = &together->letters;
    BK_ASSERT(size <= body->size - body->at);
    uint32_t done = 0;
    while (done < size) {
        const uint32_t run = bk_runs_find(&letters->runs, person, count + done);
        BK_ASSERT(run != BK_RUN_NONE);
        const bk_run *self = &letters->runs.all[run];
        const uint32_t inside = count + done - self->count;
        const uint32_t rest = self->size - inside;
        const uint32_t part = rest < size - done ? rest : size - done;
        bk_written_read(letters, run, inside, &body->bytes[body->at], part);
        body->at += part;
        done += part;
    }
}

// The largest cut of a text that is between two letters.
static uint32_t send_text_cut(
    const blk_together *together, uint16_t person, uint32_t count, uint32_t size) {
    const bk_written *letters = &together->letters;
    const uint32_t run = bk_runs_find(&letters->runs, person, count + size);
    BK_ASSERT(run != BK_RUN_NONE);
    const uint32_t inside = count + size - letters->runs.all[run].count;
    const uint32_t start = bk_written_start_before(letters, run, inside);
    BK_ASSERT(inside - start < size);
    return size - (inside - start);
}

// The first letters of a text that go in a message: as many as fit with their keys in a row.
static void send_text_measure(
    const blk_together *together, const bk_entry *entry, uint32_t room, bk_wire_edit *edit) {
    BK_ASSERT(room >= TEXT_BYTES_MIN);
    // One more than what fits is enough to know that it is cut. The rest may be all of a session,
    // and it would be looked at again for each message.
    const uint32_t most = edit->size > room ? room + 1U : edit->size;
    const uint32_t size = send_text_size(together, entry->person, edit->count, most, &edit->key);
    BK_ASSERT(size > 0);
    edit->size = size;
    if (size > room) edit->size = send_text_cut(together, entry->person, edit->count, room);
    const bool goes_on = edit->count > entry->count;
    if (goes_on) edit->other_count = edit->count - 1U;
    if (edit->other != edit->person || edit->other_count + 1U != edit->count) return;
    const bk_runs *runs = &together->letters.runs;
    const bk_run *before = &runs->all[bk_runs_find(runs, entry->person, edit->other_count)];
    const uint32_t key = before->key + (edit->other_count - before->count);
    edit->is_after_own = key + 1U == edit->key;
}

// Some of an entry, from one of its things on. Answers how many went, or zero if nothing fits.
static uint32_t send_entry(
    const blk_together *together, send_message *message, const bk_entry *entry, uint32_t from) {
    bk_wire_writer *body = &message->body;
    const uint32_t room = body->size - body->at;
    if (room < BK_WIRE_EDIT_BYTES_MAX + TEXT_BYTES_MIN) return 0;
    const uint32_t before = message->people_count;
    bk_wire_edit edit = {.kind = entry->kind,
        .person = send_person(message, entry->person),
        .count = entry->count + from,
        .size = entry->size - from,
        .other = BK_WIRE_NOBODY,
        .other_count = entry->other_count + from,
        .starts = from == 0 && (entry->flags & BK_ENTRY_STARTS) != 0};
    const bool is_write = entry->kind == BK_ENTRY_WRITE;
    const uint16_t other = is_write && from > 0 ? entry->person : entry->other;
    if (edit.person == BK_WIRE_NOBODY) return 0;
    if (other != BK_PERSON_NONE) {
        edit.other = send_person(message, other);
        if (edit.other == BK_WIRE_NOBODY) {
            message->people_count = before; // Who does it may have come in only for this.
            return 0;
        }
    }
    if (is_write) send_text_measure(together, entry, room - BK_WIRE_EDIT_BYTES_MAX, &edit);
    bk_wire_write_edit(body, &edit);
    if (is_write) send_text(together, body, entry->person, edit.count, edit.size);
    return bk_entry_is_turn(entry) ? 1U : edit.size;
}

blk_result blk_together_send(
    blk_together *together, uint8_t *message, uint64_t message_max, uint64_t *message_bytes) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(message_bytes != NULL);
    *message_bytes = 0;
    if (message == NULL || message_max < BLK_TOGETHER_MESSAGE_BYTES_MIN) return BLK_INVALID;
    bk_own *own = &together->own;
    const uint32_t seen = together->people.all[together->me].seen;
    BK_ASSERT(own->sent <= seen);
    if (own->sent == seen) {
        if (!bk_saved_is_unsent(together)) return BLK_NOTHING_TO_DO;
        *message_bytes = bk_saved_write(together, message, send_room(message_max));
        together->saving.is_unsent = false;
        return *message_bytes > 0 ? BLK_OK : BLK_NOTHING_TO_DO;
    }
    send_message sending = send_open(message, message_max);
    while (own->sent < seen) {
        const bk_entry *entry = &together->edits.all[bk_edits_find(
            &together->edits, &together->people, together->me, own->sent)];
        const uint32_t went = send_entry(together, &sending, entry, own->sent - entry->count);
        if (went == 0) break;
        own->sent += went;
    }
    *message_bytes = send_close(together, &sending);
    return BLK_OK;
}

// How much of each one another copy has.
static bool send_theirs(blk_together *together, const uint8_t *seen, uint64_t seen_bytes) {
    bk_people *people = &together->people;
    BK_ASSERT(people->count <= people->count_max);
    for (uint32_t index = 0; index < people->count; index += 1) people->theirs[index] = 0;
    if (seen_bytes == 0) return true;
    if (seen == NULL) return false;
    if (bk_wire_check(seen, seen_bytes, together->session) != BK_WIRE_SEEN) return false;
    const bk_wire_head head = bk_wire_head_read(seen, (uint32_t)seen_bytes);
    bk_wire_reader reader = {.bytes = seen, .size = (uint32_t)seen_bytes, .at = head.body_at};
    for (uint32_t index = 0; index < head.people_count; index += 1) {
        const uint32_t count = bk_wire_read(&reader);
        const uint16_t person = bk_people_find(people, bk_wire_person(seen, &head, index));
        if (person != BK_PERSON_NONE) people->theirs[person] = count;
    }
    BK_ASSERT(!reader.is_wrong);
    return true;
}

// Where a message goes on in the list of edits.
typedef struct send_place {
    uint64_t index;
    uint32_t inside; // How much of that entry went.
} send_place;

// As much as fits of what somebody does not have, by `people.theirs`.
static void send_missing(const blk_together *together, send_message *message, send_place *place) {
    const bk_edits *edits = &together->edits;
    BK_ASSERT(place->index <= edits->count);
    while (place->index < edits->count) {
        const bk_entry *entry = &edits->all[place->index];
        const uint32_t theirs = together->people.theirs[entry->person];
        const uint32_t things = bk_entry_end(entry) - entry->count;
        if (theirs > entry->count && theirs - entry->count > place->inside) {
            place->inside = theirs - entry->count;
        }
        if (place->inside < things) {
            const uint32_t went = send_entry(together, message, entry, place->inside);
            if (went == 0) return;
            place->inside += went;
        }
        if (place->inside < things) continue;
        *place = (send_place){.index = place->index + 1U};
    }
    BK_ASSERT(place->inside == 0);
}

blk_result blk_together_missing(blk_together *together, blk_piece seen, uint64_t *from,
    uint8_t *message, uint64_t message_max, uint64_t *message_bytes) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(message_bytes != NULL);
    *message_bytes = 0;
    if (from == NULL || message == NULL) return BLK_INVALID;
    if (message_max < BLK_TOGETHER_MESSAGE_BYTES_MIN) return BLK_INVALID;
    uint64_t went = *from & FROM_SAVING_WENT;
    send_place place = {.index = (*from ^ went) >> 32U, .inside = (uint32_t)*from};
    if (place.index > together->edits.count) return BLK_INVALID;
    if (place.index == together->edits.count && place.inside > 0) return BLK_INVALID;
    if (!send_theirs(together, seen.text, seen.text_bytes)) return BLK_INVALID;
    send_message sending = send_open(message, message_max);
    send_missing(together, &sending, &place);
    if (sending.people_count > 0) {
        *message_bytes = send_close(together, &sending);
    } else if (went == 0) {
        // Nobody says whether they have it, so it goes always, after the edits.
        *message_bytes = bk_saved_write(together, message, send_room(message_max));
        if (*message_bytes > 0) went = FROM_SAVING_WENT;
    }
    *from = went | (place.index << 32U) | place.inside;
    return *message_bytes > 0 ? BLK_OK : BLK_NOTHING_TO_DO;
}

blk_result blk_together_seen(
    const blk_together *together, uint8_t *message, uint64_t message_max, uint64_t *message_bytes) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(message_bytes != NULL);
    const bk_people *people = &together->people;
    *message_bytes = BK_WIRE_HEAD_BYTES + BK_WIRE_NUMBER_BYTES_MAX +
                     ((8U + BK_WIRE_NUMBER_BYTES_MAX) * (uint64_t)people->count);
    if (message == NULL || message_max < *message_bytes) return BLK_LIMIT_REACHED;
    bk_wire_writer writer = {.bytes = message, .size = (uint32_t)*message_bytes};
    bk_wire_write_head(&writer, BK_WIRE_SEEN, together->session);
    bk_wire_write(&writer, people->count);
    for (uint32_t index = 0; index < people->count; index += 1) {
        bk_wire_write_long(&writer, people->numbers[index]);
    }
    for (uint32_t index = 0; index < people->count; index += 1) {
        bk_wire_write(&writer, people->all[index].seen);
    }
    *message_bytes = writer.at;
    return BLK_OK;
}
