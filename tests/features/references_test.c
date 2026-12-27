// Also what `referencesModel.test.ts` of Monaco has.
#include "features/references.h"

#include "blinky.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static blk_reference at(const char *file, uint32_t line, uint32_t unit) {
    return (blk_reference){
        .file = {.text = (const uint8_t *)file, .text_bytes = strlen(file)},
        .line = line,
        .unit = unit,
        .line_end = line,
        .unit_end = unit + 1U,
    };
}

static void in_order_and_once(void) {
    blk_reference list[] = {at("b", 1, 0), at("a", 5, 2), at("b", 1, 0), at("ab", 0, 0),
        at("a", 5, 1), at("a", 10, 0), at("a", 5, 2)};
    list[6].unit_end = 9;
    for (uint32_t index = 0; index < 7; index += 1) list[index].id = index;
    TEST_CHECK(bk_references_sort(list, 7) == 6);
    static const uint32_t ids[] = {4, 1, 6, 5, 3, 0};
    for (uint32_t index = 0; index < 6; index += 1) TEST_CHECK(list[index].id == ids[index]);
    TEST_CHECK(bk_references_sort(list, 6) == 6);
    TEST_CHECK(bk_references_sort(NULL, 0) == 0);
}

static uint32_t near(const blk_reference *list, uint32_t count, blk_reference place) {
    return bk_references_nearest(list, count, &place);
}

static void the_nearest(void) {
    const blk_reference files[] = {at("file:///out/obj/can", 0, 0),
        at("file:///out/obj/can2", 0, 0), at("file:///src/can", 0, 0)};
    TEST_CHECK(near(files, 3, at("file:///src/can", 0, 0)) == 2);
    TEST_CHECK(near(files, 3, at("file:///src/someOtherFileInSrc", 0, 0)) == 2);
    TEST_CHECK(near(files, 3, at("file:///out/someOtherFile", 0, 0)) == 0);
    TEST_CHECK(near(files, 3, at("file:///out/obj/can2222", 0, 0)) == 1);
    const blk_reference lines[] = {at("a", 2, 90), at("a", 3, 0), at("a", 9, 4), at("b", 2, 0)};
    TEST_CHECK(near(lines, 4, at("a", 2, 0)) == 0); // 90 letters are less than a line.
    TEST_CHECK(near(lines, 4, at("a", 3, 95)) == 1);
    TEST_CHECK(near(lines, 4, at("a", 40, 0)) == 2);
    TEST_CHECK(near(lines, 4, at("c", 2, 0)) == 3); // No file is like it, so only the place counts.
    TEST_CHECK(near(NULL, 0, at("a", 0, 0)) == UINT32_MAX);
}

// The address of the place is also the start of another one, and the lines decide (#624).
static void a_file_that_starts_as_another(void) {
    const blk_reference same = at("file:///main.c", 7, 0);
    const blk_reference longer = at("file:///main.cpp", 0, 0);
    const blk_reference place = at("file:///main.c", 0, 0);
    TEST_CHECK(near((const blk_reference[]){same, longer}, 2, place) == 1);
    TEST_CHECK(near((const blk_reference[]){longer, same}, 2, place) == 0);
    // As near as the other one, the first of the list, which is in order, is the one of the file.
    const blk_reference close = at("file:///main.c", 0, 0);
    TEST_CHECK(near((const blk_reference[]){close, longer}, 2, place) == 0);
    // Neither of them is the file.
    const blk_reference neither = at("file:///main.h", 0, 0);
    TEST_CHECK(near((const blk_reference[]){same, longer}, 2, neither) == 1);
    TEST_CHECK(near((const blk_reference[]){longer, same}, 2, neither) == 0);
}

static void around(void) {
    const blk_reference list[] = {at("a", 0, 0), at("a", 1, 0), at("b", 0, 0)};
    TEST_CHECK(bk_references_next(list, 3, 0, true) == 1);
    TEST_CHECK(bk_references_next(list, 3, 1, true) == 2);
    TEST_CHECK(bk_references_next(list, 3, 2, true) == 0);
    TEST_CHECK(bk_references_next(list, 3, 0, false) == 2);
    TEST_CHECK(bk_references_next(list, 3, 2, false) == 1);
    TEST_CHECK(bk_references_next(list, 1, 0, true) == 0);
    TEST_CHECK(bk_references_next(list, 1, 0, false) == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(in_order_and_once),
        TEST_CASE(the_nearest),
        TEST_CASE(a_file_that_starts_as_another),
        TEST_CASE(around),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
