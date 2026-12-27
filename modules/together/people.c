#include "together/people.h"

#include "base/arena.h"
#include "base/assert.h"
#include "together/runs.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

static uint32_t people_table_size(uint32_t count_max) {
    BK_ASSERT(count_max <= BK_PEOPLE_MAX);
    uint32_t size = 4;
    while (size < 2U * count_max) size *= 2U;
    BK_ASSERT(size <= 4U * BK_PEOPLE_MAX);
    return size;
}

bk_people bk_people_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    const uint32_t table_size = people_table_size(count_max);
    bk_people people = {.count_max = count_max, .table_size = table_size};
    people.numbers = bk_arena_take(
        arena, sizeof(uint64_t) * (uint64_t)count_max, alignof(uint64_t));
    people.all = bk_arena_take(arena, sizeof(bk_person) * (uint64_t)count_max, alignof(bk_person));
    people.table = bk_arena_take(arena, sizeof(uint16_t) * (uint64_t)table_size, alignof(uint16_t));
    people.theirs = bk_arena_take(arena, sizeof(uint32_t) * (uint64_t)count_max, alignof(uint32_t));
    if (bk_arena_is_measuring(arena)) return people;
    BK_ASSERT(people.table != NULL);
    for (uint32_t at = 0; at < table_size; at += 1) people.table[at] = BK_PERSON_NONE;
    return people;
}

// Where a number is, or the empty place where it would be. The app chooses the numbers of its
// people, and somebody else may choose bad ones: then this goes over all of them, and no more.
static uint32_t people_place(const bk_people *people, uint64_t number) {
    BK_ASSERT(people->count < people->table_size);
    const uint32_t mask = people->table_size - 1U;
    uint64_t mixed = number ^ (number >> 32U);
    mixed *= UINT64_C(0x9E3779B97F4A7C15);
    uint32_t at = (uint32_t)(mixed >> 40U) & mask;
    for (uint32_t step = 0; step < people->table_size; step += 1) {
        const uint16_t index = people->table[at];
        if (index == BK_PERSON_NONE || people->numbers[index] == number) return at;
        at = (at + 1U) & mask;
    }
    BK_ASSERT(false);
    return 0;
}

uint16_t bk_people_find(const bk_people *people, uint64_t number) {
    BK_ASSERT(people->table != NULL);
    const uint16_t index = people->table[people_place(people, number)];
    BK_ASSERT(index == BK_PERSON_NONE || index < people->count);
    return index;
}

uint16_t bk_people_add(bk_people *people, uint64_t number) {
    BK_ASSERT(people->count < people->count_max);
    BK_ASSERT(number > 0);
    const uint32_t at = people_place(people, number);
    BK_ASSERT(people->table[at] == BK_PERSON_NONE);
    const uint16_t index = (uint16_t)people->count;
    people->count += 1;
    people->table[at] = index;
    people->numbers[index] = number;
    people->all[index] = (bk_person){.last = BK_ENTRY_NONE};
    return index;
}

void bk_people_take_back(bk_people *people) {
    BK_ASSERT(people->count > 0);
    const uint32_t index = people->count - 1U;
    BK_ASSERT(people->all[index].seen == 0);
    BK_ASSERT(people->all[index].last == BK_ENTRY_NONE);
    // Nobody was put after it, so no search goes over its place.
    const uint32_t at = people_place(people, people->numbers[index]);
    BK_ASSERT(people->table[at] == index);
    people->table[at] = BK_PERSON_NONE;
    people->count = index;
}

void bk_people_copy(bk_people *to, const bk_people *from) {
    BK_ASSERT(to->count == 0);
    BK_ASSERT(from->count <= to->count_max);
    for (uint32_t index = 0; index < from->count; index += 1) {
        const uint16_t added = bk_people_add(to, from->numbers[index]);
        to->all[added] = from->all[index];
    }
}
