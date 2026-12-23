#include "language/fold_scan.h"

#include "language/fold_ranges.h"
#include "language/folds_world.h"
#include "language/heads.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define DEEP 1100U
#define TEXT_BYTES (1U << 21U)

static char text[TEXT_BYTES];
static const folds_world_options usual = {
    .lines_max = 1U << 15U, .limit = 5000, .kept_max = 10, .language = HEADS_PLAIN};

static uint32_t text_add(uint32_t at, uint32_t blanks, const char *line) {
    const uint32_t size = (uint32_t)strlen(line);
    TEST_CHECK(at + blanks + size + 2U < sizeof(text));
    memset(&text[at], ' ', blanks);
    memcpy(&text[at + blanks], line, size);
    text[at + blanks + size] = '\n';
    text[at + blanks + size + 1U] = 0;
    return at + blanks + size + 1U;
}

static void test_what_is_too_deep_has_no_folds(void) {
    uint32_t at = 0;
    for (uint32_t line = 0; line < 2; line += 1) {
        // Down to the deepest one, and at once to the start.
        for (uint32_t depth = 0; depth < DEEP / 2U; depth += 1) at = text_add(at, depth, "a");
    }
    folds_world world;
    folds_world_open(&world, text, &usual);
    folds_world_settle(&world);
    TEST_CHECK(world.folds.shown.count == DEEP - 2U);
    TEST_CHECK(!world.folds.scan.is_deep);
    folds_world_close(&world);
    at = 0;
    for (uint32_t depth = 0; depth < DEEP; depth += 1) at = text_add(at, depth, "a");
    for (uint32_t depth = DEEP; depth > 0; depth -= 1) at = text_add(at, depth - 1U, "a");
    folds_world_open(&world, text, &usual);
    folds_world_settle(&world);
    TEST_CHECK(world.folds.scan.is_deep);
    // The ones that are less deep are as always.
    const bk_fold_list *shown = &world.folds.shown;
    TEST_CHECK(shown->count == BK_FOLD_DEPTH_MAX - 2U);
    for (uint32_t index = 0; index < shown->count; index += 1) {
        TEST_CHECK(shown->starts[index] == index);
        TEST_CHECK(shown->ends[index] == (2U * DEEP) - 2U - index);
    }
    folds_world_close(&world);
}

static void test_regions_with_too_many_ends_leave_the_rest_alone(void) {
    folds_world_options csharp = usual;
    csharp.language = HEADS_CSHARP;
    uint32_t at = 0;
    at = text_add(at, 0, "#region");
    for (uint32_t line = 0; line < DEEP; line += 1) at = text_add(at, 0, "#region");
    for (uint32_t line = 0; line < DEEP; line += 1) at = text_add(at, 0, "#endregion");
    (void)text_add(at, 0, "#endregion");
    folds_world world;
    folds_world_open(&world, text, &csharp);
    folds_world_settle(&world);
    TEST_CHECK(world.folds.scan.is_deep);
    const bk_fold_list *shown = &world.folds.shown;
    TEST_CHECK(shown->count == BK_FOLD_DEPTH_MAX - 1U);
    // Each one ends where it should, and the ones inside of all of them are missing.
    for (uint32_t index = 0; index < shown->count; index += 1) {
        TEST_CHECK(shown->starts[index] == index);
        TEST_CHECK(shown->ends[index] == (2U * DEEP) + 1U - index);
    }
    folds_world_close(&world);
}

static void test_many_more_than_the_limit(void) {
    // Of three depths, in many lines: 500, 1500 and 6000 of them.
    uint32_t at = 0;
    for (uint32_t line = 0; line < 500; line += 1) {
        at = text_add(at, 0, "a");
        for (uint32_t inside = 0; inside < 3; inside += 1) {
            at = text_add(at, 1, "b");
            for (uint32_t deep = 0; deep < 4; deep += 1) {
                at = text_add(at, 2, "c");
                at = text_add(at, 3, "d");
            }
        }
    }
    static const struct {
        uint32_t limit;
        uint32_t counts[3];
    } expected[] = {{100, {100, 0, 0}}, {500, {500, 0, 0}}, {1000, {500, 500, 0}},
        {2500, {500, 1500, 500}}, {5000, {500, 1500, 3000}}};
    for (uint32_t round = 0; round < 5; round += 1) {
        folds_world_options few = usual;
        few.limit = expected[round].limit;
        folds_world world;
        folds_world_open(&world, text, &few);
        folds_world_settle(&world);
        TEST_CHECK(world.folds.found_count == 8000);
        TEST_CHECK(world.folds.shown.count == few.limit);
        uint32_t counts[3] = {0};
        for (uint32_t index = 0; index < few.limit; index += 1) {
            const uint32_t line = world.folds.shown.starts[index] % 28U;
            const uint32_t depth = line == 0 ? 0U : ((line - 1U) % 9U == 0 ? 1U : 2U);
            // The first ones of the text.
            const uint32_t per_line[] = {1, 3, 12};
            TEST_CHECK(world.folds.shown.starts[index] / 28U <= counts[depth] / per_line[depth]);
            counts[depth] += 1;
        }
        TEST_CHECK(memcmp(counts, expected[round].counts, sizeof(counts)) == 0);
        folds_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_what_is_too_deep_has_no_folds),
        TEST_CASE(test_regions_with_too_many_ends_leave_the_rest_alone),
        TEST_CASE(test_many_more_than_the_limit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
