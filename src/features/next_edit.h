// An edit that a source suggests somewhere in the text, that may replace what is there: the inline
// edits of Monaco (`InlineEditItem`), with the same answers. It is cut in the pieces that really
// change, and they follow what is typed. One for each editor.
//
// Nobody is asked from here and there is no clock. The app asks its sources, and paints.
#pragma once

#include "base/arena.h"
#include "base/units.h"
#include "features/diff.h"
#include "features/edit_piece.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// After so many commands that did nothing of it, it goes away.
#define BK_NEXT_EDIT_COMMANDS_MAX 20U

typedef struct bk_next_edit_limits {
    uint32_t pieces;
    uint32_t text_bytes; // Of what it replaces, and of what it writes.
    uint32_t lines;      // The same.
} bk_next_edit_limits;

typedef struct bk_next_edit {
    bk_next_edit_limits limits;
    bk_diff diff;
    bk_edit_piece *pieces; // From the first one in the text to the last one.
    uint32_t count;        // Zero without an edit.
    uint32_t text_bytes;
    uint8_t *text;
    uint64_t version;       // Of the last command that it saw.
    uint64_t version_typed; // Of the last one that did a part of it.
    bool is_typed;          // The last command did a part of it.
    bool is_lost;           // There is none because something else was written there.
} bk_next_edit;

bk_next_edit bk_next_edit_create(bk_arena *arena, const bk_next_edit_limits *limits);

void bk_next_edit_clear(bk_next_edit *self);

/// What it changes, in the place of the one that there was.
typedef struct bk_next_edit_question {
    const bk_reader *reader;   // Of the document.
    bk_byte start;             // Where `original` starts in it.
    const bk_reader *original; // What it replaces.
    const bk_reader *modified; // What it writes.
    uint64_t version;          // Of the document.
    uint64_t steps_max;        // Of work. After them the pieces are larger.
} bk_next_edit_question;

/// False if it does not fit, and then there is none.
bool bk_next_edit_set(bk_next_edit *self, const bk_next_edit_question *question);

/// After each change of the document, with the new text. All the changes of a command have the same
/// `version`.
void bk_next_edit_follow(
    bk_next_edit *self, const bk_reader *reader, const bk_change *change, uint64_t version);
