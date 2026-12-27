#include "together/edits.h"

#include "base/arena.h"
#include "base/assert.h"
#include "together/people.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

_Static_assert(sizeof(bk_entry) == 32, "two in each line of the cache");

bk_edits bk_edits_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max < BK_ENTRY_NONE);
    bk_entry *all = bk_arena_take(arena, sizeof(bk_entry) * (uint64_t)count_max, alignof(bk_entry));
    return (bk_edits){.all = all, .count_max = count_max};
}

bool bk_entry_is_turn(const bk_entry *entry) {
    BK_ASSERT(entry->kind <= BK_ENTRY_ON);
    BK_ASSERT(entry->size > 0);
    return entry->kind == BK_ENTRY_OFF || entry->kind == BK_ENTRY_ON;
}

uint32_t bk_entry_end(const bk_entry *entry) {
    const uint32_t size = bk_entry_is_turn(entry) ? 1U : entry->size;
    BK_ASSERT(entry->count <= UINT32_MAX - size);
    return entry->count + size;
}

// Whether something goes on from the last entry of its person.
static bool edits_goes_on(const bk_edits *edits, uint32_t last, const bk_entry *added) {
    if (last == BK_ENTRY_NONE || (added->flags & BK_ENTRY_STARTS) != 0) return false;
    BK_ASSERT(last < edits->count);
    const bk_entry *entry = &edits->all[last];
    BK_ASSERT(entry->person == added->person);
    if (entry->kind != added->kind || bk_entry_is_turn(added)) return false;
    if (added->kind == BK_ENTRY_WRITE) {
        // Its key may be the one that it is for a letter of an entry in the middle.
        if (last + 1U != edits->count && (added->flags & BK_ENTRY_IN_A_ROW) == 0) return false;
        return added->other == added->person && added->other_count + 1U == added->count;
    }
    // What it deletes may be newer than the entries in the middle.
    if (last + 1U != edits->count || (entry->flags & BK_ENTRY_IS_OFF) != 0) return false;
    return entry->other == added->other && entry->other_count + entry->size == added->other_count;
}

// Each entry can go back to the one before, or jump. With these jumps, any one is found in about
// twice the logarithm of how many there are.
static uint32_t edits_jump(const bk_edits *edits, uint32_t before) {
    BK_ASSERT(before < edits->count);
    const bk_entry *near = &edits->all[before];
    const bk_entry *middle = &edits->all[near->jump];
    const bk_entry *far = &edits->all[middle->jump];
    BK_ASSERT(far->depth <= middle->depth);
    return near->depth - middle->depth == middle->depth - far->depth ? middle->jump : before;
}

void bk_edits_add(bk_edits *edits, bk_people *people, const bk_entry *added) {
    BK_ASSERT(added->person < people->count);
    bk_person *person = &people->all[added->person];
    BK_ASSERT(added->count == person->seen);
    person->seen = bk_entry_end(added);
    edits->added += 1;
    if (edits_goes_on(edits, person->last, added)) {
        bk_entry *entry = &edits->all[person->last];
        entry->size += added->size;
        BK_ASSERT(bk_entry_end(entry) == person->seen);
        return;
    }
    BK_ASSERT(edits->count < edits->count_max);
    const uint32_t index = edits->count;
    bk_entry *entry = &edits->all[index];
    *entry = *added;
    entry->flags &= (uint8_t)~BK_ENTRY_IN_A_ROW;
    entry->before = person->last;
    entry->jump = index;
    entry->depth = 0;
    if (person->last != BK_ENTRY_NONE) {
        entry->depth = edits->all[person->last].depth + 1U;
        entry->jump = edits_jump(edits, person->last);
    }
    edits->count += 1;
    person->last = index;
}

uint32_t bk_edits_find(
    const bk_edits *edits, const bk_people *people, uint16_t person, uint32_t count) {
    BK_ASSERT(person < people->count);
    BK_ASSERT(count < people->all[person].seen);
    uint32_t index = people->all[person].last;
    for (uint32_t step = 0; edits->all[index].count > count; step += 1) {
        BK_ASSERT(step <= edits->count);
        const bk_entry *entry = &edits->all[index];
        const bk_entry *jump = &edits->all[entry->jump];
        // A jump that goes too far is not taken.
        const bool is_far = entry->jump == index || bk_entry_end(jump) <= count;
        index = is_far ? entry->before : entry->jump;
    }
    BK_ASSERT(count < bk_entry_end(&edits->all[index]));
    return index;
}

void bk_edits_take_back(bk_edits *edits, bk_people *people) {
    BK_ASSERT(edits->count > 0);
    const bk_entry *entry = &edits->all[edits->count - 1U];
    bk_person *person = &people->all[entry->person];
    BK_ASSERT(bk_entry_is_turn(entry));
    BK_ASSERT(person->last == edits->count - 1U);
    person->last = entry->before;
    person->seen = entry->count;
    edits->count -= 1;
}
