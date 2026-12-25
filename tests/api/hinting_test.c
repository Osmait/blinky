// The inlay hints and the code lenses of a language server, as an app shows them: only with
// `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LENS_LOOK 5U

static void what_to_ask_for(void) {
    view_world self;
    view_world_open(&self, view_world_lines(100), NULL);
    blk_range ranges[4];
    uint32_t count = 0;
    // Five rows, and twenty to each side. Each line has four bytes with its break.
    TEST_CHECK(blk_view_near(self.view, 0, ranges, 4, &count) == BLK_OK);
    TEST_CHECK(count == 1);
    TEST_CHECK(ranges[0].start == 0 && ranges[0].end == (UINT64_C(24) * 4) + 3);
    TEST_CHECK(blk_view_lines_hide(self.view, 10, 30) == BLK_OK);
    TEST_CHECK(blk_view_near(self.view, 2, ranges, 4, &count) == BLK_OK);
    TEST_CHECK(count == 2);
    TEST_CHECK(ranges[0].end == (UINT64_C(11) * 4) + 3);
    TEST_CHECK(ranges[1].start == UINT64_C(38) * 4);
    TEST_CHECK(blk_view_near(self.view, 0, NULL, 0, &count) == BLK_OK);
    TEST_CHECK(count == 2);
    TEST_CHECK(blk_view_near(self.view, 0, NULL, 1, &count) == BLK_INVALID);
    view_world_close(&self);
}

// The hint goes with the name before it, also while the name grows.
static void a_type_after_a_name(void) {
    view_world self;
    view_world_open(&self, "let one = 1", NULL);
    blk_hint_place place = {.size = sizeof(place)};
    TEST_CHECK(blk_editor_hint_place(self.editor, 7, &place) == BLK_OK);
    TEST_CHECK(place.is_after == 1);
    TEST_CHECK(place.start == 4 && place.end == 7);
    blk_hint_label label = {
        .text = {.text = (const uint8_t *)": integer", .text_bytes = 9}, .room = BLK_HINT_ROOM_ANY};
    TEST_CHECK(blk_hint_labels_fit(&label, 1, 5) == BLK_OK);
    TEST_CHECK(label.shown == BLK_HINT_LABEL_CUT);
    TEST_CHECK(label.shown_bytes == 5);
    char shown[16];
    const int written = snprintf(
        shown, sizeof(shown), "%.*s\xE2\x80\xA6", (int)label.shown_bytes, label.text.text);
    TEST_CHECK(written == 8);
    const blk_hint hint = {.size = sizeof(hint),
        .marks = BLK_MARK_END_AFTER | BLK_MARK_COLLAPSES,
        .start = place.start,
        .end = place.end,
        .is_after = place.is_after,
        .stops = BLK_STOPS_RIGHT,
        .text = {.text = (const uint8_t *)shown, .text_bytes = 8}};
    blk_mark added;
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "let one: int\xE2\x80\xA6 = 1");
    view_world_cursor(&self, 7);
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "s") == BLK_OK);
    frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "let ones: int\xE2\x80\xA6 = 1");
    view_world_close(&self);
}

static void what_is_refused(void) {
    view_world self;
    view_world_open(&self, "\xC3\xA9", NULL);
    blk_hint_place place = {.size = 1};
    TEST_CHECK(blk_editor_hint_place(self.editor, 0, &place) == BLK_INVALID);
    place.size = sizeof(place);
    TEST_CHECK(blk_editor_hint_place(self.editor, 1, &place) == BLK_INVALID);
    TEST_CHECK(blk_editor_hint_place(self.editor, 3, &place) == BLK_INVALID);
    view_world_close(&self);
    blk_hint_label label = {.text = {.text = (const uint8_t *)"\xFF", .text_bytes = 1}};
    TEST_CHECK(blk_hint_labels_fit(&label, 1, 0) == BLK_INVALID);
    label.text.text = (const uint8_t *)"a";
    label.reserved = 1;
    TEST_CHECK(blk_hint_labels_fit(&label, 1, 0) == BLK_UNSUPPORTED);
    label.reserved = 0;
    TEST_CHECK(blk_hint_labels_keep(&label, 1, NULL, 1) == BLK_INVALID);
    TEST_CHECK(blk_hint_labels_keep(&label, 1, NULL, 0) == BLK_OK);
    TEST_CHECK(label.room == 0);
    // The room of the labels of before, which is not what they were shown with, ends no app.
    blk_hint_label two[] = {label, label};
    two[1].hint = 1;
    const uint32_t had[] = {BLK_HINT_ROOM_ANY, BLK_HINT_ROOM_ANY};
    TEST_CHECK(blk_hint_labels_keep(two, 2, had, 2) == BLK_OK);
    TEST_CHECK(blk_hint_labels_fit(two, 2, 0) == BLK_OK);
    TEST_CHECK(two[0].shown == BLK_HINT_LABEL_WHOLE && two[1].shown == BLK_HINT_LABEL_WHOLE);
}

typedef struct lens {
    blk_mark mark; // What it is about: a function.
    blk_mark zone;
} lens;

static lens lens_add(const view_world *self, blk_decorations *marks, blk_range range) {
    const blk_decoration_options options = {.size = sizeof(options),
        .start = range.start,
        .end = range.end,
        .decoration = {.look = LENS_LOOK}};
    lens made;
    TEST_CHECK(blk_decorations_add(marks, &options, &made.mark) == BLK_OK);
    const blk_zone zone = {.size = sizeof(zone),
        .flags = BLK_ZONE_IN_ROWS | (range.start == 0 ? BLK_ZONE_IS_FIRST : 0),
        .place = range.start == 0 ? 0 : range.start - 1U,
        .height = BLK_ROW_PARTS,
        .look = LENS_LOOK};
    TEST_CHECK(blk_view_zone_add(self->view, &zone, &made.zone) == BLK_OK);
    return made;
}

// Two functions, each one with its lens. The answer after an edit takes the place of the one before
// and the first row of the screen does not move.
static void lenses_above_the_lines(void) {
    view_world self;
    view_world_open(&self, "f() {\n}\ng() {\n}\n1\n2\n3\n4\n5\n6", NULL);
    blk_decorations *marks = NULL;
    const blk_allocator allocator = app_allocator(&self.memory);
    TEST_CHECK(blk_decorations_create(&allocator, self.document, 8, &marks) == BLK_OK);
    lens lenses[] = {lens_add(&self, marks, (blk_range){.start = 0, .end = 7}),
        lens_add(&self, marks, (blk_range){.start = 8, .end = 15})};
    blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.zones_count == 2);
    TEST_CHECK(frame.zones[0].top == 0);
    TEST_CHECK(frame.rows[0].top == WORLD_ROW);
    TEST_CHECK(frame.zones[1].top == 3U * WORLD_ROW);
    TEST_CHECK(frame.rows[2].top == 4U * WORLD_ROW);
    // A line more in the first one: the second lens goes down with its function.
    view_world_cursor(&self, 5);
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "\n") == BLK_OK);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.zones[1].top == 4U * WORLD_ROW);
    // All of the second function is taken out, and its mark is empty: Monaco drops its lens.
    const blk_edit edit = {.start = 9, .end = 16};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
    blk_decoration_options now = {.size = sizeof(now)};
    TEST_CHECK(blk_decorations_get(marks, lenses[1].mark, &now) == BLK_OK);
    TEST_CHECK(now.start == now.end);
    TEST_CHECK(blk_view_zone_remove(self.view, lenses[1].zone) == BLK_OK);
    TEST_CHECK(blk_view_scroll_set(self.view, 4U * WORLD_ROW, 0) == BLK_OK);
    frame = view_world_frame(&self);
    const uint32_t line = frame.rows[0].line;
    // The new answer: the first lens again. What is on the screen stays there.
    TEST_CHECK(blk_view_zone_remove(self.view, lenses[0].zone) == BLK_OK);
    lenses[0] = lens_add(&self, marks, (blk_range){.start = 0, .end = 8});
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].line == line);
    TEST_CHECK(frame.scroll_top == 4U * WORLD_ROW);
    blk_decorations_destroy(marks);
    view_world_close(&self);
}

// The name under the cursor, and one edit in two documents that undo takes out of both.
static void a_name_in_two_documents(void) {
    static view_world worlds[2];
    view_world_open(&worlds[0], "old(old)", NULL);
    view_world_open(&worlds[1], "x = old", NULL);
    blk_range name;
    TEST_CHECK(blk_editor_word(worlds[0].editor, 5, &name) == BLK_OK);
    TEST_CHECK(name.start == 4 && name.end == 7);
    const blk_edit first[] = {
        {.start = 0, .end = 3, .text = (const uint8_t *)"newer", .text_bytes = 5},
        {.start = 4, .end = 7, .text = (const uint8_t *)"newer", .text_bytes = 5}};
    const blk_edit second = {.start = 4, .end = 7, .text = first[0].text, .text_bytes = 5};
    const blk_command commands[] = {
        {.size = sizeof(blk_command), .edits = first, .count = 2, .tag = 31},
        {.size = sizeof(blk_command), .edits = &second, .count = 1, .tag = 31}};
    for (uint32_t index = 0; index < 2; index += 1) {
        TEST_CHECK(blk_document_edit(worlds[index].document, &commands[index], NULL) == BLK_OK);
    }
    blk_frame frame = view_world_frame(&worlds[0]);
    view_world_row_is(&frame, 0, "newer(newer)");
    for (uint32_t index = 0; index < 2; index += 1) {
        uint32_t tag = 0;
        TEST_CHECK(blk_document_undo_tag(worlds[index].document, 0, &tag) == BLK_OK);
        TEST_CHECK(tag == 31);
        TEST_CHECK(view_world_run(&worlds[index], BLK_DO_UNDO, "") == BLK_OK);
    }
    frame = view_world_frame(&worlds[0]);
    view_world_row_is(&frame, 0, "old(old)");
    frame = view_world_frame(&worlds[1]);
    view_world_row_is(&frame, 0, "x = old");
    view_world_close(&worlds[1]);
    view_world_close(&worlds[0]);
}

// A wider window has fewer rows than the guess, and the last ones may not be there any more (#82).
static void near_the_end_after_it_gets_wider(void) {
    static view_world self;
    static char text[65536];
    static const uint32_t counts[] = {60, 260, 1460};
    for (uint32_t index = 0; index < 3U; index += 1) {
        size_t bytes = 0;
        for (uint32_t line = 0; line < counts[index]; line += 1) {
            const char *next = line % 3U == 0 ? "some words that need two rows here\n" : "short\n";
            memcpy(&text[bytes], next, strlen(next) + 1U);
            bytes += strlen(next);
        }
        blk_view_settings settings = view_world_settings();
        settings.wrap = BLK_WRAP_ON;
        view_world_open(&self, text, &settings);
        (void)view_world_frame(&self);
        while (blk_view_step(self.view) == 0) continue;
        TEST_CHECK(blk_view_reveal(self.view, bytes, bytes, 0, 0) == BLK_OK);
        (void)view_world_frame(&self);
        settings.width *= 3U;
        TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
        const blk_frame frame = view_world_frame(&self);
        blk_range ranges[4];
        uint32_t count = 0;
        TEST_CHECK(blk_view_near(self.view, 0, ranges, 4, &count) == BLK_OK);
        TEST_CHECK(count == 1);
        TEST_CHECK(ranges[0].end == bytes);
        TEST_CHECK(ranges[0].start < bytes && frame.rows_count > 0);
        view_world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_to_ask_for),
        TEST_CASE(a_type_after_a_name),
        TEST_CASE(what_is_refused),
        TEST_CASE(lenses_above_the_lines),
        TEST_CASE(a_name_in_two_documents),
        TEST_CASE(near_the_end_after_it_gets_wider),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
