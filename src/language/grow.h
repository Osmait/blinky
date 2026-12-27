// Grows the selections of an editor step by step, and shrinks them by the same steps:
// `SmartSelectController` of Monaco.
//
// Only where each one started and how many steps it took are kept: the ranges are found again.
#pragma once

#include "base/arena.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "language/bracket_pairs.h"
#include "language/grow_ranges.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_grow {
    bk_selection *origins; // One for each cursor: the selections when it started.
    uint32_t *steps;       // Of each one. Zero is where it started.
    uint32_t *order;       // Of `origins`: as they go in the text.
    bk_selection *wanted;  // What each one selects now. Two may be the same one in the editor.
    bk_selection *shown;   // The ones of the editor then.
    bk_grow_range *room;   // `BK_GROW_ROOM` of them.
    uint32_t count_max;
    uint32_t count; // Zero if it has not started.
    uint32_t shown_count;
    const bk_document *document; // Only to know if it is the same one.
    uint64_t version;            // Of it.
} bk_grow;

bk_grow bk_grow_create(bk_arena *arena, uint32_t cursors_max);

/// `editor.action.smartSelect.expand`, or `shrink`. It starts again if the selections are not the
/// ones that it left, or if the text changed or is another one. `pairs` may be NULL. It reads first
/// the lines whose brackets are not known, as Monaco does. A line longer than what the editor reads
/// has no words.
bk_done bk_grow_do(bk_grow *grow, bk_bracket_pairs *pairs, bk_editor *editor,
    bk_grow_options options, bool is_growing);
