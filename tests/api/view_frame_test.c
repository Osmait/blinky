// What a view paints, with only `blinky.h`: frames, what is under a pixel, where a place is, the
// ruler and the lanes.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void what_is_painted(void) {
    view_world self;
    view_world_open(&self, "one\ntwo\n", NULL);
    const blk_selection two[2] = {{.anchor = 0, .cursor = 2}, {.anchor = 5, .cursor = 5}};
    TEST_CHECK(blk_editor_select(self.editor, two, 2, NULL) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.rows_count == 3);
    view_world_row_is(&frame, 0, "one");
    view_world_row_is(&frame, 1, "two");
    view_world_row_is(&frame, 2, "");
    TEST_CHECK(frame.rows[1].top == WORLD_ROW && frame.rows[1].height == WORLD_ROW);
    TEST_CHECK(frame.rows[1].width == 24);
    TEST_CHECK((frame.rows[1].flags & BLK_FRAME_ROW_IS_FINAL) == 0);
    TEST_CHECK((frame.rows[2].flags & BLK_FRAME_ROW_IS_FINAL) != 0);
    TEST_CHECK(frame.selections_count == 1);
    TEST_CHECK(frame.selections[0].range.start == 0 && frame.selections[0].range.end == 2);
    TEST_CHECK(frame.cursors_count == 2);
    TEST_CHECK(frame.cursors[0].row == 0 && frame.cursors[0].at == 2);
    TEST_CHECK(frame.cursors[1].row == 1 && frame.cursors[1].at == 1);
    blk_frame bad = {.size = 1};
    TEST_CHECK(blk_view_frame(self.view, &bad) == BLK_INVALID);
    view_world_close(&self);
}

static void a_row_keeps_its_stamp(void) {
    view_world self;
    view_world_open(&self, "one\ntwo", NULL);
    blk_frame frame = view_world_frame(&self);
    const uint64_t first = frame.rows[0].stamp;
    const uint64_t second = frame.rows[1].stamp;
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "x") == BLK_OK);
    // The last frame is as it was until the next one.
    view_world_row_is(&frame, 0, "one");
    frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "xone");
    TEST_CHECK(frame.rows[0].stamp != first);
    TEST_CHECK(frame.rows[1].stamp == second);
    view_world_close(&self);
}

static void colours_of_a_row(void) {
    view_world self;
    view_world_open(&self, "const x = 1", NULL);
    const blk_allocator allocator = app_allocator(&self.memory);
    blk_languages *languages = NULL;
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_OK);
    const blk_document_colours_options options = {.size = sizeof(options),
        .allocator = allocator,
        .document = self.document,
        .languages = languages};
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self.editor, colours) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.is_late == 0);
    TEST_CHECK(frame.pieces[0].range.end == 5);
    const uint8_t *name = NULL;
    uint64_t bytes = 0;
    TEST_CHECK(blk_document_colours_type(colours, frame.pieces[0].token, &name, &bytes) == BLK_OK);
    TEST_CHECK(bytes == strlen("keyword.ts") && memcmp(name, "keyword.ts", (size_t)bytes) == 0);
    TEST_CHECK(blk_document_colours_type(colours, BLK_PIECE_NO_TYPE, &name, &bytes) == BLK_INVALID);
    TEST_CHECK(blk_editor_colours_set(self.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(colours);
    blk_languages_destroy(languages);
    view_world_close(&self);
}

static void a_cursor_at_a_cut(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_COLUMN;
    settings.wrap_column = 5;
    view_world_open(&self, "aaaa bbbb", &settings);
    // The end of the first row, which is the same byte as the start of the second one.
    blk_view_hit hit = {.size = sizeof(hit)};
    TEST_CHECK(blk_view_hit_get(self.view, 60, 1, &hit) == BLK_OK);
    TEST_CHECK(hit.place == 5 && hit.row == 0 && hit.aside != 0 && hit.is_past_row == 1);
    const blk_editor_command click = {
        .size = sizeof(click), .kind = BLK_DO_MOVE_TO, .place = hit.place, .aside = hit.aside};
    TEST_CHECK(blk_editor_do(self.editor, &click, NULL) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.cursors[0].row == 0 && frame.cursors[0].at == 5);
    blk_view_box box = {.size = sizeof(box)};
    TEST_CHECK(blk_view_box_get(self.view, 5, hit.aside, &box) == BLK_OK);
    TEST_CHECK(box.row == 0 && box.left == 5U * WORLD_COLUMN && box.top == 0);
    TEST_CHECK(blk_view_box_get(self.view, 5, 0, &box) == BLK_OK);
    TEST_CHECK(box.row == 1 && box.left == 0 && box.top == WORLD_ROW);
    TEST_CHECK(blk_view_box_get(self.view, 99, 0, &box) == BLK_INVALID);
    view_world_cursor(&self, 5);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.cursors[0].row == 1 && frame.cursors[0].at == 0);
    view_world_close(&self);
}

static void what_is_under_a_pixel(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.space_top = 7;
    view_world_open(&self, "abcdef\ngh", &settings);
    blk_view_hit hit = {.size = sizeof(hit)};
    TEST_CHECK(blk_view_hit_get(self.view, 5, 8, &hit) == BLK_OK);
    TEST_CHECK(hit.place == 3 && hit.row == 0 && hit.visible == 3);
    TEST_CHECK(hit.is_past_row == 0 && hit.is_past_end == 0 && hit.is_in_zone == 0);
    TEST_CHECK(blk_view_hit_get(self.view, 4, 17, &hit) == BLK_OK);
    TEST_CHECK(hit.place == 9 && hit.row == 1 && hit.line == 1);
    TEST_CHECK(blk_view_hit_get(self.view, -30, -30, &hit) == BLK_OK);
    TEST_CHECK(hit.place == 0 && hit.visible == 0);
    TEST_CHECK(blk_view_hit_get(self.view, 30, 48, &hit) == BLK_OK);
    TEST_CHECK(hit.place == 9 && hit.is_past_end == 1 && hit.visible == 15);
    const blk_zone zone = {.size = sizeof(zone), .place = 0, .height = 20};
    blk_mark added;
    TEST_CHECK(blk_view_zone_add(self.view, &zone, &added) == BLK_OK);
    TEST_CHECK(blk_view_hit_get(self.view, 0, 20, &hit) == BLK_OK);
    TEST_CHECK(hit.is_in_zone == 1 && hit.zone.index == added.index);
    TEST_CHECK(hit.zone.age == added.age && hit.line == 1);
    hit.size = 0;
    TEST_CHECK(blk_view_hit_get(self.view, 0, 0, &hit) == BLK_INVALID);
    view_world_close(&self);
}

static void the_widest_row(void) {
    view_world self;
    view_world_open(&self, "0123456789012345678901234\n1\n2\n3\n4\n5\n6\n7\n8", NULL);
    TEST_CHECK(view_world_info(&self).width == 40);
    (void)view_world_frame(&self);
    TEST_CHECK(view_world_info(&self).width == 50);
    TEST_CHECK(blk_view_scroll_set(self.view, 0, 1000) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_left == 10);
    // It does not go back when that row leaves the screen, and one of the app may be wider.
    TEST_CHECK(blk_view_scroll_set(self.view, 1000, 0) == BLK_OK);
    (void)view_world_frame(&self);
    TEST_CHECK(view_world_info(&self).width == 50);
    blk_view_widest_add(self.view, 70);
    blk_view_widest_add(self.view, 60);
    TEST_CHECK(view_world_info(&self).width == 70);
    view_world_close(&self);
}

static void what_marks_the_text(void) {
    view_world self;
    view_world_open(&self, view_world_lines(10), NULL);
    const blk_allocator allocator = app_allocator(&self.memory);
    blk_decorations *decorations = NULL;
    TEST_CHECK(blk_decorations_create(&allocator, self.document, 8, &decorations) == BLK_OK);
    const uint16_t paint = BLK_PAINT_TEXT | BLK_PAINT_RULER | BLK_PAINT_GLYPH;
    const blk_decoration_options options = {.size = sizeof(options),
        .start = 5,
        .end = 7,
        .decoration = {.look = 42, .paint = paint, .lane = 2}};
    blk_mark added;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_OK);
    uint32_t always = 9;
    TEST_CHECK(view_world_frame(&self).decorations_count == 0);
    TEST_CHECK(blk_view_ruler(self.view, 100, 2, NULL, 0) == 0);
    TEST_CHECK(blk_view_lanes(self.view, &always) == 1 && always == 0);
    TEST_CHECK(blk_view_decorations_set(self.view, decorations) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.decorations_count == 1);
    TEST_CHECK(frame.rows[1].decorations_count == 1);
    TEST_CHECK(frame.decorations[0].decoration.look == 42);
    TEST_CHECK(frame.decorations[0].range.start == 1 && frame.decorations[0].range.end == 3);
    blk_ruler_mark mark;
    TEST_CHECK(blk_view_ruler(self.view, 100, 2, &mark, 1) == 1);
    TEST_CHECK(mark.look == 42 && mark.lane == 2 && mark.part.from < mark.part.to);
    TEST_CHECK(blk_view_ruler(self.view, 0, 0, &mark, 1) == 0);
    TEST_CHECK(blk_view_lanes(self.view, &always) == 1 && always == 0);
    TEST_CHECK(blk_view_lanes_at(self.view, 1, always) == 4);
    TEST_CHECK(blk_view_lanes_at(self.view, 0, always) == 0);
    TEST_CHECK(blk_view_lanes_at(self.view, 10, always) == 0);
    // The ones of another document are not of this view.
    view_world other;
    view_world_open(&other, "x", NULL);
    TEST_CHECK(blk_view_decorations_set(other.view, decorations) == BLK_INVALID);
    view_world_close(&other);
    TEST_CHECK(blk_view_decorations_set(self.view, NULL) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).decorations_count == 0);
    blk_decorations_destroy(decorations);
    view_world_close(&self);
}

// `stopRenderingLineAfter`, and what `longLinesHelper` does when somebody clicks after it.
static void a_row_that_is_cut(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.row_bytes_max = 4;
    view_world_open(&self, "a long row\nb", &settings);
    blk_frame frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "a lo");
    TEST_CHECK((frame.rows[0].flags & BLK_FRAME_ROW_IS_CUT) != 0);
    TEST_CHECK((frame.rows[1].flags & BLK_FRAME_ROW_IS_CUT) == 0);
    settings.row_bytes_max = 0;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "a long row");
    TEST_CHECK((frame.rows[0].flags & BLK_FRAME_ROW_IS_CUT) == 0);
    view_world_close(&self);
}

// A row that is wider than the screen brings the bar of below, which moves the end of the text. The
// rows of the frame are still the ones of its own top.
static void a_wide_row_moves_the_end(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags &= ~BLK_VIEW_PAST_LAST_LINE;
    settings.bar_height = 4;
    view_world_open(&self, "a\nb\nc\nd\ne\nf\ng\na row wider than the screen", &settings);
    TEST_CHECK(blk_view_scroll_set(self.view, UINT32_MAX, 0) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    const uint64_t top = frame.scroll_top;
    TEST_CHECK(top == (3U * WORLD_ROW) + 4U);
    TEST_CHECK(frame.rows[0].row == 3);
    TEST_CHECK(frame.rows_count == 5);
    TEST_CHECK(view_world_info(&self).scroll_top == top);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.scroll_top == top);
    view_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_painted),
        TEST_CASE(a_row_keeps_its_stamp),
        TEST_CASE(colours_of_a_row),
        TEST_CASE(a_cursor_at_a_cut),
        TEST_CASE(what_is_under_a_pixel),
        TEST_CASE(the_widest_row),
        TEST_CASE(a_row_that_is_cut),
        TEST_CASE(a_wide_row_moves_the_end),
        TEST_CASE(what_marks_the_text),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
