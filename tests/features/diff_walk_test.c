#include "features/diff_walk.h"

#include "base/arena.h"
#include "features/diff_side.h"
#include "features/diff_table.h"
#include "features/diff_world.h"
#include "features/walk_model.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_diff_answer walk_find_all(
    diff_world *world, uint32_t snakes_max, uint32_t part, uint32_t *snakes_used) {
    bk_diff_side sides[BK_DIFF_SIDES];
    world_sides(world, sides);
    bk_arena arena = bk_arena_open(world->align.desk.memory, world->align.desk.size_bytes);
    const uint32_t items = sides[0].count > sides[1].count ? sides[0].count : sides[1].count;
    bk_diff_walk walk = bk_diff_walk_create(&arena, items, snakes_max);
    bk_diff_walk_open(&walk, sides, &world->steps);
    bk_diff_answer answer = BK_DIFF_MORE;
    uint32_t calls = 0;
    while (answer == BK_DIFF_MORE) {
        uint32_t work = part;
        answer = bk_diff_walk_run(&walk, sides, &world->steps, &work, &world->list);
        calls += 1;
        TEST_CHECK(calls < 100000U);
    }
    *snakes_used = walk.snakes_used;
    bk_arena_close(&arena);
    return answer;
}

static void letters_find(const char *original, const char *modified, const char *expected) {
    diff_world world = world_open(original, modified);
    uint32_t snakes = 0;
    for (uint32_t part = 1; part < 40U; part += 13U) {
        TEST_CHECK(walk_find_all(&world, 100, part, &snakes) == BK_DIFF_FOUND);
        LIST_CHECK(&world.list, expected);
    }
    world_close(&world);
}

static void changes_of_letters(void) {
    letters_find("abc", "abc", "");
    letters_find("abc", "xyz", "0-3:0-3");
    letters_find("abcd", "abd", "2-3:2-2");
    letters_find("abd", "abcd", "2-2:2-3");
    letters_find("xabc", "abcy", "0-1:0-0 4-4:3-4");
}

// `myers` of the tests of Monaco, which only asks that it ends. The answer is the one of Monaco.
static void hello_world(void) {
    letters_find("hello world", "hallo welt", "1-2:1-2 7-9:7-8 10-11:9-10");
}

// Monaco reads outside of its array with a side of nine letters, and does not find the shortest
// answer, which would keep more than one letter.
static void where_monaco_has_no_number(void) {
    letters_find("aaaaaaaaa", "b", "0-9:0-1");
    letters_find("abcdefghi", "i", "0-8:0-0");
}

static void snakes_are_used_again(void) {
    static char first[1024];
    static char second[1024];
    test_random random = {.state = 7};
    for (uint32_t at = 0; at < 600U; at += 1) {
        first[at] = (char)('a' + (test_random_next(&random) % 3U));
        second[at] = (char)('a' + (test_random_next(&random) % 3U));
    }
    diff_world world = world_open(first, second);
    uint32_t snakes = 0;
    TEST_CHECK(walk_find_all(&world, 4096, UINT32_MAX, &snakes) == BK_DIFF_FOUND);
    // If nobody gave them back there would be tens of thousands.
    TEST_CHECK(snakes > 1000);
    TEST_CHECK(snakes < 4000);
    const uint32_t changes = world.list.count;
    uint32_t again = 0;
    TEST_CHECK(walk_find_all(&world, snakes, 1000, &again) == BK_DIFF_FOUND);
    TEST_CHECK(again == snakes);
    TEST_CHECK(world.list.count == changes);
    TEST_CHECK(walk_find_all(&world, snakes - 1U, 1000, &again) == BK_DIFF_FULL);
    world.list.max = changes - 1U;
    TEST_CHECK(walk_find_all(&world, snakes, 1000, &again) == BK_DIFF_FULL);
    world_close(&world);
}

static void it_counts_its_steps(void) {
    diff_world world = world_open("abcdef", "abxdef");
    uint32_t snakes = 0;
    TEST_CHECK(walk_find_all(&world, 10, 1000, &snakes) == BK_DIFF_FOUND);
    const uint64_t used = UINT64_MAX - world.steps.left;
    TEST_CHECK(used > 5);
    world.steps = (bk_diff_steps){.left = used};
    TEST_CHECK(walk_find_all(&world, 10, 1, &snakes) == BK_DIFF_FOUND);
    TEST_CHECK(world.steps.left == 0);
    world.steps = (bk_diff_steps){.left = used - 1U};
    TEST_CHECK(walk_find_all(&world, 10, 1, &snakes) == BK_DIFF_LATE);
    TEST_CHECK(world.steps.is_over);
    world_close(&world);
}

// Every pair of small texts with two letters, and then larger ones around the sizes where the lists
// of Monaco grow: 10, 20, 40, 80 and 160.
static void as_the_walk_of_monaco(void) {
    uint16_t letters[BK_DIFF_SIDES][8];
    for (uint32_t bits = 0; bits < 1U << 12U; bits += 1) {
        for (uint32_t at = 0; at < 6U; at += 1) {
            letters[0][at] = (uint16_t)('a' + ((bits >> at) & 1U));
            letters[1][at] = (uint16_t)('a' + ((bits >> (at + 6U)) & 1U));
        }
        walk_model_check(letters[0], 1U + (bits % 6U), letters[1], 1U + (bits / 6U % 6U));
    }
    static uint8_t actions[520];
    test_random random = {.state = 98};
    for (uint32_t time = 0; time < 500U; time += 1) {
        for (uint32_t at = 0; at < sizeof(actions); at += 1) {
            actions[at] = (uint8_t)test_random_next(&random);
        }
        static const uint8_t sizes[] = {8, 9, 10, 18, 19, 20, 38, 39, 40, 78, 79, 80, 159, 255};
        for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
            if (actions[side] % 4U == 0) continue;
            actions[side] = sizes[actions[side] % sizeof(sizes)];
        }
        walk_model_run(actions, sizeof(actions));
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(changes_of_letters),
        TEST_CASE(hello_world),
        TEST_CASE(where_monaco_has_no_number),
        TEST_CASE(snakes_are_used_again),
        TEST_CASE(it_counts_its_steps),
        TEST_CASE(as_the_walk_of_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
