#include "rules/names.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What goes before the letters of each name, so that they can be moved in order.
typedef struct name_head {
    uint32_t index;
    uint32_t size;
} name_head;

#define HEAD_BYTES ((uint32_t)sizeof(name_head))

uint32_t bk_name_blanks(bk_name name) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    uint32_t count = 0;
    while (count < name.size && (name.text[count] == ' ' || name.text[count] == '\t')) count += 1U;
    BK_ASSERT(count <= name.size);
    return count;
}

uint32_t bk_name_units(bk_name name) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    const uint32_t units = bk_utf8_count(name.text, name.size).units;
    BK_ASSERT(units <= name.size);
    return units;
}

static uint32_t name_hash(bk_name name) {
    uint32_t hash = 2166136261U;
    BK_ASSERT(name.text != NULL || name.size == 0);
    for (uint32_t index = 0; index < name.size; index += 1) {
        hash = (hash ^ name.text[index]) * 16777619U;
    }
    BK_ASSERT(name.size < BK_NAME_NONE);
    return hash ^ (hash >> 15U);
}

// What no name has: the places from the last one on, and the bytes after the last one.
static void names_forbid(const bk_names *names) {
    const uint64_t slots = (uint64_t)names->count_max - names->count_top;
    BK_ASSERT(names->count_top <= names->count_max);
    BK_ASSERT(names->bytes_used <= names->bytes_max);
    bk_memory_forbid(&names->slots[names->count_top], sizeof(bk_name_slot) * slots);
    bk_memory_forbid(&names->bytes[names->bytes_used], names->bytes_max - names->bytes_used);
}

bk_names bk_names_create(
    bk_arena *arena, uint32_t count_max, uint32_t bytes_max, uint32_t id_first) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= UINT32_MAX / 8U);
    uint32_t table_count = 4;
    while (table_count < count_max * 2U) table_count *= 2U;
    const bk_names names = {
        .bytes = bk_arena_take(arena, bytes_max, 1),
        .slots = bk_arena_take(
            arena, (uint64_t)sizeof(bk_name_slot) * count_max, alignof(bk_name_slot)),
        .table = bk_arena_take(arena, (uint64_t)sizeof(uint32_t) * table_count, alignof(uint32_t)),
        .table_mask = table_count - 1U,
        .id_first = id_first,
        .count_max = count_max,
        .bytes_max = bytes_max,
        .free_first = BK_NAME_NONE,
    };
    if (!bk_arena_is_measuring(arena)) names_forbid(&names);
    return names;
}

void bk_names_clear(bk_names *names) {
    BK_ASSERT(names->table != NULL);
    BK_ASSERT(((names->table_mask + 1U) & names->table_mask) == 0);
    bk_memory_zero(names->table, ((uint64_t)names->table_mask + 1U) * sizeof(uint32_t));
    names->count = 0;
    names->count_top = 0;
    names->bytes_used = 0;
    names->free_first = BK_NAME_NONE;
    names_forbid(names);
}

bool bk_names_is_used(const bk_names *names, uint32_t id) {
    BK_ASSERT(names->slots != NULL);
    BK_ASSERT(names->count_top <= names->count_max);
    if (id < names->id_first || id - names->id_first >= names->count_top) return false;
    return names->slots[id - names->id_first].size != BK_NAME_NONE;
}

bk_name bk_names_at(const bk_names *names, uint32_t id) {
    BK_ASSERT(id >= names->id_first);
    BK_ASSERT(id - names->id_first < names->count_top);
    const bk_name_slot *slot = &names->slots[id - names->id_first];
    BK_ASSERT(slot->size != BK_NAME_NONE);
    return (bk_name){.text = &names->bytes[slot->start], .size = slot->size};
}

// Where a name is in the table, or the empty place where it would go.
static uint32_t names_place(const bk_names *names, bk_name name) {
    uint32_t place = name_hash(name) & names->table_mask;
    BK_ASSERT(names->count <= names->count_max);
    for (uint32_t step = 0; step <= names->table_mask; step += 1) {
        if (names->table[place] == 0) return place;
        const bk_name other = bk_names_at(names, names->table[place] - 1U + names->id_first);
        if (other.size == name.size && bk_memory_is_equal(other.text, name.text, name.size)) break;
        place = (place + 1U) & names->table_mask;
    }
    BK_ASSERT(names->table[place] != 0);
    return place;
}

uint32_t bk_names_find(const bk_names *names, bk_name name) {
    const uint32_t slot = names->table[names_place(names, name)];
    BK_ASSERT(slot <= names->count_top);
    BK_ASSERT(names->count_top <= names->count_max);
    return slot == 0 ? BK_NAME_NONE : slot - 1U + names->id_first;
}

uint32_t bk_names_add(bk_names *names, bk_name name) {
    const uint32_t place = names_place(names, name);
    if (names->table[place] != 0) return names->table[place] - 1U + names->id_first;
    const uint32_t free_bytes = names->bytes_max - names->bytes_used;
    if (free_bytes < HEAD_BYTES || name.size > free_bytes - HEAD_BYTES) return BK_NAME_NONE;
    uint32_t index = names->free_first;
    if (index != BK_NAME_NONE) {
        names->free_first = names->slots[index].start;
    } else {
        if (names->count_top == names->count_max) return BK_NAME_NONE;
        index = names->count_top;
        names->count_top += 1;
        bk_memory_allow(&names->slots[index], sizeof(bk_name_slot));
    }
    BK_ASSERT(index < names->count_top);
    const name_head head = {.index = index, .size = name.size};
    bk_memory_allow(&names->bytes[names->bytes_used], (uint64_t)HEAD_BYTES + name.size);
    bk_memory_undefined(&names->bytes[names->bytes_used], (uint64_t)HEAD_BYTES + name.size);
    bk_memory_copy(&names->bytes[names->bytes_used], &head, sizeof(head));
    names->bytes_used += HEAD_BYTES;
    names->slots[index] = (bk_name_slot){.start = names->bytes_used, .size = name.size};
    bk_memory_copy(&names->bytes[names->bytes_used], name.text, name.size);
    names->bytes_used += name.size;
    names->table[place] = index + 1U;
    names->count += 1;
    BK_ASSERT(names->count <= names->count_max);
    return index + names->id_first;
}

// The bytes go to the start, over the ones of the names that went away.
static void names_pack(bk_names *names) {
    uint32_t at = 0;
    uint32_t done = 0; // The bytes before this one are in their place.
    while (at < names->bytes_used) {
        name_head head;
        bk_memory_copy(&head, &names->bytes[at], sizeof(head));
        const uint32_t size = HEAD_BYTES + head.size;
        bk_name_slot *slot = &names->slots[head.index];
        BK_ASSERT(head.index < names->count_top);
        if (slot->size != BK_NAME_NONE) {
            BK_ASSERT(slot->start == at + HEAD_BYTES);
            bk_memory_move(&names->bytes[done], &names->bytes[at], size);
            slot->start = done + HEAD_BYTES;
            done += size;
        }
        at += size;
    }
    BK_ASSERT(at == names->bytes_used);
    names->bytes_used = done;
    names_forbid(names);
}

void bk_names_keep(bk_names *names, const uint64_t *bits) {
    BK_ASSERT(bits != NULL || names->count_top == 0);
    for (uint32_t index = 0; index < names->count_top; index += 1) {
        bk_name_slot *slot = &names->slots[index];
        const bool is_kept = ((bits[index >> 6U] >> (index & 63U)) & 1U) != 0;
        if (slot->size == BK_NAME_NONE || is_kept) continue;
        *slot = (bk_name_slot){.start = names->free_first, .size = BK_NAME_NONE};
        names->free_first = index;
        BK_ASSERT(names->count > 0);
        names->count -= 1;
    }
    names_pack(names);
    bk_memory_zero(names->table, ((uint64_t)names->table_mask + 1U) * sizeof(uint32_t));
    for (uint32_t index = 0; index < names->count_top; index += 1) {
        if (names->slots[index].size == BK_NAME_NONE) continue;
        const bk_name name = bk_names_at(names, index + names->id_first);
        names->table[names_place(names, name)] = index + 1U;
    }
}
