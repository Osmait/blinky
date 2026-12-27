// Rows in two directions, with only `blinky.h`. Where each letter goes has a model of its own in
// `row_order_test`, and here is what an app sees of it.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ALEF "\xD7\x90"
#define BET "\xD7\x91"
#define GIMEL "\xD7\x92"
#define LETTER UINT64_C(8) // Units.
#define PARTS_MAX 8U
#define BIDI_BYTES 1000U

// A view that orders its rows, 20 columns wide, and two of them are under the bar.
static void order_open(view_world *self, const char *text, uint32_t direction) {
    view_world_open(self, text, NULL);
    blk_view_destroy(self->view);
    blk_view_options options = view_world_options(self);
    options.bidi_bytes_max = BIDI_BYTES;
    self->settings.direction = direction;
    self->settings.bar_width = (uint32_t)(2U * WORLD_COLUMN);
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
}

typedef struct parts {
    blk_row_run runs[PARTS_MAX];
    blk_row_box boxes[PARTS_MAX];
    uint32_t count;
} parts;

static parts runs_of(const view_world *self, uint32_t row) {
    parts found = {.count = 0};
    TEST_CHECK(blk_view_runs(self->view, row, 0, found.runs, PARTS_MAX, &found.count) == BLK_OK);
    TEST_CHECK(found.count <= PARTS_MAX);
    return found;
}

static parts boxes_of(const view_world *self, uint32_t row, uint32_t start, uint32_t end) {
    parts found = {.count = 0};
    const blk_row_range range = {.start = start, .end = end};
    TEST_CHECK(
        blk_view_boxes(self->view, row, range, found.boxes, PARTS_MAX, &found.count) == BLK_OK);
    TEST_CHECK(found.count <= PARTS_MAX);
    return found;
}

static bool run_is(const blk_row_run *run, uint32_t start, uint32_t end, uint64_t left_letters) {
    return run->range.start == start && run->range.end == end && run->left == left_letters * LETTER;
}

static bool box_is(const blk_row_box *box, uint64_t left_letters, uint64_t right_letters) {
    return box->left == left_letters * LETTER && box->right == right_letters * LETTER;
}

static blk_view_box box_at(const view_world *self, uint64_t place) {
    blk_view_box box = {.size = sizeof(box)};
    TEST_CHECK(blk_view_box_get(self->view, place, 0, &box) == BLK_OK);
    return box;
}

static blk_view_hit hit_at(const view_world *self, int32_t column, int32_t row) {
    blk_view_hit hit = {.size = sizeof(hit)};
    const int32_t y = (row * (int32_t)WORLD_ROW) + 1;
    TEST_CHECK(blk_view_hit_get(self->view, column * (int32_t)WORLD_COLUMN, y, &hit) == BLK_OK);
    return hit;
}

static void a_word_from_right_to_left(void) {
    view_world self;
    order_open(&self, "ab " ALEF BET GIMEL " cd\nplain", BLK_DIRECTION_FROM_LEFT);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK((frame.rows[0].flags & BLK_FRAME_ROW_IS_ORDERED) != 0);
    TEST_CHECK((frame.rows[0].flags & BLK_FRAME_ROW_FROM_RIGHT) == 0);
    TEST_CHECK((frame.rows[1].flags & BLK_FRAME_ROW_IS_ORDERED) == 0);
    TEST_CHECK(frame.rows[0].start_width == 0 && frame.rows[0].width == 9U * LETTER);
    parts found = runs_of(&self, 0);
    TEST_CHECK(found.count == 3);
    TEST_CHECK(run_is(&found.runs[0], 0, 3, 0) && found.runs[0].level == 0);
    TEST_CHECK(run_is(&found.runs[1], 3, 9, 3) && found.runs[1].level == 1);
    TEST_CHECK(run_is(&found.runs[2], 9, 12, 6) && found.runs[2].right == 9U * LETTER);
    // Only some of them.
    blk_row_run one;
    uint32_t count = 0;
    TEST_CHECK(blk_view_runs(self.view, 0, 1, &one, 1, &count) == BLK_OK);
    TEST_CHECK(count == 3 && run_is(&one, 3, 9, 3));
    TEST_CHECK(blk_view_runs(self.view, 0, 0, NULL, 0, &count) == BLK_OK && count == 3);
    // A selection of `b`, a blank and the first letter of the word is two boxes.
    found = boxes_of(&self, 0, 1, 5);
    TEST_CHECK(found.count == 2);
    TEST_CHECK(box_is(&found.boxes[0], 1, 3) && box_is(&found.boxes[1], 5, 6));
    TEST_CHECK(boxes_of(&self, 0, 4, 4).count == 0);
    TEST_CHECK(boxes_of(&self, 0, 0, 1000).count == 1);
    blk_row_letter letters[2];
    TEST_CHECK(blk_view_letters(self.view, 0, 2, letters, 2, &count) == BLK_OK && count == 9);
    TEST_CHECK(letters[0].left == 2U * LETTER && letters[1].range.start == 3);
    TEST_CHECK(letters[1].left == 5U * LETTER && letters[1].right == 6U * LETTER);
    view_world_close(&self);
}

static void a_row_that_goes_to_the_right(void) {
    view_world self;
    order_open(&self, ALEF "\nplain", BLK_DIRECTION_FROM_LEFT);
    const parts found = runs_of(&self, 1);
    TEST_CHECK(found.count == 1 && run_is(&found.runs[0], 0, 5, 0) && found.runs[0].level == 0);
    TEST_CHECK(found.runs[0].right == 5U * LETTER);
    const parts boxes = boxes_of(&self, 1, 1, 3);
    TEST_CHECK(boxes.count == 1 && box_is(&boxes.boxes[0], 1, 3));
    TEST_CHECK(boxes_of(&self, 1, 5, 9).count == 0);
    uint32_t count = 9;
    TEST_CHECK(blk_view_runs(self.view, 2, 0, NULL, 0, &count) == BLK_INVALID && count == 0);
    const blk_row_range bad = {.start = 2, .end = 1};
    TEST_CHECK(blk_view_boxes(self.view, 0, bad, NULL, 0, &count) == BLK_INVALID);
    view_world_close(&self);
}

static void the_cursor_and_the_mouse(void) {
    view_world self;
    order_open(&self, "ab " ALEF BET GIMEL " cd", BLK_DIRECTION_FROM_LEFT);
    TEST_CHECK(box_at(&self, 2).left == 2U * WORLD_COLUMN && box_at(&self, 2).flags == 0);
    const blk_view_box inside = box_at(&self, 5);
    TEST_CHECK(inside.left == 5U * WORLD_COLUMN && inside.flags == BLK_BOX_IS_FROM_RIGHT);
    // Two places, and it is the one at the left.
    TEST_CHECK(box_at(&self, 3).left == 3U * WORLD_COLUMN);
    TEST_CHECK(box_at(&self, 9).left == 3U * WORLD_COLUMN);
    // Under the pixel is the second letter from the left of the word, near its right side.
    const blk_view_hit hit = hit_at(&self, 5, 0);
    TEST_CHECK(hit.place == 5 && hit.visible == 4 && hit.is_past_row == 0);
    TEST_CHECK(hit_at(&self, 12, 0).place == 12 && hit_at(&self, 12, 0).is_past_row == 1);
    view_world_close(&self);
}

static void a_line_from_right_to_left(void) {
    view_world self;
    order_open(&self, "abc\n" ALEF BET "\n", BLK_DIRECTION_FROM_RIGHT);
    const blk_frame frame = view_world_frame(&self);
    // 18 columns are left of the bar.
    TEST_CHECK(frame.rows[0].start_width == 15U * LETTER && frame.rows[0].width == 18U * LETTER);
    TEST_CHECK((frame.rows[0].flags & BLK_FRAME_ROW_FROM_RIGHT) != 0);
    TEST_CHECK(frame.rows[2].start_width == 18U * LETTER && frame.rows[2].width == 18U * LETTER);
    TEST_CHECK(view_world_info(&self).width == 20U * WORLD_COLUMN);
    TEST_CHECK(box_at(&self, 8).left == 18U * WORLD_COLUMN - (2U * WORLD_COLUMN));
    TEST_CHECK(box_at(&self, 9).left == 18U * WORLD_COLUMN);
    // Its end is at the left, and its start at the right, also outside of the screen.
    const blk_view_hit past = hit_at(&self, 10, 1);
    TEST_CHECK(past.place == 8 && past.is_past_row == 1 && past.visible == 8);
    TEST_CHECK(hit_at(&self, -5, 1).place == 8);
    TEST_CHECK(hit_at(&self, 19, 1).place == 4 && hit_at(&self, 40, 1).place == 4);
    // Left goes on, and right comes back.
    view_world_cursor(&self, 4);
    TEST_CHECK(view_world_run(&self, BLK_DO_LEFT, NULL) == BLK_OK);
    blk_selection now;
    TEST_CHECK(blk_editor_selections(self.editor, &now, 1) == 1 && now.cursor == 6);
    TEST_CHECK(view_world_run(&self, BLK_DO_RIGHT, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_selections(self.editor, &now, 1) == 1 && now.cursor == 4);
    view_world_close(&self);
}

static void a_decoration_turns_one_line(void) {
    view_world self;
    order_open(&self, "abc\ndef", BLK_DIRECTION_BY_TEXT);
    const blk_allocator allocator = app_allocator(&self.memory);
    blk_decorations *marks = NULL;
    TEST_CHECK(blk_decorations_create(&allocator, self.document, 4, &marks) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(self.view, marks) == BLK_OK);
    const uint64_t stamp = view_world_frame(&self).rows[0].stamp;
    const blk_decoration_options turned = {.size = sizeof(turned),
        .start = 5,
        .end = 5,
        .decoration = {.flags = BLK_DECORATION_FROM_RIGHT}};
    blk_mark mark;
    TEST_CHECK(blk_decorations_add(marks, &turned, &mark) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].stamp == stamp && frame.rows[0].start_width == 0);
    TEST_CHECK(frame.rows[1].start_width == 15U * LETTER);
    // The commands know it too, without another frame.
    view_world_cursor(&self, 5);
    TEST_CHECK(view_world_run(&self, BLK_DO_LEFT, NULL) == BLK_OK);
    blk_selection now;
    TEST_CHECK(blk_editor_selections(self.editor, &now, 1) == 1 && now.cursor == 6);
    TEST_CHECK(blk_view_decorations_set(self.view, NULL) == BLK_OK);
    TEST_CHECK(view_world_run(&self, BLK_DO_LEFT, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_selections(self.editor, &now, 1) == 1 && now.cursor == 5);
    TEST_CHECK(view_world_frame(&self).rows[1].start_width == 0);
    blk_decorations_destroy(marks);
    view_world_close(&self);
}

static void a_row_that_wraps(void) {
    view_world self;
    order_open(&self, ALEF BET " " ALEF BET " " ALEF BET, BLK_DIRECTION_BY_TEXT);
    blk_view_settings settings = self.settings;
    settings.wrap = BLK_WRAP_COLUMN;
    settings.wrap_column = 3;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.rows_count == 3);
    // The blank where it is cut is at the left, where its line goes on (L1).
    const parts found = runs_of(&self, 1);
    TEST_CHECK(found.count == 1 && run_is(&found.runs[0], 0, 5, 15));
    TEST_CHECK(box_at(&self, 5).left == 18U * WORLD_COLUMN && box_at(&self, 5).row == 1);
    view_world_close(&self);
}

// Two texts in a list, which keep their order from when the colours of their line are known.
typedef struct list_world {
    view_world view;
    blk_languages *languages;
    blk_document_colours *colours;
} list_world;

#define LIST_BET 8U // After `["`, the first letter and `", "`.

static void list_colours_open(list_world *self) {
    const blk_allocator allocator = app_allocator(&self->view.memory);
    const blk_grammar *const grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    const blk_document_colours_options options = {.size = sizeof(options),
        .command_lines = 4,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->view.document};
    TEST_CHECK(blk_document_colours_create(&options, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->view.editor, self->colours) == BLK_OK);
    // All is measured, so nothing else changes.
    for (uint32_t turn = 0; turn < 8U; turn += 1) (void)blk_view_step(self->view.view);
}

static void list_open(list_world *self) {
    order_open(&self->view, "\n[\"" ALEF "\", \"" BET "\"]", BLK_DIRECTION_FROM_LEFT);
    list_colours_open(self);
    // The first question comes before the colours.
    const parts before = boxes_of(&self->view, 1, LIST_BET, LIST_BET + 2U);
    TEST_CHECK(before.count == 1 && box_is(&before.boxes[0], 2, 3));
}

static void list_close(list_world *self) {
    TEST_CHECK(blk_editor_colours_set(self->view.editor, NULL) == BLK_OK);
    const parts without = boxes_of(&self->view, 1, LIST_BET, LIST_BET + 2U);
    TEST_CHECK(box_is(&without.boxes[0], 2, 3));
    blk_document_colours_destroy(self->colours);
    blk_languages_destroy(self->languages);
    view_world_close(&self->view);
}

static void the_colours_come_later(void) {
    list_world self;
    list_open(&self);
    TEST_CHECK(boxes_of(&self.view, 1, LIST_BET, LIST_BET + 2U).count == 1);
    (void)blk_document_colours_run(self.colours, 8);
    const parts after = boxes_of(&self.view, 1, LIST_BET, LIST_BET + 2U);
    TEST_CHECK(after.count == 1 && box_is(&after.boxes[0], 7, 8));
    list_close(&self);
}

// A frame colours the lines that it paints, and it orders them with that. The next one, which looks
// at the row again for its blanks, finds it as it was.
static void a_frame_orders_with_its_colours(void) {
    list_world self;
    list_open(&self);
    self.view.settings.whitespace = BLK_WHITESPACE_SELECTED;
    TEST_CHECK(blk_view_settings_set(self.view.view, &self.view.settings) == BLK_OK);
    const blk_selection selection = {.anchor = 1, .cursor = 3};
    TEST_CHECK(blk_editor_select(self.view.editor, &selection, 1, NULL) == BLK_OK);
    TEST_CHECK(boxes_of(&self.view, 1, LIST_BET, LIST_BET + 2U).count == 1);
    uint64_t stamps[2] = {0};
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        blk_frame frame = {.size = sizeof(frame)};
        TEST_CHECK(blk_view_frame(self.view.view, &frame) == BLK_OK);
        TEST_CHECK(frame.is_late == 0 && frame.rows_count == 2);
        stamps[turn] = frame.rows[1].stamp;
        const parts seen = boxes_of(&self.view, 1, LIST_BET, LIST_BET + 2U);
        TEST_CHECK(seen.count == 1 && box_is(&seen.boxes[0], 7, 8));
    }
    TEST_CHECK(stamps[0] == stamps[1]);
    list_close(&self);
}

static void key_do(const view_world *self, uint32_t kind, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(self->editor, &command, NULL) == BLK_OK);
}

// A key above opens a comment, and the numbers of the last row are turned around. Other keys go
// over that line before the frame, or the mouse does, and it is not painted as it was.
static void a_row_asked_for_before_its_frame(void) {
    static const char text[] = "a\nb\nxyz = \"" ALEF "\"; /* 12 + 34 - 56 ab";
    for (uint32_t way = 0; way < 3U; way += 1) {
        list_world self;
        order_open(&self.view, text, BLK_DIRECTION_FROM_LEFT);
        self.view.settings.wrap = BLK_WRAP_COLUMN;
        self.view.settings.wrap_column = 16;
        TEST_CHECK(blk_view_settings_set(self.view.view, &self.view.settings) == BLK_OK);
        list_colours_open(&self);
        (void)blk_document_colours_run(self.colours, 8);
        blk_frame frame = view_world_frame(&self.view);
        TEST_CHECK(frame.rows_count == 4 && frame.is_late == 0);
        TEST_CHECK((frame.rows[3].flags & BLK_FRAME_ROW_IS_ORDERED) == 0);
        TEST_CHECK(runs_of(&self.view, 3).count == 1);
        const uint64_t stamp = frame.rows[3].stamp;
        view_world_cursor(&self.view, 0);
        key_do(&self.view, BLK_DO_TYPE, "/*");
        if (way == 1) {
            key_do(&self.view, BLK_DO_DOWN, "");
            key_do(&self.view, BLK_DO_DOWN, "");
        }
        if (way == 2) (void)hit_at(&self.view, 4, 3);
        frame = view_world_frame(&self.view);
        TEST_CHECK(frame.rows_count == 4 && frame.is_late == 0);
        TEST_CHECK(runs_of(&self.view, 3).count > 1);
        TEST_CHECK((frame.rows[3].flags & BLK_FRAME_ROW_IS_ORDERED) != 0);
        TEST_CHECK(frame.rows[3].stamp != stamp);
        TEST_CHECK(blk_editor_colours_set(self.view.editor, NULL) == BLK_OK);
        blk_document_colours_destroy(self.colours);
        blk_languages_destroy(self.languages);
        view_world_close(&self.view);
    }
}

static void what_is_refused(void) {
    view_world self;
    view_world_open(&self, ALEF "a", NULL);
    // Without memory all of it goes to the right, and nothing else may be asked.
    TEST_CHECK((view_world_frame(&self).rows[0].flags & BLK_FRAME_ROW_IS_ORDERED) == 0);
    TEST_CHECK(runs_of(&self, 0).count == 1);
    blk_view_settings settings = self.settings;
    settings.direction = BLK_DIRECTION_FROM_RIGHT;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_INVALID);
    settings.direction = BLK_DIRECTION_BY_TEXT + 1U;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_UNSUPPORTED);
    settings = self.settings;
    settings.reserved = 1;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_UNSUPPORTED);
    blk_view_destroy(self.view);
    blk_view *other = NULL;
    blk_view_options options = view_world_options(&self);
    self.settings.direction = BLK_DIRECTION_BY_TEXT;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_INVALID);
    options = view_world_options(&self);
    options.bidi_bytes_max = options.row_bytes_max - 1U;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_INVALID);
    options.bidi_bytes_max = UINT32_MAX;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_INVALID);
    options = view_world_options(&self);
    options.reserved_more = 1;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_UNSUPPORTED);
    // An app of before has no such fields, and what comes after its struct is not read.
    options = view_world_options(&self);
    options.bidi_bytes_max = 1;
    options.size = (uint32_t)offsetof(blk_view_options, bidi_bytes_max);
    self.settings.direction = 7;
    self.settings.size = (uint32_t)offsetof(blk_view_settings, direction);
    TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
    view_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_word_from_right_to_left),
        TEST_CASE(a_row_that_goes_to_the_right),
        TEST_CASE(the_cursor_and_the_mouse),
        TEST_CASE(a_line_from_right_to_left),
        TEST_CASE(a_decoration_turns_one_line),
        TEST_CASE(a_row_that_wraps),
        TEST_CASE(the_colours_come_later),
        TEST_CASE(a_frame_orders_with_its_colours),
        TEST_CASE(a_row_asked_for_before_its_frame),
        TEST_CASE(what_is_refused),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
