#include "rules/pattern_hint.h"

#include "base/bytes.h"
#include "rules/pattern.h"
#include "rules/workshop.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static bk_pattern_hint hint_of(const char *source, uint32_t flags) {
    workshop *shop = workshop_open();
    const bk_pattern pattern = workshop_compile(
        shop, source, flags | BK_PATTERN_UNICODE | BK_PATTERN_LINE_BY_LINE);
    return bk_pattern_hint_find(&shop->shop, &pattern);
}

// Whether the hint is these two bytes at this distance, at a fixed place or anywhere.
static void check_pair(
    const char *source, char first, char last, uint32_t distance, int32_t place) {
    const bk_pattern_hint hint = hint_of(source, 0);
    const bool is_right = hint.pair.ways > 0 && bk_bytes_have(hint.pair.first, (uint8_t)first) &&
                          bk_bytes_have(hint.pair.last, (uint8_t)last) &&
                          hint.pair.distance == distance && hint.is_fixed == (place >= 0) &&
                          (place < 0 || hint.offset == (uint32_t)place);
    if (!is_right) {
        (void)printf("%s: %c %c, distance %u, offset %u, fixed %d\n", source, hint.pair.first[0],
            hint.pair.last[0], hint.pair.distance, hint.offset, hint.is_fixed);
    }
    TEST_CHECK(is_right);
}

static void letters_at_a_fixed_place(void) {
    check_pair("zq", 'z', 'q', 1, 0);
    check_pair("\\dzq", 'z', 'q', 1, 1);
    check_pair("(zq)x{0}", 'z', 'q', 1, 0);
    check_pair("\\bzq(?=x)", 'z', 'q', 1, 0);
}

static void letters_anywhere(void) {
    check_pair("\\w+zq", 'z', 'q', 1, -1);
    check_pair("a?zq", 'z', 'q', 1, -1);
    check_pair("(\\w+)=>", '=', '>', 1, -1);
}

static void without_letters_for_every_match(void) {
    static const char *const sources[] = {"\\d+", "\\w+$", "zq|\\d", "(?:zq)?", "(?:zq)+",
        "(?=zq)\\w", "(?!zq)\\w", "(?<=zq)\\w", "[^z]", "", "^"};
    for (uint32_t index = 0; index < sizeof(sources) / sizeof(sources[0]); index += 1) {
        const bk_pattern_hint hint = hint_of(sources[index], 0);
        if (hint.pair.ways > 0) (void)printf("%s\n", sources[index]);
        TEST_CHECK(hint.pair.ways == 0);
    }
}

static void each_option_is_a_way(void) {
    // Four ways are kept, also if an option after them has a byte that is there already.
    const bk_pattern_hint four = hint_of("zq|xj|vk|bw|xq", 0);
    TEST_CHECK(four.pair.ways > 1);
    const bk_pattern_hint two = hint_of("zq|xj", 0);
    TEST_CHECK(two.pair.ways > 1);
    TEST_CHECK(bk_bytes_have(two.pair.first, 'z'));
    TEST_CHECK(bk_bytes_have(two.pair.first, 'x'));
    const bk_pattern_hint cased = hint_of("zq", BK_PATTERN_IGNORES_CASE);
    TEST_CHECK(cased.pair.ways > 1);
    TEST_CHECK(bk_bytes_have(cased.pair.first, 'Z'));
    TEST_CHECK(bk_bytes_have(cased.pair.last, 'Q'));
}

static void a_first_repetition_that_only_ends_in_one_place(void) {
    TEST_CHECK(hint_of("\\d+", 0).run != BK_PATTERN_NO_OP);
    TEST_CHECK(hint_of("(\\w+)$", 0).run != BK_PATTERN_NO_OP);
    // What it looks at before, or how much it takes, changes with the start.
    TEST_CHECK(hint_of("\\b\\w+$", 0).run == BK_PATTERN_NO_OP);
    TEST_CHECK(hint_of("\\w{1,3}x", 0).run == BK_PATTERN_NO_OP);
    TEST_CHECK(hint_of("\\w+?x", 0).run == BK_PATTERN_NO_OP);
    TEST_CHECK(hint_of("a|\\w+", 0).run == BK_PATTERN_NO_OP);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(letters_at_a_fixed_place),
        TEST_CASE(letters_anywhere),
        TEST_CASE(without_letters_for_every_match),
        TEST_CASE(each_option_is_a_way),
        TEST_CASE(a_first_repetition_that_only_ends_in_one_place),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
