// Stretches of places, in order and without crossing, that move with the changes of what they are
// in, as the lines of a text.
//
// The changes of a command come one beside the other, from the last one or from the first one. So
// the stretches after the last change are at the other end of the room, and count their places from
// the end: a change there moves nobody, however many stretches there are.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

/// From `start` to before `end`. Never empty in a list.
typedef struct bk_stretch {
    uint32_t start;
    uint32_t end;
} bk_stretch;

typedef struct bk_stretches {
    bk_stretch *of;
    uint32_t count_max;
    uint32_t before; // How many there are at the start of the room.
    uint32_t after;  // And at its end, with their places from the end.
    uint32_t total;  // How many places there are.
} bk_stretches;

/// Over an arena that measures it only counts.
bk_stretches bk_stretches_create(bk_arena *arena, uint32_t count_max);

/// No stretch, over so many places.
void bk_stretches_clear(bk_stretches *stretches, uint32_t total);

uint32_t bk_stretches_count(const bk_stretches *stretches);
bool bk_stretches_is_full(const bk_stretches *stretches);

/// They are in order.
bk_stretch bk_stretches_at(const bk_stretches *stretches, uint32_t index);

/// Whether a place is in some stretch.
bool bk_stretches_has(const bk_stretches *stretches, uint32_t place);

/// The places from `start` to before `end` are now `count` places without any stretch. What is
/// after them moves. It may cut one in two, so the list is not full.
void bk_stretches_change(bk_stretches *stretches, bk_stretch places, uint32_t count);

/// Adds a stretch that crosses no other one. It may touch them. The list is not full.
void bk_stretches_add(bk_stretches *stretches, bk_stretch added);

/// Adds a stretch, and the ones that it crosses or touches become one with it. The list is not
/// full.
void bk_stretches_join(bk_stretches *stretches, bk_stretch added);

/// Makes room for a quarter of the list: stretches beside each other become one with what is
/// between them, first where that is least.
void bk_stretches_squeeze(bk_stretches *stretches);

/// Takes away what is from a place on.
void bk_stretches_cut(bk_stretches *stretches, uint32_t place);

/// Takes away what the first stretch has before a place, which is not after its end.
void bk_stretches_first_from(bk_stretches *stretches, uint32_t place);

/// Takes the last stretch out.
bk_stretch bk_stretches_take_last(bk_stretches *stretches);
