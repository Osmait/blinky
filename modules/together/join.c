// Puts what the others did in the runs. The form of a message was checked, and nothing else: here
// it is seen whether it makes sense.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "together/edits.h"
#include "together/inbox.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/people.h"
#include "together/runs.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BK_WIRE_WRITE == BK_ENTRY_WRITE, "the same numbers");
_Static_assert(BK_WIRE_DELETE == BK_ENTRY_DELETE, "the same numbers");
_Static_assert(BK_WIRE_OFF == BK_ENTRY_OFF, "the same numbers");
_Static_assert(BK_WIRE_ON == BK_ENTRY_ON, "the same numbers");

/// A text that is longer than this is more than one piece of work.
#define TEXT_BYTES_OF_WORK 4096U

// An edit of a message, with the people of here.
typedef struct join_edit {
    bk_wire_edit wire;
    uint16_t person;
    uint16_t other; // BK_PERSON_NONE if nobody is, or if they are not here yet.
    uint32_t done;  // How many of its things are here already.
} join_edit;

static uint32_t join_things(const bk_wire_edit *edit) {
    BK_ASSERT(edit->size > 0);
    BK_ASSERT(edit->kind <= BK_WIRE_ON);
    return edit->kind == BK_WIRE_WRITE || edit->kind == BK_WIRE_DELETE ? edit->size : 1U;
}

blk_result bk_join_look(const blk_together *together, const uint8_t *bytes, uint32_t size) {
    const bk_people *people = &together->people;
    const bk_wire_head head = bk_wire_head_read(bytes, size);
    BK_ASSERT(head.kind == BK_WIRE_EDITS);
    BK_ASSERT(head.people_count <= BK_WIRE_PEOPLE_MAX);
    uint16_t indexes[BK_WIRE_PEOPLE_MAX];
    for (uint32_t index = 0; index < head.people_count; index += 1) {
        indexes[index] = bk_people_find(people, bk_wire_person(bytes, &head, index));
    }
    bk_wire_reader reader = {.bytes = bytes, .size = size, .at = head.body_at};
    bool is_known = true;
    while (reader.at < size) {
        const bk_wire_edit edit = bk_wire_read_edit(&reader);
        const uint16_t person = indexes[edit.person];
        const uint32_t seen = person == BK_PERSON_NONE ? 0 : people->all[person].seen;
        if (edit.count + join_things(&edit) <= seen) continue;
        if (person == together->me) return BLK_INVALID;
        is_known = false;
    }
    return is_known ? BLK_NOTHING_TO_DO : BLK_OK;
}

// Writing ----------------------------------------------------------------------------------------

// Where a text goes.
typedef struct join_place {
    uint32_t before; // The run with the letter before, or BK_RUN_NONE.
    uint32_t inside; // Which byte of it.
    uint32_t key;    // Of the text.
} join_place;

static bk_joined join_place_find(
    const blk_together *together, const join_edit *edit, join_place *place) {
    const bk_written *letters = &together->letters;
    const bk_wire_edit *wire = &edit->wire;
    // What goes on from the first part of the same text is after its last letter.
    const bool goes_on = edit->done > 0 || wire->is_after_own;
    *place = (join_place){.before = BK_RUN_NONE, .key = wire->key + edit->done};
    if (!goes_on && wire->other == BK_WIRE_NOBODY) {
        return place->key <= letters->total + 1U ? BK_JOINED_ALL : BK_JOINED_EARLY;
    }
    const uint16_t other = goes_on ? edit->person : edit->other;
    const uint32_t count = goes_on ? wire->count + edit->done - 1U : wire->other_count;
    if (other == BK_PERSON_NONE || count >= together->people.all[other].seen) {
        return BK_JOINED_EARLY;
    }
    place->before = bk_runs_find(&letters->runs, other, count);
    if (place->before == BK_RUN_NONE) return BK_JOINED_WRONG; // It is not a letter.
    const bk_run *run = &letters->runs.all[place->before];
    place->inside = count - run->count;
    if (!bk_written_is_start(letters, place->before, place->inside + 1U)) return BK_JOINED_WRONG;
    const uint32_t key = run->key + place->inside;
    if (wire->is_after_own) place->key = key + 1U;
    if (place->key <= key) return BK_JOINED_WRONG;
    // Who wrote it had seen as many letters as that, so some of them did not come yet.
    return place->key <= letters->total + 1U ? BK_JOINED_ALL : BK_JOINED_EARLY;
}

// Whether the last run before a place, which is of the same person, takes a text too.
static bool join_goes_on(
    const bk_written *letters, const join_place *place, uint16_t person, uint32_t count) {
    if (place->before == BK_RUN_NONE) return false;
    const bk_run *run = &letters->runs.all[place->before];
    if (run->person != person || place->inside + 1U != run->size) return false;
    if (run->count + run->size != count || run->key + run->size != place->key) return false;
    if (run->hiders > 0 || (run->flags & (BK_RUN_OFF | BK_RUN_KEPT)) != 0) return false;
    BK_ASSERT(run->shown <= run->size);
    return (run->flags & BK_RUN_NEW) == 0 || run->text + run->size == letters->fresh_bytes;
}

// Whether a letter of the same person has the place of a text already. It is seen before a run is
// cut, as nothing would join it again: the rest of that run is the first thing after the place.
static bool join_is_twice(const bk_runs *runs, const join_place *place, bk_rank rank) {
    BK_ASSERT(rank.key == place->key);
    if (place->before != BK_RUN_NONE) {
        const bk_run *run = &runs->all[place->before];
        const bk_rank rest = {.key = run->key + place->inside + 1U, .person = run->person};
        BK_ASSERT(rest.key <= rank.key);
        if (place->inside + 1U < run->size && !bk_rank_is_less(runs, rank, rest)) {
            return rest.key == rank.key && rest.person == rank.person;
        }
    }
    const uint32_t next = bk_runs_not_before(runs, place->before, rank);
    if (next == BK_RUN_NONE) return false;
    return runs->all[next].key == rank.key && runs->all[next].person == rank.person;
}

// Puts some bytes of a person in their place. There is room for them.
static bool join_text(bk_written *letters, const join_place *place, uint16_t person, uint32_t count,
    const uint8_t *text, uint32_t size) {
    bk_runs *runs = &letters->runs;
    BK_ASSERT(size <= letters->fresh_max - letters->fresh_bytes);
    BK_ASSERT(bk_runs_free(runs) >= 2);
    const bk_rank rank = {.key = place->key, .person = person};
    if (join_is_twice(runs, place, rank)) return false;
    // The rest of a run that is cut has the next key, and it is seen as one more.
    const bool is_inside = place->before != BK_RUN_NONE &&
                           place->inside + 1U < runs->all[place->before].size;
    if (is_inside) (void)bk_written_cut(letters, place->before, place->inside + 1U);
    const uint32_t next = bk_runs_not_before(runs, place->before, rank);
    const uint32_t before = bk_runs_before(runs, BK_RUNS_TEXT, next);
    bk_memory_copy(&letters->fresh[letters->fresh_bytes], text, size);
    if (before == place->before && join_goes_on(letters, place, person, count)) {
        bk_run *run = &runs->all[before];
        // The start of the run is in the document, so its text would start before the fresh one.
        run->text = letters->fresh_bytes - run->size;
        run->flags |= BK_RUN_NEW;
        run->size += size;
        bk_written_settle(letters, before);
    } else {
        const uint32_t added = bk_runs_add(runs, before,
            &(bk_run){.key = place->key,
                .count = count,
                .size = size,
                .text = letters->fresh_bytes,
                .person = person,
                .flags = BK_RUN_NEW});
        bk_written_settle(letters, added);
    }
    letters->fresh_bytes += size;
    letters->total += size;
    return true;
}

static bk_joined join_full(blk_together *together, uint32_t full) {
    BK_ASSERT(full != BK_FULL_NONE);
    BK_ASSERT(full <= BK_FULL_PRESENT);
    together->full = full;
    return BK_JOINED_FULL;
}

static bk_joined join_write(blk_together *together, join_edit *edit, uint32_t *work) {
    bk_written *letters = &together->letters;
    const bk_wire_edit *wire = &edit->wire;
    join_place place;
    const bk_joined found = join_place_find(together, edit, &place);
    if (found != BK_JOINED_ALL) return found;
    const uint8_t *text = &wire->text[edit->done];
    uint32_t size = wire->size - edit->done;
    BK_ASSERT(size > 0);
    if (bk_utf8_is_tail(text[0])) return BK_JOINED_WRONG;
    if (size > UINT32_MAX - 2U - letters->total) return join_full(together, BK_FULL_COUNT);
    if (bk_runs_free(&letters->runs) < 2) return join_full(together, BK_FULL_RUNS);
    if (together->edits.count == together->edits.count_max) {
        return join_full(together, BK_FULL_EDITS);
    }
    const uint32_t room = letters->fresh_max - letters->fresh_bytes;
    if (size > room) {
        size = room;
        while (size > 0 && bk_utf8_is_tail(text[size])) size -= 1;
        if (size == 0) return BK_JOINED_FRESH;
    }
    const uint32_t count = wire->count + edit->done;
    const bool goes_on = edit->done > 0 || wire->is_after_own;
    if (!join_text(letters, &place, edit->person, count, text, size)) return BK_JOINED_WRONG;
    uint32_t other_count = wire->other == BK_WIRE_NOBODY ? 0 : wire->other_count;
    if (goes_on) other_count = count - 1U;
    const uint32_t flags = (wire->starts && edit->done == 0 ? BK_ENTRY_STARTS : 0U) |
                           (goes_on ? BK_ENTRY_IN_A_ROW : 0U);
    bk_edits_add(&together->edits, &together->people,
        &(bk_entry){.count = count,
            .size = size,
            .other_count = other_count,
            .person = edit->person,
            .other = goes_on ? edit->person : edit->other,
            .kind = BK_ENTRY_WRITE,
            .flags = (uint8_t)flags});
    edit->done += size;
    const uint32_t more = size / TEXT_BYTES_OF_WORK;
    *work -= more < *work ? more : *work;
    return edit->done == wire->size ? BK_JOINED_ALL : BK_JOINED_FRESH;
}

// Deleting and undoing ---------------------------------------------------------------------------

// Whether the next part of a deletion is of letters, and whole ones. It is seen for one run at a
// time, and everybody finds the same.
static uint32_t join_delete_size(const bk_written *letters, const join_edit *edit) {
    const uint32_t count = edit->wire.other_count + edit->done;
    const uint32_t size = edit->wire.size - edit->done;
    const uint32_t run = bk_runs_find(&letters->runs, edit->other, count);
    BK_ASSERT(size > 0);
    if (run == BK_RUN_NONE) return 0;
    const bk_run *self = &letters->runs.all[run];
    const uint32_t inside = count - self->count;
    BK_ASSERT(inside < self->size);
    const uint32_t part = size < self->size - inside ? size : self->size - inside;
    const bool is_whole = bk_written_is_start(letters, run, inside) &&
                          bk_written_is_start(letters, run, inside + part);
    return is_whole ? part : 0;
}

static bk_joined join_delete(blk_together *together, join_edit *edit, uint32_t *work) {
    const bk_wire_edit *wire = &edit->wire;
    if (edit->other == BK_PERSON_NONE) return BK_JOINED_EARLY;
    if (wire->other_count + wire->size > together->people.all[edit->other].seen) {
        return BK_JOINED_EARLY;
    }
    while (edit->done < wire->size) {
        if (*work == 0) return BK_JOINED_WORK;
        if (together->edits.count == together->edits.count_max) {
            return join_full(together, BK_FULL_EDITS);
        }
        const uint32_t part = join_delete_size(&together->letters, edit);
        if (part == 0) return BK_JOINED_WRONG;
        uint32_t full = BK_FULL_NONE;
        const uint32_t done = bk_written_turn(&together->letters, BK_TURN_HIDE,
            (bk_written_part){
                .count = wire->other_count + edit->done, .size = part, .person = edit->other},
            work, &full);
        if (full != BK_FULL_NONE) return join_full(together, full);
        BK_ASSERT(done == part);
        bk_edits_add(&together->edits, &together->people,
            &(bk_entry){.count = wire->count + edit->done,
                .size = part,
                .other_count = wire->other_count + edit->done,
                .person = edit->person,
                .other = edit->other,
                .kind = BK_ENTRY_DELETE,
                .flags = wire->starts && edit->done == 0 ? BK_ENTRY_STARTS : 0U});
        edit->done += part;
    }
    return BK_JOINED_ALL;
}

static bk_joined join_turn(blk_together *together, const join_edit *edit, uint32_t *work) {
    const bk_wire_edit *wire = &edit->wire;
    bk_turn *turn = &together->turn;
    const uint32_t end = wire->other_count + wire->size;
    BK_ASSERT(end <= together->people.all[edit->person].seen);
    if (together->edits.count == together->edits.count_max) {
        return join_full(together, BK_FULL_EDITS);
    }
    if (!turn->is_on) {
        if (!bk_turn_is_good(together, edit->person, wire->other_count, end)) {
            return BK_JOINED_WRONG;
        }
        *turn = bk_turn_open(
            together, edit->person, wire->other_count, end, wire->kind == BK_WIRE_ON);
    }
    BK_ASSERT(turn->person == edit->person);
    uint32_t full = BK_FULL_NONE;
    bk_turn_go(together, turn, work, &full);
    if (full != BK_FULL_NONE) return join_full(together, full);
    if (turn->is_on) return BK_JOINED_WORK;
    bk_edits_add(&together->edits, &together->people,
        &(bk_entry){.count = wire->count,
            .size = wire->size,
            .other_count = wire->other_count,
            .person = edit->person,
            .other = edit->person,
            .kind = (uint8_t)wire->kind});
    return BK_JOINED_ALL;
}

// Messages ---------------------------------------------------------------------------------------

// Who does an edit, who may be new here.
static bk_joined join_person(
    blk_together *together, const uint8_t *bytes, const bk_wire_head *head, join_edit *edit) {
    bk_people *people = &together->people;
    const uint64_t number = bk_wire_person(bytes, head, edit->wire.person);
    edit->person = bk_people_find(people, number);
    edit->other = BK_PERSON_NONE;
    if (edit->wire.other != BK_WIRE_NOBODY) {
        edit->other = bk_people_find(people, bk_wire_person(bytes, head, edit->wire.other));
    }
    if (edit->person != BK_PERSON_NONE) return BK_JOINED_ALL;
    if (edit->wire.count > 0) return BK_JOINED_EARLY;
    // Only a text or a deletion may be the first thing of somebody, as it was checked.
    BK_ASSERT(edit->wire.kind == BK_WIRE_WRITE || edit->wire.kind == BK_WIRE_DELETE);
    if (people->count == people->count_max) return join_full(together, BK_FULL_PEOPLE);
    edit->person = bk_people_add(people, number);
    return BK_JOINED_ALL;
}

static bk_joined join_edit_do(blk_together *together, join_edit *edit, uint32_t *work) {
    const bk_wire_edit *wire = &edit->wire;
    const uint32_t seen = together->people.all[edit->person].seen;
    BK_ASSERT(*work > 0);
    if (wire->count + join_things(wire) <= seen) return BK_JOINED_ALL;
    if (edit->person == together->me) return BK_JOINED_WRONG;
    if (wire->count > seen) return BK_JOINED_EARLY;
    // An undo that is half done goes on before anything else.
    BK_ASSERT(!together->turn.is_on || together->turn.person == edit->person);
    edit->done = seen - wire->count;
    BK_ASSERT(edit->done < join_things(wire));
    if (wire->kind == BK_WIRE_WRITE) return join_write(together, edit, work);
    if (wire->kind == BK_WIRE_DELETE) return join_delete(together, edit, work);
    return join_turn(together, edit, work);
}

bk_joined bk_join(blk_together *together, bk_message *message, uint32_t *work) {
    const uint8_t *bytes = &together->inbox.bytes[message->start];
    const bk_wire_head head = bk_wire_head_read(bytes, message->size);
    BK_ASSERT(head.kind == BK_WIRE_EDITS);
    bk_wire_reader reader = {.bytes = bytes, .size = message->size, .at = head.body_at};
    if (message->at > 0) reader.at = message->at;
    while (reader.at < message->size) {
        message->at = reader.at;
        // Reading it takes one, and what it does takes one at least.
        if (*work < 2) {
            *work = 0;
            return BK_JOINED_WORK;
        }
        *work -= 1;
        join_edit edit = {.wire = bk_wire_read_edit(&reader)};
        BK_ASSERT(!reader.is_wrong);
        bk_joined joined = join_person(together, bytes, &head, &edit);
        if (joined == BK_JOINED_ALL) {
            joined = join_edit_do(together, &edit, work);
            // Who did nothing that makes sense is nobody yet, and takes no place of the others.
            const bk_people *people = &together->people;
            const bool is_new = edit.person != together->me && people->all[edit.person].seen == 0;
            BK_ASSERT(!is_new || joined != BK_JOINED_ALL);
            if (is_new) bk_people_take_back(&together->people);
        }
        if (joined != BK_JOINED_ALL) return joined;
    }
    return BK_JOINED_ALL;
}
