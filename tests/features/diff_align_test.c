#include "features/diff_align.h"

#include "features/diff_side.h"
#include "features/diff_table.h"
#include "features/diff_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_diff_answer align_find(diff_world *world, bool may_use_table) {
    bk_diff_side sides[BK_DIFF_SIDES];
    world_sides(world, sides);
    bk_diff_align_open(&world->align, sides, may_use_table, &world->steps);
    bk_diff_answer answer = BK_DIFF_MORE;
    while (answer == BK_DIFF_MORE) {
        uint32_t work = 100;
        answer = bk_diff_align_run(&world->align, &world->steps, &work, &world->list);
    }
    return answer;
}

static void the_size_chooses_the_way(void) {
    static char text[252];
    for (uint32_t at = 0; at < 250U; at += 1) text[at] = 'a';
    diff_world world;
    world_open(&world, text, text);
    TEST_CHECK(align_find(&world, true) == BK_DIFF_FOUND);
    TEST_CHECK(!world.align.has_table); // 500 letters together.
    LIST_CHECK(&world.list, "");
    world_close(&world);
    text[249] = 0;
    world_open(&world, text, text);
    TEST_CHECK(align_find(&world, true) == BK_DIFF_FOUND);
    TEST_CHECK(world.align.has_table);
    LIST_CHECK(&world.list, "");
    TEST_CHECK(align_find(&world, false) == BK_DIFF_FOUND);
    TEST_CHECK(!world.align.has_table);
    world_close(&world);
}

// The desk is dirty when each one starts.
static void one_after_another(void) {
    diff_world world;
    world_open(&world, "one two three", "one 2 three four");
    for (uint32_t time = 0; time < 6U; time += 1) {
        TEST_CHECK(align_find(&world, time % 2U == 0) == BK_DIFF_FOUND);
        LIST_CHECK(&world.list, "4-7:4-5 13-13:11-16");
    }
    world_close(&world);
}

static void with_nothing_in_a_side(void) {
    diff_world world;
    world_open(&world, "", "abc");
    world.steps = (bk_diff_steps){.is_over = true}; // Nobody looks at them.
    TEST_CHECK(align_find(&world, true) == BK_DIFF_FOUND);
    LIST_CHECK(&world.list, "0-0:0-3");
    world_close(&world);
}

static void without_steps_or_memory_it_is_one_change(void) {
    diff_world world;
    world_open(&world, "abcd", "bcde");
    for (uint32_t way = 0; way < 2U; way += 1) {
        world.steps = (bk_diff_steps){.left = 1};
        TEST_CHECK(align_find(&world, way == 0) == BK_DIFF_LATE);
        LIST_CHECK(&world.list, "0-4:0-4");
        world.steps = (bk_diff_steps){.left = 1000};
        world.list.max = 1; // It needs two.
        TEST_CHECK(align_find(&world, way == 0) == BK_DIFF_FULL);
        LIST_CHECK(&world.list, "0-4:0-4");
        world.list.max = WORLD_ITEMS_MAX;
    }
    world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_size_chooses_the_way),
        TEST_CASE(one_after_another),
        TEST_CASE(with_nothing_in_a_side),
        TEST_CASE(without_steps_or_memory_it_is_one_change),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
