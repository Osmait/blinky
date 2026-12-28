// How a view paints the brackets of its editor, as an app sees it.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/brackets_world.h"
#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LOOK_FIRST 40U
#define LOOK_UNEXPECTED 77U
#define LOOK_MATCH 90U

static blk_bracket_looks looks_usual(void) {
    return (blk_bracket_looks){.size = sizeof(blk_bracket_looks),
        .shows = BLK_BRACKETS_SHOW_ALWAYS,
        .match = {.look = LOOK_MATCH, .paint = BLK_PAINT_BACK | BLK_PAINT_RULER},
        .look_first = LOOK_FIRST,
        .looks_count = 3,
        .look_unexpected = LOOK_UNEXPECTED};
}

// The look of the letters of a row at a byte, or zero.
static uint32_t look_at(const blk_frame *frame, uint32_t row, uint32_t at) {
    TEST_CHECK(row < frame->rows_count);
    const blk_frame_row *own = &frame->rows[row];
    for (uint32_t index = 0; index < own->pieces_count; index += 1) {
        const blk_row_piece *piece = &frame->pieces[own->pieces + index];
        if (at < piece->range.start || at >= piece->range.end) continue;
        TEST_CHECK(piece->looks_count <= 1);
        return piece->looks_count == 0 ? 0 : frame->looks[piece->looks];
    }
    return 0;
}

// The places of the row where a pair is shown, as the digits of a number.
static uint32_t shown_at(const blk_frame *frame, uint32_t row) {
    TEST_CHECK(row < frame->rows_count);
    const blk_frame_row *own = &frame->rows[row];
    uint32_t places = 0;
    for (uint32_t index = 0; index < own->decorations_count; index += 1) {
        const blk_row_decoration *one = &frame->decorations[own->decorations + index];
        if (one->decoration.look != LOOK_MATCH) continue;
        TEST_CHECK(one->range.end == one->range.start + 1U && one->range.start < 10U);
        places = (places * 10U) + one->range.start;
    }
    return places;
}

static void how_they_are_painted(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "([{(\n))");
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(look_at(&frame, 0, 0) == 0);
    blk_bracket_looks looks = looks_usual();
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(look_at(&frame, 0, 3) == LOOK_FIRST); // The fourth one starts again.
    TEST_CHECK(look_at(&frame, 1, 0) == LOOK_FIRST);
    const uint32_t outer = look_at(&frame, 1, 1);
    TEST_CHECK(outer == look_at(&frame, 0, 0));
    // One more in the first line changes the ones of the second one.
    view_world_cursor(&self.world, 0);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "x(") == BLK_OK);
    brackets_world_run(&self);
    frame = view_world_frame(&self.world);
    TEST_CHECK(look_at(&frame, 1, 0) == LOOK_FIRST + 1U);
    looks.looks_count = 0;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(look_at(&frame, 1, 0) == 0);
    brackets_world_close(&self);
}

static void looks_that_are_wrong(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "()");
    const blk_bracket_looks good = looks_usual();
    blk_bracket_looks looks = good;
    looks.size -= 1U;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_INVALID);
    looks = good;
    looks.shows = BLK_BRACKETS_SHOW_ALWAYS + 1U;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_UNSUPPORTED);
    looks = good;
    looks.is_by_kind = 2; // Any number but zero is yes.
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    looks = good;
    looks.look_first = UINT32_MAX - 1U;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_INVALID);
    looks = good;
    looks.match.paint |= BLK_PAINT_GLYPH;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_INVALID);
    TEST_CHECK(blk_view_brackets_set(self.world.view, NULL) == BLK_OK);
    brackets_world_close(&self);
}

static void the_pair_that_is_shown(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "(a[b]c)");
    blk_bracket_looks looks = looks_usual();
    looks.looks_count = 0;
    blk_view *view = self.world.view;
    TEST_CHECK(blk_view_brackets_set(view, &looks) == BLK_OK);
    view_world_cursor(&self.world, 2);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(shown_at(&frame, 0) == 24);
    blk_ruler_mark marks[4];
    TEST_CHECK(blk_view_ruler(view, 100, 2, marks, 4) >= 1);
    // With no bracket beside the cursor it is the pair around it, which is not in the ruler.
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "xy") == BLK_OK);
    brackets_world_run(&self);
    view_world_cursor(&self.world, 3);
    frame = view_world_frame(&self.world);
    TEST_CHECK(shown_at(&frame, 0) == 8);
    TEST_CHECK(blk_view_ruler(view, 100, 2, marks, 4) == 0);
    looks.shows = BLK_BRACKETS_SHOW_NEAR;
    TEST_CHECK(blk_view_brackets_set(view, &looks) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(shown_at(&frame, 0) == 0);
    // Two cursors beside the same pair show it once, and without the focus nothing is.
    const blk_selection two[] = {{.anchor = 4, .cursor = 4}, {.anchor = 7, .cursor = 7}};
    TEST_CHECK(blk_editor_select(self.world.editor, two, 2, NULL) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(shown_at(&frame, 0) == 46);
    blk_editor_focus_set(self.world.editor, 0);
    frame = view_world_frame(&self.world);
    TEST_CHECK(shown_at(&frame, 0) == 0);
    brackets_world_close(&self);
}

// Lines without colours are read as if they were plain. The rows of a frame may give them theirs,
// and find that the pair is in a comment.
/// The ruler may be asked before the frame, and somebody else may have made the text shorter.
static void a_ruler_before_the_frame(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "(a)\n(b)\n(c)");
    blk_bracket_looks looks = looks_usual();
    looks.looks_count = 0;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    view_world_cursor(&self.world, 11);
    (void)view_world_frame(&self.world);
    const blk_edit edits[] = {{.start = 3, .end = 11}, {.start = 0, .end = 3}};
    blk_ruler_mark marks[4];
    for (uint32_t index = 0; index < 2; index += 1) { // Fewer lines, and then fewer letters.
        const blk_command command = {.size = sizeof(command), .edits = &edits[index], .count = 1};
        TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
        TEST_CHECK((blk_view_ruler(self.world.view, 100, 2, marks, 4) > 0) == (index == 0));
    }
    brackets_world_close(&self);
}

static void a_pair_that_a_frame_takes_out(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "x");
    blk_bracket_looks looks = looks_usual();
    looks.looks_count = 0;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.is_late == 0);
    // Nobody gave colours to these lines, so there are no old ones that make the frame late.
    static const char text[] = "/*\n(\n)";
    const blk_edit edit = {
        .start = 0, .end = 1, .text = (const uint8_t *)text, .text_bytes = sizeof(text) - 1U};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    view_world_cursor(&self.world, 3);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[1].decorations_count == 1 && frame.rows[2].decorations_count == 1);
    TEST_CHECK(frame.is_late == 1);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[1].decorations_count == 0 && frame.rows[2].decorations_count == 0);
    TEST_CHECK(frame.is_late == 0);
    brackets_world_close(&self);
}

// The two looks of the letters of the first row at a byte, one digit each, the one below first.
static uint32_t two_looks_at(const blk_frame *frame, uint32_t at) {
    const blk_frame_row *own = &frame->rows[0];
    for (uint32_t index = 0; index < own->pieces_count; index += 1) {
        const blk_row_piece *piece = &frame->pieces[own->pieces + index];
        if (at < piece->range.start || at >= piece->range.end) continue;
        TEST_CHECK(piece->looks_count == 2);
        const uint32_t *looks = &frame->looks[piece->looks];
        TEST_CHECK(looks[0] < 10U && looks[1] < 10U);
        return (looks[0] * 10U) + looks[1];
    }
    return 0;
}

// Only the order changes, and the rows that are on the screen are painted again (#265).
static void another_order(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "f(a);");
    blk_decorations *decorations = NULL;
    const blk_allocator allocator = app_allocator(&self.world.memory);
    TEST_CHECK(blk_decorations_create(&allocator, self.world.document, 8, &decorations) == BLK_OK);
    const blk_decoration_options options = {.size = sizeof(options),
        .start = 0,
        .end = 5,
        .decoration = {.look = 7, .paint = BLK_PAINT_TEXT}};
    blk_mark added;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(self.world.view, decorations) == BLK_OK);
    blk_bracket_looks looks = looks_usual();
    looks.shows = BLK_BRACKETS_SHOW_NEVER;
    looks.look_first = 4;
    looks.order = -1;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(two_looks_at(&frame, 1) == 47);
    const uint64_t stamp = frame.rows[0].stamp;
    looks.order = 1;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(two_looks_at(&frame, 1) == 74);
    TEST_CHECK(frame.rows[0].stamp != stamp);
    const uint64_t stamp_new = frame.rows[0].stamp;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].stamp == stamp_new); // Nothing changed.
    TEST_CHECK(blk_view_decorations_set(self.world.view, NULL) == BLK_OK);
    blk_decorations_destroy(decorations);
    brackets_world_close(&self);
}

// A command over many lines: the frames read the brackets of so many each, and say that they are
// late until all of them are right (#308). The ruler does not wait either.
static void a_frame_does_not_wait_for_all_the_brackets(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    static char text[(6U * 900U) + 1U];
    static const char line[] = "f(a);\n";
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) text[at] = line[at % 6U];
    brackets_world_open(&self, text);
    const blk_bracket_looks looks = looks_usual();
    TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
    blk_view_settings settings = view_world_settings();
    settings.colour_lines = 300;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    const blk_selection all = {.anchor = 0, .cursor = sizeof(text) - 1U};
    TEST_CHECK(blk_editor_select(self.world.editor, &all, 1, NULL) == BLK_OK);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_INDENT, NULL) == BLK_OK);
    blk_guide found[8];
    blk_guides guides = {.size = sizeof(guides),
        .flags = BLK_GUIDES_PAIRS,
        .rows_count = 5,
        .guides = found,
        .guides_max = 8};
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK);
    TEST_CHECK(guides.is_guess == 1);
    uint32_t late = 0;
    blk_frame frame = view_world_frame(&self.world);
    for (; frame.is_late == 1; late += 1) {
        TEST_CHECK(late < 4U);
        TEST_CHECK(look_at(&frame, 0, 5) == LOOK_FIRST);
        frame = view_world_frame(&self.world);
    }
    TEST_CHECK(late >= 2U);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK);
    TEST_CHECK(guides.is_guess == 0);
    // If the ruler waited, the guides after it would be right.
    TEST_CHECK(view_world_run(&self.world, BLK_DO_INDENT, NULL) == BLK_OK);
    blk_ruler_mark marks[8];
    TEST_CHECK(blk_view_ruler(self.world.view, 100, 2, marks, 8) == 0);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK);
    TEST_CHECK(guides.is_guess == 1);
    // Beside a bracket, once a frame is not late, it has the marks of the pair.
    view_world_cursor(&self.world, blk_text_end(blk_document_text(self.world.document)).byte - 3U);
    while (view_world_frame(&self.world).is_late == 1) late += 1;
    TEST_CHECK(late < 8U);
    TEST_CHECK(blk_view_ruler(self.world.view, 100, 2, marks, 8) > 0);
    brackets_world_close(&self);
}

// The brackets of both frames have the same look, letter by letter.
static bool brackets_are_same(const blk_frame *one, const blk_frame *other) {
    if (one->rows_count != other->rows_count) return false;
    for (uint32_t row = 0; row < one->rows_count; row += 1) {
        if (one->rows[row].bytes != other->rows[row].bytes) return false;
        for (uint32_t at = 0; at < one->rows[row].bytes; at += 1) {
            if (look_at(one, row, at) != look_at(other, row, at)) return false;
        }
    }
    return true;
}

#define PIECES_COUNT 12U
#define TEXT_LINES 40U

// A line of code, or what opens or closes something that reaches far below.
static const char *line_any(test_random *random) {
    static const char *const lines[PIECES_COUNT] = {"f(a);\n", "f(a);\n", "[b];\n", "if (a) {\n",
        "}\n", "`\n", "/*\n", "*/\n", "(\n", ")\n", "'a';\n", "\n"};
    return lines[test_random_next(random) % PIECES_COUNT];
}

static void line_change(view_world *world, test_random *random) {
    const blk_text *text = blk_document_text(world->document);
    const uint32_t line = (uint32_t)(test_random_next(random) % blk_text_end(text).line);
    const bool deletes = test_random_next(random) % 2U == 0;
    uint64_t start = 0;
    uint64_t end = 0;
    TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
    const char *added = deletes ? "" : line_any(random);
    const blk_edit edit = {.start = start,
        .end = deletes ? end + 1U : start, // With its line break.
        .text = (const uint8_t *)added,
        .text_bytes = strlen(added)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
}

// What the header says of `is_late`: with all the colours read, the next frame has the brackets of
// an editor that was just opened, also if their pairs are below the screen (#731).
static void the_brackets_are_right_after_the_colours(void) {
    static brackets_world self;
    static brackets_world other;
    static char text[4096];
    test_random random = {.state = 731};
    const blk_bracket_looks looks = looks_usual();
    uint32_t wrong = 0;
    for (uint32_t run = 0; run < 40; run += 1) {
        text[0] = 0;
        for (uint32_t line = 0; line < TEXT_LINES; line += 1) {
            test_text_add(text, sizeof(text), line_any(&random));
        }
        self = (brackets_world){.brackets = NULL};
        brackets_world_open(&self, text);
        TEST_CHECK(blk_view_brackets_set(self.world.view, &looks) == BLK_OK);
        for (uint32_t step = 0; step < 12; step += 1) {
            line_change(&self.world, &random);
            blk_frame before = view_world_frame(&self.world);
            while (before.is_late == 1) before = view_world_frame(&self.world);
            uint64_t size = 0;
            TEST_CHECK(blk_text_read(blk_document_text(self.world.document), 0, (uint8_t *)text,
                           sizeof(text) - 1U, &size) == BLK_OK);
            text[size] = 0;
            other = (brackets_world){.brackets = NULL};
            brackets_world_open(&other, text);
            TEST_CHECK(blk_view_brackets_set(other.world.view, &looks) == BLK_OK);
            const blk_frame right = view_world_frame(&other.world);
            if (!brackets_are_same(&before, &right)) wrong += 1;
            TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
            const blk_frame after = view_world_frame(&self.world);
            TEST_CHECK(after.is_late == 0);
            TEST_CHECK(brackets_are_same(&after, &right));
            brackets_world_close(&other);
        }
        brackets_world_close(&self);
    }
    TEST_CHECK(wrong > 0); // Or the texts are too easy, and this says nothing.
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(how_they_are_painted),
        TEST_CASE(looks_that_are_wrong),
        TEST_CASE(the_pair_that_is_shown),
        TEST_CASE(a_ruler_before_the_frame),
        TEST_CASE(a_pair_that_a_frame_takes_out),
        TEST_CASE(another_order),
        TEST_CASE(a_frame_does_not_wait_for_all_the_brackets),
        TEST_CASE(the_brackets_are_right_after_the_colours),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
