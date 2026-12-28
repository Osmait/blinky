// The cursors of the others. They are kept as letters, so they follow the text without being
// changed.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "together/app_structs.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/people.h"
#include "together/runs.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_TOGETHER_NAME_BYTES_MAX == BK_WIRE_NAME_BYTES_MAX, "the same limit");

// Writing ----------------------------------------------------------------------------------------

// The people that a message names, and its cursors, before they are written.
typedef struct cursors_people {
    uint32_t count;
    uint16_t all[BK_WIRE_PEOPLE_MAX];
} cursors_people;

// The first end of a selection stays with the letter after it, as in the editor of its owner. The
// other end, and a cursor, stay with the one before.
static bool cursors_goes_before(const blk_selection *selection, bool is_anchor) {
    const uint64_t place = is_anchor ? selection->anchor : selection->cursor;
    const uint64_t other = is_anchor ? selection->cursor : selection->anchor;
    BK_ASSERT(place <= UINT32_MAX);
    BK_ASSERT(other <= UINT32_MAX);
    return place < other;
}

// A place of the document as the letter before it, or after it if the place is before that one,
// from a run. It is the start with BK_PERSON_NONE.
static uint16_t cursors_letter(
    const blk_together *together, uint64_t place, bool is_before, uint32_t *count) {
    const bk_runs *runs = &together->letters.runs;
    BK_ASSERT(place + (is_before ? 1U : 0U) <= bk_runs_shown(runs));
    *count = 0;
    if (place == 0 && !is_before) return BK_PERSON_NONE;
    uint32_t inside = 0;
    const uint32_t run = bk_runs_holding(
        runs, is_before ? (uint32_t)place : (uint32_t)place - 1U, &inside);
    BK_ASSERT(run != BK_RUN_NONE);
    *count = runs->all[run].count + inside;
    return runs->all[run].person;
}

static bool cursors_name(cursors_people *people, uint16_t person) {
    BK_ASSERT(people->count > 0);
    BK_ASSERT(people->count <= BK_WIRE_PEOPLE_MAX);
    if (person == BK_PERSON_NONE) return true;
    for (uint32_t index = 0; index < people->count; index += 1) {
        if (people->all[index] == person) return true;
    }
    if (people->count == BK_WIRE_PEOPLE_MAX) return false;
    people->all[people->count] = person;
    people->count += 1;
    return true;
}

static uint32_t cursors_index(const cursors_people *people, uint16_t person) {
    if (person == BK_PERSON_NONE) return 0;
    uint32_t index = 0;
    while (people->all[index] != person) {
        index += 1;
        BK_ASSERT(index < people->count);
    }
    BK_ASSERT(index < people->count);
    return index + 1U;
}

// How many selections go in a message, and the people that they name.
static uint32_t cursors_gather(const blk_together *together, const blk_selection *selections,
    uint32_t count, uint64_t message_max, cursors_people *people) {
    BK_ASSERT(message_max >= BLK_TOGETHER_MESSAGE_BYTES_MIN);
    BK_ASSERT(people->count == 1);
    // Each place takes two numbers. The people take the most that they can.
    uint64_t room = message_max - BK_WIRE_HEAD_BYTES_MAX - BK_WIRE_NAME_BYTES_MAX -
                    (3U * (uint64_t)BK_WIRE_NUMBER_BYTES_MAX);
    room /= 4U * (uint64_t)BK_WIRE_NUMBER_BYTES_MAX;
    if (count > together->limits.selections_max) count = together->limits.selections_max;
    if (count > room) count = (uint32_t)room;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_selection *one = &selections[index];
        uint32_t unused = 0;
        const uint16_t anchor = cursors_letter(
            together, one->anchor, cursors_goes_before(one, true), &unused);
        const uint16_t cursor = cursors_letter(
            together, one->cursor, cursors_goes_before(one, false), &unused);
        if (!cursors_name(people, anchor) || !cursors_name(people, cursor)) return index;
    }
    return count;
}

static bool cursors_are_good(
    const blk_together *together, const blk_selection *selections, uint32_t count) {
    const uint64_t text_bytes = bk_runs_shown(&together->letters.runs);
    BK_ASSERT(count == 0 || selections != NULL);
    bool are_good = true;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_selection *selection = &selections[index];
        are_good = are_good && selection->anchor <= text_bytes && selection->cursor <= text_bytes;
    }
    return are_good;
}

static void cursors_write_place(const blk_together *together, const cursors_people *people,
    const blk_selection *selection, bool is_anchor, bk_wire_writer *writer) {
    const uint64_t place = is_anchor ? selection->anchor : selection->cursor;
    const bool is_before = cursors_goes_before(selection, is_anchor);
    uint32_t count = 0;
    const uint16_t person = cursors_letter(together, place, is_before, &count);
    BK_ASSERT(writer->at < writer->size);
    BK_ASSERT(person != BK_PERSON_NONE || !is_before);
    bk_wire_write(writer, cursors_index(people, person) + (is_before ? people->count : 0));
    if (person != BK_PERSON_NONE) bk_wire_write(writer, count);
    BK_ASSERT(writer->at <= writer->size);
}

static void cursors_write_head(
    blk_together *together, const cursors_people *people, bk_wire_writer *writer) {
    BK_ASSERT(people->count > 0);
    BK_ASSERT(people->all[0] == together->me);
    bk_wire_write_head(writer, BK_WIRE_CURSORS, together->session);
    bk_wire_write(writer, people->count);
    for (uint32_t index = 0; index < people->count; index += 1) {
        bk_wire_write_long(writer, together->people.numbers[people->all[index]]);
    }
    together->own.cursors_count += 1;
    bk_wire_write(writer, together->own.cursors_count);
}

blk_result blk_together_cursors_write(blk_together *together, const blk_together_cursors *cursors,
    uint8_t *message, uint64_t message_max, uint64_t *message_bytes) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(message_bytes != NULL);
    *message_bytes = 0;
    blk_together_cursors given;
    const blk_result known = bk_app_together_cursors_read(&given, cursors);
    if (known != BLK_OK) return known;
    if (message == NULL || message_max < BLK_TOGETHER_MESSAGE_BYTES_MIN) return BLK_INVALID;
    if (given.name_bytes > BLK_TOGETHER_NAME_BYTES_MAX) return BLK_LIMIT_REACHED;
    const uint32_t name_bytes = (uint32_t)given.name_bytes;
    if (name_bytes > 0 && (given.name == NULL || !bk_utf8_is_valid(given.name, name_bytes))) {
        return BLK_INVALID;
    }
    if (given.selections == NULL && given.count > 0) return BLK_INVALID;
    if (!cursors_are_good(together, given.selections, given.count)) return BLK_INVALID;
    cursors_people people = {.count = 1, .all = {together->me}};
    const uint32_t count = cursors_gather(
        together, given.selections, given.count, message_max, &people);
    bk_wire_writer writer = {.bytes = message,
        .size = message_max > UINT32_MAX / 2U ? UINT32_MAX / 2U : (uint32_t)message_max};
    cursors_write_head(together, &people, &writer);
    bk_wire_write(&writer, name_bytes);
    bk_wire_write_bytes(&writer, given.name, name_bytes);
    bk_wire_write(&writer, count);
    for (uint32_t index = 0; index < count; index += 1) {
        cursors_write_place(together, &people, &given.selections[index], true, &writer);
        cursors_write_place(together, &people, &given.selections[index], false, &writer);
    }
    *message_bytes = writer.at;
    return BLK_OK;
}

// Taking -----------------------------------------------------------------------------------------

static uint32_t cursors_find(const blk_together *together, uint64_t person) {
    BK_ASSERT(together->present_count <= together->limits.present_max);
    uint32_t index = 0;
    while (index < together->present_count && together->present[index].person != person) index += 1;
    BK_ASSERT(index <= together->present_count);
    return index;
}

blk_result bk_present_take(blk_together *together, const uint8_t *bytes, uint32_t size) {
    const bk_wire_head head = bk_wire_head_read(bytes, size);
    BK_ASSERT(head.kind == BK_WIRE_CURSORS);
    BK_ASSERT(head.people_count > 0);
    const uint64_t person = bk_wire_person(bytes, &head, 0);
    bk_wire_reader reader = {.bytes = bytes, .size = size, .at = head.body_at};
    const uint32_t count = bk_wire_read(&reader);
    if (person == together->people.numbers[together->me]) return BLK_NOTHING_TO_DO;
    const uint32_t index = cursors_find(together, person);
    if (index == together->limits.present_max) {
        together->full = BK_FULL_PRESENT;
        return BLK_LIMIT_REACHED;
    }
    bk_present *present = &together->present[index];
    if (index == together->present_count) {
        together->present_count += 1;
    } else if (count <= present->count) {
        return BLK_NOTHING_TO_DO;
    }
    present->person = person;
    present->count = count;
    present->name_bytes = bk_wire_read(&reader);
    bk_memory_copy(
        present->name, bk_wire_read_bytes(&reader, present->name_bytes), present->name_bytes);
    uint32_t selections = bk_wire_read(&reader);
    if (selections > together->limits.selections_max) selections = together->limits.selections_max;
    present->selections_count = selections;
    for (uint32_t place = 0; place < 2U * selections; place += 1) {
        const uint32_t who = bk_wire_read(&reader);
        bk_letter_name *name = &present->names[place];
        *name = (bk_letter_name){.person = 0};
        if (who == 0) continue;
        name->is_before = who > head.people_count ? 1U : 0U;
        name->person = bk_wire_person(bytes, &head, (who - 1U) % head.people_count);
        name->count = bk_wire_read(&reader);
    }
    BK_ASSERT(!reader.is_wrong);
    return BLK_OK;
}

// Where a cursor is now. False if its letter is not here.
static bool cursors_place(
    const blk_together *together, const bk_letter_name *name, uint64_t *place) {
    const bk_written *letters = &together->letters;
    *place = 0;
    if (name->person == 0) return true;
    const uint16_t person = bk_people_find(&together->people, name->person);
    if (person == BK_PERSON_NONE) return false;
    const uint32_t run = bk_runs_find(&letters->runs, person, name->count);
    if (run == BK_RUN_NONE) return false;
    const bk_run *self = &letters->runs.all[run];
    const uint32_t inside = name->count - self->count + 1U - name->is_before;
    BK_ASSERT(inside <= self->size);
    *place = bk_runs_place(&letters->runs, run);
    if (self->shown == 0) return true;
    *place += inside < self->shown ? bk_written_start_before(letters, run, inside) : self->shown;
    BK_ASSERT(*place <= bk_runs_shown(&letters->runs));
    return true;
}

blk_result blk_together_present_get(
    const blk_together *together, uint32_t index, blk_together_present *present) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(present != NULL);
    const blk_result known = bk_app_together_present_fits(present);
    if (known != BLK_OK) return known;
    if (index >= together->present_count) return BLK_NOTHING_TO_DO;
    const bk_present *self = &together->present[index];
    const blk_together_present answer = {.name_bytes = self->name_bytes,
        .person = self->person,
        .name = self->name,
        .selections = self->selections_count};
    bk_app_together_present_write(present, &answer);
    return BLK_OK;
}

uint32_t blk_together_selections(const blk_together *together, uint32_t index,
    blk_selection *selections, uint32_t selections_max) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(selections != NULL || selections_max == 0);
    if (index >= together->present_count) return 0;
    const bk_present *self = &together->present[index];
    uint32_t count = 0;
    for (uint32_t at = 0; at < self->selections_count; at += 1) {
        const bk_letter_name *names = &self->names[2U * (uint64_t)at];
        blk_selection selection = {.anchor = 0};
        if (!cursors_place(together, &names[0], &selection.anchor)) continue;
        if (!cursors_place(together, &names[1], &selection.cursor)) continue;
        if (count < selections_max) selections[count] = selection;
        count += 1;
    }
    return count;
}

blk_result blk_together_gone(blk_together *together, uint64_t person) {
    BK_ASSERT(together != NULL);
    const uint32_t index = cursors_find(together, person);
    if (index == together->present_count) return BLK_NOTHING_TO_DO;
    // The last one takes its place, with its room for names.
    bk_present *last = &together->present[together->present_count - 1U];
    bk_present *gone = &together->present[index];
    bk_letter_name *names = gone->names;
    *gone = *last;
    last->names = names;
    together->present_count -= 1;
    BK_ASSERT(together->present_count < together->limits.present_max);
    return BLK_OK;
}
