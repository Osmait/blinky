// Where the rows of a long line start, one place for each few KiB, so that nobody has to walk all
// of it for a key. `docs/budgets/view.md` says how, and ADR 0003 why.
//
// A line is cut in parts, and each one starts where a row does. A part is *counted* if its rows are
// right for its start and the start of the next one, and *linked* if it starts where the walk of
// the one before ends. When every part is both, the rows are the ones of the whole line. Until
// then, some of them start where somebody guessed.
#pragma once

#include "base/arena.h"
#include "view/line_walk.h"

#include <stdbool.h>
#include <stdint.h>

/// The long lines that are known at the same time. A screen has two of them, and some more are for
/// the cursors and for the one that is measured.
#define BK_LONG_LINES 4U

typedef struct bk_long_limits {
    uint32_t parts_max;   // Of each line. With zero, no line is long.
    uint32_t part_bytes;  // How long they are, if there is room for all.
    uint32_t line_bytes;  // A line is long from so many on, with its hints.
    uint32_t exact_bytes; // Up to so many, all of its parts are always right.
    uint32_t step_rows;   // The ones that are walked at once after an edit, and in one step.
} bk_long_limits;

#define BK_LONG_PART_LINKED (1U << 0U)
#define BK_LONG_PART_COUNTED (1U << 1U)
#define BK_LONG_PART_GUESS (1U << 2U) // There is no walk to its start.
#define BK_LONG_PART_LOOSE (1U << 3U) // A guess that may be in the middle of a letter.
#define BK_LONG_PART_ROUGH (1U << 4U) // Some width was missing when it was counted.
#define BK_LONG_PART_TABS (1U << 5U)  // `has_tabs` of its walk.

typedef struct bk_long_line {
    uint64_t used; // When somebody asked for it, or zero if it has no line.
    uint64_t start_width;
    uint64_t version; // It goes up when some row may be another one.
    uint32_t line;
    uint32_t text_bytes;
    uint32_t hint_bytes;
    uint32_t part_bytes;
    uint32_t count_max;
    uint32_t count;
    uint32_t rows;
    uint32_t exact; // The parts before it are counted, and the ones after them linked.
    bool is_cutting_escaped;
    bool is_edited; // Since somebody asked for it.
    // Of each part. The walks are as they were when they were made: what is before may have changed
    // since then, and `starts`, `texts` and `widths` say where they are now.
    bk_line_walk *walks;
    uint64_t *widths; // The visible width before its first row.
    uint32_t *starts; // Where that row starts, in the line with its hints.
    uint32_t *texts;  // The next letter of its walk, in the line without them.
    uint32_t *rows_of;
    uint8_t *flags;
} bk_long_line;

typedef struct bk_long_lines {
    bk_long_line lines[BK_LONG_LINES];
    bk_long_limits limits;
    uint64_t clock;
} bk_long_lines;

/// What somebody looks for in a line: one of its rows, or a byte with its hints.
typedef struct bk_long_goal {
    uint32_t row;
    uint32_t joined;
    bool is_row;
    bool is_left; // Where two rows meet, a byte is in the second one unless it is left.
} bk_long_goal;

bk_long_lines bk_long_lines_create(bk_arena *arena, const bk_long_limits *limits);

/// Whether it is cut in parts. It has to wrap.
bool bk_long_lines_has(const bk_long_lines *lines, const bk_line_source *source);

/// The one that has a line, or NULL.
bk_long_line *bk_long_lines_find(bk_long_lines *lines, uint32_t line);

/// The one that another line may take: nobody asked for it since longer than for the others. One
/// that is always walked whole goes before any other, because it comes back as it was, without
/// guesses.
bk_long_line *bk_long_lines_oldest(bk_long_lines *lines);

/// All of it is a guess, but for its start. `rows` is how many there were, or zero.
void bk_long_lines_open(bk_long_lines *lines, bk_long_line *own, const bk_line_source *source,
    uint32_t line, uint32_t rows);

/// Whether it still is the line of the source, after `bk_long_lines_change`. If it is not, it has
/// to be opened again.
bool bk_long_line_is_of(const bk_long_line *own, const bk_line_source *source);
bool bk_long_line_is_exact(const bk_long_line *own);

/// Goes on from the first part that is not right, until so many rows were counted or all of them
/// are right. After an edit, it is the first thing to do.
void bk_long_line_step(bk_long_line *own, const bk_line_source *source, uint32_t rows_max);

/// The part that has what somebody looks for, counted. A row past the end is the last one.
uint32_t bk_long_line_part(
    bk_long_line *own, const bk_line_source *source, const bk_long_goal *goal);

/// The rows before a part, and the walk from its start.
uint32_t bk_long_line_rows_before(const bk_long_line *own, uint32_t part);
bk_line_walk bk_long_line_walk(
    const bk_long_line *own, const bk_line_source *source, uint32_t part);

/// An edit of the text, by lines and by bytes of its first line. The ones that it cuts or joins are
/// forgotten.
typedef struct bk_long_change {
    uint32_t line;
    uint32_t lines_removed;
    uint32_t lines_added;
    uint32_t start; // From the start of the line.
    uint32_t end_old;
    uint32_t end_new;
    // A hint that comes at `start`, or that goes: nothing of the text changes then.
    int32_t hints;      // One more, or one less.
    int32_t hint_bytes; // Of its text.
} bk_long_change;

/// Whether something is kept of some line from one to another.
bool bk_long_lines_has_in(const bk_long_lines *lines, uint32_t first, uint32_t last);

void bk_long_lines_change(bk_long_lines *lines, const bk_long_change *change);

/// The widths that were missing are there now.
void bk_long_line_rough_forget(bk_long_line *own);
bool bk_long_line_is_rough(const bk_long_line *own);

void bk_long_line_clear(bk_long_line *own);
void bk_long_lines_clear(bk_long_lines *lines);
