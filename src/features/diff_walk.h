// The changes between two long sides, with the algorithm of Myers: how far each diagonal gets with
// one change more in each round. Its memory grows with the changes and not with the sides, and so
// does its time: the diagonals that got to the end of a side are left out.
#pragma once

#include "base/arena.h"
#include "features/diff_side.h"
#include "features/diff_table.h"

#include <stdint.h>

/// Things in a row that are the same in both sides, and the ones before them.
typedef struct bk_diff_snake {
    uint32_t of[BK_DIFF_SIDES];
    uint32_t count;
    uint32_t before; // Zero if none, and one more than its place if not. The next free one too.
    uint32_t users;  // Diagonals and snakes that have it before them.
} bk_diff_snake;

typedef struct bk_diff_walk {
    // For each diagonal, from zero up and from -1 down: how far it gets in the first side, and its
    // last snake.
    uint32_t *reach[2];
    uint32_t *paths[2];
    uint32_t known[2]; // How many of each are written.
    bk_diff_snake *snakes;
    uint32_t items_max;
    uint32_t snakes_max;
    uint32_t snakes_used;
    uint32_t snake_free;
    uint32_t round;
    uint32_t rounds_whole; // Up to this round no diagonal is left out. The tests have another one.
    // The diagonals of this round in Monaco, from two to two, and the ones that are left: the next
    // one and the last one.
    int32_t low;
    int32_t high;
    int32_t next;
    int32_t last;
    // The closest diagonals to the one of both ends that got to the end of the second side, below
    // it, and of the first side, above it. `ended` is what this round knows, and `limits` what it
    // knew when it started: they and the ones farther than them are left out.
    int32_t ended[2];
    int32_t limits[2];
    // Where it started again for want of memory, in each side. What is before has its changes.
    uint32_t origin[BK_DIFF_SIDES];
} bk_diff_walk;

/// For sides of up to `items_max`.
bk_diff_walk bk_diff_walk_create(bk_arena *arena, uint32_t items_max, uint32_t snakes_max);

/// Starts with two sides, which are not empty.
void bk_diff_walk_open(bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps);

/// Goes on with the same sides, some diagonals in each call, and at the end writes the changes.
///
/// If there is no room for more snakes, it writes the changes of the way that got farthest, and
/// starts again after it. If there is none for more changes, the last one goes up to the end of
/// both sides. The answer is BK_DIFF_FULL then, and its changes are true, but there may be shorter
/// ones. If the steps end after that, what is left is one change. If they end before, there is no
/// list.
bk_diff_answer bk_diff_walk_run(bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps,
    uint32_t *work, bk_diff_list *found);
