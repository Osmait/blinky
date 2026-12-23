#include "language/fold_commands.h"

#include "base/result.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "language/folds_world.h"
#include "language/heads.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

static const folds_world_options usual = {
    .lines_max = 4096, .limit = 10, .kept_max = 2, .language = HEADS_PLAIN};
// A range of the whole text, with three inside, and one more inside of the second one.
static const char *const text = "a\n b\n  c\n d\n  e\n   f\n g\n  h\ni";

static void test_the_smallest_open_one_folds(void) {
    folds_world world;
    folds_world_open(&world, text, &usual);
    folds_world_settle(&world);
    folds_world_check(&world, "0-7 1-2 3-5 4-5 6-7");
    const uint32_t line = 5;
    const bk_fold_lines lines = {.of = &line, .count = 1};
    TEST_CHECK(bk_folds_fold(&world.folds, &lines));
    folds_world_check(&world, "0-7 1-2 3-5 4-5+ 6-7");
    TEST_CHECK(bk_folds_fold(&world.folds, &lines));
    TEST_CHECK(bk_folds_fold(&world.folds, &lines));
    folds_world_check(&world, "0-7+ 1-2 3-5+ 4-5+ 6-7");
    TEST_CHECK(!bk_folds_fold(&world.folds, &lines));
    TEST_CHECK(bk_folds_seen_line(&world.folds, 5) == 0);
    TEST_CHECK(bk_folds_reveal(&world.folds, &lines));
    folds_world_check(&world, "0-7 1-2 3-5 4-5 6-7");
    folds_world_close(&world);
}

static void test_a_range_by_hand_wins(void) {
    folds_world world;
    folds_world_open(&world, text, &usual);
    folds_world_settle(&world);
    // Across the end of another one, which goes away.
    const bk_fold_selection selections[] = {{.first_line = 2, .last_line = 4}};
    uint32_t line = 0;
    TEST_CHECK(bk_folds_make(&world.folds, selections, 1, &line) == BK_OK);
    TEST_CHECK(line == 2);
    folds_world_check(&world, "0-7 2-4u+ 6-7");
    folds_world_settle(&world);
    const bk_fold_selection cursor = {.first_line = 3, .last_line = 3, .is_empty = true};
    bk_folds_remove_made(&world.folds, &cursor, 1);
    folds_world_check(&world, "0-7 6-7");
    folds_world_settle(&world);
    folds_world_check(&world, "0-7 1-2 3-5 4-5 6-7");
    folds_world_close(&world);
}

static void test_what_has_no_room_is_said(void) {
    folds_world world;
    folds_world_options few = usual;
    few.limit = 2;
    few.kept_max = 1;
    folds_world_open(&world, text, &few);
    folds_world_settle(&world);
    folds_world_check(&world, "0-7 1-2");
    const bk_fold_selection selections[] = {
        {.first_line = 3, .last_line = 4}, {.first_line = 6, .last_line = 7}};
    uint32_t line = 0;
    TEST_CHECK(bk_folds_make(&world.folds, selections, 2, &line) == BK_LIMIT_REACHED);
    folds_world_check(&world, "0-7 1-2 3-4u+");
    bk_fold_saved saved[4];
    TEST_CHECK(bk_folds_save(&world.folds, saved, 4) == 1);
    TEST_CHECK(saved[0].start_line == 3 && saved[0].source == BK_FOLD_MADE);
    TEST_CHECK(bk_folds_save(&world.folds, saved, 0) == 1);
    for (uint32_t at = 0; at < 4; at += 1) {
        saved[at] = (bk_fold_saved){
            .start_line = 2U * at, .end_line = (2U * at) + 1U, .is_collapsed = true};
    }
    TEST_CHECK(bk_folds_restore(&world.folds, saved, 4, false) == BK_LIMIT_REACHED);
    saved[0].start_line = 3;
    TEST_CHECK(bk_folds_restore(&world.folds, saved, 4, false) == BK_INVALID);
    folds_world_close(&world);
}

// Monaco reads past its last range there, and goes to the first line.
static void test_nothing_comes_after_the_last_range(void) {
    folds_world world;
    folds_world_open(&world, "a\n b\n  c\n d\ne", &usual);
    folds_world_settle(&world);
    folds_world_check(&world, "0-3 1-2");
    TEST_CHECK(bk_folds_next_line(&world.folds, 0) == BK_FOLD_NONE);
    TEST_CHECK(bk_folds_next_line(&world.folds, 1) == BK_FOLD_NONE);
    TEST_CHECK(bk_folds_next_line(&world.folds, 2) == BK_FOLD_NONE);
    folds_world_close(&world);
}

static void test_without_folds_nothing_happens(void) {
    folds_world world;
    folds_world_open(&world, text, &usual);
    folds_world_settle(&world);
    const uint32_t line = 1;
    const bk_fold_lines lines = {.of = &line, .count = 1};
    TEST_CHECK(bk_folds_fold(&world.folds, &lines));
    bk_folds_options options = world.folds.options;
    options.is_enabled = false;
    bk_folds_options_set(&world.folds, &options);
    folds_world_check(&world, "");
    TEST_CHECK(!bk_folds_fold(&world.folds, &lines));
    const bk_fold_selection selection = {.first_line = 1, .last_line = 3};
    uint32_t made = 0;
    TEST_CHECK(bk_folds_make(&world.folds, &selection, 1, &made) == BK_NOTHING_TO_DO);
    bk_folds_remove_made(&world.folds, &selection, 1);
    app_edit(world.document, 0, 0, "x\n");
    folds_world_settle(&world);
    folds_world_check(&world, "");
    options.is_enabled = true;
    bk_folds_options_set(&world.folds, &options);
    folds_world_settle(&world);
    // What was folded is forgotten, as in Monaco.
    folds_world_check(&world, "1-8 2-3 4-6 5-6 7-8");
    folds_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_the_smallest_open_one_folds),
        TEST_CASE(test_a_range_by_hand_wins),
        TEST_CASE(test_what_has_no_room_is_said),
        TEST_CASE(test_nothing_comes_after_the_last_range),
        TEST_CASE(test_without_folds_nothing_happens),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
