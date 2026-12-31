// Find and replace, with only `blinky.h`. The tests with a number of an issue are the ones of
// `findController.test.ts` of Monaco that are about the text.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LOOK_MATCH 1U
#define LOOK_CURRENT 2U
#define LOOK_LINE 3U
#define LOOK_SCOPE 4U
#define SEED_MAX 64U
#define SNAPSHOTS_MAX 16U // Of a document, as the header says.

typedef struct box {
    view_world world;
    blk_finding *finding;
} box;

static blk_finding_options box_options(box *self) {
    const uint16_t paint = BLK_PAINT_BACK | BLK_PAINT_RULER;
    return (blk_finding_options){.size = sizeof(blk_finding_options),
        .allocator = app_allocator(&self->world.memory),
        .text_bytes_max = 64,
        .matches_max = 8,
        .scopes_max = 2,
        .edits_max = 8,
        .written_bytes_max = 64,
        .selections_max = 4,
        .looks = {.match = {.look = LOOK_MATCH, .paint = paint},
            .current = {.look = LOOK_CURRENT, .order = 3, .paint = paint},
            .current_line = {.look = LOOK_LINE,
                .order = -1,
                .paint = BLK_PAINT_BACK,
                .flags = BLK_DECORATION_WHOLE_LINE},
            .scope = {.look = LOOK_SCOPE,
                .order = -2,
                .paint = BLK_PAINT_BACK,
                .flags = BLK_DECORATION_WHOLE_LINE}}};
}

static void box_open(box *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_finding_options options = box_options(self);
    TEST_CHECK(blk_finding_create(&options, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->world.editor) == BLK_OK);
    blk_view_finding_set(self->world.view, self->finding);
}

static void box_close(box *self) {
    blk_view_finding_set(self->world.view, NULL);
    blk_finding_destroy(self->finding);
    view_world_close(&self->world);
}

static void box_wait(box *self) {
    uint32_t calls = 0;
    while (blk_finding_step(self->finding, 16) == 0) {
        calls += 1;
        TEST_CHECK(calls < 100000);
    }
}

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void box_ask(box *self, const char *text, const char *replacement, uint32_t flags) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = flags | BLK_FINDING_LOOPING,
        .text = piece(text),
        .replacement = piece(replacement)};
    TEST_CHECK(blk_finding_change(self->finding, &asked) == BLK_OK);
    box_wait(self);
}

static void box_run(box *self, uint32_t command, uint32_t index) {
    TEST_CHECK(blk_finding_do(self->finding, command, index) == BLK_OK);
    box_wait(self);
}

static blk_finding_state box_state(box *self) {
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
    return state;
}

static void selection_is(box *self, uint64_t start, uint64_t end) {
    blk_selection found[2];
    TEST_CHECK(blk_editor_selections(self->world.editor, found, 2) == 1);
    TEST_CHECK(found[0].anchor == start);
    TEST_CHECK(found[0].cursor == end);
}

static void select_range(box *self, uint64_t start, uint64_t end) {
    const blk_selection selection = {.anchor = start, .cursor = end};
    TEST_CHECK(blk_editor_select(self->world.editor, &selection, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_finding_moved(self->finding) == BLK_OK);
}

static void text_is(box *self, const char *expected) {
    uint8_t text[1024];
    uint64_t size = 0;
    const blk_text *now = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(now, 0, text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(text, expected, (size_t)size) == 0);
}

// How many decorations of a look a row has.
static uint32_t row_looks(const blk_frame *frame, uint32_t row, uint32_t look) {
    TEST_CHECK(row < frame->rows_count);
    uint32_t count = 0;
    for (uint32_t index = 0; index < frame->rows[row].decorations_count; index += 1) {
        const uint32_t at = frame->rows[row].decorations + index;
        if (frame->decorations[at].decoration.look == look) count += 1;
    }
    return count;
}

static void matches_are_painted(void) {
    box self;
    box_open(&self, "one two one\ntwo\none");
    box_ask(&self, "one", "", 0);
    const blk_finding_state state = box_state(&self);
    TEST_CHECK(state.count == 3 && state.at == 1);
    TEST_CHECK(state.flags == (BLK_FINDING_CAN_GO_NEXT | BLK_FINDING_CAN_GO_BACK));
    blk_range match;
    TEST_CHECK(blk_finding_match(self.finding, 2, &match) == BLK_OK);
    TEST_CHECK(match.start == 16 && match.end == 19);
    TEST_CHECK(blk_finding_match(self.finding, 3, &match) == BLK_NOTHING_TO_DO);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(row_looks(&frame, 0, LOOK_MATCH) == 2);
    TEST_CHECK(row_looks(&frame, 1, LOOK_MATCH) == 0);
    TEST_CHECK(row_looks(&frame, 2, LOOK_MATCH) == 1);
    const uint64_t stamps[] = {frame.rows[0].stamp, frame.rows[1].stamp, frame.rows[2].stamp};
    // The one that is selected has its own look, over the others, and only its row is painted
    // again.
    box_run(&self, BLK_FINDING_GO, 1);
    selection_is(&self, 8, 11);
    frame = view_world_frame(&self.world);
    TEST_CHECK(row_looks(&frame, 0, LOOK_MATCH) == 1);
    TEST_CHECK(row_looks(&frame, 0, LOOK_LINE) == 1);
    TEST_CHECK(row_looks(&frame, 0, LOOK_CURRENT) == 1);
    const blk_row_decoration *last =
        &frame.decorations[frame.rows[0].decorations + frame.rows[0].decorations_count - 1U];
    TEST_CHECK(last->decoration.look == LOOK_CURRENT);
    TEST_CHECK(last->range.start == 8 && last->range.end == 11);
    TEST_CHECK(frame.rows[0].stamp != stamps[0]);
    TEST_CHECK(frame.rows[1].stamp == stamps[1]);
    TEST_CHECK(frame.rows[2].stamp == stamps[2]);
    blk_ruler_mark marks[8];
    TEST_CHECK(blk_view_ruler(self.world.view, 100, 2, marks, 8) == 3);
    TEST_CHECK(marks[2].look == LOOK_CURRENT);
    // A box that is closed paints nothing.
    blk_finding_close(self.finding);
    frame = view_world_frame(&self.world);
    TEST_CHECK(row_looks(&frame, 0, LOOK_MATCH) == 0);
    TEST_CHECK(blk_view_ruler(self.world.view, 100, 2, marks, 8) == 0);
    TEST_CHECK(frame.rows[1].stamp == stamps[1]);
    box_close(&self);
}

static void the_match_is_seen(void) {
    box self;
    box_open(&self, view_world_lines(50));
    TEST_CHECK(view_world_frame(&self.world).scroll_top == 0);
    // The search alone moves nothing.
    box_ask(&self, "040", "", 0);
    TEST_CHECK(view_world_frame(&self.world).scroll_top == 0);
    box_run(&self, BLK_FINDING_NEXT, 0);
    const blk_frame frame = view_world_frame(&self.world);
    // In the center, where `blk_view_reveal` leaves it.
    const uint64_t top = frame.scroll_top;
    TEST_CHECK(top > 0);
    TEST_CHECK(blk_view_scroll_set(self.world.view, 0, 0) == BLK_OK);
    blk_range match;
    TEST_CHECK(blk_finding_match(self.finding, 0, &match) == BLK_OK);
    TEST_CHECK(
        blk_view_reveal(self.world.view, match.start, match.end, BLK_REVEAL_CENTER, 0) == BLK_OK);
    TEST_CHECK(view_world_frame(&self.world).scroll_top == top);
    box_close(&self);
}

// `SEARCH_STRING_MAX_LENGTH` of Monaco.
static void a_very_long_selection_gives_nothing(void) {
    static char text[524290];
    memset(text, 'a', sizeof(text) - 1U);
    box self;
    box_open(&self, text);
    uint8_t taken[SEED_MAX];
    uint32_t bytes = 0;
    select_range(&self, 0, 524287);
    TEST_CHECK(blk_editor_seed(self.world.editor, 0, taken, SEED_MAX, &bytes) == BLK_LIMIT_REACHED);
    select_range(&self, 0, 524288);
    TEST_CHECK(blk_editor_seed(self.world.editor, 0, taken, SEED_MAX, &bytes) == BLK_NOTHING_TO_DO);
    box_close(&self);
}

static void it_goes_while_somebody_writes(void) {
    box self;
    box_open(&self, "ABC\nABC\nXYZ\nABC");
    box_ask(&self, "A", "", BLK_FINDING_MOVING);
    box_ask(&self, "AB", "", BLK_FINDING_MOVING);
    box_ask(&self, "ABC", "", BLK_FINDING_MOVING);
    selection_is(&self, 0, 3); // issue #1857
    box_run(&self, BLK_FINDING_PREVIOUS, 0);
    selection_is(&self, 12, 15);
    box_close(&self);
}

static void next_match_f3(void) { // issue #3090
    box self;
    box_open(&self, "import nls = require('vs/nls');");
    select_range(&self, 8, 8);
    uint8_t text[SEED_MAX];
    uint32_t bytes = 0;
    TEST_CHECK(blk_editor_seed(self.world.editor, 0, text, SEED_MAX, &bytes) == BLK_OK);
    TEST_CHECK(bytes == 3 && memcmp(text, "nls", 3) == 0);
    box_ask(&self, "nls", "", 0);
    box_run(&self, BLK_FINDING_NEXT, 0);
    selection_is(&self, 25, 28);
    box_run(&self, BLK_FINDING_NEXT, 0);
    selection_is(&self, 7, 10);
    box_close(&self);
}

static void what_is_taken_is_escaped(void) { // issue #6149, #38232
    box self;
    box_open(&self, "var x = (3 * 5)\nvar y = (3 * 5)\nvar z = (3  * 5)");
    select_range(&self, 8, 12);
    uint8_t text[SEED_MAX];
    uint32_t bytes = 0;
    TEST_CHECK(
        blk_editor_seed(self.world.editor, BLK_SEED_REGEX, text, SEED_MAX, &bytes) == BLK_OK);
    TEST_CHECK(bytes == 6 && memcmp(text, "\\(3 \\*", 6) == 0);
    TEST_CHECK(blk_editor_seed(self.world.editor, 0, text, 3, &bytes) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_editor_seed(self.world.editor, 8, text, 3, &bytes) == BLK_UNSUPPORTED);
    box_ask(&self, "\\(3 \\*", "", BLK_FINDING_REGEX);
    box_run(&self, BLK_FINDING_NEXT, 0);
    selection_is(&self, 24, 28);
    box_run(&self, BLK_FINDING_NEXT, 0);
    selection_is(&self, 8, 12);
    box_close(&self);
}

static void replacing(void) {
    box self; // issue #18111
    box_open(&self, "HRESULT OnAmbientPropertyChange(DISPID   dispid);");
    box_ask(&self, "\\b\\s{3}\\b", " ", BLK_FINDING_REGEX);
    box_run(&self, BLK_FINDING_NEXT, 0);
    selection_is(&self, 38, 41);
    box_run(&self, BLK_FINDING_REPLACE, 0);
    text_is(&self, "HRESULT OnAmbientPropertyChange(DISPID dispid);");
    box_close(&self);
    box_open(&self, "\nline2\nline3"); // issue #24714
    box_ask(&self, "^", "x", BLK_FINDING_REGEX);
    box_run(&self, BLK_FINDING_NEXT, 0);
    selection_is(&self, 1, 1);
    box_run(&self, BLK_FINDING_REPLACE, 0);
    text_is(&self, "\nxline2\nline3");
    box_run(&self, BLK_FINDING_REPLACE_ALL, 0);
    text_is(&self, "x\nxxline2\nxline3");
    TEST_CHECK(view_world_run(&self.world, BLK_DO_UNDO, NULL) == BLK_OK);
    text_is(&self, "\nxline2\nline3");
    box_close(&self);
}

static void all_are_selected(void) {
    box self;
    box_open(&self, "a a a a a a");
    box_ask(&self, "a", "", 0);
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    TEST_CHECK(blk_editor_selections(self.world.editor, NULL, 0) == 4);
    const blk_finding_state state = box_state(&self);
    TEST_CHECK(state.left_out == 2 && state.result == BLK_OK);
    box_close(&self);
}

// What did not fit the last time says nothing of a command that selects none (#466).
static void what_was_left_out_is_of_the_last_time(void) {
    box self;
    box_open(&self, "a a a a a a");
    box_ask(&self, "a", "", 0);
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    TEST_CHECK(box_state(&self).left_out == 2);
    box_ask(&self, "z", "", 0);
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    TEST_CHECK(box_state(&self).left_out == 0);
    // Nor of one that somebody stopped, however far it went.
    for (uint32_t steps = 1; steps < 8; steps += 1) {
        box_ask(&self, "a", "", 0);
        TEST_CHECK(blk_editor_select(self.world.editor, &(blk_selection){0}, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_SELECT_ALL, 0) == BLK_OK);
        for (uint32_t step = 0; step < steps; step += 1) (void)blk_finding_step(self.finding, 1);
        TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, " ") == BLK_OK);
        TEST_CHECK(blk_finding_step(self.finding, 1) == 1);
        const blk_finding_state state = box_state(&self);
        if (state.result == BLK_BUSY) TEST_CHECK(state.left_out == 0);
        if (steps == 1) TEST_CHECK(state.result == BLK_BUSY);
    }
    box_close(&self);
}

static void selections_are(box *self, const blk_range *expected, uint32_t count) {
    blk_selection found[8];
    TEST_CHECK(count <= 8);
    TEST_CHECK(blk_editor_selections(self->world.editor, found, 8) == count);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(found[index].anchor == expected[index].start);
        TEST_CHECK(found[index].cursor == expected[index].end);
    }
}

// Six matches with one of them selected, or none: it stays the first one and in its direction, and
// with the first ones of the others they are never above the limit (#467).
static void selected_with(
    uint32_t selections_max, uint32_t cursors_limit, uint32_t primary, bool is_reversed) {
    box self = {.finding = NULL};
    view_world_open(&self.world, "a a a a a a", NULL);
    blk_finding_options options = box_options(&self);
    options.selections_max = selections_max;
    TEST_CHECK(blk_finding_create(&options, &self.finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self.finding, self.world.editor) == BLK_OK);
    blk_view_finding_set(self.world.view, self.finding);
    const blk_editor_settings settings = {.size = sizeof(settings), .cursors_limit = cursors_limit};
    TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
    box_ask(&self, "a", "", 0);
    blk_range expected[6];
    uint32_t count = 0;
    if (primary < 6) {
        const uint64_t start = UINT64_C(2) * primary;
        expected[0] = (blk_range){.start = start, .end = start + 1U};
        if (is_reversed) expected[0] = (blk_range){.start = start + 1U, .end = start};
        select_range(&self, expected[0].start, expected[0].end);
        count = 1;
    }
    const uint32_t most = selections_max < cursors_limit ? selections_max : cursors_limit;
    for (uint32_t index = 0; index < 6 && count < most; index += 1) {
        if (index == primary) continue;
        expected[count] = (blk_range){.start = UINT64_C(2) * index};
        expected[count].end = expected[count].start + 1U;
        count += 1;
    }
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    selections_are(&self, expected, count);
    TEST_CHECK(box_state(&self).left_out == 6U - count);
    TEST_CHECK(box_state(&self).result == BLK_OK);
    box_close(&self);
}

static void what_is_selected_counts_too(void) {
    for (uint32_t selections_max = 1; selections_max < 8; selections_max += 1) {
        for (uint32_t primary = 0; primary < 7; primary += 1) {
            selected_with(selections_max, 100, primary, false);
            selected_with(selections_max, 100, primary, true);
            selected_with(selections_max, 3, primary, true);
        }
    }
}

// The ones of `multicursor.test.ts` about a pattern, where the occurrences ask for the box.
static void all_the_matches_of_a_pattern(void) {
    box self; // issue #5400
    box_open(&self, "something\nsomeething\nsomeeething\nnothing");
    box_ask(&self, "some+thing", "", BLK_FINDING_REGEX);
    const blk_find find = {.size = sizeof(find),
        .fields = BLK_FIND_TEXT | BLK_FIND_REVEALED | BLK_FIND_REGEX,
        .text = (const uint8_t *)"some+thing",
        .text_bytes = 10,
        .is_revealed = 1,
        .is_regex = 1};
    TEST_CHECK(blk_editor_find_set(self.world.editor, &find) == BLK_OK);
    blk_editor_focus_set(self.world.editor, 0);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_SELECT_MATCHES, NULL) == BLK_UNSUPPORTED);
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    selections_are(&self, (const blk_range[]){{0, 9}, {10, 20}, {21, 32}}, 3);
    box_close(&self);
    box_open(&self, "foo\nfooBar\nxfoo\nFoo\nfoo");
    select_range(&self, 0, 3);
    box_ask(&self, "^foo$", "", BLK_FINDING_REGEX);
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    selections_are(&self, (const blk_range[]){{0, 3}, {16, 19}, {20, 23}}, 3);
    box_ask(&self, "^foo$", "", BLK_FINDING_REGEX | BLK_FINDING_MATCHING_CASE);
    select_range(&self, 0, 3);
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    selections_are(&self, (const blk_range[]){{0, 3}, {20, 23}}, 2);
    box_close(&self);
}

// The occurrences that were being selected start again from what the box selected.
static void the_box_ends_the_occurrences(void) {
    box self;
    box_open(&self, "foo\nfooBar\nbar\nbarista");
    const blk_editor_settings settings = {
        .size = sizeof(settings), .match_mode = BLK_MATCH_ANY_CASE};
    TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
    select_range(&self, 0, 3);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_ADD_NEXT_MATCH, NULL) == BLK_OK);
    selections_are(&self, (const blk_range[]){{0, 3}, {4, 7}}, 2);
    box_ask(&self, "bar$", "", BLK_FINDING_REGEX | BLK_FINDING_MATCHING_CASE);
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    selections_are(&self, (const blk_range[]){{11, 14}}, 1);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_ADD_NEXT_MATCH, NULL) == BLK_OK);
    selections_are(&self, (const blk_range[]){{11, 14}, {15, 18}}, 2);
    box_close(&self);
}

static void only_in_the_selection(void) { // issue #27083, #58604, #9043
    box self;
    box_open(&self, "var x = (3 * 5)\nvar y = (3 * 5)\nvar z = (3 * 5)");
    select_range(&self, 1, 1);
    TEST_CHECK(blk_finding_scopes_take(self.finding, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK((box_state(&self).flags & BLK_FINDING_HAS_SCOPES) == 0);
    select_range(&self, 0, 16);
    TEST_CHECK(blk_finding_scopes_take(self.finding, BLK_FINDING_TRIMMED) == BLK_OK);
    box_ask(&self, "var", "", 0);
    TEST_CHECK(box_state(&self).count == 1);
    TEST_CHECK((box_state(&self).flags & BLK_FINDING_HAS_SCOPES) != 0);
    const blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(row_looks(&frame, 0, LOOK_SCOPE) == 1);
    TEST_CHECK(row_looks(&frame, 1, LOOK_SCOPE) == 0);
    // Only a line break takes its line, but not for the button.
    select_range(&self, 31, 32);
    TEST_CHECK(blk_finding_scopes_take(self.finding, BLK_FINDING_TRIMMED) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_finding_scopes_take(self.finding, 0) == BLK_OK);
    box_wait(&self);
    TEST_CHECK(box_state(&self).count == 1);
    blk_range match;
    TEST_CHECK(blk_finding_match(self.finding, 0, &match) == BLK_OK);
    TEST_CHECK(match.start == 16);
    TEST_CHECK(blk_finding_scopes_set(self.finding, NULL, 0, 0) == BLK_OK);
    box_wait(&self);
    TEST_CHECK(box_state(&self).count == 3);
    const blk_range scope = {.start = 0, .end = 4};
    TEST_CHECK(blk_finding_scopes_set(self.finding, &scope, 1, BLK_FINDING_MOVING) == BLK_OK);
    blk_finding_close(self.finding);
    TEST_CHECK(blk_finding_open(self.finding, self.world.editor) == BLK_OK);
    TEST_CHECK(box_state(&self).flags == 0);
    box_close(&self);
}

static void what_cannot_be_asked(void) {
    box self;
    box_open(&self, "caf\xC3\xA9 one");
    blk_finding_asked asked = {.size = sizeof(asked), .flags = 64, .text = piece("one")};
    TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_UNSUPPORTED);
    asked.flags = 0;
    asked.size = 1;
    TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_INVALID);
    asked.size = sizeof(asked);
    asked.text.text_bytes = UINT64_MAX;
    TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_LIMIT_REACHED);
    asked.text = piece("\xC3");
    TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_INVALID);
    asked.text = (blk_piece){.text_bytes = 1};
    TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_INVALID);
    const blk_range scopes[] = {{.start = 0, .end = 4}, {.start = 0, .end = 1}, {.end = 1}};
    TEST_CHECK(blk_finding_scopes_set(self.finding, scopes, 1, 0) == BLK_INVALID);
    TEST_CHECK(blk_finding_scopes_set(self.finding, scopes, 3, 0) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_finding_scopes_set(self.finding, &scopes[1], 1, 1) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_finding_scopes_take(self.finding, 1) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_finding_do(self.finding, 7, 0) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_finding_open(self.finding, self.world.editor) == BLK_NOTHING_TO_DO);
    box_ask(&self, "(", "", BLK_FINDING_REGEX);
    TEST_CHECK(box_state(&self).pattern == BLK_PATTERN_WRONG);
    TEST_CHECK(box_state(&self).count == 0);
    blk_finding_state state = {.size = 0};
    TEST_CHECK(blk_finding_get(self.finding, &state) == BLK_INVALID);
    box_close(&self);
}

static void while_it_is_closed(void) {
    box self;
    box_open(&self, "one");
    blk_finding_close(self.finding);
    blk_finding_close(self.finding);
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(self.finding, &state) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_finding_step(self.finding, 1) == 1);
    TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_NEXT, 0) == BLK_INVALID);
    TEST_CHECK(blk_finding_moved(self.finding) == BLK_INVALID);
    TEST_CHECK(blk_finding_scopes_take(self.finding, 0) == BLK_INVALID);
    TEST_CHECK(blk_finding_scopes_set(self.finding, NULL, 0, 0) == BLK_INVALID);
    const blk_finding_asked asked = {.size = sizeof(asked)};
    TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_INVALID);
    box_close(&self);
}

static void what_cannot_be_made(void) {
    box self;
    box_open(&self, "one");
    blk_finding *other = NULL;
    blk_finding_options options = box_options(&self);
    options.size = 0;
    TEST_CHECK(blk_finding_create(&options, &other) == BLK_INVALID);
    options = box_options(&self);
    options.looks.match.paint = BLK_PAINT_GLYPH;
    TEST_CHECK(blk_finding_create(&options, &other) == BLK_INVALID);
    options = box_options(&self);
    options.looks.scope.lane = 8;
    TEST_CHECK(blk_finding_create(&options, &other) == BLK_INVALID);
    options = box_options(&self);
    options.matches_max = UINT32_MAX;
    TEST_CHECK(blk_finding_create(&options, &other) == BLK_INVALID);
    options = box_options(&self);
    options.allocator.release = NULL;
    TEST_CHECK(blk_finding_create(&options, &other) == BLK_INVALID);
    options = box_options(&self);
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_finding_create(&options, &other) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    options.edits_max = 1U << 20U; // More than the ones of the editor.
    TEST_CHECK(blk_finding_create(&options, &other) == BLK_OK);
    TEST_CHECK(blk_finding_open(other, self.world.editor) == BLK_INVALID);
    blk_finding_destroy(other);
    box_close(&self);
}

static void box_type(box *self, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(self->world.editor, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_finding_moved(self->finding) == BLK_OK);
}

// Who goes on in the text before the search ends stays there.
static void who_types_in_the_text_is_not_moved(void) {
    static char text[8192];
    memset(text, '.', sizeof(text) - 1U);
    static const char word[] = {'w', 'o', 'r', 'd'};
    memcpy(&text[sizeof(text) - 5U], word, sizeof(word));
    for (uint32_t types = 0; types < 2; types += 1) {
        box self;
        box_open(&self, text);
        const blk_finding_asked asked = {.size = sizeof(asked),
            .flags = BLK_FINDING_LOOPING | BLK_FINDING_MOVING,
            .text = piece("word"),
            .replacement = piece("")};
        TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
        TEST_CHECK(blk_finding_step(self.finding, 16) == 0);
        select_range(&self, 10, 10);
        if (types == 1) box_type(&self, "h");
        box_wait(&self);
        selection_is(&self, 10U + types, 10U + types);
        TEST_CHECK(box_state(&self).count == 1);
        box_close(&self);
    }
}

typedef struct limits {
    uint64_t text_bytes_max;
    uint32_t undo_steps_max;
} limits;

// A box over a document with little room, and without a view.
static void small_open(box *self, const char *text, limits max) {
    *self = (box){.finding = NULL};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->world.memory),
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .undo_steps_max = max.undo_steps_max,
        .text_bytes_max = max.text_bytes_max};
    TEST_CHECK(blk_document_create(&document, &self->world.document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = 1,
        .allocator = app_allocator(&self->world.memory),
        .document = self->world.document};
    TEST_CHECK(blk_editor_create(&editor, &self->world.editor) == BLK_OK);
    const blk_finding_options options = box_options(self);
    TEST_CHECK(blk_finding_create(&options, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->world.editor) == BLK_OK);
}

static void small_close(box *self) {
    blk_finding_destroy(self->finding);
    blk_editor_destroy(self->world.editor);
    TEST_CHECK(blk_document_destroy(self->world.document) == BLK_OK);
}

static uint64_t bytes_of(const box *self) {
    return blk_text_end(blk_document_text(self->world.document)).byte;
}

static blk_document_info info_of(const box *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->world.document, &info) == BLK_OK);
    return info;
}

#define WORDS 600U

static const char *words_text(void) {
    static char text[(WORDS * 4U) + 1U];
    static const char word[] = {'o', 'l', 'd', '\n'};
    for (uint32_t at = 0; at < WORDS * 4U; at += 1) text[at] = word[at % 4U];
    return text;
}

// Many rounds of 8 edits: all of them or none, and one undo for all (#87).
static void all_is_replaced_or_nothing(void) {
    const char *text = words_text();
    const uint64_t bytes = UINT64_C(4) * WORDS;
    static const limits all[] = {{65536, 0}, {65536, 100}, {65536, WORDS}, {3000, 0}, {4500, 0}};
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        box self;
        small_open(&self, text, all[index]);
        box_ask(&self, "old", "newer", 0);
        uint32_t reserves = 0;
        for (;;) {
            box_run(&self, BLK_FINDING_REPLACE_ALL, 0);
            const blk_finding_state state = box_state(&self);
            if (state.result == BLK_OK) break;
            TEST_CHECK(state.result == BLK_LIMIT_REACHED);
            TEST_CHECK(bytes_of(&self) == bytes);
            TEST_CHECK(info_of(&self).can_undo == 0 && info_of(&self).can_redo == 0);
            if (all[index].undo_steps_max == 100) {
                // More memory does not help.
                TEST_CHECK(state.missing_bytes == 0);
                break;
            }
            TEST_CHECK(state.missing_bytes > 0);
            TEST_CHECK(blk_document_reserve(self.world.document, state.missing_bytes) == BLK_OK);
            reserves += 1;
        }
        TEST_CHECK(reserves <= 2);
        TEST_CHECK(all[index].text_bytes_max == 65536 || reserves > 0);
        if (all[index].undo_steps_max != 100) {
            TEST_CHECK(bytes_of(&self) == bytes + (UINT64_C(2) * WORDS));
            TEST_CHECK(blk_document_undo(self.world.document, NULL) == BLK_OK);
        }
        TEST_CHECK(bytes_of(&self) == bytes);
        TEST_CHECK(info_of(&self).can_undo == 0);
        small_close(&self);
    }
}

// Over another editor it knows nothing of the one before (#466).
static void an_open_box_starts_again(void) {
    box self;
    box other;
    small_open(&self, words_text(), (limits){3000, 0});
    box_ask(&self, "old", "newer", 0);
    box_run(&self, BLK_FINDING_REPLACE_ALL, 0);
    TEST_CHECK(box_state(&self).result == BLK_LIMIT_REACHED);
    TEST_CHECK(box_state(&self).missing_bytes > 0);
    blk_finding_close(self.finding);
    box_open(&other, "other");
    blk_finding_close(other.finding);
    TEST_CHECK(blk_finding_open(self.finding, other.world.editor) == BLK_OK);
    const blk_finding_state state = box_state(&self);
    TEST_CHECK(state.result == BLK_OK && state.count == 0);
    TEST_CHECK(state.missing_bytes == 0 && state.undo_forgotten == 0);
    blk_finding_close(self.finding);
    box_close(&other);
    small_close(&self);
}

// The one of the box is not of the app, that cannot release it (#123).
static void only_a_snapshot_of_the_app_is_to_blame(void) {
    const char *text = words_text();
    box self;
    small_open(&self, text, (limits){6000, 0});
    box_ask(&self, "old", "newest", 0);
    box_run(&self, BLK_FINDING_REPLACE_ALL, 0);
    blk_finding_state state = box_state(&self);
    for (uint32_t turn = 0; turn < 3 && state.result != BLK_OK; turn += 1) {
        TEST_CHECK(state.result == BLK_LIMIT_REACHED && state.missing_bytes > 0);
        TEST_CHECK(blk_document_reserve(self.world.document, state.missing_bytes) == BLK_OK);
        box_run(&self, BLK_FINDING_REPLACE_ALL, 0);
        state = box_state(&self);
    }
    TEST_CHECK(state.result == BLK_OK && state.missing_bytes == 0);
    small_close(&self);
}

static uint64_t box_version(const box *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->world.document, &info) == BLK_OK);
    return info.version;
}

// It reads one while it works, and says at once that there is no place for it.
static void without_a_snapshot_nothing_is_replaced(void) {
    blk_snapshot *all[SNAPSHOTS_MAX];
    box self;
    box_open(&self, "one two one");
    box_ask(&self, "one", "six", 0);
    for (uint32_t index = 0; index < SNAPSHOTS_MAX; index += 1) {
        TEST_CHECK(blk_snapshot_take(self.world.document, &all[index]) == BLK_OK);
    }
    const uint64_t version = box_version(&self);
    TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_LIMIT_REACHED);
    TEST_CHECK(box_version(&self) == version);
    box_run(&self, BLK_FINDING_NEXT, 0); // No other command needs one.
    box_run(&self, BLK_FINDING_REPLACE, 0);
    TEST_CHECK(box_version(&self) > version);
    blk_snapshot_release(all[0]);
    box_run(&self, BLK_FINDING_REPLACE_ALL, 0);
    TEST_CHECK(box_state(&self).result == BLK_OK);
    for (uint32_t index = 1; index < SNAPSHOTS_MAX; index += 1) blk_snapshot_release(all[index]);
    box_close(&self);
}

static void separators_set(box *self, const char *separators) {
    const blk_editor_settings settings = {.size = sizeof(settings),
        .word_separators = (const uint8_t *)separators,
        .word_separators_bytes = strlen(separators)};
    TEST_CHECK(blk_editor_settings_set(self->world.editor, &settings) == BLK_OK);
}

// The old text of the separators can be released after others are set (#119).
static void the_separators_are_the_ones_of_now(void) {
    box self;
    box_open(&self, "foo-bar foo");
    char *old = malloc(3);
    TEST_CHECK(old != NULL);
    memcpy(old, "-.", 3);
    separators_set(&self, old);
    box_ask(&self, "foo", "x", BLK_FINDING_WHOLE_WORD);
    TEST_CHECK(box_state(&self).count == 2);
    separators_set(&self, ".");
    free(old);
    box_run(&self, BLK_FINDING_SEARCH, 0);
    TEST_CHECK(box_state(&self).count == 1);
    separators_set(&self, "-");
    box_run(&self, BLK_FINDING_SELECT_ALL, 0);
    TEST_CHECK(blk_editor_selections(self.world.editor, NULL, 0) == 2);
    box_close(&self);
}

// They change in the middle of each thing that the box does.
static void the_separators_change_in_the_middle(void) {
    static const uint32_t commands[] = {
        BLK_FINDING_SEARCH, BLK_FINDING_SELECT_ALL, BLK_FINDING_REPLACE_ALL};
    char text[700] = "foo-bar foo";
    memset(&text[11], ' ', 600);
    test_text_add(text, sizeof(text), "foo-foo");
    for (uint32_t index = 0; index < sizeof(commands) / sizeof(commands[0]); index += 1) {
        box self;
        box_open(&self, text);
        char *old = malloc(2);
        TEST_CHECK(old != NULL);
        memcpy(old, "-", 2);
        separators_set(&self, old);
        box_ask(&self, "foo", "x", BLK_FINDING_WHOLE_WORD);
        TEST_CHECK(box_state(&self).count == 4);
        TEST_CHECK(blk_finding_do(self.finding, commands[index], 0) == BLK_OK);
        TEST_CHECK(blk_finding_step(self.finding, 1) == 0);
        separators_set(&self, ".");
        free(old);
        box_wait(&self);
        const bool is_search = commands[index] == BLK_FINDING_SEARCH;
        TEST_CHECK(box_state(&self).result == (is_search ? BLK_OK : BLK_BUSY));
        text_is(&self, text);
        box_run(&self, BLK_FINDING_SEARCH, 0);
        TEST_CHECK(box_state(&self).count == 1);
        box_close(&self);
    }
}

#define NEEDLES 20000U
#define NEEDLE_LINE 500U

// Lines of `x` with a `needle` in each one, 10 MB in all.
static char *needles_text(void) {
    const size_t size = (size_t)NEEDLES * NEEDLE_LINE;
    char *text = malloc(size + 1U);
    TEST_CHECK(text != NULL);
    memset(text, 'x', size);
    static const char needle[] = {'n', 'e', 'e', 'd', 'l', 'e'};
    for (size_t at = 0; at < size; at += NEEDLE_LINE) {
        memcpy(&text[at], needle, sizeof(needle));
        text[at + NEEDLE_LINE - 1U] = '\n';
    }
    text[size] = 0;
    return text;
}

static uint32_t calls_of(box *self, uint32_t work) {
    uint32_t calls = 1;
    while (blk_finding_step(self->finding, work) == 0) calls += 1;
    return calls;
}

// Each call does all the work that it is asked, whatever there is to do (#88).
static void more_work_is_fewer_calls(void) {
    char *text = needles_text();
    box self;
    small_open(&self, text, (limits){1U << 26U, 65536});
    free(text);
    blk_finding_destroy(self.finding);
    blk_finding_options options = box_options(&self);
    options.matches_max = 19999;
    options.selections_max = 0;
    TEST_CHECK(blk_finding_create(&options, &self.finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self.finding, self.world.editor) == BLK_OK);
    static const uint32_t commands[] = {BLK_FINDING_SEARCH, BLK_FINDING_SELECT_ALL};
    const blk_finding_asked asked = {
        .size = sizeof(asked), .flags = BLK_FINDING_LOOPING, .text = piece("needle")};
    TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
    TEST_CHECK(calls_of(&self, 1U << 20U) < 50);
    TEST_CHECK(box_state(&self).count == 19999);
    for (uint32_t index = 0; index < sizeof(commands) / sizeof(commands[0]); index += 1) {
        uint32_t last = UINT32_MAX;
        for (uint32_t work = 1000; work <= 100000; work *= 10) {
            TEST_CHECK(blk_finding_do(self.finding, commands[index], 0) == BLK_OK);
            const uint32_t calls = calls_of(&self, work);
            TEST_CHECK(calls == 1 || calls < last / 5U);
            last = calls;
        }
        TEST_CHECK(last < 10);
    }
    small_close(&self);
}

// The number and the flag, with the usual limits and only one part (#120).
static void over_the_usual_limits_it_says_so(void) {
    for (uint32_t is_over = 0; is_over < 2; is_over += 1) {
        box self;
        char *text = needles_text();
        if (is_over == 0) text[0] = 'x'; // 19,999.
        small_open(&self, text, (limits){1U << 26U, 65536});
        free(text);
        blk_finding_destroy(self.finding);
        const blk_finding_options options = {
            .size = sizeof(options), .allocator = app_allocator(&self.world.memory)};
        TEST_CHECK(blk_finding_create(&options, &self.finding) == BLK_OK);
        TEST_CHECK(blk_finding_open(self.finding, self.world.editor) == BLK_OK);
        const blk_finding_asked asked = {
            .size = sizeof(asked), .flags = BLK_FINDING_LOOPING, .text = piece("needle")};
        TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
        while (blk_finding_step(self.finding, 65536) == 0) continue;
        const blk_finding_state state = box_state(&self);
        TEST_CHECK(state.count == 19999);
        TEST_CHECK(((state.flags & BLK_FINDING_IS_CUT) != 0) == (is_over == 1));
        small_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(matches_are_painted),
        TEST_CASE(the_match_is_seen),
        TEST_CASE(a_very_long_selection_gives_nothing),
        TEST_CASE(it_goes_while_somebody_writes),
        TEST_CASE(next_match_f3),
        TEST_CASE(what_is_taken_is_escaped),
        TEST_CASE(replacing),
        TEST_CASE(all_are_selected),
        TEST_CASE(what_is_selected_counts_too),
        TEST_CASE(what_was_left_out_is_of_the_last_time),
        TEST_CASE(all_the_matches_of_a_pattern),
        TEST_CASE(the_box_ends_the_occurrences),
        TEST_CASE(only_in_the_selection),
        TEST_CASE(what_cannot_be_asked),
        TEST_CASE(while_it_is_closed),
        TEST_CASE(what_cannot_be_made),
        TEST_CASE(who_types_in_the_text_is_not_moved),
        TEST_CASE(all_is_replaced_or_nothing),
        TEST_CASE(an_open_box_starts_again),
        TEST_CASE(only_a_snapshot_of_the_app_is_to_blame),
        TEST_CASE(without_a_snapshot_nothing_is_replaced),
        TEST_CASE(the_separators_are_the_ones_of_now),
        TEST_CASE(the_separators_change_in_the_middle),
        TEST_CASE(more_work_is_fewer_calls),
        TEST_CASE(over_the_usual_limits_it_says_so),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
