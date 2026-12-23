// The guides of indentation: how many there are in each line, and which one the cursor is in.
// `getLinesIndentGuides` and `getActiveIndentGuide` of Monaco, from how each line starts.
//
// While some lines are not known yet, a few of the text are read, and the answer says whether they
// were enough. `docs/budgets/folds.md` says what they cost.
#pragma once

#include "language/indents.h"

#include <stdbool.h>
#include <stdint.h>

/// How many lines that nobody knows yet a call reads at most, besides the ones that it is asked.
#define BK_GUIDES_READS_MAX 1024U
/// The active guide goes no further than this from its line, as in Monaco.
#define BK_GUIDES_AWAY_MAX 50000U

/// Writes how many guides each one of `count` lines has, from `first` on. A blank line has the ones
/// of the lines with text around it. `indent_size` is what separates two guides, in columns. False
/// if some blank line may have others, because what is around it is not known.
bool bk_guides_of_lines(
    bk_indents *indents, uint32_t indent_size, uint32_t first, uint32_t count, uint16_t *levels);

typedef struct bk_guides_around {
    uint32_t line;       // The one of the cursor.
    uint32_t first_line; // Nobody looks further than these two, but for the next line of `line`.
    uint32_t last_line;
} bk_guides_around;

typedef struct bk_guide_active {
    uint32_t start_line;
    uint32_t end_line;
    uint32_t level;   // From 1 on. Zero if there is none.
    bool is_complete; // False if some lines were not known, and it may be longer.
} bk_guide_active;

/// The guide that goes along the lines around one.
bk_guide_active bk_guides_active(
    bk_indents *indents, uint32_t indent_size, const bk_guides_around *around);
