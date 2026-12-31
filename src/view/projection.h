// From the text to the rows of a view and back, with hidden lines, hints and wrapping in one place
// (D7). It follows its document, and measures the lines when somebody looks at them, or in steps.
//
// A row counts from the first one of the text. While there are lines above that nobody measured,
// its number is a guess, so what stays on the screen is a place of the text and never a row.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "text/followers.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/escapes.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/long_lines.h"
#include "view/spans.h"
#include "view/widths.h"
#include "view/wrapping.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

/// The rows of a line that are looked at together. A line may have any number of them.
#define BK_PROJECTION_ROWS 256U

typedef struct bk_projection_limits {
    uint32_t spans_max; // `bk_spans_create` says what for.
    uint32_t zones_max;
    uint32_t tall_max; // Ranges with a height of their own.
    uint32_t hints_max;
    uint32_t hint_text_max; // Bytes of all the hints together.
    bk_long_limits long_lines;
} bk_projection_limits;

/// Some rows of the line that somebody looked at last.
typedef struct bk_projection_line {
    bool is_valid;
    bool has_end; // The last row that is here is the last one of the line.
    uint32_t line;
    uint32_t first; // The first row that is here.
    uint32_t start; // Bytes of the text, without the line break.
    uint32_t end;
    uint32_t joined;      // Where the first row starts, in the line with its hints.
    uint64_t width;       // The visible width of the line before it.
    uint64_t start_width; // Where the rows after the first one of the line start.
    bk_line_rows rows;    // All the hints of the line, and the ends of the rows that are here.
    bool is_long;         // It is cut in parts.
} bk_projection_line;

/// The last line whose rows were counted to find a row. Commands and the screen go row by row, and
/// the next one is close to it.
typedef struct bk_projection_found {
    bool is_valid;
    uint32_t line;
    uint32_t row; // The first one of the line.
    uint32_t rows;
    uint64_t measures; // Of the projection, and `hides`: with others the rows moved.
    uint64_t hides;
} bk_projection_found;

/// How many lines the projection remembers the rows of: some more than the ones of a screen. One
/// takes the place of another whose number ends the same.
#define BK_PROJECTION_COUNTED 128U

/// Up to so many rows, a counted line also remembers where they end.
#define BK_PROJECTION_COUNTED_ROWS 4U

/// The rows of a line that somebody counted. A long line is not here, as it has its parts.
typedef struct bk_projection_counted {
    uint32_t line;
    uint32_t rows;                                         // Zero if there is none.
    bk_wrapping_cut cuts[BK_PROJECTION_COUNTED_ROWS - 1U]; // The last row ends with the line.
} bk_projection_counted;

/// Where the last line that was read is. The next one starts after its break.
typedef struct bk_projection_read {
    bool is_valid;
    uint32_t line;
    bk_line_bytes bytes;
} bk_projection_read;

/// Its own marks: the hints, the zones and the tall rows.
#define BK_PROJECTION_MARKS 3U
/// What a view has over it: the scroll and the frames.
#define BK_PROJECTION_OVER_MAX 2U

typedef struct bk_projection {
    bk_document *document;
    // A view follows its document once, so a document has room for more of them. The projection
    // tells each change to its own marks, which go first, and to what is over it, which goes last.
    bk_follower own[BK_PROJECTION_MARKS];
    bk_follower over[BK_PROJECTION_OVER_MAX];
    uint32_t over_count;
    bk_spans spans;
    bk_hints hints;
    bk_heights heights;
    bk_long_lines long_lines;
    bk_escapes escapes; // Only used if the rules cut there.
    bk_line_rules rules;
    uint32_t row_height; // Pixels.
    uint32_t measured;   // Every line before it was measured.
    uint32_t rough_line; // The lines measured with a letter whose width was missing.
    uint32_t rough_lines;
    uint32_t touched; // The lines that changed inside, whose rows are a guess when a command ends.
    uint32_t touched_lines;
    uint64_t version;     // It goes up when the hints or the rules change, and not with the text.
    uint64_t widths;      // It goes up when the letters may be as wide as they were not.
    uint64_t widths_seen; // The changes of the widths of the app, then.
    uint64_t hides;       // It goes up when lines are hidden or seen again.
    uint64_t shows_all;   // It goes up when an edit takes out all that was seen: nobody hides now.
    uint64_t measures;    // It goes up when some lines are measured: the rows after them may move.
    uint64_t moves;       // It goes up when some rows of a long line that were a guess are counted.
    bk_projection_line line;
    bk_projection_found found;
    bk_projection_read read;
    bk_reader_near near; // Of the last line that somebody read.
    bk_projection_counted *counted;
    bk_wrapping_cut *cuts;  // Of `line`.
    bk_row_hint *row_hints; // Of `line`.
} bk_projection;

/// A row, and a byte of it, counting the letters of its hints.
typedef struct bk_view_place {
    uint32_t row;
    uint32_t at;
} bk_view_place;

/// What a row is.
typedef struct bk_view_row {
    uint64_t start_width;  // The blanks before it, if it is not the first one of its line.
    uint64_t width_before; // The visible width of its line before it: the tabs go on from there.
    uint32_t row;
    uint32_t line;
    uint32_t row_in_line;
    uint32_t joined;  // Where it starts, in the line with its hints.
    uint32_t bytes;   // With its hints.
    bool is_last;     // Of its line.
    bool is_cut_last; // It was the last one, and `bytes` is less than what it had.
} bk_view_row;

/// It starts with every line as one row. The arena gives all its memory.
bk_projection bk_projection_create(bk_arena *arena, const bk_projection_limits *limits);

/// From now on it follows a document, until `bk_projection_detach`. Its address cannot change
/// meanwhile. `BK_LIMIT_REACHED` if too many objects follow it. Leaving it also drops its hints and
/// what has a height.
bk_result bk_projection_attach(
    bk_projection *projection, bk_document *document, const bk_line_rules *rules);
void bk_projection_detach(bk_projection *projection);

/// From now on something hears the changes of the document after the projection, until it is
/// removed or before the projection leaves. There is room for `BK_PROJECTION_OVER_MAX`.
void bk_projection_over_add(bk_projection *projection, const bk_follower *follower);
void bk_projection_over_remove(bk_projection *projection, const void *context);

/// Another width, font or tab. Every line has to be measured again, but not now.
void bk_projection_rules_set(bk_projection *projection, const bk_line_rules *rules);

/// Another number when some row that was seen may be another one now. The rows of a long line may
/// be others when there are as many as before, and that is not in `measures`.
uint64_t bk_projection_seen_version(const bk_projection *projection);

/// For who asks for several things that have to agree, as the row of a place and its top. Each of
/// them may measure something, and move the rows that were there before. So it asks for all of them
/// again until a whole turn measures nothing:
///
///     bk_settling settling = {.turns = 0};
///     while (bk_projection_is_moving(projection, &settling)) { ... }
///
/// A turn that looks at more long lines than are kept (`BK_LONG_LINES`) may always count some of
/// them again, so it also ends after `BK_SETTLING_TURNS_MAX`. Three were the most that a test
/// needed.
#define BK_SETTLING_TURNS_MAX 32U

typedef struct bk_settling {
    uint64_t version;
    uint32_t turns; // The ones that started.
} bk_settling;

bool bk_projection_is_moving(const bk_projection *projection, bk_settling *settling);

/// Whether some line was measured without knowing how wide a letter of it is. What was answered
/// since then is of no use: the app gives the widths that are missing, and asks again.
bool bk_projection_is_rough(const bk_projection *projection);

/// The width of some letters. The rules have the widths of the app. If it does not end well, the
/// letters before the one that fails have theirs. Another width for a letter that had one measures
/// every line again, so for another font it is better to clear them and set the rules.
bk_result bk_projection_widths_set(
    bk_projection *projection, const bk_letter_width *letters, uint32_t letters_count);

/// Measures some lines that nobody measured, from the first one. False if there are none left. If
/// widths are missing it does nothing.
bool bk_projection_step(bk_projection *projection);

uint32_t bk_projection_rows(const bk_projection *projection);

/// Hides or shows some lines. At least one line is always seen: `BK_INVALID`, and nothing happens,
/// if it would hide the last one. `BK_LIMIT_REACHED` if there would be too many ranges.
bk_result bk_projection_hide(bk_projection *projection, bk_line line, uint32_t lines, uint32_t by);
bk_result bk_projection_show(bk_projection *projection, bk_line line, uint32_t lines, uint32_t by);
bool bk_projection_is_seen(const bk_projection *projection, bk_line line);

/// The same as `bk_hints_add` and `bk_hints_remove`.
bk_result bk_projection_hint_add(
    bk_projection *projection, const bk_hint_options *options, bk_mark *added);
void bk_projection_hint_remove(bk_projection *projection, bk_mark hint);

/// The row that has a byte of the text. In a hidden line, the end of the line that is seen before
/// it, or the start of the first one that is seen.
bk_view_place bk_projection_place_of(
    bk_projection *projection, bk_byte place, bk_affinity affinity);

/// The byte of the text at a place of a row. Past its end, its last one.
bk_byte bk_projection_text_at(bk_projection *projection, bk_view_place place);

/// On which side of a cut or of a hint a place is, for who keeps only the byte of the text. Zero is
/// the side of `bk_projection_place_of` without an affinity.
uint32_t bk_projection_aside(bk_projection *projection, bk_view_place place);
/// The place of a byte on that side, or on the usual one if there is no such side any more.
bk_view_place bk_projection_place_aside(bk_projection *projection, bk_byte place, uint32_t aside);

/// The place where the cursor stops if it wants to be at this one: `normalizePosition`.
bk_view_place bk_projection_stop(
    bk_projection *projection, bk_view_place place, bk_affinity affinity);

/// What a row is. If its line was a guess, it is measured, and the answer may be a row close to it.
/// `line` has its line until somebody asks for another one.
bk_view_row bk_projection_row(bk_projection *projection, uint32_t row);

/// The closest line that is seen, from one on to the end or to the start, or `UINT32_MAX`.
uint32_t bk_projection_line_seen(const bk_projection *projection, uint32_t line, bool is_up);

/// Measures the lines around one that nobody measured, so many that are seen to each side.
void bk_projection_measure(bk_projection *projection, bk_line line, uint32_t around);

/// The rows of one line that is seen, for `vertical.h`. The first one reads the line.
uint32_t bk_projection_line_rows(bk_projection *projection, bk_line line);

/// Reads all of a line that is seen, if some of its rows are a guess.
void bk_projection_line_finish(bk_projection *projection, bk_line line);
/// The row of the line that has a byte of the text, which is in the line.
uint32_t bk_projection_line_row(
    bk_projection *projection, bk_line line, bk_byte place, bk_affinity affinity);
/// Whether there is room for one more line that is not as the others. What the zones may need when
/// the text changes is kept for them.
bool bk_projection_has_room(const bk_projection *projection);
/// Whether there is room to hide some lines anywhere. In the middle of a span, that makes three.
bool bk_projection_has_room_to_hide(const bk_projection *projection);
/// A line is going to leave its span, and then nobody knows the rows of each of the others.
void bk_projection_unmeasure(bk_projection *projection, bk_line line);
