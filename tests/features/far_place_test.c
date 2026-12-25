// Where the small window goes. `places_replay` compares it with Monaco, and here is what its tests
// say: `longDistanceWidgetPlacement.test.ts`, `layout.test.ts` and `scrollToReveal.test.ts`.
#include "features/far_place.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

#define HEIGHT 100U // Of a row, so that the window fits in one.

static bk_far_place place_of(const uint32_t *widths, uint32_t count, uint32_t line) {
    bk_far_line lines[BK_FAR_LINES_MAX];
    TEST_CHECK(count <= BK_FAR_LINES_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        lines[index] = (bk_far_line){.line = index,
            .top = 1000U + ((uint64_t)index * HEIGHT),
            .height = HEIGHT,
            .width = widths[index]};
    }
    const bk_far_question question = {.lines = lines,
        .count = count,
        .line = line,
        .width = 500,
        .width_all = 500,
        .preview_width = 300,
        .preview_height = 20};
    bk_far_place place = {.top = 0};
    TEST_CHECK(bk_far_place_of(&question, &place));
    return place;
}

static void where_there_is_room(void) {
    const uint32_t free[] = {100, 100, 100, 100, 100};
    const bk_far_place here = place_of(free, 5, 2);
    TEST_CHECK(!here.is_over);
    TEST_CHECK(here.top == 1200U - BK_FAR_MARGIN);
    // It is as wide as what it shows, after some space, and the free room is 360 there.
    TEST_CHECK(here.left == 500U - 360U + 10U && here.width == 304);
    TEST_CHECK(here.height == 20U + 2U + (2U * BK_FAR_MARGIN) + BK_FAR_BAR_HEIGHT);
    // The line of the hint is full, and the margin of a window under it would touch it.
    const uint32_t full[] = {100, 100, 100, 490, 100, 100, 100, 100};
    TEST_CHECK(place_of(full, 8, 3).top == 1200U - BK_FAR_MARGIN);
    // Going up it may be the second line, and never the first one.
    const uint32_t under[] = {100, 100, 490, 490, 490, 490};
    TEST_CHECK(place_of(under, 6, 2).top == 1100U - BK_FAR_MARGIN);
    const uint32_t first[] = {100, 490, 490, 490, 490, 490};
    TEST_CHECK(place_of(first, 6, 2).is_over);
}

static void where_there_is_none(void) {
    const uint32_t full[] = {460, 470, 480, 460, 460};
    const bk_far_place over = place_of(full, 5, 1);
    TEST_CHECK(over.is_over);
    TEST_CHECK(over.top == 1300U + 10U - BK_FAR_MARGIN);
    // Under the last line that there is.
    TEST_CHECK(place_of(full, 5, 4).top == 1500U + 10U - BK_FAR_MARGIN);
    const uint32_t two[] = {0, 0};
    TEST_CHECK(place_of(two, 2, 0).is_over);
}

static void nothing_fits(void) {
    const bk_far_line line = {.height = HEIGHT};
    const bk_far_question question = {
        .lines = &line, .count = 1, .width = 40, .width_all = 59, .preview_height = 20};
    bk_far_place place = {.top = 0};
    TEST_CHECK(!bk_far_place_of(&question, &place));
}

static void what_is_revealed(void) {
    TEST_CHECK(bk_far_reveal(10, 40, 20, 30) == 10);
    TEST_CHECK(bk_far_reveal(10, 40, 10, 50) == 10);
    TEST_CHECK(bk_far_reveal(20, 40, 5, 15) == 5);
    TEST_CHECK(bk_far_reveal(10, 40, 50, 80) == 40);
    TEST_CHECK(bk_far_reveal(10, 40, 20, 100) == 20);
    TEST_CHECK(bk_far_reveal(10, 40, 25, 25) == 10);
    TEST_CHECK(bk_far_reveal(10, 0, 20, 30) == 20);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(where_there_is_room),
        TEST_CASE(where_there_is_none),
        TEST_CASE(nothing_fits),
        TEST_CASE(what_is_revealed),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
