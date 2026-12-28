// What the person of this copy does in the document: the functions of its author.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/assert.h"
#include "together/edits.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/people.h"
#include "together/runs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Of one change: both ends of what it deletes, or one of them to write in the middle, and the new
// one.
#define CHANGE_RUNS 3U
// Undo may cut the runs at both ends of its step, and it is an entry too.
#define UNDO_RUNS 2U
#define UNDO_ENTRIES 1U
// How many hidden runs are looked at for a new text. There may be a million of them in one place.
#define LOOKED_RUNS 16U

static uint64_t own_document_bytes(const blk_together *together) {
    BK_ASSERT(together->document != NULL);
    return blk_text_end(blk_document_text(together->document)).byte;
}

static uint32_t own_seen(const blk_together *together) {
    BK_ASSERT(together->me < together->people.count);
    return together->people.all[together->me].seen;
}

static blk_result own_refuse(blk_together *together, uint32_t full) {
    BK_ASSERT(full != BK_FULL_NONE);
    BK_ASSERT(full <= BK_FULL_PRESENT);
    together->full = full;
    return BLK_LIMIT_REACHED;
}

// How many runs an edit deletes, whole or in part. Each one may be an entry. `halves` gets the ones
// of others whose end is not in the document yet: each one is cut there.
static uint32_t own_deleted_runs(
    const blk_together *together, uint64_t start, uint64_t end, uint64_t *halves) {
    const bk_runs *runs = &together->letters.runs;
    BK_ASSERT(end <= bk_runs_shown(runs));
    if (start >= end) return 0;
    uint32_t inside = 0;
    uint32_t run = bk_runs_holding(runs, (uint32_t)start, &inside);
    uint64_t place = start - inside;
    uint32_t count = 0;
    while (place < end) {
        BK_ASSERT(run != BK_RUN_NONE);
        const bk_run *self = &runs->all[run];
        count += self->shown > 0 ? 1U : 0U;
        *halves += self->shown > 0 && self->shown < self->size ? 1U : 0U;
        place += self->shown;
        run = bk_runs_next(runs, BK_RUNS_TEXT, run);
    }
    return count;
}

blk_result bk_own_fits(void *context, const blk_edit *edits, uint32_t count, uint32_t more_edits,
    uint64_t more_written, uint64_t more_deleted) {
    blk_together *together = context;
    BK_ASSERT(edits != NULL || count == 0);
    const bk_written *letters = &together->letters;
    // Somebody else wrote in this document in the name of the others.
    if (bk_runs_shown(&letters->runs) != own_document_bytes(together)) return BLK_INVALID;
    const uint64_t changes = (uint64_t)count + more_edits;
    uint64_t entries = (2U * changes) + UNDO_ENTRIES;
    uint64_t runs = (changes * CHANGE_RUNS) + UNDO_RUNS;
    uint64_t written = more_written;
    uint64_t deleted = more_deleted;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_edit *edit = &edits[index];
        entries += own_deleted_runs(together, edit->start, edit->end, &runs);
        written += edit->text_bytes;
        deleted += edit->end - edit->start;
    }
    if (changes > together->limits.writes_max) return own_refuse(together, BK_FULL_WRITES);
    if (runs > bk_runs_free(&letters->runs)) return own_refuse(together, BK_FULL_RUNS);
    if (entries > together->edits.count_max - together->edits.count) {
        return own_refuse(together, BK_FULL_EDITS);
    }
    // A command that could not be undone is not done.
    if (written + deleted > letters->kept_max - letters->kept_bytes) {
        return own_refuse(together, BK_FULL_KEPT);
    }
    const uint64_t left = UINT32_MAX - 1U - (uint64_t)UNDO_ENTRIES;
    if (own_seen(together) + written + deleted > left || letters->total + written > left) {
        return own_refuse(together, BK_FULL_COUNT);
    }
    return BLK_OK;
}

// Some bytes of the document, which this person takes out. They are hidden from the last one, so
// the places of the ones that are still to be read do not change. Answers the run of the last one,
// or BK_RUN_NONE.
static uint32_t own_delete(blk_together *together, uint32_t start, uint32_t end, bool *starts) {
    bk_written *letters = &together->letters;
    uint32_t taken = BK_RUN_NONE;
    BK_ASSERT(end <= bk_runs_shown(&letters->runs));
    while (end > start) {
        uint32_t last = 0;
        uint32_t run = bk_runs_holding(&letters->runs, end - 1U, &last);
        const uint32_t first = last < end - start ? 0 : last - (end - start) + 1U;
        run = bk_written_cut(letters, run, first);
        const uint32_t size = last + 1U - first;
        if (size < letters->runs.all[run].size) (void)bk_written_cut(letters, run, size);
        bk_run *self = &letters->runs.all[run];
        uint32_t work = 1;
        uint32_t full = BK_FULL_NONE;
        const uint32_t done = bk_written_turn(letters, BK_TURN_HIDE,
            (bk_written_part){.count = self->count, .size = size, .person = self->person}, &work,
            &full);
        BK_ASSERT(done == size);
        self->flags |= BK_RUN_TAKEN;
        self->shown = 0; // The document takes it out after this.
        bk_written_settle(letters, run);
        bk_edits_add(&together->edits, &together->people,
            &(bk_entry){.count = own_seen(together),
                .size = size,
                .other_count = self->count,
                .person = together->me,
                .other = self->person,
                .kind = BK_ENTRY_DELETE,
                .flags = *starts ? BK_ENTRY_STARTS : 0U});
        *starts = false;
        end -= size;
        if (taken == BK_RUN_NONE) taken = run;
    }
    BK_ASSERT(end == start);
    return taken;
}

// Whether a text goes on from a run of this person, as the next letter of a word.
static bool own_goes_on(const blk_together *together, uint32_t before, uint32_t key) {
    if (before == BK_RUN_NONE) return false;
    const bk_run *run = &together->letters.runs.all[before];
    BK_ASSERT(run->size > 0);
    BK_ASSERT(key > run->key);
    return run->person == together->me && run->count + run->size == own_seen(together) &&
           run->key + run->size == key && run->shown == run->size && run->hiders == 0 &&
           (run->flags & (BK_RUN_OFF | BK_RUN_KEPT)) == 0;
}

// The run with the letter that a text at a place of the document goes after, and which one of its
// bytes, or BK_RUN_NONE for the start. It is the one before the place, but what this person took
// out there goes before the text: if undo gives it back, it is in its place, and not after what
// others wrote behind the text since then. `taken` is what this same change took out, or
// BK_RUN_NONE.
static uint32_t own_before(
    const blk_together *together, uint32_t start, uint32_t taken, uint32_t *inside) {
    const bk_runs *runs = &together->letters.runs;
    uint32_t before = taken;
    BK_ASSERT(start <= bk_runs_shown(runs));
    *inside = 0;
    if (taken == BK_RUN_NONE && start > 0) {
        before = bk_runs_holding(runs, start - 1U, inside);
        if (*inside + 1U < runs->all[before].size) return before;
    }
    uint32_t unused = 0;
    const uint32_t seen = start < bk_runs_shown(runs) ? bk_runs_holding(runs, start, &unused)
                                                      : BK_RUN_NONE;
    uint32_t run = bk_runs_before(runs, BK_RUNS_TEXT, seen);
    for (uint32_t looked = 0; looked < LOOKED_RUNS && run != before; looked += 1) {
        BK_ASSERT(run != BK_RUN_NONE);
        const bk_run *self = &runs->all[run];
        const bool is_undone = self->person == together->me && (self->flags & BK_RUN_OFF) != 0;
        if (self->shown == 0 && (is_undone || (self->flags & BK_RUN_TAKEN) != 0)) {
            before = run;
            break;
        }
        run = bk_runs_before(runs, BK_RUNS_TEXT, run);
    }
    if (before != BK_RUN_NONE) *inside = runs->all[before].size - 1U;
    return before;
}

// A text just after a byte of the document, which it will have after this. `taken` is of
// `own_before`.
static void own_write(
    blk_together *together, uint32_t start, uint32_t size, bool starts, uint32_t taken) {
    bk_written *letters = &together->letters;
    bk_runs *runs = &letters->runs;
    BK_ASSERT(start <= bk_runs_shown(runs));
    BK_ASSERT(size > 0);
    bk_entry entry = {.count = own_seen(together),
        .size = size,
        .person = together->me,
        .other = BK_PERSON_NONE,
        .kind = BK_ENTRY_WRITE,
        .flags = starts ? BK_ENTRY_STARTS : 0U};
    uint32_t inside = 0;
    uint32_t key = 0; // Of the letter before.
    const uint32_t before = own_before(together, start, taken, &inside);
    if (before != BK_RUN_NONE) {
        if (inside + 1U < runs->all[before].size) {
            (void)bk_written_cut(letters, before, inside + 1U);
        }
        key = runs->all[before].key + inside;
        entry.other = runs->all[before].person;
        entry.other_count = runs->all[before].count + inside;
    }
    const uint32_t key_before = key;
    // Larger than the one of the letter after too, so that it goes just here, before what others
    // wrote after the same letter.
    const uint32_t next = bk_runs_next(runs, BK_RUNS_TEXT, before);
    if (next != BK_RUN_NONE && runs->all[next].key > key) key = runs->all[next].key;
    if (key == key_before) entry.flags |= BK_ENTRY_IN_A_ROW;
    key += 1U;
    if (own_goes_on(together, before, key)) {
        runs->all[before].size += size;
        runs->all[before].shown += size;
        bk_written_settle(letters, before);
    } else {
        (void)bk_runs_add(runs, before,
            &(bk_run){.key = key,
                .count = entry.count,
                .size = size,
                .shown = size,
                .person = together->me});
    }
    letters->total += size;
    bk_edits_add(&together->edits, &together->people, &entry);
}

uint32_t bk_own_change(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts) {
    blk_together *together = context;
    BK_ASSERT(start <= end);
    BK_ASSERT(!together->own.is_undoing);
    const uint32_t count = own_seen(together);
    bool is_first = starts != 0;
    const uint32_t taken = own_delete(together, (uint32_t)start, (uint32_t)end, &is_first);
    if (written_bytes > 0) {
        own_write(together, (uint32_t)start, (uint32_t)written_bytes, is_first, taken);
    }
    BK_ASSERT(own_seen(together) == count + (end - start) + written_bytes);
    return count;
}

blk_result bk_own_start(blk_together *together, uint32_t text_bytes) {
    BK_ASSERT(own_seen(together) == 0);
    BK_ASSERT(together->letters.runs.count == 0);
    if (text_bytes == 0) return BLK_OK;
    if (text_bytes > UINT32_MAX / 2U) return own_refuse(together, BK_FULL_COUNT);
    own_write(together, 0, text_bytes, false, BK_RUN_NONE);
    BK_ASSERT(bk_runs_shown(&together->letters.runs) == text_bytes);
    return BLK_OK;
}

// Undo
// ---------------------------------------------------------------------------------------------

// Everything as it was before the first call of this step. All of each entry was done, so its cuts
// are there, and what was cut stays cut.
static void own_undo_back(blk_together *together) {
    bk_edits *edits = &together->edits;
    BK_ASSERT(together->own.is_undoing);
    BK_ASSERT(together->own.undo_entry <= edits->count);
    while (edits->count > together->own.undo_entry) {
        const bk_entry entry = edits->all[edits->count - 1U];
        BK_ASSERT(entry.person == together->me);
        uint32_t work = UINT32_MAX;
        uint32_t full = BK_FULL_NONE;
        bk_turn turn = bk_turn_open(together, entry.person, entry.other_count,
            entry.other_count + entry.size, entry.kind == BK_ENTRY_OFF);
        bk_turn_go(together, &turn, &work, &full);
        BK_ASSERT(!turn.is_on);
        bk_edits_take_back(edits, &together->people);
    }
    together->own.is_undoing = false;
}

// Turns some things off or on, all of them or none. The calls before it are for `own_undo_back`.
static bool own_turn(blk_together *together, uint32_t first, uint32_t end, bool is_redo) {
    bk_edits *edits = &together->edits;
    BK_ASSERT(first < end);
    if (edits->count == edits->count_max || own_seen(together) >= UINT32_MAX - 1U) {
        together->full = edits->count == edits->count_max ? BK_FULL_EDITS : BK_FULL_COUNT;
        return false;
    }
    uint32_t work = UINT32_MAX;
    uint32_t full = BK_FULL_NONE;
    bk_turn turn = bk_turn_open(together, together->me, first, end, is_redo);
    bk_turn_go(together, &turn, &work, &full);
    BK_ASSERT(turn.is_on == (full != BK_FULL_NONE));
    if (turn.is_on) {
        together->full = full;
        bk_turn_back(together, &turn, end);
        return false;
    }
    bk_edits_add(edits, &together->people,
        &(bk_entry){.count = own_seen(together),
            .size = end - first,
            .other_count = first,
            .person = together->me,
            .other = together->me,
            .kind = is_redo ? BK_ENTRY_ON : BK_ENTRY_OFF});
    return true;
}

blk_result bk_own_undo(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes) {
    blk_together *together = context;
    bk_own *own = &together->own;
    BK_ASSERT(end <= own_seen(together));
    if (!own->is_undoing) {
        // What the others wrote goes first, or undo would write it as if it was of this person.
        // And the document has to know of all of it, or undo would say that a text of before is
        // back.
        if (!bk_show_is_done(together) || together->has_untold) {
            *missing_bytes = together->missing_bytes;
            return own_refuse(together, BK_FULL_DOCUMENT);
        }
        own->is_undoing = true;
        own->undo_entry = together->edits.count;
    }
    if (!own_turn(together, first, end, (flags & BLK_AUTHOR_REDO) != 0)) {
        own_undo_back(together);
        return BLK_LIMIT_REACHED;
    }
    if ((flags & BLK_AUTHOR_IS_LAST) == 0) return BLK_OK;
    const bool only_room = (flags & BLK_AUTHOR_ONLY_ROOM) != 0;
    const blk_result result = bk_show(together, true, only_room);
    if (result != BLK_OK) *missing_bytes = together->missing_bytes;
    if (result != BLK_OK || only_room) own_undo_back(together);
    own->is_undoing = false;
    BK_ASSERT(bk_show_is_done(together));
    return result;
}
