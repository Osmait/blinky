// Lines that went to another place: what was taken away in one change, and is in another one.
#pragma once

#include "base/arena.h"
#include "features/diff_align.h"
#include "features/diff_lines.h"
#include "features/diff_refine.h"
#include "features/diff_side.h"

#include <stdbool.h>
#include <stdint.h>

/// Lines that changed, and which parts of them. The parts are in a list of who has the changes.
typedef struct bk_diff_change {
    bk_diff_pair lines;
    uint32_t parts_first;
    uint32_t parts_count;
} bk_diff_change;

/// Lines that went to another place, and what changed in them on the way.
typedef struct bk_diff_move {
    bk_diff_pair lines;
    uint32_t changes_first; // While they are looked for, the order in which they were found.
    uint32_t changes_count;
} bk_diff_move;

/// Lines that are the same in both texts, three at least.
typedef struct bk_diff_mapping {
    uint32_t start[BK_DIFF_SIDES];
    uint32_t count;
    uint32_t order;
} bk_diff_mapping;

typedef enum bk_diff_moves_stage {
    BK_DIFF_MOVES_NEXT = 0, // The next change that only takes away.
    BK_DIFF_MOVES_ADD,      // Its letters are counted.
    BK_DIFF_MOVES_PAIR,     // The next change that only adds.
    BK_DIFF_MOVES_TAKE,     // Its letters are compared with those.
    BK_DIFF_MOVES_GIVE,     // And go back.
    BK_DIFF_MOVES_CLEAR,
    BK_DIFF_MOVES_INDEX, // Where each three lines are.
    BK_DIFF_MOVES_MATCH,
    BK_DIFF_MOVES_SELECT,
    BK_DIFF_MOVES_GROW, // Lines around a move that are almost the same go with it.
    BK_DIFF_MOVES_JOIN,
    BK_DIFF_MOVES_END,
} bk_diff_moves_stage;

typedef struct bk_diff_moves {
    // What the caller gives.
    const bk_diff_text *texts;
    const bk_diff_change *changes;
    uint32_t changes_count;

    bk_diff_move *items;
    uint32_t count;
    uint32_t count_max;
    uint32_t *taken[BK_DIFF_SIDES]; // A bit for each line that has moved.
    uint32_t *used;                 // A bit for each change that is all of a move.
    uint32_t lines_max;
    uint32_t changes_max;
    uint32_t mappings_max;
    bool is_full; // There may be more moves, but no memory for them.

    // In the desk.
    int32_t *tally;   // How many there are of each letter.
    uint64_t *totals; // The letters of each change, with the ends of its lines.
    uint32_t *heads;  // The last place where three lines with this hash start, and the one before.
    uint32_t heads_mask;
    uint32_t *nexts;
    uint32_t *lasts; // The last mapping with each distance between the two texts.
    bk_diff_mapping *mappings;
    uint32_t mappings_count;

    bk_diff_moves_stage stage;
    uint32_t change;
    uint32_t other;
    uint32_t line;
    uint32_t match; // The next place with the same three lines.
    bool is_matching;
    uint32_t index;
    uint32_t similar; // Of the changes that only add, the best one, with one more. Zero if none.
    uint64_t similar_differences;
    uint64_t similar_total;
    uint64_t differences;
    uint32_t alone_count; // The first moves, that were whole changes.
    uint32_t grown;       // How many lines the move grew in this direction.
    bool is_growing_down;
    bool is_comparing;
} bk_diff_moves;

/// Room in the desk for its work.
uint64_t bk_diff_moves_bytes(uint32_t lines_max, uint32_t changes_max, uint32_t mappings_max);

bk_diff_moves bk_diff_moves_create(bk_arena *arena, uint32_t lines_max, uint32_t changes_max,
    uint32_t moves_max, uint32_t mappings_max);

/// Starts with all the changes of two texts. They stay as they are until the end.
void bk_diff_moves_open(bk_diff_moves *moves, bk_diff_desk desk, const bk_diff_text *texts,
    const bk_diff_change *changes, uint32_t changes_count);

/// True at the end. It uses `refine` and `align` to compare lines, so they cannot be busy.
bool bk_diff_moves_run(bk_diff_moves *moves, bk_diff_refine *refine, bk_diff_align *align,
    bk_diff_steps *steps, uint32_t *work);
