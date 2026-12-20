// The steps of random sessions: undo in groups, and markers. `oracle/sessions.mjs` makes them.
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "json.h"
#include "parity/replay.h"
#include "test.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/history.h"
#include "text/positions.h"
#include "text/room.h"

#include <stdbool.h>
#include <stdint.h>

#define CONTENTS_MAX 4096U

// A marker of Monaco is a range, and here it is two anchors.
typedef struct mark {
    blk_anchor start;
    blk_anchor end;
    blk_side end_side;
} mark;

static mark marks[REPLAY_MARKS_MAX];
static uint32_t marks_count;
// For each number that Monaco gives to a content, the one that we give.
static uint32_t contents[CONTENTS_MAX];

static void step_push(replay *self) {
    replay_check(self, replay_edits(self, replay_flag(self, 3)) == BLK_OK, "the edit is refused");
}

static void step_newline_push(replay *self) {
    blk_answer answer;
    const blk_result result = blk_document_newline_set(
        replay_target(self)->document, replay_flag(self, 2), replay_flag(self, 3), &answer);
    replay_check(self, result == BLK_OK, "the line ending is refused");
}

static void step_undo(replay *self) {
    blk_answer answer;
    const blk_result result = blk_document_undo(replay_target(self)->document, &answer);
    replay_check(self, result == BLK_OK, "there is no undo");
}

static void step_redo(replay *self) {
    blk_answer answer;
    const blk_result result = blk_document_redo(replay_target(self)->document, &answer);
    replay_check(self, result == BLK_OK, "there is no redo");
}

// The same content has the same number in both, or an app could not say that a file is saved.
static void step_state(replay *self) {
    const replay_text *text = replay_target(self);
    replay_text_check(self, text);
    const int64_t theirs = replay_number(self, 2);
    TEST_CHECK(theirs > 0);
    TEST_CHECK(theirs < CONTENTS_MAX);
    const uint32_t ours = text->document->content + 1U;
    if (contents[theirs] == 0) contents[theirs] = ours;
    replay_check(self, contents[theirs] == ours, "the number of the content");
    const blk_history *history = &text->document->history;
    const bool can_undo = blk_history_undo_group(history) > 0;
    const bool can_redo = blk_history_redo_group(history) > 0;
    replay_check(self, can_undo == replay_flag(self, 3), "whether there is undo");
    replay_check(self, can_redo == replay_flag(self, 4), "whether there is redo");
    const bool is_pair = text->document->newline_is_pair;
    replay_check(self, is_pair == replay_flag(self, 5), "the line ending");
}

static void step_mark(replay *self) {
    const replay_text *text = replay_target(self);
    replay_range range = {0};
    TEST_CHECK(replay_range_read(self, replay_value(self, 2), &range));
    const blk_places places = replay_places(text, &range);
    // Always grows, never grows, grows at the start, grows at the end.
    const int64_t stickiness = replay_number(self, 3);
    const bool start_grows = stickiness == 0 || stickiness == 2;
    const bool end_grows = stickiness == 0 || stickiness == 3;
    TEST_CHECK(marks_count < REPLAY_MARKS_MAX);
    mark *added = &marks[marks_count];
    marks_count += 1;
    added->end_side = end_grows ? BLK_SIDE_AFTER : BLK_SIDE_BEFORE;
    TEST_CHECK(blk_anchor_add(text->document, places.start.of[BLK_SUM_BYTES],
                   start_grows ? BLK_SIDE_BEFORE : BLK_SIDE_AFTER, &added->start) == BLK_OK);
    TEST_CHECK(blk_anchor_add(text->document, places.end.of[BLK_SUM_BYTES], added->end_side,
                   &added->end) == BLK_OK);
}

static void step_marks(replay *self) {
    const replay_text *text = replay_target(self);
    const uint32_t expected = replay_value(self, 2);
    TEST_CHECK(self->test.nodes[expected].count == marks_count);
    for (uint32_t index = 0; index < marks_count; index += 1) {
        mark *now = &marks[index];
        const blk_byte start = blk_anchor_place(text->document, now->start);
        if (blk_anchor_place(text->document, now->end).at < start.at) {
            // An empty range that does not grow would be the wrong way around.
            blk_anchor_remove(text->document, now->end);
            TEST_CHECK(
                blk_anchor_add(text->document, start.at, now->end_side, &now->end) == BLK_OK);
        }
        replay_range range = {0};
        TEST_CHECK(replay_range_read(self, json_item(&self->test, expected, index), &range));
        const blk_places places = replay_places(text, &range);
        const blk_byte end = blk_anchor_place(text->document, now->end);
        replay_check(self, places.start.of[BLK_SUM_BYTES] == start.at, "where a mark starts");
        replay_check(self, places.end.of[BLK_SUM_BYTES] == end.at, "where a mark ends");
    }
}

void replay_marks_remove(replay *self) {
    for (uint32_t index = 0; index < marks_count; index += 1) {
        blk_anchor_remove(self->texts[0].document, marks[index].start);
        blk_anchor_remove(self->texts[0].document, marks[index].end);
    }
    marks_count = 0;
    for (uint32_t index = 0; index < CONTENTS_MAX; index += 1) contents[index] = 0;
}

bool replay_session(replay *self, uint32_t name) {
    static const struct {
        const char *name;
        void (*run)(replay *self);
    } kinds[] = {
        {"push", step_push},
        {"newline_push", step_newline_push},
        {"undo", step_undo},
        {"redo", step_redo},
        {"state", step_state},
        {"mark", step_mark},
        {"marks", step_marks},
    };
    for (uint32_t kind = 0; kind < sizeof(kinds) / sizeof(kinds[0]); kind += 1) {
        if (!json_is_text(&self->test, name, kinds[kind].name)) continue;
        kinds[kind].run(self);
        return true;
    }
    return false;
}
