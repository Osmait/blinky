#include "features/far_boxes.h"

#include "base/result.h"
#include "base/units.h"
#include "features/edit_boxes.h"
#include "features/edit_look.h"
#include "features/edit_piece.h"
#include "features/edit_scene.h"
#include "test.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static void out_of_the_screen(void) {
    const bk_edit_piece piece = scene_piece(6, 7, "x");
    scene_open("a\nb\n  cd\ne\nf\ng\nh\ni\nj\nk\nl", 0, &piece, 1);
    stage.screen.top = 55;
    scene_make(BK_EDIT_LOOK_WORDS);
    TEST_CHECK(stage.boxes.count == 0);
    const bk_far_boxes_question far = {.edit = &stage.question, .line = 5};
    TEST_CHECK(bk_far_boxes_make(&stage.boxes, &stage.measure, &far));
    // From 400, a letter and 40 less, and then a space of 10. The blanks are not seen.
    scene_box_is(0, BK_EDIT_BOX_FAR, 58, 50, 250, 10 + 2 + 10 + 20);
    scene_box_is(1, BK_EDIT_BOX_NEW_LETTERS, 63, 55, 8, 10);
    scene_box_is(2, BK_EDIT_BOX_TEXT, 63, 55, 16, 10);
    TEST_CHECK(memcmp(&stage.lines.text[stage.boxes.boxes[2].text], "xd", 2) == 0);
    TEST_CHECK(stage.boxes.count == 3);
    // A place to go to shows its line, with the letters of the document.
    const bk_far_boxes_question place = {
        .edit = &stage.question, .line = 5, .place = {7}, .is_place = true};
    bk_edit_boxes_clear(&stage.boxes);
    TEST_CHECK(bk_far_boxes_make(&stage.boxes, &stage.measure, &place));
    TEST_CHECK(stage.boxes.count == 2);
    scene_box_is(1, BK_EDIT_BOX_TEXT_OLD, 63, 55, 16, 10);
    TEST_CHECK(stage.boxes.boxes[1].text == 6 && stage.boxes.boxes[1].text_bytes == 2);
    scene_close();
}

// What only goes out is shown as it is, with what goes out.
static void only_deletions(void) {
    const bk_edit_piece pieces[] = {scene_piece(1, 2, ""), scene_piece(3, 4, "")};
    scene_open("abcd\ne\nf\ng\nh\ni\nj\nk", 0, pieces, 2);
    const bk_far_boxes_question far = {.edit = &stage.question, .line = 4};
    TEST_CHECK(bk_far_boxes_make(&stage.boxes, &stage.measure, &far));
    TEST_CHECK(stage.boxes.count == 4);
    TEST_CHECK(stage.boxes.boxes[1].kind == BK_EDIT_BOX_OLD_LETTERS);
    TEST_CHECK(stage.boxes.boxes[1].left == stage.boxes.boxes[0].left + 5U + 8U);
    TEST_CHECK(stage.boxes.boxes[2].left == stage.boxes.boxes[0].left + 5U + 24U);
    TEST_CHECK(stage.boxes.boxes[3].kind == BK_EDIT_BOX_TEXT_OLD);
    TEST_CHECK(stage.boxes.boxes[3].text == 0 && stage.boxes.boxes[3].text_bytes == 4);
    scene_close();
}

// A long line starts where what changes is seen, with whole letters, and ends inside.
static void a_long_line(void) {
    char text[205];
    memset(text, 'a', 200);
    memcpy(&text[200], "\nb\n", 4);
    const bk_edit_piece piece = scene_piece(120, 121, "X");
    scene_open(text, 0, &piece, 1);
    const bk_far_boxes_question far = {.edit = &stage.question, .line = 2};
    TEST_CHECK(bk_far_boxes_make(&stage.boxes, &stage.measure, &far));
    TEST_CHECK(stage.boxes.count == 3);
    const bk_edit_box *window = &stage.boxes.boxes[0];
    const bk_edit_box *letters = &stage.boxes.boxes[2];
    TEST_CHECK(letters->text > 0 && letters->text <= 115);
    TEST_CHECK(letters->text + letters->text_bytes > 121);
    TEST_CHECK(letters->left >= window->left + 5U);
    TEST_CHECK(letters->left + letters->width <= window->left + window->width - 5U);
    scene_close();
}

static void a_fold_is_nothing(void) {
    const bk_edit_piece piece = scene_piece(0, 1, "x");
    scene_open("a\nb\nc\nd\ne\nf", 0, &piece, 1);
    TEST_CHECK(bk_projection_hide(&stage.projection, (bk_line){0}, 2, 1) == BK_OK);
    const bk_far_boxes_question far = {.edit = &stage.question, .line = 2};
    TEST_CHECK(bk_far_boxes_make(&stage.boxes, &stage.measure, &far));
    TEST_CHECK(stage.boxes.boxes[0].kind == BK_EDIT_BOX_FAR);
    scene_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(out_of_the_screen),
        TEST_CASE(only_deletions),
        TEST_CASE(a_long_line),
        TEST_CASE(a_fold_is_nothing),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
