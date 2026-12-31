// An editor with all that some command looks at: a language, its colours, its brackets and what
// grows a selection. For the tests that go over every command.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "growth/sweep_commands.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define COMMAND_TEXT_BYTES 1024U
#define COMMAND_CURSORS 16U

/// The languages of every world.
#define COMMAND_TYPESCRIPT 0U
#define COMMAND_RUBY 1U // Its lines have rules of indentation.

typedef enum room_limit {
    ROOM_TEXT, // Of the document, which can have more later.
    ROOM_UNDO_STEPS,
    ROOM_ANCHORS, // Of the document too.
    ROOM_EDITS,
    ROOM_EDITS_TEXT,
    ROOM_LINE,
    ROOM_SORT_LINES,
    ROOM_FIND,
    ROOM_CLOSED,
    ROOM_COMPOSE,
    ROOM_GROUPS,
    ROOM_SELECTIONS,
    ROOM_CURSOR_UNDO,
    ROOM_AUTHOR, // How many edits who keeps the undo has room for, as when several people write.
    ROOM_LIMITS,
} room_limit;

/// What is seen of an editor. `text_bytes` is first, so that nothing before the text is not known.
typedef struct command_seen {
    uint8_t text[COMMAND_TEXT_BYTES];
    uint64_t text_bytes;
    uint64_t version;
    blk_selection selections[COMMAND_CURSORS];
    uint32_t selections_count;
} command_seen;

typedef struct command_world {
    app_memory memory;
    bool has_forgotten; // Some of undo went away to make room, and the answer said it.
    blk_document *document;
    blk_editor *editor;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_growing *growing;
    room_limit limit;     // The one that is small, or ROOM_LIMITS.
    uint32_t author_left; // Of the edits that it takes.
    uint32_t author_count;
    bool has_author;
    bool has_transform; // The snippet of `command_world_prepare` writes when its place is left.
} command_world;

/// Making the languages takes longer than all the rest, so every world has the same ones.
void command_languages_open(void);
void command_languages_close(void);

/// With `value` for one limit, or with room for all with ROOM_LIMITS. False if so little is refused
/// already when the objects are made.
bool command_world_open(
    command_world *self, blk_piece text, uint32_t language, room_limit limit, uint32_t value);
void command_world_close(command_world *self);

void command_world_see(const command_world *self, command_seen *seen);
bool command_seen_is_text(const command_seen *left, const command_seen *right);
bool command_seen_is_same(const command_seen *left, const command_seen *right);

/// What some commands need to have something to do. False if there is no room for that.
bool command_world_prepare(command_world *self, uint32_t kind);

/// The app has every colour before the command, and gives the others when it waits for them. The
/// first `skipped` bytes of its text are not given.
blk_result command_world_do(
    command_world *self, const sweep_command *command, blk_editor_answer *answer, uint64_t skipped);
