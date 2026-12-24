// Changes that are long enough to need more steps or more memory than there is. They take seconds
// with the sanitizers, so they are apart from `diff_test.c`.
#include "features/diff.h"
#include "features/diff_check.h"
#include "features/diff_side.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

// Monaco goes over all the diagonals in every round, and here it would be more than 100 million.
static void a_changed_line_and_many_new_ones(void) {
    static char original[1U << 16U];
    static char modified[1U << 18U];
    uint32_t sizes[BK_DIFF_SIDES] = {0, 0};
    for (uint32_t line = 0; line < 1000U; line += 1) {
        char *to = &original[sizes[0]];
        sizes[0] += (uint32_t)snprintf(to, 64, "a line with number %u of it\n", line);
        const char *const word = line == 500U ? "other" : "number";
        to = &modified[sizes[1]];
        sizes[1] += (uint32_t)snprintf(to, 64, "a line with %s %u of it\n", word, line);
        for (uint32_t added = 0; line == 500U && added < 1500U; added += 1) {
            to = &modified[sizes[1]];
            sizes[1] += (uint32_t)snprintf(to, 64, "new %u here\n", added * 31U);
        }
    }
    diff_texts texts = diff_texts_open(original, modified);
    texts.pair.options.steps_max = 20000000;
    const bk_diff_limits limits = bk_diff_usual_limits(16384, 1U << 18U);
    diff_room room = diff_room_open(&limits);
    const bk_diff_result result = diff_run(&room, &texts.pair, 100000);
    TEST_CHECK(!result.is_late);
    TEST_CHECK(!result.is_coarse);
    TEST_CHECK(result.changes_count == 1);
    TEST_CHECK(result.changes[0].parts_count == 2);
    diff_room_close(&room);
    diff_texts_close(&texts);
}

// Lines of five words, and the same ones with another word in each.
static void words_write(char *original, char *modified, uint32_t lines) {
    static const char *const words[] = {"alpha", "return", "value", "index", "buffer", "count",
        "begin", "length", "window", "node", "offset", "state", "line", "text", "range"};
    test_random random = {.state = 97};
    for (uint32_t line = 0; line < lines; line += 1) {
        const uint32_t changed = 1U + (test_random_next(&random) % 3U); // Not at an end.
        for (uint32_t at = 0; at < 5U; at += 1) {
            const char *word = words[test_random_next(&random) % 15U];
            const uint32_t number = test_random_next(&random) % 1000U;
            const char *end = at < 4U ? " " : "\n";
            original += snprintf(original, 32, "%s%u%s", word, number, end);
            modified += at == changed ? snprintf(modified, 32, "changed%s", end)
                                      : snprintf(modified, 32, "%s%u%s", word, number, end);
        }
    }
}

typedef struct words_case {
    uint32_t lines;
    uint32_t made_for; // Lines that the object has room for.
    uint32_t snakes;   // At most, and more than nine of ten.
    bool is_coarse;
} words_case;

// A name that changes in lines that are together. The figures of groups are the ones of
// `docs/budgets/diff.md`. Without room for all of them the walk starts again, and each line has its
// part too.
static void lines_together_with_a_word_changed_in_each(void) {
    static char original[1U << 16U];
    static char modified[1U << 16U];
    static const words_case cases[] = {{100, 10000, 11000, false}, {200, 10000, 34000, false},
        {400, 1000, 0, true}, {800, 10000, 0, true}};
    for (uint32_t at = 0; at < sizeof(cases) / sizeof(cases[0]); at += 1) {
        const words_case *of = &cases[at];
        words_write(original, modified, of->lines);
        diff_texts texts = diff_texts_open(original, modified);
        const bk_diff_limits limits = bk_diff_usual_limits(of->made_for, of->made_for * 40U);
        diff_room room = diff_room_open(&limits);
        const bk_diff_result result = diff_run(&room, &texts.pair, 100000);
        TEST_CHECK(result.changes_count == 1);
        TEST_CHECK(result.changes[0].parts_count == of->lines);
        TEST_CHECK(result.is_coarse == of->is_coarse);
        const uint32_t snakes = room.diff.align.walk.snakes_used;
        if (!of->is_coarse) TEST_CHECK(snakes <= of->snakes);
        if (!of->is_coarse) TEST_CHECK(snakes > of->snakes * 9U / 10U);
        diff_room_close(&room);
        diff_texts_close(&texts);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_changed_line_and_many_new_ones),
        TEST_CASE(lines_together_with_a_word_changed_in_each),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
