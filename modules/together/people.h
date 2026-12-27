// Who ever wrote in this text, and how much of what each one did is here. A person has a number of
// 64 bits for everybody, and here an index, which never changes.
#pragma once

#include "base/arena.h"
#include "together/runs.h"

#include <stdint.h>

/// As many as there can be, so that one more is still an index.
#define BK_PEOPLE_MAX 65000U
#define BK_ENTRY_NONE UINT32_MAX

typedef struct bk_person {
    uint32_t seen; // How much of all that they did is here: always the first part.
    uint32_t last; // Their last entry in the list of edits, or BK_ENTRY_NONE.
} bk_person;

typedef struct bk_people {
    uint64_t *numbers;
    bk_person *all;
    uint16_t *table;     // By number: an index, or BK_PERSON_NONE.
    uint32_t *theirs;    // Room to read how much another copy has.
    uint32_t table_size; // A power of two, with half of it empty at least.
    uint32_t count;
    uint32_t count_max;
} bk_people;

bk_people bk_people_create(bk_arena *arena, uint32_t count_max);
/// The same people in a larger room.
void bk_people_copy(bk_people *to, const bk_people *from);

/// BK_PERSON_NONE if they never wrote.
uint16_t bk_people_find(const bk_people *people, uint64_t number);
/// There is a place for them, and they are not here.
uint16_t bk_people_add(bk_people *people, uint64_t number);
/// Forgets the last one that was added, who did nothing yet and whom nothing names.
void bk_people_take_back(bk_people *people);
