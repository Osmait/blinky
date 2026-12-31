// How many rows the lines have: one tree of spans of lines (ADR 0003). It only counts. What a line
// says, and why it is hidden, is known by who calls. `docs/budgets/view.md` says what it costs.
#pragma once

#include "base/arena.h"
#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stdint.h>

/// A longer one becomes several. The bits above it say what the span is.
#define BK_SPAN_LINES_MAX 65535U
/// Lines that wrap in their own way go together up to here, so finding a row reads few of them.
#define BK_SPAN_MIXED_LINES_MAX 32U
#define BK_SPAN_MIXED_ROWS_MAX 64U
#define BK_SPANS_MAX (1U << 24U)

typedef enum bk_span_kind {
    BK_SPAN_HIDDEN, // Its lines have no rows.
    BK_SPAN_EVEN,   // All its lines have the same rows.
    BK_SPAN_TOTAL,  // Only the rows of all together are known. It may have many lines. If it has
                    // one, its rows may change, and it is not joined with others.
    BK_SPAN_GUESS,  // Nobody measured it, or it was with another width.
} bk_span_kind;

/// Who hides some lines, as the `source` of `setHiddenAreas`. They are seen when nobody does.
#define BK_HIDDEN_BY_APP 1U
#define BK_HIDDEN_BY_FOLDS 2U
#define BK_HIDDEN_BY_ALL 3U

/// What a line has that is not a normal row. A line with this is alone in its span.
typedef struct bk_span_extra {
    uint32_t rows;   // How many of its rows have a height of their own.
    uint32_t height; // Of those rows and of its zones.
} bk_span_extra;

typedef struct bk_span {
    uint32_t line;
    uint32_t lines;
    uint32_t row; // The first one, counted from the first line.
    uint32_t rows;
    bk_span_extra extra_before; // Of all the lines before.
    bk_span_extra extra;
    bk_span_kind kind;
    uint32_t hidden_by; // BK_HIDDEN_BY_... of all its lines. Zero if they are seen.
} bk_span;

typedef struct bk_spans {
    bk_tree_nodes nodes;
    uint32_t root;
    uint32_t spans_max;
    uint32_t rows;        // Of all of them, which is asked for each row that is painted.
    uint32_t lines;       // The same, asked for each line that changes.
    uint32_t alone_count; // The spans that are never joined: hidden, or with extras.
    uint32_t epoch;       // One more with each width. A span of another epoch is a guess.
    uint32_t keep_line;   // What is on the screen: it is the last to be joined.
    uint32_t keep_lines;
    uint32_t sweep_line;  // Where the next ones will be joined to make room.
    uint32_t sweep_count; // How many times they were.
    uint32_t hidden_by;   // Everybody that hid lines since it was opened.
    uint64_t changes;     // It goes up when some lines may have other rows, or are a guess now.
} bk_spans;

/// `spans_max` is at least twice the hidden ranges and the lines with extras that there may be, and
/// one more for each `BK_SPAN_LINES_MAX` lines. What is over it remembers how the lines wrap.
bk_spans bk_spans_create(bk_arena *arena, uint32_t spans_max);

/// Whether so many spans more may be hidden or have extras. Who does not ask, and needs more than
/// there are, stops the program.
bool bk_spans_has_room(const bk_spans *spans, uint32_t alone_more);

/// All the lines of a document, without measuring. Forgets what there was.
void bk_spans_open(bk_spans *spans, uint32_t lines);

/// As one span from the first line. Its kind says nothing.
bk_span bk_spans_total(const bk_spans *spans);

/// Only the rows of the total, or its lines, with much less work.
uint32_t bk_spans_rows(const bk_spans *spans);
uint32_t bk_spans_lines(const bk_spans *spans);

bk_span bk_spans_at_line(const bk_spans *spans, uint32_t line);
/// The one that has a row, which is less than the total.
bk_span bk_spans_at_row(const bk_spans *spans, uint32_t row);
/// The one at a height, which is less than the total, if a normal row is `row_height`.
bk_span bk_spans_at_height(const bk_spans *spans, uint64_t height, uint32_t row_height);

/// Where the last span was, for who goes over the ones that are together. It starts with zeros, and
/// starts again when the spans change.
typedef struct bk_spans_near {
    const bk_tree_node *leaf;
    uint32_t line; // The lines of the leaf.
    uint32_t line_end;
    uint32_t at; // The last span in it, and everything before.
    bk_tree_sums before;
} bk_spans_near;

/// The same as `bk_spans_at_line`, and much less work if the line is close to the last one.
bk_span bk_spans_near_line(const bk_spans *spans, uint32_t line, bk_spans_near *near);

/// Whether the rows before a line inside of a span that is seen are found by reading few lines.
bool bk_span_is_known(const bk_span *span);

/// The height of so many rows with their extras.
uint64_t bk_spans_height(uint32_t rows, bk_span_extra extra, uint32_t row_height);

typedef struct bk_spans_measure {
    uint32_t line;
    uint32_t lines; // None of them is hidden, and one with extras goes alone.
    uint32_t rows;
    bool is_even; // One line that is not even stays apart, as its rows may change.
} bk_spans_measure;

/// How many rows some lines have now. They keep their extras.
void bk_spans_measured(bk_spans *spans, const bk_spans_measure *measure);

/// The rows of one line that is seen, and its extras.
void bk_spans_line_set(bk_spans *spans, uint32_t line, uint32_t rows, bk_span_extra extra);

/// The extras of one line, hidden or not. Zeros if it has none.
void bk_spans_extra_set(bk_spans *spans, uint32_t line, bk_span_extra extra);

/// `line` is another one, and after it `removed` lines become `added` new ones, which are hidden if
/// it is. `line` keeps its extras.
void bk_spans_lines_change(bk_spans *spans, uint32_t line, uint32_t removed, uint32_t added);

/// Some lines changed inside, and may have other rows. Until somebody measures them, the ones they
/// had are a guess: the rows after them do not move. They keep their extras.
void bk_spans_lines_guess(bk_spans *spans, uint32_t line, uint32_t lines);

/// The lines that change lose their extras.
void bk_spans_hide(bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by);
void bk_spans_show(bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by);

/// How many spans more that are never joined there may be after one of those.
uint32_t bk_spans_hide_more(const bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by);
uint32_t bk_spans_show_more(const bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by);

/// Every line may have other rows: another width, font or tab. It does not go over them.
void bk_spans_stale(bk_spans *spans);

/// The same for some lines, and the ones that share a span with them.
void bk_spans_lines_stale(bk_spans *spans, uint32_t line, uint32_t lines);

/// What is on the screen, which each frame says. It is the last to be joined to make room.
void bk_spans_keep(bk_spans *spans, uint32_t line, uint32_t lines);
