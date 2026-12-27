// Each way with its numbers. The letters have 8 pixels, the rows have 10, and the first row is
// at 5.
#include "features/edit_boxes.h"

#include "base/result.h"
#include "base/units.h"
#include "features/edit_boxes_model.h"
#include "features/edit_look.h"
#include "features/edit_piece.h"
#include "features/edit_scene.h"
#include "rules/grammar.h"
#include "test.h"
#include "view/projection.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ROUNDS 4000U

static void letters_are(uint32_t index, const char *expected) {
    TEST_CHECK(index < stage.boxes.count);
    const bk_edit_box *box = &stage.boxes.boxes[index];
    TEST_CHECK(box->kind == BK_EDIT_BOX_TEXT);
    TEST_CHECK(box->text_bytes == strlen(expected));
    TEST_CHECK(memcmp(&stage.lines.text[box->text], expected, box->text_bytes) == 0);
}

static void an_insertion(void) {
    const bk_edit_piece piece = scene_piece(5, 5, "cd");
    scene_open("a\nlet b;\n", 0, &piece, 1);
    scene_make(BK_EDIT_LOOK_INSERTION);
    TEST_CHECK(stage.boxes.count == 2);
    scene_box_is(0, BK_EDIT_BOX_NEW_LETTERS, 24, 15, 16, 10);
    scene_box_is(1, BK_EDIT_BOX_TEXT, 24, 15, 16, 10);
    letters_are(1, "cd");
    TEST_CHECK(stage.boxes.room.place.at == 5 && stage.boxes.room.width == 16);
    TEST_CHECK(stage.boxes.room.line == BK_INDEX_NONE);
    scene_close();
}

static void more_rows(void) {
    const bk_edit_piece after = scene_piece(1, 1, "\n  x\n");
    scene_open("a\nb", 0, &after, 1);
    scene_make(BK_EDIT_LOOK_ROWS);
    // The empty line at the end is not in the frame, but it has room.
    scene_box_is(0, BK_EDIT_BOX_NEW, 16, 15, 8, 10);
    TEST_CHECK(stage.boxes.room.line == 0 && stage.boxes.room.height == 20);
    TEST_CHECK(stage.boxes.count == 3);
    letters_are(2, "  x");
    scene_close();
    // In the middle of a line, what is after it goes down.
    const bk_edit_piece middle = scene_piece(1, 1, "1\n2");
    scene_open("abc", 0, &middle, 1);
    scene_make(BK_EDIT_LOOK_ROWS);
    scene_box_is(0, BK_EDIT_BOX_NEW, 0, 15, 24, 10);
    scene_box_is(1, BK_EDIT_BOX_COVER, 8, 5, 16, 10);
    scene_box_is(2, BK_EDIT_BOX_NEW_LETTERS, 8, 5, 8, 10);
    scene_box_is(3, BK_EDIT_BOX_TEXT, 8, 5, 8, 10);
    letters_are(3, "1");
    scene_box_is(4, BK_EDIT_BOX_NEW_LETTERS, 0, 15, 8, 10);
    letters_are(5, "2bc");
    TEST_CHECK(stage.boxes.count == 6);
    TEST_CHECK(stage.boxes.room.line == 0 && stage.boxes.room.height == 10);
    scene_close();
}

static void a_deletion(void) {
    const bk_edit_piece piece = scene_piece(4, 6, "");
    scene_open("  let abc;", 0, &piece, 1);
    scene_make(BK_EDIT_LOOK_DELETION);
    TEST_CHECK(stage.boxes.count == 2);
    scene_box_is(0, BK_EDIT_BOX_OLD, 16, 5, 64, 10);
    scene_box_is(1, BK_EDIT_BOX_OLD_LETTERS, 32, 5, 16, 10);
    scene_close();
}

static void a_word(void) {
    const bk_edit_piece piece = scene_piece(5, 6, "XYZ");
    scene_open("let total;", 0, &piece, 1);
    scene_make(BK_EDIT_LOOK_WORDS);
    TEST_CHECK(stage.boxes.count == 4);
    scene_box_is(0, BK_EDIT_BOX_OLD, 32, 5, 40, 10);
    scene_box_is(1, BK_EDIT_BOX_ARROW, 32, 19, 24, 10);
    scene_box_is(2, BK_EDIT_BOX_NEW, 56, 19, 56, 10);
    scene_box_is(3, BK_EDIT_BOX_TEXT, 56, 19, 56, 10);
    letters_are(3, "tXYZtal");
    scene_close();
}

// Only one line changes, and the word grows to the line before or the next one: it is painted in
// its own.
static void a_word_over_a_break(void) {
    const bk_edit_piece next = scene_piece(4, 8, "bar1\n");
    scene_open("one foo\nyz\nb", 0, &next, 1);
    TEST_CHECK(bk_edit_look_of(&stage.edit) == BK_EDIT_LOOK_WORDS);
    scene_make(BK_EDIT_LOOK_WORDS);
    TEST_CHECK(stage.boxes.count == 4);
    scene_box_is(0, BK_EDIT_BOX_OLD, 32, 5, 24, 10);
    scene_box_is(3, BK_EDIT_BOX_TEXT, 56, 19, 32, 10);
    letters_are(3, "bar1");
    scene_close();
    // The way stays while the edit is typed, also with more pieces.
    const bk_edit_piece pieces[] = {scene_piece(3, 5, "\nx"), scene_piece(6, 8, "z\n")};
    scene_open("abc\nd e\nf", 0, pieces, 2);
    TEST_CHECK(bk_edit_look_holds(BK_EDIT_LOOK_WORDS, &stage.edit));
    stage.question.look = BK_EDIT_LOOK_WORDS;
    bk_edit_boxes_clear(&stage.boxes);
    bk_edit_boxes_make(&stage.boxes, &stage.measure, &stage.question);
    TEST_CHECK(stage.boxes.count == 8);
    scene_box_is(0, BK_EDIT_BOX_OLD, 0, 15, 8, 10);
    letters_are(3, "x");
    scene_box_is(4, BK_EDIT_BOX_OLD, 16, 15, 8, 10);
    letters_are(7, "z");
    scene_close();
}

static void the_lines(void) {
    // Two changes in one line, and a letter of East Asia that is as wide as two.
    const bk_edit_piece pieces[] = {scene_piece(4, 5, "\xE6\xBC\xA2"), scene_piece(8, 9, "yy")};
    scene_open("  a b c d;", 0, pieces, 2);
    scene_make(BK_EDIT_LOOK_LINES);
    scene_box_is(0, BK_EDIT_BOX_OLD, 16, 5, 80, 10);
    scene_box_is(1, BK_EDIT_BOX_NEW, 16, 15, 80, 10);
    scene_box_is(2, BK_EDIT_BOX_NEW_LETTERS, 32, 15, 16, 10);
    scene_box_is(3, BK_EDIT_BOX_NEW_LETTERS, 72, 15, 16, 10);
    letters_are(4, "a \xE6\xBC\xA2 c yy;");
    scene_box_is(5, BK_EDIT_BOX_OLD_LETTERS, 32, 5, 8, 10);
    scene_box_is(6, BK_EDIT_BOX_OLD_LETTERS, 64, 5, 8, 10);
    TEST_CHECK(stage.boxes.count == 7);
    TEST_CHECK(stage.boxes.room.line == 0 && stage.boxes.room.height == 10);
    // Without moving the rows it goes over them.
    stage.edit.shift = BK_EDIT_SHIFT_NEVER;
    scene_make(BK_EDIT_LOOK_LINES);
    TEST_CHECK(stage.boxes.room.line == BK_INDEX_NONE && stage.boxes.room.height == 0);
    scene_close();
}

static void in_a_row_that_wraps(void) {
    const bk_edit_piece piece = scene_piece(2, 7, "\tz");
    scene_open("aaa bbb ccc", 4, &piece, 1);
    scene_make(BK_EDIT_LOOK_LINES);
    // Three rows, and what goes out is in two of them. A tab is not a letter to paint.
    scene_box_is(0, BK_EDIT_BOX_OLD, 0, 5, 72, 30);
    scene_box_is(1, BK_EDIT_BOX_NEW, 0, 35, 72, 10);
    scene_box_is(2, BK_EDIT_BOX_NEW_LETTERS, 16, 35, 24, 10);
    letters_are(3, "aa");
    scene_box_is(4, BK_EDIT_BOX_TEXT, 32, 35, 40, 10);
    letters_are(4, "z ccc");
    scene_box_is(5, BK_EDIT_BOX_OLD_LETTERS, 16, 5, 16, 10);
    scene_box_is(6, BK_EDIT_BOX_OLD_LETTERS, 0, 15, 24, 10);
    TEST_CHECK(stage.boxes.count == 7);
    scene_close();
}

static void beside(void) {
    const bk_edit_piece piece = scene_piece(4, 11, "xx\n    yyyy\n    z");
    scene_open("    aa\nbbbbbb", 0, &piece, 1);
    TEST_CHECK(bk_edit_boxes_fit(&stage.measure, &stage.question));
    stage.edit.goes_beside = true;
    scene_make(BK_EDIT_LOOK_BESIDE);
    // 48 and 20 more. The indentation that all the new lines have is not painted.
    scene_box_is(0, BK_EDIT_BOX_OLD, 0, 5, 68, 20);
    scene_box_is(1, BK_EDIT_BOX_NEW, 68, 5, 44, 30);
    scene_box_is(3, BK_EDIT_BOX_TEXT, 68, 5, 16, 10);
    letters_are(3, "xx");
    scene_box_is(5, BK_EDIT_BOX_TEXT, 68, 15, 32, 10);
    letters_are(5, "yyyy");
    TEST_CHECK(stage.boxes.room.height == 0);
    // 48, 64, and the spaces and borders of Monaco.
    stage.screen.width = 48 + 64 + 20 + 12 + 2;
    TEST_CHECK(!bk_edit_boxes_fit(&stage.measure, &stage.question));
    scene_close();
}

// More hidden lines than the ones that are measured, and then one with less indentation (#511).
static void after_a_long_fold(void) {
    static const char *const lines[] = {"}", "", "abcdefghijklmno", "  }"};
    static char text[4096];
    for (uint32_t index = 0; index < 8; index += 1) {
        const char *seen = lines[index % 4U];
        const uint32_t size = (uint32_t)strlen(seen);
        const uint32_t bytes = 3000;
        for (size_t line = 0; line < 300; line += 1) {
            TEST_CHECK(snprintf(&text[line * 10U], 11, "        a\n") == 10);
        }
        TEST_CHECK(snprintf(&text[bytes], 64, "%s\n        bc", seen) > 10);
        const char *written = index < 4 ? "" : "y";
        const bk_edit_piece pieces[] = {scene_piece(8, 9, written),
            scene_piece(bytes + size + 9U, bytes + size + 10U, written)};
        scene_open(text, 0, pieces, 2);
        TEST_CHECK(bk_projection_hide(&stage.projection, (bk_line){0}, 300, 1) == BK_OK);
        scene_make(index < 4 ? BK_EDIT_LOOK_DELETION : BK_EDIT_LOOK_LINES);
        const uint32_t left = index % 4U == 3U ? 16 : 0;
        const uint32_t right = size > 10U ? size * 8U : 80;
        scene_box_is(0, BK_EDIT_BOX_OLD, left, 5, right - left, 20);
        scene_close();
    }
}

static void only_a_mark(void) {
    const bk_edit_piece piece = scene_piece(2, 3, "x");
    scene_open("abc\nd", 0, &piece, 1);
    bk_edit_boxes_spot(&stage.boxes, &stage.measure, (bk_byte){2}, BK_EDIT_BOX_MARK, false);
    scene_box_is(0, BK_EDIT_BOX_MARK, 13, 14, 6, 4);
    bk_edit_boxes_spot(&stage.boxes, &stage.measure, (bk_byte){1}, BK_EDIT_BOX_PLACE, false);
    scene_box_is(1, BK_EDIT_BOX_PLACE, 8, 5, 0, 10);
    bk_edit_boxes_spot(&stage.boxes, &stage.measure, (bk_byte){1}, BK_EDIT_BOX_PLACE, true);
    scene_box_is(2, BK_EDIT_BOX_PLACE, 24, 5, 0, 10);
    scene_close();
}

static void what_does_not_fit(void) {
    const bk_edit_piece piece = scene_piece(5, 6, "XYZ");
    scene_open("let total;", 0, &piece, 1);
    stage.boxes.max = 3;
    scene_make(BK_EDIT_LOOK_WORDS);
    TEST_CHECK(stage.boxes.count == 3 && stage.boxes.left_out == 1);
    scene_close();
}

static void by_chance(void) {
    test_random random = {.state = 1912};
    uint8_t data[220];
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        const uint32_t size = test_random_next(&random) % (uint32_t)sizeof(data);
        for (uint32_t at = 0; at < size; at += 1) data[at] = (uint8_t)test_random_next(&random);
        edit_boxes_model_play(data, size);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_insertion),
        TEST_CASE(more_rows),
        TEST_CASE(a_deletion),
        TEST_CASE(a_word),
        TEST_CASE(a_word_over_a_break),
        TEST_CASE(the_lines),
        TEST_CASE(in_a_row_that_wraps),
        TEST_CASE(beside),
        TEST_CASE(after_a_long_fold),
        TEST_CASE(only_a_mark),
        TEST_CASE(what_does_not_fit),
        TEST_CASE(by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
