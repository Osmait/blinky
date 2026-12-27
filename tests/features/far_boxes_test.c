#include "features/far_boxes.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "features/edit_boxes.h"
#include "features/edit_look.h"
#include "features/edit_piece.h"
#include "features/edit_scene.h"
#include "test.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/widths.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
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

// Letters of 2, 3 and 4 bytes at each side of the room for a row, which has 256 bytes here (#510).
static void a_long_line_of_wide_letters(void) {
    static const char *const letters[] = {"\xC3\xA9", "\xE0\xA4\x85", "\xF0\x90\x90\x80"};
    static char text[512];
    for (uint32_t index = 0; index < 12; index += 1) {
        const uint32_t size = (index / 4U) + 2U;
        const uint32_t before = index % 4U;
        memset(text, 'x', before);
        uint32_t bytes = before;
        for (; bytes < 400; bytes += size) memcpy(&text[bytes], letters[size - 2U], size);
        memcpy(&text[bytes], "\nb\n", 4);
        const uint32_t cut = before + ((256U - before) / size * size);
        const bk_edit_piece piece = scene_piece(cut - (4U * size), cut, "");
        scene_open(text, 0, &piece, 1);
        for (uint32_t is_place = 0; is_place < 2; is_place += 1) {
            const bk_far_boxes_question far = {
                .edit = &stage.question, .line = 2, .place = {cut}, .is_place = is_place == 1};
            bk_edit_boxes_clear(&stage.boxes);
            TEST_CHECK(bk_far_boxes_make(&stage.boxes, &stage.measure, &far));
            const bk_edit_box *last = &stage.boxes.boxes[stage.boxes.count - 1U];
            TEST_CHECK(last->kind == BK_EDIT_BOX_TEXT_OLD);
            TEST_CHECK((last->text - before) % size == 0);
            TEST_CHECK(last->text + last->text_bytes == cut);
        }
        scene_close();
    }
}

// The app says how wide each letter is, and the ones of this test have 14 pixels: less than `wide`,
// which is what a part of one has while nobody measured it.
static void widths_give(void) {
    const bk_letter_width *letter = bk_widths_missing(stage.projection.rules.letter_widths, NULL);
    while (letter != NULL) {
        bk_letter_width given = *letter;
        given.width = given.bytes == 1 ? 8 : 14;
        TEST_CHECK(bk_projection_widths_set(&stage.projection, &given, 1) == BK_OK);
        letter = bk_widths_missing(stage.projection.rules.letter_widths, NULL);
    }
    stage.measure.is_rough = false;
}

// An edit may start inside of a letter of several code points, whose first part alone is wider than
// all of it. The window has the whole letter, and nobody asks how wide a part of it is (#666).
static void a_part_of_a_letter(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[16384];
    static const char *const letters[] = {"\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", // A skin tone.
        "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"};                                  // A flag.
    for (uint32_t index = 0; index < 4; index += 1) {
        char text[32];
        (void)snprintf(text, sizeof(text), "ab %sc\nd\ne\nf\ng\nh", letters[index / 2U]);
        // Only the end of the letter goes out, or it is another one.
        const bool is_old = index % 2U == 0;
        const bk_edit_piece piece = scene_piece(7, 11, is_old ? "" : "x");
        scene_open(text, 0, &piece, 1);
        bk_arena arena = bk_arena_open(memory, sizeof(memory));
        bk_widths widths = bk_widths_create(&arena, 16);
        bk_line_rules rules = stage.projection.rules;
        rules.letter_widths = &widths;
        bk_projection_rules_set(&stage.projection, &rules);
        // It is on the screen in another line, so the app gave its width already.
        TEST_CHECK(bk_widths_add(&widths, BK_FONT_NORMAL, (const uint8_t *)letters[index / 2U], 8));
        widths_give();
        const bk_far_boxes_question far = {.edit = &stage.question, .line = 5};
        uint32_t turns = 0;
        do {
            widths_give();
            bk_edit_boxes_clear(&stage.boxes);
            TEST_CHECK(bk_far_boxes_make(&stage.boxes, &stage.measure, &far));
            turns += 1U;
        } while (stage.measure.is_rough && turns < 4);
        TEST_CHECK(!stage.measure.is_rough);
        // Nobody was asked for a part of the letter, if the text has all of it.
        for (uint32_t at = 0; is_old && at < widths.letters_count; at += 1) {
            TEST_CHECK(widths.letters[at].bytes == 1 || widths.letters[at].bytes == 8);
        }
        const uint32_t left = stage.boxes.boxes[0].left + 5U;
        const uint32_t top = (uint32_t)stage.boxes.boxes[0].top + 5U;
        if (is_old) {
            // What goes out is painted over all of its letter.
            scene_box_is(1, BK_EDIT_BOX_OLD_LETTERS, left + 24U, top, 14, 10);
            scene_box_is(2, BK_EDIT_BOX_TEXT_OLD, left, top, 24 + 14 + 8, 10);
        } else {
            scene_box_is(2, BK_EDIT_BOX_TEXT, left, top, 24 + 14 + 8 + 8, 10);
        }
        scene_close();
    }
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
        TEST_CASE(a_long_line_of_wide_letters),
        TEST_CASE(a_part_of_a_letter),
        TEST_CASE(a_fold_is_nothing),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
