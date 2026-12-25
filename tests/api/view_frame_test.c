// What a view paints, with only `blinky.h`: frames, what is under a pixel, where a place is, the
// ruler and the lanes.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdalign.h>
#include <stdbool.h>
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

// An app that paints some rows more than the ones that are seen gives another height for the frame.
static void the_same_settings_keep_the_stamps(void) {
    view_world self;
    view_world_open(&self, "a b\ntwo\nthree\nfour\n", NULL);
    const uint64_t first = view_world_frame(&self).rows[0].stamp;
    blk_view_settings settings = view_world_settings();
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].stamp == first);
    settings.height += settings.row_height;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].stamp == first);
    settings.whitespace = BLK_WHITESPACE_ALL;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].stamp != first);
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

#define COLOURS_BYTES (4U << 20U)

typedef struct painted {
    view_world world;
    blk_languages *languages;
    blk_document_colours *colours;
} painted;

static void *colours_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    static alignas(64) uint8_t place[COLOURS_BYTES];
    TEST_CHECK(size_bytes <= sizeof(place) && alignment_bytes <= 64U);
    TEST_CHECK(context == NULL);
    return place;
}

static void colours_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    TEST_CHECK(context == NULL && memory != NULL);
    TEST_CHECK(size_bytes <= COLOURS_BYTES && alignment_bytes <= 64U);
}

// Other colours, in the same place of the memory as the ones before if those were from here too.
static void painted_change(painted *self, uint32_t language, uint32_t lines_max) {
    TEST_CHECK(blk_editor_colours_set(self->world.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    const blk_document_colours_options options = {.size = sizeof(options),
        .lines_max = lines_max,
        .language = language,
        .allocator = {.allocate = colours_allocate, .release = colours_release},
        .document = self->world.document,
        .languages = self->languages};
    TEST_CHECK(blk_document_colours_create(&options, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->world.editor, self->colours) == BLK_OK);
}

// A text in TypeScript with its colours.
static void painted_open(painted *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_allocator allocator = app_allocator(&self->world.memory);
    const blk_grammar *grammars[] = {blk_grammar_typescript(), blk_grammar_json()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 2, &self->languages) == BLK_OK);
    const blk_document_colours_options options = {.size = sizeof(options),
        .allocator = allocator,
        .document = self->world.document,
        .languages = self->languages};
    TEST_CHECK(blk_document_colours_create(&options, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->world.editor, self->colours) == BLK_OK);
}

static void painted_close(painted *self) {
    TEST_CHECK(blk_editor_colours_set(self->world.editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->world.editor, NULL, 0) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    blk_languages_destroy(self->languages);
    view_world_close(&self->world);
}

static void colours_of_a_row(void) {
    painted self;
    painted_open(&self, "const x = 1");
    const blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.is_late == 0);
    TEST_CHECK(frame.pieces[0].range.end == 5);
    const uint8_t *name = NULL;
    uint64_t bytes = 0;
    TEST_CHECK(
        blk_document_colours_type(self.colours, frame.pieces[0].token, &name, &bytes) == BLK_OK);
    TEST_CHECK(bytes == strlen("keyword.ts") && memcmp(name, "keyword.ts", (size_t)bytes) == 0);
    TEST_CHECK(
        blk_document_colours_type(self.colours, BLK_PIECE_NO_TYPE, &name, &bytes) == BLK_INVALID);
    painted_close(&self);
}

// Far from the other cursors, the rows that no edit touched keep their colours in the next frame,
// also before the lines between them are coloured.
static void rows_far_from_the_cursors_keep_their_colours(void) {
    static const char line[] = "let a = 'b'; // c\n";
    static char text[(3000U * (sizeof(line) - 1U)) + 1U];
    const uint32_t size = sizeof(line) - 1U;
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) text[at] = line[at % size];
    static painted self;
    painted_open(&self, text);
    TEST_CHECK(blk_document_colours_run(self.colours, 5000) == 1);
    TEST_CHECK(blk_view_scroll_set(self.world.view, 2995U * WORLD_ROW, 0) == BLK_OK);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows_count > 3);
    const uint32_t pieces = frame.rows[1].pieces_count;
    TEST_CHECK(pieces > 5);
    blk_selection cursors[] = {{.anchor = 0}, {.anchor = size}, {.anchor = 2997ULL * size}};
    for (uint32_t index = 0; index < 3U; index += 1) cursors[index].cursor = cursors[index].anchor;
    TEST_CHECK(blk_editor_select(self.world.editor, cursors, 3, NULL) == BLK_OK);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "x") == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.is_late == 0);
    TEST_CHECK(frame.rows[1].pieces_count == pieces);
    TEST_CHECK(frame.rows[3].pieces_count == pieces);
    painted_close(&self);
}

#define STATEMENTS_MAX 1500U
#define STATEMENT "f('x');"
#define STATEMENT_BYTES 7U

static uint64_t document_bytes(const painted *self) {
    return blk_text_end(blk_document_text(self->world.document)).byte;
}

// Typing a letter that closes itself at the end of a line writes two.
static void closes_at_the_end(painted *self, uint64_t size, const char *letter) {
    const blk_selection end = {.anchor = size, .cursor = size};
    TEST_CHECK(blk_editor_select(self->world.editor, &end, 1, NULL) == BLK_OK);
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)letter,
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self->world.editor, &type, NULL) == BLK_OK);
    TEST_CHECK(document_bytes(self) == size + 2U);
    TEST_CHECK(view_world_run(&self->world, BLK_DO_UNDO, "") == BLK_OK);
    TEST_CHECK(document_bytes(self) == size);
}

// A line of a minified file, in a view with the usual limits.
static void a_long_line_has_all_its_colours(void) {
    static char text[(STATEMENTS_MAX * STATEMENT_BYTES) + 1U];
    static const uint32_t statements[] = {100, STATEMENTS_MAX};
    for (uint32_t index = 0; index < 2; index += 1) {
        const uint32_t size = statements[index] * STATEMENT_BYTES;
        for (uint32_t at = 0; at < size; at += 1) text[at] = STATEMENT[at % STATEMENT_BYTES];
        text[size] = '\0';
        static painted self;
        painted_open(&self, text);
        blk_view_destroy(self.world.view);
        const blk_view_settings settings = view_world_settings();
        const blk_view_options options = {.size = sizeof(options),
            .allocator = app_allocator(&self.world.memory),
            .editor = self.world.editor,
            .settings = &settings};
        TEST_CHECK(blk_view_create(&options, &self.world.view) == BLK_OK);
        TEST_CHECK(blk_document_colours_run(self.colours, 10) == 1);
        const blk_frame frame = view_world_frame(&self.world);
        TEST_CHECK(frame.rows[0].bytes == (size < 10000U ? size : 10000U));
        // The name, two parentheses, the string and the end.
        TEST_CHECK(frame.rows[0].pieces_count >= frame.rows[0].bytes / STATEMENT_BYTES * 5U);
        TEST_CHECK(blk_editor_language_set(self.world.editor, self.languages, 0) == BLK_OK);
        closes_at_the_end(&self, size, "'");
        closes_at_the_end(&self, size, "(");
        painted_close(&self);
    }
}

// `lines_max` is 3 states, for two lines, so the others are plain.
static void a_line_that_gets_room_is_drawn_with_colours(void) {
    static painted self;
    painted_open(&self, "let a;\nlet b;\nlet c;\nlet d;\nlet e;");
    painted_change(&self, 0, 3);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[1].pieces_count > 1);
    TEST_CHECK(frame.rows[2].pieces_count == 1 && frame.rows[3].pieces_count == 1);
    // The first one goes away, and `let c;` is the second one.
    const blk_edit edit = {.start = 0, .end = 7};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[1].pieces_count > 1);
    TEST_CHECK(frame.rows[2].pieces_count == 1);
    painted_close(&self);
}

// An allocator may give the same place again, and the first state of a language is always the same.
static void other_colours_draw_every_row(void) {
    static painted self;
    painted_open(&self, "let a;\nlet b;");
    painted_change(&self, 0, 0);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].pieces_count > 1);
    const uint64_t stamp = frame.rows[0].stamp;
    painted_change(&self, 1, 0);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].stamp != stamp);
    const uint8_t *name = NULL;
    uint64_t bytes = 0;
    TEST_CHECK(
        blk_document_colours_type(self.colours, frame.pieces[0].token, &name, &bytes) == BLK_OK);
    TEST_CHECK(bytes < 3 || memcmp(&name[bytes - 3U], ".ts", 3) != 0);
    painted_close(&self);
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

static uint64_t place_under(view_world *self, int32_t x, int32_t y) {
    blk_view_hit hit = {.size = sizeof(hit)};
    TEST_CHECK(blk_view_hit_get(self->view, x, y, &hit) == BLK_OK);
    return hit.place;
}

// As `mouseTarget.ts` and `_getPositionOutsideEditor` of `mouseHandler.ts`.
static void what_is_around_the_text(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.space_top = 7;
    view_world_open(&self, "abcdef\nghijkl", &settings);
    const int32_t bottom = (int32_t)settings.height;
    const int32_t right = (int32_t)settings.width;
    TEST_CHECK(place_under(&self, 4, 6) == 0);       // The space before the first row.
    TEST_CHECK(place_under(&self, 4, 17) == 9);      // A row.
    TEST_CHECK(place_under(&self, 4, 27) == 13);     // Under the last one.
    TEST_CHECK(place_under(&self, 4, bottom) == 13); // Out of the screen.
    TEST_CHECK(place_under(&self, right, 8) == 6);
    TEST_CHECK(place_under(&self, -1, 17) == 7);
    TEST_CHECK(place_under(&self, -1, 27) == 7); // At the left, also under the last row.
    TEST_CHECK(place_under(&self, -1, bottom) == 13);
    view_world_close(&self);
    view_world_open(&self, "abcdef\nghijkl\n1\n2\n3\n4\n5\n6\n7\n8\n9", NULL);
    TEST_CHECK(blk_view_scroll_set(self.view, 2U * WORLD_ROW, 0) == BLK_OK);
    TEST_CHECK(place_under(&self, 4, -1) == 7); // The start of the row that is above.
    TEST_CHECK(place_under(&self, 0, (int32_t)view_world_settings().height) == 25);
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

#define RIGHT_LINES 6U
#define RIGHT_BYTES 900U
#define RIGHT_EACH 7U // Bytes from a mark to the next one.

static bool row_has_mark(const blk_frame *frame, const blk_frame_row *row, uint32_t start) {
    for (uint32_t index = 0; index < row->decorations_count; index += 1) {
        const blk_row_decoration *one = &frame->decorations[row->decorations + index];
        if (one->range.start == start) return one->range.end == start + 2U;
    }
    return false;
}

static bool row_has_look(const blk_frame *frame, const blk_frame_row *row, uint32_t at) {
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        const blk_row_piece *piece = &frame->pieces[row->pieces + index];
        if (at < piece->range.start || at >= piece->range.end) continue;
        return piece->looks_count == 1 && frame->looks[piece->looks] == 5;
    }
    return false;
}

static void right_open(view_world *self, blk_decorations **decorations) {
    static char text[(RIGHT_LINES * (RIGHT_BYTES + 1U)) + 1U];
    memset(text, 'x', sizeof(text));
    for (uint32_t line = 1; line <= RIGHT_LINES; line += 1) {
        text[((size_t)line * (RIGHT_BYTES + 1U)) - 1U] = '\n';
    }
    text[sizeof(text) - 1U] = 0;
    view_world_open(self, text, NULL);
    blk_view_destroy(self->view);
    blk_view_options options = view_world_options(self);
    options.text_bytes_max = 3000; // Less than a half of what the rows have.
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_decorations_create(&allocator, self->document, 1000, decorations) == BLK_OK);
    for (uint32_t line = 0; line < RIGHT_LINES; line += 1) {
        for (uint32_t at = 0; at + 2U <= RIGHT_BYTES; at += RIGHT_EACH) {
            const uint64_t start = (line * (RIGHT_BYTES + 1U)) + at;
            const blk_decoration_options one = {.size = sizeof(one),
                .start = start,
                .end = start + 2U,
                .decoration = {.look = 5, .paint = BLK_PAINT_TEXT}};
            blk_mark mark;
            TEST_CHECK(blk_decorations_add(*decorations, &one, &mark) == BLK_OK);
        }
    }
    TEST_CHECK(blk_view_decorations_set(self->view, *decorations) == BLK_OK);
}

// Every mark on the screen is there, with its look.
static void right_marks_check(const blk_frame *frame) {
    const uint32_t left = frame->scroll_left / (uint32_t)WORLD_COLUMN;
    for (uint32_t each = 0; each < frame->rows_count; each += 1) {
        const blk_frame_row *row = &frame->rows[each];
        for (uint32_t at = 0; at + 2U <= row->bytes; at += RIGHT_EACH) {
            if (at < left || at + 2U > left + 20U) continue;
            TEST_CHECK(row_has_mark(frame, row, at));
            TEST_CHECK(row_has_look(frame, row, at));
        }
    }
}

// A person writes at the right of a line, and each row has room for less letters than that. The
// row of the main cursor has all of its own, and its marks are the ones on the screen (#223).
static void a_cursor_at_the_right_is_seen(void) {
    view_world self;
    blk_decorations *decorations = NULL;
    right_open(&self, &decorations);
    for (uint32_t step = 0; step < 4U * 21U; step += 1) {
        const uint32_t line = step / 21U;
        const uint32_t column = step % 21U * 45U;
        const uint64_t place = (line * (RIGHT_BYTES + 1U)) + column;
        view_world_cursor(&self, place);
        TEST_CHECK(blk_view_reveal(self.view, place, place, BLK_REVEAL_NEAREST, 0) == BLK_OK);
        blk_frame frame = {.size = sizeof(frame)};
        TEST_CHECK(blk_view_frame(self.view, &frame) == BLK_OK);
        TEST_CHECK(frame.left_out > 0);
        TEST_CHECK(frame.cursors_count == 1);
        TEST_CHECK(frame.cursors[0].at == column);
        const blk_frame_row *row = &frame.rows[frame.cursors[0].row];
        TEST_CHECK(row->line == line);
        TEST_CHECK(row->bytes == RIGHT_BYTES);
        TEST_CHECK((row->flags & BLK_FRAME_ROW_IS_CUT) == 0);
        right_marks_check(&frame);
    }
    TEST_CHECK(blk_view_decorations_set(self.view, NULL) == BLK_OK);
    blk_decorations_destroy(decorations);
    view_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_painted),
        TEST_CASE(a_row_keeps_its_stamp),
        TEST_CASE(the_same_settings_keep_the_stamps),
        TEST_CASE(colours_of_a_row),
        TEST_CASE(rows_far_from_the_cursors_keep_their_colours),
        TEST_CASE(a_long_line_has_all_its_colours),
        TEST_CASE(a_line_that_gets_room_is_drawn_with_colours),
        TEST_CASE(other_colours_draw_every_row),
        TEST_CASE(a_cursor_at_a_cut),
        TEST_CASE(what_is_under_a_pixel),
        TEST_CASE(what_is_around_the_text),
        TEST_CASE(the_widest_row),
        TEST_CASE(a_row_that_is_cut),
        TEST_CASE(a_cursor_at_the_right_is_seen),
        TEST_CASE(a_wide_row_moves_the_end),
        TEST_CASE(what_marks_the_text),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
