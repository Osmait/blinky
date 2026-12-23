// The letters of some lines of a text, one after another in units of UTF-16, with a `\n` between
// two lines. They may leave out the blanks at the ends of each line.
#pragma once

#include "base/arena.h"
#include "features/diff_lines.h"
#include "features/diff_side.h"

#include <stdbool.h>
#include <stdint.h>

/// Which part of the lines of a change is compared. Both sides have the same one.
typedef enum bk_diff_slice_kind {
    /// Up to the start of the line after them.
    BK_DIFF_SLICE_TO_NEXT = 0,
    /// Up to the end of the last one, as there are no more. No side is empty.
    BK_DIFF_SLICE_TO_END,
    /// The same, from the end of the line before them.
    BK_DIFF_SLICE_FROM_BEFORE,
} bk_diff_slice_kind;

/// A place of the text.
typedef struct bk_diff_place {
    uint32_t line;
    uint32_t byte; // From the start of the text.
    bool is_line_start;
    bool is_line_end;
} bk_diff_place;

typedef struct bk_diff_slice {
    const bk_diff_text *text;
    uint16_t *letters;
    uint32_t *starts; // Where each line starts.
    uint8_t *cuts;    // A bit for each place that is not inside of what a person sees as a letter.
    uint32_t units_max;
    uint32_t lines_max;
    uint32_t count;
    uint32_t lines_count;
    uint32_t line_first;
    bool is_from_end; // The first line is only its end.
    bool is_trimmed;
    bool is_plain; // Every letter is one unit, so `cuts` is not written.

    // The last place that was asked for. They come in order.
    uint32_t place_line; // Of the slice.
    uint32_t place_unit;
    uint32_t place_bytes; // From where the letters of that line start.
} bk_diff_slice;

/// Up to `lines_max` lines with `units_max` units, counting line breaks.
bk_diff_slice bk_diff_slice_create(bk_arena *arena, uint32_t units_max, uint32_t lines_max);

bk_diff_slice_kind bk_diff_slice_kind_of(
    const bk_diff_text *original, const bk_diff_text *modified, const bk_diff_pair *lines);

/// Takes the letters of some lines. False if they do not fit.
bool bk_diff_slice_open(bk_diff_slice *slice, const bk_diff_text *text, bk_diff_slice_kind kind,
    bk_diff_range lines, bool is_trimmed);

bk_diff_side bk_diff_slice_side(const bk_diff_slice *slice);

/// The line of a place, from the first one of the slice.
uint32_t bk_diff_slice_line(const bk_diff_slice *slice, uint32_t unit);

/// Where the line of `unit` starts, and where the first line starts that is not before `unit`: the
/// end if there is none.
uint32_t bk_diff_slice_line_start(const bk_diff_slice *slice, uint32_t unit);
uint32_t bk_diff_slice_line_after(const bk_diff_slice *slice, uint32_t unit);

/// Whether a change may start or end here without cutting a letter of several units.
bool bk_diff_slice_is_cut(const bk_diff_slice *slice, uint32_t unit);

/// The word that a letter is in: letters of ASCII and digits. With `is_part`, only its part, as
/// `foo` in `fooBar`. False if the letter is of no word.
bool bk_diff_slice_word(
    const bk_diff_slice *slice, uint32_t unit, bool is_part, bk_diff_range *word);

/// The place in the text. When the blanks are left out, the start of a line is after them for where
/// a change starts, and before them for where it ends. The next call is for a place after this one,
/// or for `bk_diff_slice_rewind`.
bk_diff_place bk_diff_slice_place(bk_diff_slice *slice, uint32_t unit, bool is_end);
void bk_diff_slice_rewind(bk_diff_slice *slice);
