#include "features/letter_diff.h"

#include "base/arena.h"
#include "features/letters_model.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LETTERS_MAX 1024U
#define MEMORY_BYTES (1U << 21U)

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];

static bk_letter_diff diff_open(uint32_t rounds_max) {
    const bk_letter_diff_limits limits = {.letters_max = LETTERS_MAX, .rounds_max = rounds_max};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    return bk_letter_diff_create(&arena, &limits);
}

static void side_put(bk_letter_diff *diff, uint32_t side, const char *text, uint32_t times) {
    const size_t size = strlen(text);
    diff->counts[side] = 0;
    for (uint32_t time = 0; time < times; time += 1) {
        for (size_t index = 0; index < size; index += 1) {
            TEST_CHECK(diff->counts[side] < LETTERS_MAX);
            diff->letters[side][diff->counts[side]] = (uint8_t)text[index];
            diff->counts[side] += 1;
        }
    }
}

// The letters that are in both texts, from the first one.
static void same_is(const bk_letter_diff *diff, const char *same) {
    uint32_t at = 0;
    uint32_t index = 0;
    const size_t size = strlen(same);
    size_t found = 0;
    while (at < diff->counts[0]) {
        if (index < diff->changes_count && diff->changes[index].start[0] == at) {
            at += diff->changes[index].count[0];
            index += 1;
            continue;
        }
        TEST_CHECK(found < size);
        TEST_CHECK(diff->letters[0][at] == (uint8_t)same[found]);
        found += 1;
        at += 1;
    }
    TEST_CHECK(found == size);
}

// "LcsDiff - different strings tests", with its same texts many times too.
static void as_the_tests_of_monaco(void) {
    static const char *const pairs[][3] = {
        {"heLLo world", "hello orlando", "heo orld"},
        {"abcde", "acd", "acd"},
        {"abcdbce", "bcede", "bcde"},
        {"abcdefgabcdefg", "bcehafg", "bceafg"},
        {"abcde", "fgh", ""},
        {"abcfabc", "fabc", "fabc"},
        {"0azby0", "9axbzby9", "azby"},
        {"0abc00000", "9a1b2c399999", "abc"},
        {"fooBar", "myfooBar", "fooBar"},
        {"fooBar", "fooMyBar", "fooBar"},
        {"fooBar", "fooBar", "fooBar"},
    };
    bk_letter_diff diff = diff_open(300);
    for (uint32_t index = 0; index < sizeof(pairs) / sizeof(pairs[0]); index += 1) {
        side_put(&diff, 0, pairs[index][0], 1);
        side_put(&diff, 1, pairs[index][1], 1);
        TEST_CHECK(bk_letter_diff_run(&diff, false, UINT64_MAX));
        letters_check(&diff);
        same_is(&diff, pairs[index][2]);
        for (uint32_t times = 8; times <= 64; times *= 2) {
            side_put(&diff, 0, pairs[index][0], times);
            side_put(&diff, 1, pairs[index][1], times);
            TEST_CHECK(bk_letter_diff_run(&diff, false, UINT64_MAX));
            letters_check(&diff);
        }
    }
}

// "stringDiff does not split surrogate pairs", and the one of the ends: a letter is whole here.
static void one_letter(void) {
    bk_letter_diff diff = diff_open(8);
    diff.letters[0][0] = 'a';
    diff.letters[0][1] = 0x1F600;
    diff.letters[0][2] = 'b';
    diff.letters[1][0] = 'a';
    diff.letters[1][1] = 0x1F603;
    diff.letters[1][2] = 'b';
    diff.counts[0] = 3;
    diff.counts[1] = 3;
    TEST_CHECK(bk_letter_diff_run(&diff, true, UINT64_MAX));
    TEST_CHECK(diff.changes_count == 1);
    TEST_CHECK(diff.changes[0].start[0] == 1 && diff.changes[0].count[0] == 1);
    TEST_CHECK(diff.changes[0].start[1] == 1 && diff.changes[0].count[1] == 1);
    diff.counts[0] = 1;
    diff.counts[1] = 2;
    TEST_CHECK(bk_letter_diff_run(&diff, false, UINT64_MAX));
    TEST_CHECK(diff.changes_count == 1);
    TEST_CHECK(diff.changes[0].start[0] == 1 && diff.changes[0].count[0] == 0);
    TEST_CHECK(diff.changes[0].start[1] == 1 && diff.changes[0].count[1] == 1);
}

static void nothing_and_everything(void) {
    bk_letter_diff diff = diff_open(8);
    TEST_CHECK(bk_letter_diff_run(&diff, true, UINT64_MAX));
    TEST_CHECK(diff.changes_count == 0);
    side_put(&diff, 1, "abc", 1);
    TEST_CHECK(bk_letter_diff_run(&diff, true, 0));
    TEST_CHECK(diff.changes_count == 1);
    TEST_CHECK(diff.changes[0].count[1] == 3);
    // Two texts with nothing to share, and no work to find it out.
    side_put(&diff, 0, "xyz", 1);
    TEST_CHECK(!bk_letter_diff_run(&diff, true, 2));
    TEST_CHECK(diff.changes_count == 1);
    TEST_CHECK(diff.changes[0].count[0] == 3);
    TEST_CHECK(diff.changes[0].count[1] == 3);
}

static void as_the_model(void) {
    test_random random = {.state = 1};
    uint8_t data[300];
    for (uint32_t round = 0; round < 3000; round += 1) {
        const uint32_t size = 2U + test_random_next(&random) % (sizeof(data) - 2U);
        const uint32_t used = round % 2U == 0 ? size : 2U + size % 30U;
        // One letter in four is only of one text, or half of them.
        const uint32_t mask = round % 3U == 0 ? 0xFFU : 0xBFU;
        for (uint32_t index = 0; index < used; index += 1) {
            const uint32_t next = test_random_next(&random);
            data[index] = (uint8_t)(next % 5U == 0 ? next >> 8U : (next >> 8U) & mask);
        }
        letters_model_play(data, used);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(as_the_tests_of_monaco),
        TEST_CASE(one_letter),
        TEST_CASE(nothing_and_everything),
        TEST_CASE(as_the_model),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
