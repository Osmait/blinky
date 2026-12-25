#include "features/edit_measure.h"

#include "base/result.h"
#include "base/units.h"
#include "edit/rows.h"
#include "features/edit_piece.h"
#include "features/edit_scene.h"
#include "rules/names.h"
#include "test.h"
#include "view/projection.h"

#include <stdint.h>

static void world_open(uint32_t columns) {
    const bk_edit_piece piece = scene_piece(0, 1, "x");
    scene_open("aaa bbb\n\tc\nd", columns, &piece, 1);
}

static void where_letters_are(void) {
    world_open(4);
    // The second row of the first line.
    const bk_edit_spot spot = bk_edit_measure_spot(&stage.measure, (bk_byte){5}, BK_AFFINITY_NONE);
    TEST_CHECK(spot.row == 1 && spot.top == 15 && spot.left == 8 && spot.height == 10);
    const bk_edit_rows rows = bk_edit_measure_line(&stage.measure, 0);
    TEST_CHECK(rows.first == 0 && rows.top == 5 && rows.bottom == 25 && rows.height == 10);
    const bk_edit_stretch first = bk_edit_measure_stretch(
        &stage.measure, 0, (bk_byte){2}, (bk_byte){6});
    TEST_CHECK(first.top == 5 && first.left == 16 && first.right == 32);
    const bk_edit_stretch second = bk_edit_measure_stretch(
        &stage.measure, 1, (bk_byte){2}, (bk_byte){6});
    TEST_CHECK(second.top == 15 && second.left == 0 && second.right == 16);
    scene_close();
}

static void how_wide_they_are(void) {
    world_open(0);
    TEST_CHECK(bk_edit_measure_widest(&stage.measure, 0, 3) == 56);
    TEST_CHECK(bk_edit_measure_widest(&stage.measure, 1, 3) == 40);
    TEST_CHECK(bk_edit_measure_widest(&stage.measure, 1, 1) == 0);
    // A folded line has no width.
    TEST_CHECK(bk_projection_hide(&stage.projection, (bk_line){0}, 1, 1) == BK_OK);
    TEST_CHECK(bk_edit_measure_widest(&stage.measure, 0, 3) == 40);
    static const uint8_t text[] = "a\tb";
    const bk_name all = {.text = text, .size = 3};
    TEST_CHECK(bk_edit_measure_text(&stage.measure, all, 0) == 40);
    // The tab is less wide after more letters.
    TEST_CHECK(bk_edit_measure_text(&stage.measure, all, 16) == 24);
    TEST_CHECK(!stage.measure.is_rough);
    scene_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(where_letters_are),
        TEST_CASE(how_wide_they_are),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
