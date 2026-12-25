#include "features/diff_table.h"

#include "base/arena.h"
#include "base/memory.h"
#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "features/diff_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Every bit of what V8 gives for `1 + Math.log(1 + n)`, up to 200,000. The number comes from a line
// of JavaScript with this same loop:
//
//     hash = ((hash ^ bits) * 0x100000001B3n) & ((1n << 64n) - 1n)
static void the_logarithm_of_v8(void) {
    uint64_t hash = 0xCBF29CE484222325U;
    for (uint32_t units = 0; units < 200000U; units += 1) {
        const double worth = bk_diff_table_worth(units);
        uint64_t bits = 0;
        memcpy(&bits, &worth, sizeof(bits));
        hash = (hash ^ bits) * 0x100000001B3U;
    }
    TEST_CHECK(hash == 0x8C70330511E47C9AU);
}

static bk_diff_answer table_find(diff_world *world, const bk_diff_side *sides, uint32_t part) {
    bk_arena arena = bk_arena_open(world->align.desk.memory, world->align.desk.size_bytes);
    bk_diff_table table = bk_diff_table_create(&arena);
    bk_diff_answer answer = bk_diff_table_open(&table, sides, &world->steps);
    uint32_t calls = 0;
    while (answer == BK_DIFF_MORE) {
        uint32_t work = part;
        answer = bk_diff_table_run(&table, sides, &work, &world->list);
        calls += 1;
        TEST_CHECK(calls < 10000U);
    }
    bk_memory_allow(arena.memory, arena.size_bytes);
    return answer;
}

static void letters_find(const char *original, const char *modified, const char *expected) {
    diff_world world;
    world_open(&world, original, modified);
    bk_diff_side sides[BK_DIFF_SIDES];
    world_sides(&world, sides);
    for (uint32_t part = 1; part < 40U; part += 13U) {
        TEST_CHECK(table_find(&world, sides, part) == BK_DIFF_FOUND);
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
    // Three in a row are worth more than the first `a` alone.
    letters_find("abc", "axabc", "0-0:0-2");
}

static void lines_find(const char *original, const char *modified, const char *expected) {
    diff_world world;
    world_open(&world, original, modified);
    const bk_diff_side sides[BK_DIFF_SIDES] = {
        bk_diff_text_side(&world.lines.texts[0]), bk_diff_text_side(&world.lines.texts[1])};
    TEST_CHECK(table_find(&world, sides, 1000) == BK_DIFF_FOUND);
    LIST_CHECK(&world.list, expected);
    world_close(&world);
}

static void lines_are_worth_what_they_say(void) {
    // A long line is worth more than two that are empty.
    lines_find("\n\na long line of text", "a long line of text\n\n", "0-2:0-0 3-3:1-3");
    // And a whole one more than one with other blanks.
    lines_find("a line", "  a line\na line", "0-0:0-1");
    lines_find("a line", "a line\n  a line", "1-1:1-2");
    // One with other blanks is worth 0.99: more than nine that are empty, and less than ten.
    lines_find(" x\n\np\n\np\n\np\n\np\n\np\n\np\n\np\n\np\n",
        "\nq\n\nq\n\nq\n\nq\n\nq\n\nq\n\nq\n\nq\n\nx", "0-0:0-17 1-18:18-18");
    lines_find(" x\n\np\n\np\n\np\n\np\n\np\n\np\n\np\n\np\n\np\n",
        "\nq\n\nq\n\nq\n\nq\n\nq\n\nq\n\nq\n\nq\n\nq\n\nx",
        "0-1:0-0 2-3:1-2 4-5:3-4 6-7:5-6 8-9:7-8 10-11:9-10 12-13:11-12 14-15:13-14 16-17:15-16 "
        "18-19:17-18 20-20:19-20");
}

static void it_counts_its_steps(void) {
    diff_world world;
    world_open(&world, "abcd", "xyz");
    bk_diff_side sides[BK_DIFF_SIDES];
    world_sides(&world, sides);
    world.steps = (bk_diff_steps){.left = 12};
    TEST_CHECK(table_find(&world, sides, 1000) == BK_DIFF_FOUND);
    TEST_CHECK(world.steps.left == 0);
    world.steps = (bk_diff_steps){.left = 11};
    TEST_CHECK(table_find(&world, sides, 1000) == BK_DIFF_LATE);
    world.steps = (bk_diff_steps){.left = 100};
    world.list.max = 0;
    TEST_CHECK(table_find(&world, sides, 1000) == BK_DIFF_FULL);
    world_close(&world);
}

static void the_largest_ones_that_fit(void) {
    static uint16_t letters[BK_DIFF_TABLE_LETTERS];
    static bk_diff_line lines[BK_DIFF_TABLE_LINES];
    bk_diff_side sides[BK_DIFF_SIDES] = {
        {.letters = letters, .count = 250}, {.letters = letters, .count = 249}};
    TEST_CHECK(bk_diff_table_fits(sides));
    sides[1].count = 250;
    TEST_CHECK(!bk_diff_table_fits(sides));
    diff_world world;
    world_open(&world, "", "");
    for (uint32_t first = 1; first < BK_DIFF_TABLE_LINES - 1U; first += 566U) {
        sides[0] = (bk_diff_side){.lines = lines, .count = first};
        sides[1] = (bk_diff_side){.lines = lines, .count = BK_DIFF_TABLE_LINES - 1U - first};
        TEST_CHECK(bk_diff_table_fits(sides));
        TEST_CHECK(table_find(&world, sides, UINT32_MAX) == BK_DIFF_FOUND);
        TEST_CHECK(world.list.count == 1);
    }
    sides[1].count += 1;
    TEST_CHECK(!bk_diff_table_fits(sides));
    world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_logarithm_of_v8),
        TEST_CASE(changes_of_letters),
        TEST_CASE(lines_are_worth_what_they_say),
        TEST_CASE(it_counts_its_steps),
        TEST_CASE(the_largest_ones_that_fit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
