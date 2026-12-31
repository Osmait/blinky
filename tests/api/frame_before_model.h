// One rule for every call that has to do with a view: it answers the same with a `blk_view_frame`
// just before it as without one, whatever changed since the last frame. What a view knows of a line
// that nobody saw is a guess, and a call that goes on with a row that was counted before another
// line was measured has a row of something else.
//
// Two apps do the same, and at the end only one of them makes a frame before it asks. Then both
// make one, and they have to be the same too.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"

#include <stdbool.h>
#include <stdint.h>

#define BEFORE_NUMBERS 8U
#define BEFORE_VALUES_MAX 512U
#define BEFORE_ITEMS 4U

/// The bytes of a run: the kind of view, how many words the text has, each one, the width, and then
/// the ones of each step. The first one of a step is where the screen is, and the others are the
/// call that changes something, and the one that asks, each one with its numbers. Only the last
/// step has a frame before the question in one of the apps, so they start it with the same behind
/// them. A step that is cut is no step.
#define BEFORE_PIECES 24U
#define BEFORE_HEAD_BYTES (3U + BEFORE_PIECES)
#define BEFORE_STEP_CHANGE 1U
#define BEFORE_STEP_ASKS (2U + BEFORE_NUMBERS)
#define BEFORE_STEP_BYTES (3U + (2U * BEFORE_NUMBERS))

/// One of the two apps.
typedef struct before_app {
    view_world world;
    blk_document_indents *indents;
    blk_folds *folds;
    blk_finding *finding;
    blk_echoes *echoes;
    blk_next_edit *next_edit;
    blk_sticky *sticky;
    blk_decorations *marks;       // For the ruler.
    blk_mark hints[BEFORE_ITEMS]; // The last ones that were added.
    blk_mark zones[BEFORE_ITEMS];
    blk_mark talls[BEFORE_ITEMS];
    uint32_t added; // Of all three.
} before_app;

/// What a call answered, number by number.
typedef struct before_answer {
    uint64_t values[BEFORE_VALUES_MAX];
    uint32_t count;
} before_answer;

/// From 0 to 255 each one. Zero is always the plainest.
typedef struct before_choice {
    uint32_t of[BEFORE_NUMBERS];
} before_choice;

/// Something that an app does: a call, with what it answers.
typedef struct before_call {
    const char *name; // As in the header.
    void (*run)(before_app *self, const before_choice *choice, before_answer *answer);
    // It shows nothing: what stays on the screen is of the last frame that somebody saw, and two
    // changes without one between them may leave another row at the top.
    bool is_quiet;
} before_call;

/// What an app asks or orders. `frame_before_calls.c` has them.
extern const before_call before_calls[];
extern const uint32_t before_calls_count;

void before_say(before_answer *self, uint64_t value);
void before_did(before_answer *self, blk_result result);
/// A place between two letters.
uint64_t before_place(const before_app *self, uint32_t number);
/// One of some words, and strange ones.
blk_piece before_word(uint32_t number);

/// What an app does when some widths are missing, which only some calls say. Each letter always has
/// the same one. The answer is false if there were none.
bool before_widths_give(before_app *self);

/// Two apps, from bytes. It ends the test when they do not agree.
void frame_before_run(const uint8_t *data, uint32_t bytes);

/// How many times each call answered BLK_OK, in all the runs.
extern uint32_t before_calls_good[];
