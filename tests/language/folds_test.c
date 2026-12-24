#include "language/folds.h"

#include "base/result.h"
#include "language/fold_commands.h"
#include "language/fold_given.h"
#include "language/fold_ranges.h"
#include "language/folds_model.h"
#include "language/folds_world.h"
#include "language/heads.h"
#include "language/indents.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACTIONS 1024U
#define SEEDS 1000U

static uint8_t actions[ACTIONS];

static void test_any_edits_and_commands_give_what_monaco_writes(void) {
    test_random random = {.state = 5};
    uint64_t seen = 0;
    for (uint32_t seed = 0; seed < SEEDS; seed += 1) {
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        folds_model_run(actions, ACTIONS);
        seen += folds_model_seen();
    }
    TEST_CHECK(seen / SEEDS > 100U);
}

static const folds_world_options usual = {
    .lines_max = 4096, .limit = 100, .kept_max = 20, .language = HEADS_PLAIN};

static void test_the_new_ranges_keep_what_was_folded(void) {
    folds_world world;
    folds_world_open(&world, "a\n  b\n  c\nd\n  e\n  f\ng", &usual);
    folds_world_check(&world, "");
    folds_world_settle(&world);
    folds_world_check(&world, "0-2 3-5");
    const uint32_t line = 4;
    const bk_fold_lines lines = {.of = &line, .count = 1};
    TEST_CHECK(bk_folds_fold(&world.folds, &lines));
    folds_world_check(&world, "0-2 3-5+");
    // It moves with the text, and then what is found has it too.
    app_edit(world.document, 0, 0, "x\n");
    folds_world_check(&world, "1-3 4-6+");
    folds_world_settle(&world);
    folds_world_check(&world, "1-3 4-6+");
    // Without its indentation nobody finds it, but what is hidden stays hidden.
    app_edit(world.document, 14, 16, "");
    app_edit(world.document, 16, 18, "");
    folds_world_settle(&world);
    folds_world_check(&world, "1-3 4-6r+");
    folds_world_close(&world);
}

static void test_a_range_without_lines_keeps_its_place(void) {
    folds_world world;
    folds_world_open(&world, "a\n b\nc", &usual);
    folds_world_settle(&world);
    folds_world_check(&world, "0-1");
    // Both of its ends go to the same place, and an open one leaves outside what is written there.
    app_edit(world.document, 1, 4, "");
    app_edit(world.document, 1, 1, "q");
    folds_world_check(&world, "0-0");
    // Then a folded one takes it.
    const uint32_t line = 0;
    const bk_fold_lines lines = {.of = &line, .count = 1};
    TEST_CHECK(bk_folds_fold(&world.folds, &lines));
    app_edit(world.document, 2, 2, "\n");
    folds_world_check(&world, "0-1+");
    folds_world_close(&world);
}

static void test_two_ranges_that_cross_go_on_moving(void) {
    folds_world world;
    folds_world_open(&world, "a\n b\nc\n d\ne", &usual);
    folds_world_settle(&world);
    const uint32_t starts[] = {0, 2};
    const bk_fold_lines lines = {.of = starts, .count = 2};
    TEST_CHECK(bk_folds_fold(&world.folds, &lines));
    folds_world_check(&world, "0-1+ 2-3+");
    // The end of the first one and the start of the other one are in the same place.
    app_edit(world.document, 4, 6, "");
    folds_world_check(&world, "0-1+ 1-2+");
    // What is folded takes what is written at its ends, so now one is in the middle of the other.
    app_edit(world.document, 4, 4, "\n");
    folds_world_check(&world, "0-2+ 1-3+");
    app_edit(world.document, 5, 5, "\n");
    folds_world_check(&world, "0-3+ 1-4+");
    folds_world_close(&world);
}

// Some edits leave a range before another one that starts sooner, and both hide their lines. A
// fuzzer found these actions: the last one leaves the ranges 7-8 and 1-7, both of them folded.
// A merge gives two that cross when what was folded is out of order, as Monaco. Their starts are
// in order, so they can be looked for.
static void test_two_ranges_that_cross_are_sorted(void) {
    folds_world world;
    folds_world_open(&world, "a\n b\nc\n d\ne", &usual);
    folds_world_settle(&world);
    const uint32_t starts[] = {0, 1, 1};
    const uint32_t ends[] = {2, 4, 3};
    for (uint32_t count = 2; count <= 3; count += 1) {
        world.folds.next.count = 0;
        for (uint32_t at = 0; at < count; at += 1) {
            const bk_fold_range range = {.start_line = starts[at], .end_line = ends[at]};
            bk_fold_list_add(&world.folds.next, &range);
        }
        bk_folds_publish(&world.folds);
        TEST_CHECK(!world.folds.is_ordered);
        TEST_CHECK(world.folds.is_sorted == (count == 2));
    }
    folds_world_close(&world);
}

static void test_ranges_out_of_order_hide_their_lines(void) {
    static const uint8_t found[] = {0xd1, 0xd1, 0xd1, 0xd1, 0xd1, 0xd1, 0x00, 0x00, 0x62, 0xbd,
        0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
        0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
        0x41, 0x41, 0x41, 0x41, 0x41, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd,
        0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xb9, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd, 0xbd,
        0xbd, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x1a, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
        0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
        0x41, 0x41, 0x41, 0x41, 0x01, 0x00, 0x00, 0x0d, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x41,
        0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0xd1, 0xd1, 0xd1, 0x27, 0xd1, 0xd1, 0x1a, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x07, 0x07, 0x07,
        0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0xd1, 0xd1, 0xd1, 0x27, 0xd1, 0xd1, 0x1a};
    folds_model_run(found, sizeof(found));
    TEST_CHECK(folds_model_seen() > 0);
}

static void test_only_the_lines_that_fit_have_folds(void) {
    folds_world world;
    folds_world_options few = usual;
    few.lines_max = 5;
    folds_world_open(&world, "a\n b\nc\n d\n e\n f\ng\n h\ni", &few);
    folds_world_settle(&world);
    // The second one goes on where nothing is known.
    folds_world_check(&world, "0-1");
    TEST_CHECK(!bk_indents_is_whole(&world.indents));
    // With less lines all of them are known.
    app_edit(world.document, 0, 13, "");
    folds_world_settle(&world);
    folds_world_check(&world, "1-2");
    TEST_CHECK(bk_indents_is_whole(&world.indents));
    folds_world_close(&world);
}

static void test_a_text_with_more_than_the_limit(void) {
    folds_world world;
    folds_world_options few = usual;
    few.limit = 2;
    folds_world_open(&world, "a\n b\n  c\nd\n e\nf\n g\nh", &few);
    folds_world_settle(&world);
    folds_world_check(&world, "0-2 3-4");
    TEST_CHECK(world.folds.found_count == 4);
    folds_world_close(&world);
}

static void test_the_app_is_asked_for_each_version(void) {
    folds_world world;
    folds_world_options given = usual;
    given.uses_given = true;
    folds_world_open(&world, "a\n b\nc\nd", &given);
    const uint32_t line = 0;
    const bk_fold_lines cursor = {.of = &line, .count = 1};
    TEST_CHECK(bk_folds_step(&world.folds, &cursor) == BK_FOLDS_NEED_RANGES);
    bk_fold_given ranges[] = {{.start_line = 1, .end_line = 3}};
    const uint64_t version = world.document->version;
    app_edit(world.document, 0, 0, "x");
    TEST_CHECK(bk_folds_give(&world.folds, version, ranges, 1) == BK_INVALID);
    TEST_CHECK(bk_folds_step(&world.folds, &cursor) == BK_FOLDS_NEED_RANGES);
    TEST_CHECK(bk_folds_give(&world.folds, world.document->version, ranges, 1) == BK_OK);
    folds_world_settle(&world);
    folds_world_check(&world, "1-3");
    // Without ranges of the app, the indentation says them.
    app_edit(world.document, 0, 0, "x");
    TEST_CHECK(bk_folds_give(&world.folds, world.document->version, NULL, 0) == BK_OK);
    folds_world_settle(&world);
    folds_world_check(&world, "0-1");
    app_edit(world.document, 0, 0, "x");
    TEST_CHECK(bk_folds_step(&world.folds, &cursor) == BK_FOLDS_NEED_RANGES);
    folds_world_close(&world);
}

static void test_the_imports_fold_only_once(void) {
    folds_world world;
    folds_world_options given = usual;
    given.uses_given = true;
    folds_world_open(&world, "a\nb\nc\nd\ne", &given);
    bk_folds_options options = world.folds.options;
    options.folds_imports = true;
    bk_folds_options_set(&world.folds, &options);
    bk_fold_given ranges[] = {{.start_line = 1, .end_line = 2, .kind = BK_FOLD_IMPORTS},
        {.start_line = 3, .end_line = 4, .kind = BK_FOLD_REGION}};
    TEST_CHECK(bk_folds_give(&world.folds, world.document->version, ranges, 2) == BK_OK);
    folds_world_settle(&world);
    folds_world_check(&world, "1-2+ 3-4");
    // The same ranges are merged again after they open.
    TEST_CHECK(bk_folds_toggle_imports(&world.folds));
    folds_world_settle(&world);
    folds_world_check(&world, "1-2 3-4");
    folds_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_the_new_ranges_keep_what_was_folded),
        TEST_CASE(test_a_range_without_lines_keeps_its_place),
        TEST_CASE(test_two_ranges_that_cross_go_on_moving),
        TEST_CASE(test_two_ranges_that_cross_are_sorted),
        TEST_CASE(test_ranges_out_of_order_hide_their_lines),
        TEST_CASE(test_only_the_lines_that_fit_have_folds),
        TEST_CASE(test_a_text_with_more_than_the_limit),
        TEST_CASE(test_the_app_is_asked_for_each_version),
        TEST_CASE(test_the_imports_fold_only_once),
        TEST_CASE(test_any_edits_and_commands_give_what_monaco_writes),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
