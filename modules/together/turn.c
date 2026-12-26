// Undo and redo of what somebody did.
#define BLK_UNSTABLE
#include "blinky_together.h"

#include "base/assert.h"
#include "together/edits.h"
#include "together/letters.h"
#include "together/objects.h"

#include <stdbool.h>
#include <stdint.h>

bool bk_turn_is_good(const blk_together *together, uint16_t person, uint32_t first, uint32_t end) {
    const uint32_t seen = together->people.all[person].seen;
    BK_ASSERT(first < end);
    BK_ASSERT(end <= seen);
    const bk_edits *edits = &together->edits;
    const bk_entry *start = &edits->all[bk_edits_find(edits, &together->people, person, first)];
    if (start->count != first || (start->flags & BK_ENTRY_STARTS) == 0) return false;
    if (end == seen) return true;
    const bk_entry *next = &edits->all[bk_edits_find(edits, &together->people, person, end)];
    if (next->count != end) return false;
    return bk_entry_is_turn(next) || (next->flags & BK_ENTRY_STARTS) != 0;
}

bk_turn bk_turn_open(
    const blk_together *together, uint16_t person, uint32_t first, uint32_t end, bool is_redo) {
    BK_ASSERT(first < end);
    BK_ASSERT(end <= together->people.all[person].seen);
    return (bk_turn){.is_on = true,
        .is_redo = is_redo,
        .person = person,
        .first = first,
        .entry = bk_edits_find(&together->edits, &together->people, person, end - 1U)};
}

// Some letters of an entry, from the ones that are done on. Answers how many.
static uint32_t turn_letters(blk_together *together, const bk_turn *turn, const bk_entry *entry,
    uint32_t size, uint32_t *work, uint32_t *full) {
    const bool is_write = entry->kind == BK_ENTRY_WRITE;
    BK_ASSERT(!bk_entry_is_turn(entry));
    BK_ASSERT(size <= entry->size - turn->inside);
    bk_turn_kind kind = turn->is_redo ? BK_TURN_HIDE : BK_TURN_SHOW;
    if (is_write) kind = turn->is_redo ? BK_TURN_ON : BK_TURN_OFF;
    const uint32_t count = is_write ? entry->count : entry->other_count;
    return bk_written_turn(&together->letters, kind,
        (bk_written_part){.count = count + turn->inside,
            .size = size,
            .person = is_write ? entry->person : entry->other},
        work, full);
}

// One entry, or a part of it.
static void turn_entry(
    blk_together *together, bk_turn *turn, bk_entry *entry, uint32_t *work, uint32_t *full) {
    const bool is_write = entry->kind == BK_ENTRY_WRITE;
    const bool is_off = (entry->flags & BK_ENTRY_IS_OFF) != 0;
    BK_ASSERT(turn->inside < entry->size);
    BK_ASSERT(*work > 0);
    // Undoing a deletion again does nothing. The runs of a text do not mind.
    if (bk_entry_is_turn(entry) || (!is_write && is_off != turn->is_redo)) {
        *work -= 1;
        turn->inside = entry->size;
        return;
    }
    turn->inside += turn_letters(together, turn, entry, entry->size - turn->inside, work, full);
    if (turn->inside == entry->size && !is_write) entry->flags ^= BK_ENTRY_IS_OFF;
}

void bk_turn_go(blk_together *together, bk_turn *turn, uint32_t *work, uint32_t *full) {
    BK_ASSERT(turn->is_on);
    BK_ASSERT(*full == BK_FULL_NONE);
    while (*work > 0 && *full == BK_FULL_NONE) {
        bk_entry *entry = &together->edits.all[turn->entry];
        BK_ASSERT(entry->person == turn->person);
        turn_entry(together, turn, entry, work, full);
        if (turn->inside < entry->size) continue;
        if (entry->count <= turn->first) {
            turn->is_on = false;
            return;
        }
        turn->entry = entry->before;
        turn->inside = 0;
    }
}

void bk_turn_back(blk_together *together, const bk_turn *turn, uint32_t end) {
    BK_ASSERT(turn->is_on);
    uint32_t work = UINT32_MAX;
    uint32_t full = BK_FULL_NONE;
    bk_turn back = bk_turn_open(together, turn->person, turn->first, end, !turn->is_redo);
    while (back.entry != turn->entry) {
        bk_entry *entry = &together->edits.all[back.entry];
        turn_entry(together, &back, entry, &work, &full);
        BK_ASSERT(back.inside == entry->size);
        back.entry = entry->before;
        back.inside = 0;
    }
    // Of the last one only a part was done, and nothing says that it was.
    if (turn->inside == 0) return;
    const bk_entry *half = &together->edits.all[turn->entry];
    const uint32_t done = turn_letters(together, &back, half, turn->inside, &work, &full);
    BK_ASSERT(done == turn->inside);
}
