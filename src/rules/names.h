// Texts with a number. The same text always has the same number, so comparing two is comparing
// numbers.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_NAME_NONE UINT32_MAX

typedef struct bk_name {
    const uint8_t *text;
    uint32_t size;
} bk_name;

/// How many spaces and tabs a text starts with.
uint32_t bk_name_blanks(bk_name name);

/// How many units of UTF-16 a text has.
uint32_t bk_name_units(bk_name name);

typedef struct bk_name_slot {
    uint32_t start; // In the bytes. If it is free, the next free one.
    uint32_t size;  // `BK_NAME_NONE` if it is free.
} bk_name_slot;

typedef struct bk_names {
    uint8_t *bytes;
    bk_name_slot *slots;
    uint32_t *table; // Of numbers plus one. Its size is a power of two.
    uint32_t table_mask;
    uint32_t id_first; // The number of the first one.
    uint32_t count_max;
    uint32_t count_top; // From here on, nobody has used them.
    uint32_t count;
    uint32_t bytes_max;
    uint32_t bytes_used;
    uint32_t free_first;
} bk_names;

/// Each name takes `BK_NAME_HEAD_BYTES` more than its letters.
#define BK_NAME_HEAD_BYTES 8U

bk_names bk_names_create(
    bk_arena *arena, uint32_t count_max, uint32_t bytes_max, uint32_t id_first);

/// Forgets all of them. The memory of an arena has nothing inside, so this goes first.
void bk_names_clear(bk_names *names);

/// `BK_NAME_NONE` if nobody added it.
uint32_t bk_names_find(const bk_names *names, bk_name name);

/// The number that it has, or a new one. `BK_NAME_NONE` if there is no room.
uint32_t bk_names_add(bk_names *names, bk_name name);

/// Whether one has this number. It has none before it is added, nor after it is forgotten.
bool bk_names_is_used(const bk_names *names, uint32_t id);

/// Valid until something is added or forgotten.
bk_name bk_names_at(const bk_names *names, uint32_t id);

/// Forgets the ones whose bit is off. The first bit is the one of `id_first`. The others keep their
/// number.
void bk_names_keep(bk_names *names, const uint64_t *bits);
