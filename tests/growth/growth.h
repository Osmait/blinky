// What an operation costs, counted and not timed: how many pieces of code run without a jump, and
// how many bytes are moved. It is the same number in any computer, however busy it is.
//
// Each row of `growth_rows.c` does one thing in a text of some size and in one four times as large.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

/// Counted since the last `growth_work_start`.
uint64_t growth_work(void);
void growth_work_start(void);

/// What `size` is of.
typedef enum growth_text {
    GROWTH_CODE,    // Lines of TypeScript, in functions of ten lines.
    GROWTH_SAME,    // Lines that are all the same.
    GROWTH_BLANK,   // Lines without anything.
    GROWTH_BLANKS,  // Lines with four spaces.
    GROWTH_COMMENT, // Lines of one comment, which ends in the last one.
    GROWTH_NEST,    // Lines, each one with a bracket that is inside of the one before.
    GROWTH_LONG,    // Words of one line.
    GROWTH_LETTERS, // Letters of one word.
    GROWTH_SPACES,  // Spaces of one line.
    GROWTH_SIGNS,   // Signs of one line, with a space after each one.
    GROWTH_PAIRS,   // Pairs of brackets of one line, without anything inside.
    GROWTH_APART,   // Pairs of brackets of one line, with a sign after each one: half of the size.
    GROWTH_TAGS,    // Lines of an element each, with a tag inside that nobody closes.
    GROWTH_QUOTES,  // Lines of a value that has a tag, and each tag goes on with the values below.
    GROWTH_BLOCKS,  // Lines of a letter in five blocks, with a blank line after each one.
    GROWTH_FLAGS,   // Two flags of one line: what each half is of depends on all the ones before.
    GROWTH_ENDS,    // Spaces of one line after a letter, and in five lines each one has its own.
} growth_text;

typedef enum growth_cursors {
    GROWTH_MIDDLE, // One, in the middle of the text.
    GROWTH_START,
    GROWTH_END,
    GROWTH_ALL,   // The whole text is selected.
    GROWTH_LINES, // One in each line, after its fourth letter if it has so many.
    GROWTH_BACK,  // The same, given from the last line to the first one.
    GROWTH_WORDS, // One in each word of the only line.
} growth_cursors;

/// In which order an app gives many cursors. It is theirs, and the first one is the main one, so a
/// command may not cost more in one than in another.
typedef enum growth_order {
    GROWTH_FORWARDS,
    GROWTH_BACKWARDS,
    GROWTH_DEALT, // One of each fifth of the text, and again.
    GROWTH_ORDERS,
} growth_order;

/// How much more work may be done when there is four times as much of everything.
typedef enum growth_limit {
    GROWTH_HARDLY,  // The same, or some more steps down a tree.
    GROWTH_AS_MUCH, // Four times. Sorting is inside of this too.
} growth_limit;

typedef struct growth_world {
    app_memory memory;
    uint32_t size;
    blk_languages *languages;
    blk_document *document;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_editor *editor;
    blk_folds *folds;
    blk_view *view;
    blk_decorations *decorations;
    blk_finding *finding;
    blk_growing *growing;
    blk_vim *vim;
    uint32_t window;
} growth_world;

typedef struct growth_row growth_row;
struct growth_row {
    const char *name;
    growth_text text;
    growth_cursors cursors;
    growth_limit limit;      // Of the action, with the frame after it, and of undoing it.
    growth_limit limit_rest; // Of what the app does later in the background.
    const char *letters;     // That are typed, or the keys of Vim. `#` is the size.
    // NULL is `command` of the editor.
    void (*prepare)(growth_world *world, const growth_row *row);
    void (*run)(growth_world *world, const growth_row *row);
    uint32_t command; // BLK_DO_..., or what `run` says.
    uint32_t flags;
    uint32_t way;
    uint32_t bidi; // `bidi_bytes_max` and `row_bytes_max` of the view. Zero is the usual one.
    // The test tries every order, and cuts a text of one line in five for some, whatever a row
    // says.
    growth_order order;
    bool has_fifths;
    bool is_ruby; // The code is of Ruby, which has `indentationRules`, and not of TypeScript.
    // On purpose it changes neither the text nor the selections, the scroll or the rows: it reads,
    // or it is refused. Without it, a row that does so fails, as its cost says nothing.
    bool is_still;
    // The answer depends on the order of the cursors, so the command has to go as the app gave them
    // and another order is other work. Only the one of the text is tried.
    bool is_in_turns;
    // It leaves long lines, and more of them in the larger text than one call reads in the small
    // one. So the longest call grows too, and it is not looked at.
    bool has_long_lines;
};

extern const growth_row growth_rows[];
extern const uint32_t growth_rows_count;

/// The ones that have to be refused.
extern const growth_row growth_wrong[];
extern const uint32_t growth_wrong_count;

/// The rows of `blinky_large`. Their file has `size` pages of some bytes, and the text of the world
/// is of no use to them. Only what they are about is counted.
void growth_large_saved(growth_world *world, const growth_row *row);
void growth_large_grown(growth_world *world, const growth_row *row);
void growth_large_replaced(growth_world *world, const growth_row *row);
void growth_large_erased(growth_world *world, const growth_row *row);
void growth_large_back(growth_world *world, const growth_row *row);

/// Opens everything that an app has, with nothing left to do in the background.
void growth_world_open(growth_world *self, const growth_row *row, uint32_t size);
void growth_world_close(growth_world *self);

/// Paints a frame until it is right.
void growth_frame(growth_world *self);

/// What an app does when nobody types, until there is nothing left. The work of its longest call,
/// of the ones that are told how many lines to read.
uint64_t growth_rest(growth_world *self);

/// Types keys of Vim, with the size in place of each `#`.
void growth_keys(growth_world *self, const char *form);
