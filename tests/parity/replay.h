// Plays what the tests of Monaco did in documents of ours. `oracle/text.mjs` writes the steps.
//
// Monaco counts lines and columns from one, and the text as UTF-16 with two units in `\r\n`. Here
// is where an app would change between both.
#pragma once

#include "base/result.h"
#include "base/tree_nodes.h"
#include "json.h"
#include "text/app.h"
#include "text/document.h"
#include "text/positions.h"

#include <stdbool.h>
#include <stdint.h>

#define REPLAY_TEXTS_MAX 64U
#define REPLAY_MARKS_MAX 64U
#define REPLAY_TEXT_BYTES_MAX (1U << 19U)

/// A text of Monaco, and what it says that there is inside.
typedef struct replay_text {
    blk_document *document;
    app_memory memory;
    char *expected;
    uint32_t expected_bytes;
} replay_text;

typedef struct replay {
    json test;
    uint32_t step; // The one of now, as a node.
    replay_text texts[REPLAY_TEXTS_MAX];
    uint32_t failures;
    char *scratch; // As much as a text may have.
} replay;

/// From one, as in Monaco.
typedef struct replay_range {
    int64_t start_line;
    int64_t start_column;
    int64_t end_line;
    int64_t end_column;
} replay_range;

/// Says which step of which test is wrong, and goes on.
void replay_check(replay *self, bool condition, const char *what);

/// What goes with a step, or ends the test if it is of another kind. The first one is 1.
uint32_t replay_value(const replay *self, uint32_t at);
int64_t replay_number(const replay *self, uint32_t at);
bool replay_flag(const replay *self, uint32_t at);

/// False if it is `null`.
bool replay_range_read(const replay *self, uint32_t node, replay_range *range);

/// Writes a string of the step and answers its size.
uint32_t replay_string(const replay *self, uint32_t node, char *to);

/// The text that a step speaks about.
replay_text *replay_target(replay *self);

/// The closest place to a position of Monaco, as it does itself.
blk_tree_sums replay_place(const replay_text *text, int64_t line, int64_t column);

/// What an app would change for a range of Monaco.
blk_places replay_places(const replay_text *text, const replay_range *range);

/// The edits of a step, with the answer of the document.
blk_result replay_edits(replay *self, bool continues);

/// Compares the whole text.
void replay_text_check(replay *self, const replay_text *text);

/// Plays the steps that only random sessions have.
bool replay_session(replay *self, uint32_t name);
void replay_marks_remove(replay *self);

/// Plays the steps that look for something.
bool replay_search(replay *self, const char *name);
