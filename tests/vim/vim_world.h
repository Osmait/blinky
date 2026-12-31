// A document, an editor and the engine, as an app has them.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define WORLD_DOCUMENT_BYTES (1U << 17U)
#define VIM_WORLD_UNDO_STEPS 8192U

typedef struct vim_world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_view *view;           // NULL if it has no size.
    blk_languages *languages; // NULL if it has no language.
    blk_vim *vim;
    blk_editor *other; // Of the second window. NULL if there is none.
    uint32_t window;
    uint32_t other_window; // With the other one, `window` says which of both gets the keys.
    blk_editor *closed;    // Of a random test: the one that is read-only, or NULL.
    uint32_t closed_keys;  // How many more keys it stays so.
    blk_anchor marks[2];   // Of a test: where the cursor of the other window has to be.
    uint64_t time;
    uint32_t rooms_given; // How many requests of room there were.
    uint32_t said;        // And messages and bells, while it gives room.
    uint32_t rooms_max;   // In a random test, the ones after it are refused. Zero is any number.
    bool gives_room;      // Each request of room has its answer at once.
    bool has_marks;
    bool has_moved_lines; // `:m` was typed. A cursor goes with its line, and no mark does.
    bool has_click;       // One that the module was not told, so its cursor is still the old one.
    bool has_one_key;     // No call may give it more of them than one.
    bool types_text;      // Of a random test: its keys come as the text of an input method.
} vim_world;

/// What a refusal says that `waiting.c` makes up: there is nothing to reserve.
#define WORLD_BYTES_NOT_MISSING 12345U

/// The document that `waiting.c` refuses nothing, to compare it with one that waits. Or `NULL`.
extern const blk_document *waiting_never;

// Of `least`.
#define VIM_WORLD_LEAST_KEYS 1U    // `keys_max`.
#define VIM_WORLD_LEAST_INSERT 16U // `insert_bytes_max`: what `.` and CTRL-A write again.
#define VIM_WORLD_LEAST_TEXT 512U  // `text_bytes_max`: the registers.

/// `columns` and `rows` are of the window, or zero for one without a view.
typedef struct vim_world_size {
    uint32_t columns;
    uint32_t rows;
    uint32_t document_bytes;    // The limit of the document. Zero is a usual one.
    uint32_t undo_steps;        // The same.
    uint32_t work_bytes;        // The room of one key. The same.
    uint32_t repeat_keys;       // Of a macro, and of what `.` repeats. The same.
    uint32_t least;             // A bit for each limit of the module that is its least one.
    const blk_grammar *grammar; // The language of the editor, or NULL.
    uint32_t flags;             // Of the module.
    uint32_t bidi_bytes;        // Of the view, for lines from right to left.
    uint32_t direction;         // BLK_DIRECTION_FROM_LEFT or another.
} vim_world_size;

/// Of its view: it wraps, and each letter has the same width.
blk_view_settings vim_world_settings(uint32_t columns, uint32_t rows);

void vim_world_open(vim_world *self, blk_piece text, uint64_t cursor, vim_world_size size);
void vim_world_close(vim_world *self);

/// Types keys as Vim writes them, and says what the engine answered.
blk_result vim_world_keys(vim_world *self, const char *keys);

/// A line of `:`.
blk_result vim_world_command(vim_world *self, const char *line);

/// Opens a second window of the same document, with an editor of its own.
void vim_world_split(vim_world *self);

/// The keys go to the other window from now on, and before that they come back.
void vim_world_go(vim_world *self);

/// The app changes the text by itself, or selects in the editor of the window: a click if both are
/// the same. It does not say it to the engine.
void vim_world_edit(vim_world *self, uint64_t start, uint64_t end, const char *text);
void vim_world_select(vim_world *self, uint64_t anchor, uint64_t cursor);

/// A click, and the app says it.
void vim_world_click(vim_world *self, uint64_t place);

/// Answers the requests of room, if the world gives it. The other events go away.
blk_result vim_world_give_room(vim_world *self, blk_result result);

blk_vim_state vim_world_state(vim_world *self);

/// The text goes in `bytes`, with a zero at the end. Ends the test if it does not fit.
uint32_t vim_world_text(vim_world *self, char *bytes, uint32_t bytes_max);

blk_piece vim_piece(const char *text);

/// Ends the test if the text is another one, or the cursor is not at a byte.
void vim_world_check(vim_world *self, const char *text, uint64_t cursor);

// What a build of the module calls in place of the document: `waiting.c`.
blk_result waiting_edit_room(blk_document *document, const blk_command *command,
    uint32_t more_edits, uint64_t more_bytes, blk_answer *answer);
blk_result waiting_undo_room(blk_document *document, uint32_t is_redo, blk_answer *answer);

/// Some keys over a text in a window of 80 by 22, and what is left.
typedef struct vim_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
} vim_row;

/// Checks each row in a window of its own, and says the ones that are not so.
void vim_world_rows(const vim_row *rows, uint32_t count);
