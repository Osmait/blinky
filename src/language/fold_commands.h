// Folding and opening: the actions of `folding.ts` of Monaco. Each one goes by the ranges that are
// shown. If the text has changed after they were found, `bk_folds_step` finds them first.
//
// The lines are the first ones of what is selected, in order. The answers of the ones that fold or
// open say whether something changed.
#pragma once

#include "base/result.h"
#include "language/fold_ranges.h"
#include "language/folds.h"

#include <stdbool.h>
#include <stdint.h>

/// As many levels as there are.
#define BK_FOLD_LEVELS_ALL UINT32_MAX

/// `editor.fold` without arguments: the smallest range around each line that is still open.
bool bk_folds_fold(bk_folds *folds, const bk_fold_lines *lines);

/// `editor.fold` and `editor.unfold` with arguments, and the recursive ones: the range around each
/// line, with so many levels of the ones inside of it or of the ones around it. Without any line,
/// all of the ranges.
bool bk_folds_set_down(
    bk_folds *folds, bool collapses, uint32_t levels, const bk_fold_lines *lines);
bool bk_folds_set_up(bk_folds *folds, bool collapses, uint32_t levels, const bk_fold_lines *lines);

/// `editor.toggleFold`, and with every level `editor.toggleFoldRecursively`.
bool bk_folds_toggle(bk_folds *folds, uint32_t levels, const bk_fold_lines *lines);

/// `editor.foldLevel1` and the rest: the ranges of one level, from 1 on, without the ones that have
/// one of the lines.
bool bk_folds_fold_level(bk_folds *folds, uint32_t level, const bk_fold_lines *lines);

/// `editor.foldAllExcept` and `editor.unfoldAllExcept`: the ones that are not around the ranges of
/// the lines, nor inside of them.
bool bk_folds_set_rest(bk_folds *folds, bool collapses, const bk_fold_lines *lines);

/// `editor.foldAllBlockComments`, `editor.foldAllMarkerRegions` and
/// `editor.unfoldAllMarkerRegions`: by what the app said of each range, or else by the text of its
/// first line.
bool bk_folds_fold_comments(bk_folds *folds);
bool bk_folds_set_regions(bk_folds *folds, bool collapses);

/// `editor.toggleImportFold`.
bool bk_folds_toggle_imports(bk_folds *folds);

/// The lines where the actions that go from one range to another go to, or `BK_FOLD_NONE`.
uint32_t bk_folds_parent_line(const bk_folds *folds, uint32_t line);
uint32_t bk_folds_previous_line(const bk_folds *folds, uint32_t line);
uint32_t bk_folds_next_line(const bk_folds *folds, uint32_t line);

/// Opens what hides some lines: the ones where each selection starts, when it does not move any
/// more. Monaco waits 200 ms.
bool bk_folds_reveal(bk_folds *folds, const bk_fold_lines *lines);

typedef enum bk_fold_click {
    BK_FOLD_CLICK_ICON,
    BK_FOLD_CLICK_END,   // After the last letter of the line, and just there.
    BK_FOLD_CLICK_AFTER, // Further away, where there is nothing.
} bk_fold_click;

typedef struct bk_fold_press {
    uint32_t line;
    bk_fold_click where;
    bool is_around;    // With Alt: the ranges that are not around it nor inside of it.
    bool is_recursive; // With Shift, or with the middle button.
} bk_fold_press;

bool bk_folds_press(bk_folds *folds, const bk_fold_press *press);

/// One selection.
typedef struct bk_fold_selection {
    uint32_t first_line;
    uint32_t last_line;
    bool ends_at_start; // Where its last line starts, so nothing of it is selected.
    bool is_empty;
} bk_fold_selection;

/// `editor.createFoldingRangeFromSelection`: a range for each selection with more than one line,
/// already folded. `*line` gets the line where the cursor goes, or `BK_FOLD_NONE` if none has them.
/// `BK_LIMIT_REACHED` if some range had no room.
bk_result bk_folds_make(
    bk_folds *folds, const bk_fold_selection *selections, uint32_t count, uint32_t *line);

/// `editor.removeManualFoldingRanges`: the ones made by hand that the selections touch, or around
/// the empty ones. If one of those has none around, all of them.
void bk_folds_remove_made(bk_folds *folds, const bk_fold_selection *selections, uint32_t count);

/// A range as it is kept from one session to the next: `CollapseMemento` of Monaco.
typedef struct bk_fold_saved {
    uint32_t start_line;
    uint32_t end_line;
    int32_t checksum; // Of its second line and its last one, or 0 if nobody knows it.
    bk_fold_source source;
    bool is_collapsed;
} bk_fold_saved;

/// The folded ranges and the ones made by hand. Answers how many there are, and writes up to `max`.
uint32_t bk_folds_save(const bk_folds *folds, bk_fold_saved *saved, uint32_t max);

/// Puts them back, if their lines are still the same ones. They come in order, or it is
/// `BK_INVALID` and nothing happens. `has_folded_imports` is what the folds had when they were
/// saved. `BK_LIMIT_REACHED` if some had no room.
bk_result bk_folds_restore(
    bk_folds *folds, const bk_fold_saved *saved, uint32_t count, bool has_folded_imports);

/// Where a line that is hidden goes: the one that is seen above it. The same line if it is seen.
/// After something was folded, the ends of a selection that are hidden go to the end of that line.
uint32_t bk_folds_seen_line(const bk_folds *folds, uint32_t line);
