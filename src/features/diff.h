// What changed between two texts, as the default diff of Monaco says it: lines, the parts of them,
// and lines that went to another place.
//
// It is made once with its limits, and used with as many texts as wanted, one pair after another.
// The work is done in parts, so an app can go on between them. The two texts have to stay as they
// are until the end: open it with the readers of two snapshots.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "features/diff_align.h"
#include "features/diff_lines.h"
#include "features/diff_moves.h"
#include "features/diff_refine.h"
#include "features/diff_side.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// What it has memory for. More lines than `lines_max` are an error when it opens. For all the
/// others there is always an answer, that is right but says less.
typedef struct bk_diff_limits {
    uint32_t lines_max;   // Of each text.
    uint32_t units_max;   // Of the lines of a change, in units of UTF-16, in each text.
    uint32_t changes_max; // With the ones of the moves.
    uint32_t parts_max;   // The same.
    uint32_t raw_max;     // Of the shortest changes. Zero if nobody will ask for them.
    uint32_t pairs_max;   // Of the changes of letters in some lines, before they are joined.
    uint32_t snakes_max;  // For how different the texts can be.
    uint32_t moves_max;
    uint32_t mappings_max; // Lines that are the same in two changes, for the moves.
} bk_diff_limits;

typedef struct bk_diff_options {
    bool ignores_blanks; // At the ends of the lines.
    bool has_parts;      // Parts of words, as `foo` in `fooBar`, change whole.
    bool has_moves;
    bool has_raw;
    /// Up to how much work, as Monaco with its time. Zero for no limit.
    uint64_t steps_max;
} bk_diff_options;

/// A part of a change. What is between two of them is the same in both texts.
typedef struct bk_diff_part {
    bk_byte start[BK_DIFF_SIDES];
    bk_byte end[BK_DIFF_SIDES];
} bk_diff_part;

/// In the memory of the object, until it opens again.
typedef struct bk_diff_result {
    const bk_diff_change *changes; // The ones of the texts first, and then the ones of the moves.
    uint32_t changes_count;        // Only the ones of the texts.
    const bk_diff_part *parts;
    const bk_diff_move *moves;
    uint32_t moves_count;
    const bk_diff_part *raw;
    uint32_t raw_count;
    bool is_late;     // The steps ended, so some changes are larger than they should.
    bool is_coarse;   // The same may be true, for want of memory.
    bool lacks_moves; // There may be more moves, but no steps or no memory for them.
} bk_diff_result;

typedef enum bk_diff_stage {
    BK_DIFF_STAGE_READ = 0,
    BK_DIFF_STAGE_LINES,
    BK_DIFF_STAGE_NEXT,
    BK_DIFF_STAGE_LETTERS,
    BK_DIFF_STAGE_MOVES,
    BK_DIFF_STAGE_MOVE_NEXT,
    BK_DIFF_STAGE_MOVE_LETTERS,
    BK_DIFF_STAGE_END,
} bk_diff_stage;

typedef struct bk_diff {
    bk_diff_limits limits;
    bk_diff_options options;
    bk_diff_desk desk;
    bk_diff_lines lines;
    bk_diff_align align;
    bk_diff_refine refine;
    bk_diff_moves moves;
    bk_diff_list pairs; // The changes of lines.
    bk_diff_steps steps;

    bk_diff_change *changes;
    uint32_t changes_count;
    uint32_t changes_own; // The ones that are not of a move.
    bk_diff_part *parts;
    uint32_t parts_count;
    bk_diff_part *raw;
    uint32_t raw_count;

    bk_diff_stage stage;
    uint32_t pair;                 // The next change of lines.
    uint32_t place[BK_DIFF_SIDES]; // The next lines that are the same.
    uint32_t move;
    uint32_t group; // The first change that a new part may join.
    bk_diff_pair
        group_first; // The lines of the first part of the last change, and of the last one.
    bk_diff_pair group_last;
    bool is_late;
    bool is_coarse;
    bool lacks_moves;
    bool is_raw_full;
} bk_diff;

/// Good limits for texts of so many lines and bytes each.
bk_diff_limits bk_diff_usual_limits(uint32_t lines_max, uint32_t text_bytes_max);

bk_diff bk_diff_create(bk_arena *arena, const bk_diff_limits *limits);

/// Starts with two texts. BK_LIMIT_REACHED if one has too many lines, and then it does nothing.
bk_result bk_diff_open(bk_diff *diff, const bk_reader *original, const bk_reader *modified,
    const bk_diff_options *options);

/// Does some work, more or less as many letters or lines as `work`. True at the end.
bool bk_diff_run(bk_diff *diff, uint32_t work);

/// Only at the end.
bk_diff_result bk_diff_get(const bk_diff *diff);
