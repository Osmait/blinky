// A view of the bridge: its frames, the widths that the app gives, and rows that are not there.
#include "bridge/bridge.h"
#include "help.h"
#include "test.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct measuring {
    uint32_t asked;
    bool is_broken;
    blk_bridge_document *document;
    blk_result entered; // From inside of the function that measures.
} measuring;

// 8 pixels for a letter of ASCII, and 16 for the others.
static bool measure(void *context, blk_letter_width *letters, uint32_t count) {
    measuring *self = context;
    self->entered = blk_bridge_enter(self->document);
    if (self->is_broken) return false;
    self->asked += count;
    for (uint32_t index = 0; index < count; index += 1) {
        letters[index].width = (letters[index].text_bytes == 1U ? 8U : 16U) * BLK_BRIDGE_UNITS;
    }
    return true;
}

static void a_frame_has_colours(void) {
    blk_bridge_document *document = document_of("int a;\n", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    TEST_CHECK(frame->rows_count == 2U && frame->cursors_count == 1U);
    const blk_row_piece *piece = &frame->pieces[frame->rows[0].pieces];
    const blk_piece name = blk_bridge_document_colour(document, piece->token);
    TEST_CHECK(name.text_bytes > 7U && memcmp(name.text, "keyword", 7) == 0);
    TEST_CHECK(blk_bridge_document_colour(document, BLK_PIECE_NO_TYPE).text_bytes == 0);
    blk_bridge_view *second = NULL;
    const blk_view_settings look = blk_bridge_look(1, 0);
    const blk_bridge_view_options options = {.settings = &look};
    TEST_CHECK(blk_bridge_view_open(editor, &options, &second) == BLK_BUSY);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void the_app_measures(void) {
    blk_bridge_document *document = document_of("a\xE4\xBD\xA0 b\n", "c", BLK_BRIDGE_COUNTS_UNITS);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    measuring asked = {.document = document};
    blk_view_settings look = blk_bridge_look(20, 8.0);
    look.width = 400;
    look.height = 100;
    const blk_bridge_view_options options = {
        .settings = &look, .measure = measure, .context = &asked};
    blk_bridge_view *view = NULL;
    TEST_CHECK(blk_bridge_view_open(editor, &options, &view) == BLK_OK);
    asked.is_broken = true;
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_NEEDS_WIDTHS);
    asked.is_broken = false;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    TEST_CHECK(asked.asked >= 3U && asked.entered == BLK_BUSY);
    TEST_CHECK(frame->rows[0].width == UINT64_C(40) * BLK_BRIDGE_UNITS);
    blk_view_hit hit;
    TEST_CHECK(blk_bridge_view_hit(view, 25, 5, &hit) == BLK_OK && hit.place == 2U);
    blk_view_box box;
    TEST_CHECK(
        blk_bridge_view_box(view, 2, &box) == BLK_OK && box.left == 24U && box.height == 20U);
    TEST_CHECK(blk_bridge_view_box(view, 9, &box) == BLK_INVALID);
    const uint32_t before = asked.asked;
    blk_bridge_view_font_changed(view);
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK && asked.asked > before);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static void a_row_that_is_gone_says_so(void) {
    blk_bridge_document *document = document_of("one\n\xC3\xB1w", "c", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    const uint64_t first = blk_bridge_row_stamp(view, &frame->rows[0]);
    const uint64_t second = blk_bridge_row_stamp(view, &frame->rows[1]);
    blk_bridge_editor *other = editor_of(document);
    blk_bridge_view *beside = view_of(other);
    uint64_t left = 0;
    TEST_CHECK(blk_bridge_row_left(view, second, 2, &left) == BLK_OK && left == 1U);
    TEST_CHECK(blk_bridge_row_left(view, second, 3, &left) == BLK_OK && left == 2U);
    TEST_CHECK(run(editor, BLK_DO_TYPE, "x") == BLK_OK);
    TEST_CHECK(blk_bridge_row_left(view, first, 0, &left) == BLK_BRIDGE_STALE);
    TEST_CHECK(blk_bridge_row_left(view, second, 2, &left) == BLK_OK && left == 1U);
    // It has the same text, and it is another row.
    TEST_CHECK(blk_bridge_row_left(beside, second, 2, &left) == BLK_BRIDGE_STALE);
    blk_bridge_view_close(beside);
    TEST_CHECK(blk_bridge_editor_close(other) == BLK_OK);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

// What is only painted in another way, as a bracket that gets its colour, is still the row that the
// app has. If it wraps in another place, it is not.
static void a_row_stays_with_its_letters(void) {
    blk_bridge_document *document = document_of(
        "f(a) and more\n", "python", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    const blk_frame *frame = NULL;
    uint64_t left = 0;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    const uint64_t stamp = blk_bridge_row_stamp(view, &frame->rows[0]);
    while (!blk_bridge_editor_rest(editor)) continue;
    TEST_CHECK(blk_bridge_row_left(view, stamp, 2, &left) == BLK_OK && left == 2U);
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    const uint64_t painted = blk_bridge_row_stamp(view, &frame->rows[0]);
    TEST_CHECK(painted != stamp);
    TEST_CHECK(blk_bridge_row_left(view, stamp, 2, &left) == BLK_BRIDGE_STALE);
    blk_view_settings look = blk_bridge_look(1, 0);
    look.width = 8;
    look.height = 9;
    blk_bridge_look_wrap(&look, 0);
    TEST_CHECK(blk_bridge_view_settings_set(view, &look) == BLK_OK);
    TEST_CHECK(blk_bridge_row_left(view, painted, 2, &left) == BLK_BRIDGE_STALE);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void it_scrolls_and_reveals(void) {
    static char text[401];
    for (uint32_t at = 0; at < 400U; at += 1) text[at] = at % 2U == 0 ? 'a' : '\n';
    blk_bridge_document *document = document_of(text, "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    TEST_CHECK(blk_bridge_view_scroll(view, 50, 0) == BLK_OK);
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK && frame->rows[0].line == 50U);
    TEST_CHECK(blk_bridge_view_reveal(view, 300, 300, BLK_REVEAL_TOP) == BLK_OK);
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK && frame->rows[0].line == 150U);
    blk_view_info info;
    TEST_CHECK(blk_bridge_view_info(view, &info) == BLK_OK && info.rows_count == 201U);
    blk_view_settings look = blk_bridge_look(1, 0);
    look.width = 20;
    look.height = 4;
    TEST_CHECK(blk_bridge_view_settings_set(view, &look) == BLK_OK);
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK && frame->rows_count < 6U);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static void a_new_editor_shows_its_pair(void) {
    blk_bridge_document *document = document_of("f(a)\n", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    TEST_CHECK(run(editor, BLK_DO_RIGHT, "") == BLK_OK);
    while (!blk_bridge_editor_rest(editor)) continue;
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    TEST_CHECK(frame->rows[0].decorations_count == 2U);
    const blk_row_decoration *pair = &frame->decorations[frame->rows[0].decorations];
    TEST_CHECK(
        pair[0].decoration.look == BLK_BRIDGE_LOOK_BRACKET_MATCH && pair[0].range.start == 1U);
    TEST_CHECK(
        pair[1].decoration.look == BLK_BRIDGE_LOOK_BRACKET_MATCH && pair[1].range.start == 3U);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

// The rows of a text of `columns` letters in a terminal of 10 columns.
static uint32_t rows_of(uint32_t columns, uint32_t wrap_column) {
    static const char letters[] = "abcdefghijklmnopqrst";
    TEST_CHECK(columns < sizeof(letters));
    blk_bridge_document *document = document_of(
        &letters[sizeof(letters) - 1U - columns], "plaintext", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_view_settings look = blk_bridge_look(1, 0);
    look.width = 10;
    look.height = 10;
    blk_bridge_look_wrap(&look, wrap_column);
    const blk_bridge_view_options options = {.settings = &look};
    blk_bridge_view *view = NULL;
    TEST_CHECK(blk_bridge_view_open(editor, &options, &view) == BLK_OK);
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    const uint32_t rows = frame->rows_count;
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    return rows;
}

static void a_terminal_wraps_at_its_width(void) {
    TEST_CHECK(rows_of(9, 0) == 1U);
    TEST_CHECK(rows_of(10, 0) == 2U); // The last column is for the cursor.
    TEST_CHECK(rows_of(5, 5) == 1U);
    TEST_CHECK(rows_of(6, 5) == 2U);
    TEST_CHECK(rows_of(10, 80) == 2U);
}

// Each place of a row is where the box of the same place is, whatever side its letters go to.
static void letters_from_right_to_left(void) {
    static const char text[] = "ab \xD7\x90\xD7\x91\xD7\x92 12 \xD7\x93 cd";
    blk_bridge_document *document = document_of(text, "plaintext", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    const uint64_t stamp = blk_bridge_row_stamp(view, &frame->rows[0]);
    uint32_t moved = 0;
    for (uint32_t byte = 0; byte < sizeof(text); byte += 1) {
        blk_view_box box;
        if (byte < sizeof(text) - 1U && ((uint8_t)text[byte] & 0xC0U) == 0x80U) continue;
        TEST_CHECK(blk_bridge_view_box(view, byte, &box) == BLK_OK);
        uint64_t left = 0;
        TEST_CHECK(blk_bridge_row_left(view, stamp, byte, &left) == BLK_OK);
        TEST_CHECK(left == box.left);
        if ((box.flags & BLK_BOX_IS_FROM_RIGHT) != 0) moved += 1U;
    }
    TEST_CHECK(moved > 3U);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

// 200 letters that are not the same one, which are asked in several calls.
static void many_letters(char *text) {
    for (uint32_t index = 0; index < 200U; index += 1) {
        const uint32_t point = 0x4E00U + index;
        const size_t at = (size_t)index * 3U;
        text[at] = (char)(0xE0U | point >> 12U);
        text[at + 1U] = (char)(0x80U | (point >> 6U & 0x3FU));
        text[at + 2U] = (char)(0x80U | (point & 0x3FU));
    }
    text[600] = '\0';
}

typedef struct leaving {
    blk_bridge_view *view;
    uint32_t asked; // Times.
    uint32_t forgotten;
    bool fails; // It has lost what it needs to measure, as it was left.
} leaving;

// A collector may run in the middle of anything, also here, and take the view that asks.
static bool measure_and_leave(void *context, blk_letter_width *letters, uint32_t count) {
    leaving *self = context;
    self->asked += 1U;
    for (uint32_t index = 0; index < count; index += 1) letters[index].width = BLK_BRIDGE_UNITS;
    if (self->asked == 1U) blk_bridge_view_leave(self->view);
    // It goes on, so what it has cannot go yet.
    TEST_CHECK(self->forgotten == 0);
    return !self->fails;
}

static void forgotten(void *context) {
    ((leaving *)context)->forgotten += 1U;
}

static void view_left_in_the_middle(bool fails, bool is_edit) {
    static char text[601];
    many_letters(text);
    blk_bridge_document *document = document_of(text, "plaintext", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    leaving self = {.asked = 0, .fails = fails};
    blk_view_settings look = blk_bridge_look(20, 8.0);
    look.width = 4000;
    look.height = 100;
    // To go to the row below it has to know where each one ends.
    if (is_edit) blk_bridge_look_wrap(&look, 0);
    const blk_bridge_view_options options = {
        .settings = &look, .measure = measure_and_leave, .context = &self, .forget = forgotten};
    TEST_CHECK(blk_bridge_view_open(editor, &options, &self.view) == BLK_OK);
    // What was asked ends as if nothing had happened, and there is nobody else to ask.
    const blk_frame *frame = NULL;
    const blk_editor_command down = {.size = sizeof(down), .kind = BLK_DO_DOWN};
    TEST_CHECK((is_edit ? blk_bridge_editor_run(editor, &down)
                        : blk_bridge_view_frame(self.view, &frame)) == BLK_OK);
    TEST_CHECK(self.asked == 1U && self.forgotten == 0);
    blk_bridge_exit(document);
    enter(document);
    TEST_CHECK(self.forgotten == 1U);
    TEST_CHECK(blk_bridge_editor_view(editor) == NULL);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void nobody_measures_for_a_view_that_was_left(void) {
    view_left_in_the_middle(false, false);
    view_left_in_the_middle(true, false);
    view_left_in_the_middle(false, true);
    view_left_in_the_middle(true, true);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(letters_from_right_to_left),
        TEST_CASE(nobody_measures_for_a_view_that_was_left), TEST_CASE(a_frame_has_colours),
        TEST_CASE(the_app_measures), TEST_CASE(a_row_that_is_gone_says_so),
        TEST_CASE(a_row_stays_with_its_letters), TEST_CASE(it_scrolls_and_reveals),
        TEST_CASE(a_new_editor_shows_its_pair), TEST_CASE(a_terminal_wraps_at_its_width)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
