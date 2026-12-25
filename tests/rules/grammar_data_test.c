#include "rules/grammar_data.h"

#include "blinky.h"

#include "base/result.h"
#include "blinky_grammars.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NUMBERS_MAX 4096U

static uint32_t starts[BK_GRAMMAR_STRINGS_MAX];
static uint32_t sizes[BK_GRAMMAR_STRINGS_MAX];

static void the_tables_are_found(void) {
    bk_grammar_data data = {.starts = starts, .sizes = sizes};
    TEST_CHECK(bk_grammar_open(&data, blk_grammar_python()) == BK_OK);
    const bk_name name = bk_grammar_text(&data, data.head.name);
    TEST_CHECK(name.size == 6);
    TEST_CHECK(memcmp(name.text, "python", 6) == 0);
    TEST_CHECK((data.head.own.flags & BK_OWN_OFF_SIDE) != 0);
    const bk_name comment = bk_grammar_text(&data, data.head.own.comment);
    TEST_CHECK(comment.size == 1);
    TEST_CHECK(comment.text[0] == '#');
    TEST_CHECK(bk_grammar_width(BK_TABLE_PAIRS) == sizeof(bk_pair) / sizeof(uint32_t));
}

// The same data with something else in one place.
static bool opens_with(const blk_grammar *good, uint32_t at, uint32_t number) {
    static uint32_t numbers[NUMBERS_MAX];
    TEST_CHECK(good->numbers_count <= NUMBERS_MAX);
    (void)memcpy(numbers, good->numbers, sizeof(uint32_t) * good->numbers_count);
    numbers[at] = number;
    blk_grammar changed = *good;
    changed.numbers = numbers;
    bk_grammar_data data = {.starts = starts, .sizes = sizes};
    return bk_grammar_open(&data, &changed) == BK_OK;
}

static void what_is_not_a_grammar_is_refused(void) {
    const blk_grammar *good = blk_grammar_ini();
    TEST_CHECK(opens_with(good, 0, BK_GRAMMAR_VERSION));
    TEST_CHECK(!opens_with(good, 0, BK_GRAMMAR_VERSION + 1U));
    // Nothing in the head or in the sizes of the texts may be any number.
    const uint32_t head = sizeof(bk_grammar_head) / sizeof(uint32_t);
    for (uint32_t at = 0; at < head + good->numbers[2]; at += 1) {
        const uint32_t own_flags = head - (uint32_t)(sizeof(bk_own_rules) / sizeof(uint32_t));
        if (at == own_flags) continue;
        TEST_CHECK(!opens_with(good, at, UINT32_MAX));
        TEST_CHECK(!opens_with(good, at, 1U << 30U));
    }
    blk_grammar changed = *good;
    bk_grammar_data data = {.starts = starts, .sizes = sizes};
    changed.size += 1;
    TEST_CHECK(bk_grammar_open(&data, &changed) != BK_OK);
    changed = *good;
    changed.numbers_count = 3;
    TEST_CHECK(bk_grammar_open(&data, &changed) != BK_OK);
    changed = *good;
    changed.text_bytes += 1;
    TEST_CHECK(bk_grammar_open(&data, &changed) != BK_OK);
}

// What opens a region goes with what closes it, or folding reads a pattern that is not there
// (#168).
static void a_region_opens_and_closes(void) {
    const blk_grammar *good = blk_grammar_typescript();
    bk_grammar_data data = {.starts = starts, .sizes = sizes};
    TEST_CHECK(bk_grammar_open(&data, good) == BK_OK);
    TEST_CHECK(data.head.own.fold_open > 0);
    TEST_CHECK(data.head.own.fold_close > 0);
    const uint32_t own = (uint32_t)(offsetof(bk_grammar_head, own) / sizeof(uint32_t));
    const uint32_t opens = own + (uint32_t)(offsetof(bk_own_rules, fold_open) / sizeof(uint32_t));
    const uint32_t closes = own + (uint32_t)(offsetof(bk_own_rules, fold_close) / sizeof(uint32_t));
    TEST_CHECK(opens_with(good, opens, data.head.own.fold_open));
    TEST_CHECK(!opens_with(good, opens, 0));
    TEST_CHECK(!opens_with(good, closes, 0));
}

static void read_a_text_that_is_not_there(void) {
    bk_grammar_data data = {.starts = starts, .sizes = sizes};
    TEST_CHECK(bk_grammar_open(&data, blk_grammar_ini()) == BK_OK);
    (void)bk_grammar_text(&data, data.head.strings_count);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(read_a_text_that_is_not_there, "string < data->head.strings_count");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_tables_are_found),
        TEST_CASE(what_is_not_a_grammar_is_refused),
        TEST_CASE(a_region_opens_and_closes),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
