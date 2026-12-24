#include "features/diff.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/diff_check.h"
#include "features/diff_model.h"
#include "features/diff_moves.h"
#include "features/diff_side.h"
#include "test.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static bk_diff_limits small_limits(void) {
    bk_diff_limits limits = bk_diff_usual_limits(1000, 20000);
    limits.raw_max = 1000;
    return limits;
}

typedef struct expected_answer {
    const char *written;
    bool is_late;
    bool is_coarse;
} expected_answer;

static void answer_check(
    const diff_texts *texts, const bk_diff_limits *limits, const expected_answer *expected) {
    diff_room room = diff_room_open(limits);
    for (uint32_t work = 1; work < 100000U; work *= 10U) {
        const bk_diff_result result = diff_run(&room, &texts->pair, work);
        DIFF_CHECK(&result, expected->written);
        TEST_CHECK(result.is_late == expected->is_late);
        TEST_CHECK(result.is_coarse == expected->is_coarse);
    }
    diff_room_close(&room);
}

static void what_changed(const char *original, const char *modified, const char *written) {
    diff_texts texts = diff_texts_open(original, modified);
    const bk_diff_limits limits = small_limits();
    answer_check(&texts, &limits, &(expected_answer){.written = written});
    diff_texts_close(&texts);
}

static void small_texts(void) {
    what_changed("", "", "");
    what_changed("same", "same", "");
    what_changed("a\nb\nc", "a\nb\nc", "");
    what_changed("", "new\nfile\n", "0-1:0-3{0-0:0-9}");
    what_changed("old\nfile\n", "", "0-3:0-1{0-9:0-0}");
    what_changed("a\nb\nc", "a\nx\nc", "1-2:1-2{2-3:2-3}");
    what_changed("a\nc", "a\nb\nc", "1-1:1-2{2-2:2-4}");
    what_changed("a\nb", "a\nb\nc", "2-2:2-3{3-3:3-5}");
}

static void blanks_at_the_ends_of_a_line(void) {
    diff_texts texts = diff_texts_open("a\n\tb\nc", "a\n  B\nc ");
    const bk_diff_limits limits = small_limits();
    answer_check(&texts, &limits, &(expected_answer){.written = "1-3:1-3{2-4:2-5 6-6:7-8}"});
    texts.pair.options.ignores_blanks = true;
    answer_check(&texts, &limits, &(expected_answer){.written = "1-2:1-2{3-4:4-5}"});
    diff_texts_close(&texts);
    // Lines that only differ in them are not seen as different at first.
    what_changed("a\nb\nc", "\ta\nb\n\tc", "0-1:0-1{0-0:0-1} 2-3:2-3{4-4:5-6}");
}

// The ones of `defaultLinesDiffComputer.test.ts` with raw changes: `diff_run` checks that they make
// the second text, and the answer has to be the same one with them or without.
static void the_shortest_changes_make_the_text(void) {
    static const char *const pairs[][2] = {{"same", "same"}, {"", "new\nfile\n"},
        {"old\nfile\n", ""}, {"a\nb\nc", "\ta\nb\n\tc"}, {"first\n\nlast", "FIRST\n\nLAST"},
        {"a a\nunchanged\nz z", "b b\nunchanged\ny y"},
        {"\U0001F600a\U0001F600a", "\U0001F600b\U0001F600b"},
        {"one\ntwo\nthree\nfour", "three\nfour\none\ntwo"}, {"a a a a", "b b b b"}};
    const bk_diff_limits limits = small_limits();
    diff_room room = diff_room_open(&limits);
    for (uint32_t at = 0; at < sizeof(pairs) / sizeof(pairs[0]); at += 1) {
        diff_texts texts = diff_texts_open(pairs[at][0], pairs[at][1]);
        texts.pair.options = (bk_diff_options){.has_moves = true, .has_parts = true};
        const bk_diff_result without = diff_run(&room, &texts.pair, 1000);
        diff_copied copy = diff_copy(&without);
        texts.pair.options.has_raw = true;
        bk_diff_result with = diff_run(&room, &texts.pair, 1000);
        TEST_CHECK((with.raw_count > 0) == (at > 0));
        with.raw_count = 0;
        diff_same_check(&copy.result, &with);
        diff_copy_close(&copy);
        diff_texts_close(&texts);
    }
    diff_room_close(&room);
}

// "preserves the timeout signal for raw character changes", with steps and not with a clock.
static void when_the_steps_end(void) {
    diff_texts texts = diff_texts_open("a a a a", "b b b b");
    texts.pair.options = (bk_diff_options){.has_raw = true, .steps_max = 1};
    const bk_diff_limits limits = small_limits();
    answer_check(
        &texts, &limits, &(expected_answer){.written = "0-1:0-1{0-7:0-7}", .is_late = true});
    diff_texts_close(&texts);
    // All the lines are one change, and its letters are one too.
    texts = diff_texts_open("a\nb\nc\nd", "a\nx\nc\ny");
    texts.pair.options.steps_max = 5;
    answer_check(
        &texts, &limits, &(expected_answer){.written = "0-4:0-4{0-7:0-7}", .is_late = true});
    // With steps for the lines and not for the letters, each change is whole.
    texts.pair.options.steps_max = 18;
    answer_check(&texts, &limits,
        &(expected_answer){.written = "1-2:1-2{2-4:2-4} 3-4:3-4{6-7:6-7}", .is_late = true});
    diff_texts_close(&texts);
}

// Monaco goes over all the diagonals in every round, and here it would be some 500 million.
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
        for (uint32_t added = 0; line == 500U && added < 3000U; added += 1) {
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

// Limits -----------------------------------------------------------------------------------------

static void more_lines_than_it_has_room_for(void) {
    bk_diff_limits limits = small_limits();
    limits.lines_max = 3;
    diff_room room = diff_room_open(&limits);
    diff_texts texts = diff_texts_open("a\nb\nc", "a\nb\nc\nd");
    const bk_reader *readers = texts.pair.readers;
    const bk_diff_options options = {.has_moves = true};
    TEST_CHECK(bk_diff_open(&room.diff, &readers[0], &readers[1], &options) == BK_LIMIT_REACHED);
    TEST_CHECK(bk_diff_open(&room.diff, &readers[1], &readers[0], &options) == BK_LIMIT_REACHED);
    TEST_CHECK(bk_diff_open(&room.diff, &readers[0], &readers[0], &options) == BK_OK);
    while (!bk_diff_run(&room.diff, 1)) TEST_CHECK(room.diff.stage != BK_DIFF_STAGE_END);
    TEST_CHECK(bk_diff_get(&room.diff).changes_count == 0);
    diff_texts_close(&texts);
    diff_room_close(&room);
}

static void what_does_not_fit_is_one_change(void) {
    diff_texts texts = diff_texts_open("a1a\nb\nc2c\nd\ne3e", "a4a\nb\nc5c\nd\ne6e");
    texts.pair.options.has_raw = true; // They have to be true too.
    const char *const fine = "0-1:0-1{1-2:1-2} 2-3:2-3{7-8:7-8} 4-5:4-5{13-14:13-14}";
    bk_diff_limits limits = small_limits();
    answer_check(&texts, &limits, &(expected_answer){.written = fine});
    limits.parts_max = 3;
    limits.changes_max = 3;
    answer_check(&texts, &limits, &(expected_answer){.written = fine});
    limits.parts_max = 2;
    answer_check(&texts, &limits,
        &(expected_answer){.written = "0-1:0-1{1-2:1-2} 2-5:2-5{7-15:7-15}", .is_coarse = true});
    limits.parts_max = 3;
    limits.changes_max = 2;
    answer_check(&texts, &limits,
        &(expected_answer){
            .written = "0-1:0-1{1-2:1-2} 2-5:2-5{7-8:7-8 13-14:13-14}", .is_coarse = true});
    limits.changes_max = 3;
    limits.units_max = 3; // Four with the line break.
    answer_check(&texts, &limits,
        &(expected_answer){.written = "0-1:0-1{0-4:0-4} 2-3:2-3{6-10:6-10} 4-5:4-5{12-15:12-15}",
            .is_coarse = true});
    diff_texts_close(&texts);
}

// The shortest changes stop where the others do, and they still make the second text.
static void all_changes_end_together(void) {
    diff_texts texts = diff_texts_open(
        "a1a\nb\nc2c\nd\ne3e\nf\ng4g", "a5a\nb\nc6c\nd\ne7e\nf\ng8g");
    texts.pair.options.has_raw = true;
    bk_diff_limits limits = small_limits();
    limits.parts_max = 2;
    answer_check(&texts, &limits,
        &(expected_answer){.written = "0-1:0-1{1-2:1-2} 2-7:2-7{7-21:7-21}", .is_coarse = true});
    diff_texts_close(&texts);
}

// Monaco says that line 2 is now line 2, although two came of it, and its own check fails.
static void lines_that_are_left_over_go_with_the_change(void) {
    what_changed("C\nX\n", "C\nX\n\t\n", "2-3:2-4{4-4:4-5 4-4:5-6}");
}

static void every_limit_at_its_smallest(void) {
    static const char *const pairs[][2] = {{"", ""}, {"a\nb", "b\na"}, {"abc abc\nx y", "x\nabc"},
        {"one\ntwo\nthree\nfour\n1\n2", "1\n2\none\ntwo\nthree\nfour"},
        {"\U0001F600a\U0001F600a", "\U0001F601b\U0001F600b"}};
    const bk_diff_limits limits = {.lines_max = 7,
        .units_max = 1,
        .changes_max = 1,
        .parts_max = 1,
        .raw_max = 1,
        .pairs_max = 1,
        .snakes_max = 1,
        .moves_max = 1,
        .mappings_max = 1};
    diff_room room = diff_room_open(&limits);
    for (uint32_t at = 0; at < sizeof(pairs) / sizeof(pairs[0]); at += 1) {
        diff_texts texts = diff_texts_open(pairs[at][0], pairs[at][1]);
        texts.pair.options = (bk_diff_options){.has_moves = true, .has_raw = true};
        const bk_diff_result result = diff_run(&room, &texts.pair, 10);
        TEST_CHECK(result.changes_count == (at > 0 ? 1U : 0U));
        diff_texts_close(&texts);
    }
    diff_room_close(&room);
}

// The figures of `docs/budgets/diff.md`, for lines of 40 bytes.
static void how_much_memory_it_takes(void) {
    static const uint32_t budgets[][2] = {{1000, 1600}, {10000, 9600}, {100000, 23200}};
    for (uint32_t at = 0; at < 3U; at += 1) {
        const bk_diff_limits limits = bk_diff_usual_limits(budgets[at][0], budgets[at][0] * 40U);
        bk_arena measured = bk_arena_measure();
        (void)bk_diff_create(&measured, &limits);
        TEST_CHECK(measured.used_bytes <= (uint64_t)budgets[at][1] * 1024U);
        TEST_CHECK(measured.used_bytes > (uint64_t)budgets[at][1] * 1024U * 9U / 10U);
    }
}

// The checks of the tests ------------------------------------------------------------------------

static bool check_accepts(const diff_pair *pair, const bk_diff_result *result) {
    TEST_CHECK(fflush(NULL) == 0);
    const pid_t child = fork();
    TEST_CHECK(child >= 0);
    if (child == 0) {
        // What it says is about a wrong answer that was expected.
        const int closed = close(STDERR_FILENO);
        TEST_CHECK(closed == 0);
        diff_check(pair, result);
        _exit(EXIT_SUCCESS);
    }
    int status = 0;
    TEST_CHECK(waitpid(child, &status, 0) == child);
    TEST_CHECK(WIFEXITED(status));
    return WEXITSTATUS(status) == EXIT_SUCCESS;
}

// "valid, invalid and unverified diffs" of `verifyLinesDiff.test.ts`. Monaco asks it of its own
// answers; here `diff_check` asks it of every answer in a test.
static void an_answer_that_is_not_true_is_noticed(void) {
    diff_texts texts = diff_texts_open("a\n\tb\nc", "a\n  B\nc");
    const bk_diff_change change = {
        .lines = {{{.start = 1, .end = 2}, {.start = 1, .end = 2}}}, .parts_count = 1};
    bk_diff_part part = {.start = {{2}, {2}}, .end = {{4}, {5}}};
    const bk_diff_result result = {.changes = &change, .changes_count = 1, .parts = &part};
    TEST_CHECK(check_accepts(&texts.pair, &result));
    // Without the blanks it is only true if somebody asked to ignore them.
    part = (bk_diff_part){.start = {{3}, {4}}, .end = {{4}, {5}}};
    TEST_CHECK(!check_accepts(&texts.pair, &result));
    texts.pair.options.ignores_blanks = true;
    TEST_CHECK(check_accepts(&texts.pair, &result));
    // It takes `b` away and does not put `B`.
    part = (bk_diff_part){.start = {{3}, {4}}, .end = {{4}, {4}}};
    TEST_CHECK(!check_accepts(&texts.pair, &result));
    // Nothing changed.
    const bk_diff_result nothing = {.changes_count = 0};
    TEST_CHECK(!check_accepts(&texts.pair, &nothing));
    diff_texts_close(&texts);
}

static void any_texts_with_any_limits(void) {
    static uint8_t actions[1024];
    test_random random = {.state = 11};
    for (uint32_t time = 0; time < 400U; time += 1) {
        const uint32_t count = test_random_next(&random) % (1U << (1U + (time % 10U)));
        for (uint32_t at = 0; at < count; at += 1) {
            actions[at] = (uint8_t)test_random_next(&random);
        }
        diff_model_run(actions, count);
    }
}

static void run_without_work(void) {
    const bk_diff_limits limits = small_limits();
    diff_room room = diff_room_open(&limits);
    (void)bk_diff_run(&room.diff, 0);
}

static void get_before_the_end(void) {
    const bk_diff_limits limits = small_limits();
    diff_room room = diff_room_open(&limits);
    diff_texts texts = diff_texts_open("a", "b");
    const bk_reader *readers = texts.pair.readers;
    const bk_diff_options options = {.has_moves = true};
    TEST_CHECK(bk_diff_open(&room.diff, &readers[0], &readers[1], &options) == BK_OK);
    (void)bk_diff_get(&room.diff);
}

static void it_is_not_used_in_a_wrong_way(void) {
    TEST_CHECK_ASSERTS(run_without_work, "work > 0");
    TEST_CHECK_ASSERTS(get_before_the_end, "BK_DIFF_STAGE_END");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(small_texts),
        TEST_CASE(blanks_at_the_ends_of_a_line),
        TEST_CASE(the_shortest_changes_make_the_text),
        TEST_CASE(when_the_steps_end),
        TEST_CASE(a_changed_line_and_many_new_ones),
        TEST_CASE(more_lines_than_it_has_room_for),
        TEST_CASE(what_does_not_fit_is_one_change),
        TEST_CASE(all_changes_end_together),
        TEST_CASE(lines_that_are_left_over_go_with_the_change),
        TEST_CASE(every_limit_at_its_smallest),
        TEST_CASE(how_much_memory_it_takes),
        TEST_CASE(an_answer_that_is_not_true_is_noticed),
        TEST_CASE(any_texts_with_any_limits),
        TEST_CASE(it_is_not_used_in_a_wrong_way),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
