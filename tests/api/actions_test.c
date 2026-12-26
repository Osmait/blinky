// References and actions, as an app sees them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void from_reference_to_reference(void) {
    blk_reference list[] = {{.file = piece("b"), .line = 3, .line_end = 3, .id = 0},
        {.file = piece("a"), .line = 1, .line_end = 2, .id = 1},
        {.file = piece("b"), .line = 3, .line_end = 3, .id = 2}};
    uint32_t left = 0;
    TEST_CHECK(blk_references_sort(list, 3, &left) == BLK_OK);
    TEST_CHECK(left == 2);
    TEST_CHECK(list[0].id == 1 && list[1].id == 0);
    uint32_t found = 9;
    const blk_reference cursor = {.file = piece("b"), .line = 8, .unit = 4};
    TEST_CHECK(blk_references_nearest(list, 2, &cursor, &found) == BLK_OK);
    TEST_CHECK(found == 1);
    TEST_CHECK(blk_references_nearest(list, 0, &cursor, &found) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_references_next(list, 2, 1, 1, &found) == BLK_OK);
    TEST_CHECK(found == 0);
    TEST_CHECK(blk_references_next(list, 2, 2, 1, &found) == BLK_INVALID);
    TEST_CHECK(blk_references_next(list, 2, 0, 2, &found) == BLK_OK);
    TEST_CHECK(blk_references_sort(NULL, 1, &left) == BLK_INVALID);
    // Only the one that it leaves and the one where it goes are read.
    blk_reference four[] = {{.file = piece("a")}, {.file = piece("b")}, {.file = piece("c")},
        {.file = piece("d"), .line = 1}};
    TEST_CHECK(blk_references_next(four, 4, 0, 1, &found) == BLK_OK && found == 1);
    TEST_CHECK(blk_references_next(four, 4, 2, 0, &found) == BLK_OK && found == 1);
    TEST_CHECK(blk_references_next(four, 4, 2, 1, &found) == BLK_INVALID && found == 1);
    TEST_CHECK(blk_references_next(four, 4, 0, 0, &found) == BLK_INVALID);
    TEST_CHECK(blk_references_next(four, 4, 3, 0, &found) == BLK_INVALID);
    TEST_CHECK(blk_references_next(NULL, 4, 0, 1, &found) == BLK_INVALID);
    TEST_CHECK(blk_references_next(NULL, 0, 0, 1, &found) == BLK_INVALID);
    list[0].line_end = 0;
    TEST_CHECK(blk_references_sort(list, 2, &left) == BLK_INVALID);
    list[0] = (blk_reference){.file = {.text = NULL, .text_bytes = 1}};
    TEST_CHECK(blk_references_sort(list, 2, &left) == BLK_INVALID);
}

static void which_actions(void) {
    blk_action list[] = {{.kind = piece("refactor.move"), .id = 0},
        {.kind = piece("quickfix"), .id = 1, .flags = BLK_ACTION_SOLVES | BLK_ACTION_PREFERRED}};
    blk_actions_filter filter = {.size = sizeof(filter)};
    blk_actions_info info = {.count = 0};
    TEST_CHECK(blk_actions_choose(list, 2, &filter, &info) == BLK_OK);
    TEST_CHECK(info.count == 2 && info.good == 2 && info.has_fix == 1);
    TEST_CHECK(list[0].id == 1);
    uint32_t may = 9;
    filter.include = piece("quickfix");
    const blk_piece refactor = piece("refactor");
    TEST_CHECK(blk_actions_may_give(&filter, &refactor, &may) == BLK_OK);
    TEST_CHECK(may == 0);
    filter.flags = 4;
    TEST_CHECK(blk_actions_choose(list, 2, &filter, &info) == BLK_UNSUPPORTED);
    filter = (blk_actions_filter){.size = sizeof(filter), .excludes_count = 1};
    TEST_CHECK(blk_actions_choose(list, 2, &filter, &info) == BLK_INVALID);
    filter = (blk_actions_filter){.size = 1};
    TEST_CHECK(blk_actions_choose(list, 2, &filter, &info) == BLK_INVALID);
    TEST_CHECK(blk_actions_may_give(&filter, &refactor, &may) == BLK_INVALID);
    filter = (blk_actions_filter){.size = sizeof(filter)};
    list[0].flags = 16;
    TEST_CHECK(blk_actions_choose(list, 2, &filter, &info) == BLK_UNSUPPORTED);
}

// What decides first: who made it, then whether it solves a problem, then whether it is preferred,
// and then its number.
static void in_which_order(void) {
    blk_action two[] = {
        {.kind = piece("quickfix"), .id = 0, .flags = BLK_ACTION_OF_AI | BLK_ACTION_SOLVES},
        {.kind = piece("refactor"), .id = 1}};
    const blk_actions_filter filter = {.size = sizeof(filter)};
    blk_actions_info info = {.count = 0};
    TEST_CHECK(blk_actions_choose(two, 2, &filter, &info) == BLK_OK);
    TEST_CHECK(info.count == 2 && info.good == 2);
    TEST_CHECK(two[0].id == 1 && two[1].id == 0);
    // Every flag, with the numbers from the last one to the first.
    static const uint32_t ranks[] = {
        BLK_ACTION_SOLVES | BLK_ACTION_PREFERRED, BLK_ACTION_SOLVES, BLK_ACTION_PREFERRED, 0};
    blk_action all[32];
    for (uint32_t at = 0; at < 32; at += 1)
        all[at] = (blk_action){.id = 31U - at, .flags = at % 16U};
    TEST_CHECK(blk_actions_choose(all, 32, &filter, &info) == BLK_OK);
    TEST_CHECK(info.count == 32 && info.good == 16);
    for (uint32_t at = 0; at < 32; at += 1) {
        const uint32_t shown = all[at].flags & ~BLK_ACTION_DISABLED;
        TEST_CHECK(shown == (ranks[(at / 4U) % 4U] | (at < 16 ? 0U : BLK_ACTION_OF_AI)));
        TEST_CHECK(at % 4U == 0 || all[at].id > all[at - 1U].id);
    }
}

static void where_to_ask(void) {
    static view_world world;
    view_world_open(&world, "a\n\n b", NULL);
    uint32_t is_on_code = 9;
    TEST_CHECK(blk_actions_on_code(world.editor, &is_on_code) == BLK_OK);
    TEST_CHECK(is_on_code == 1);
    view_world_cursor(&world, 2);
    TEST_CHECK(blk_actions_on_code(world.editor, &is_on_code) == BLK_OK);
    TEST_CHECK(is_on_code == 0);
    view_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(from_reference_to_reference),
        TEST_CASE(which_actions),
        TEST_CASE(in_which_order),
        TEST_CASE(where_to_ask),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
