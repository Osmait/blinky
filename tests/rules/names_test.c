#include "rules/names.h"

#include "base/arena.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define COUNT_MAX 40U
#define BYTES_MAX 600U
#define ID_FIRST 1000U
#define TEXT_BYTES_MAX 12U

typedef struct known {
    uint32_t id;
    bool is_there;
    char text[TEXT_BYTES_MAX + 1U];
} known;

static bk_names names_open(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[4096];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_names names = bk_names_create(&arena, COUNT_MAX, BYTES_MAX, ID_FIRST);
    bk_names_clear(&names);
    return names;
}

static bk_name name_of(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void names_check(const bk_names *names, const known *all, uint32_t count) {
    uint32_t there = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t id = bk_names_find(names, name_of(all[index].text));
        TEST_CHECK(id == (all[index].is_there ? all[index].id : BK_NAME_NONE));
        if (!all[index].is_there) continue;
        const bk_name name = bk_names_at(names, id);
        TEST_CHECK(name.size == strlen(all[index].text));
        TEST_CHECK(memcmp(name.text, all[index].text, name.size) == 0);
        there += 1;
    }
    TEST_CHECK(names->count == there);
}

// Some are added and some are forgotten, against a list that is looked at from end to end.
static void it_is_the_same_as_a_list(void) {
    static known all[200];
    test_random random = {.state = 6};
    for (uint32_t index = 0; index < 200; index += 1) {
        const uint32_t size = index == 0 ? 0 : 3U + (test_random_next(&random) % 9U);
        for (uint32_t at = 0; at < size; at += 1) {
            all[index].text[at] = (char)('a' + (test_random_next(&random) % 26U));
        }
    }
    bk_names names = names_open();
    for (uint32_t round = 0; round < 600; round += 1) {
        for (uint32_t turn = test_random_next(&random) % 30U; turn > 0; turn -= 1) {
            known *each = &all[test_random_next(&random) % 200U];
            const bk_name name = name_of(each->text);
            const bool fits = names.count < COUNT_MAX &&
                              BYTES_MAX - names.bytes_used >= name.size + BK_NAME_HEAD_BYTES;
            const uint32_t id = bk_names_add(&names, name);
            TEST_CHECK((id != BK_NAME_NONE) == (fits || each->is_there));
            if (id == BK_NAME_NONE) continue;
            TEST_CHECK(!each->is_there || each->id == id);
            TEST_CHECK(id >= ID_FIRST);
            each->id = id;
            each->is_there = true;
        }
        names_check(&names, all, 200);
        uint64_t bits[1] = {0};
        for (uint32_t index = 0; index < 200; index += 1) {
            if (!all[index].is_there) continue;
            all[index].is_there = test_random_next(&random) % 2U == 0;
            if (all[index].is_there) bits[0] |= UINT64_C(1) << (all[index].id - ID_FIRST);
        }
        bk_names_keep(&names, bits);
        names_check(&names, all, 200);
    }
}

// The number of one that was forgotten is of nobody, until another one takes it.
static void one_that_was_forgotten_is_not_used(void) {
    bk_names names = names_open();
    TEST_CHECK(!bk_names_is_used(&names, ID_FIRST));
    const uint32_t first = bk_names_add(&names, name_of("first"));
    const uint32_t second = bk_names_add(&names, name_of("second"));
    TEST_CHECK(bk_names_is_used(&names, first) && bk_names_is_used(&names, second));
    TEST_CHECK(!bk_names_is_used(&names, first - 1U));
    TEST_CHECK(!bk_names_is_used(&names, second + 1U));
    TEST_CHECK(!bk_names_is_used(&names, 0) && !bk_names_is_used(&names, BK_NAME_NONE));
    const uint64_t bits[1] = {UINT64_C(1) << (second - ID_FIRST)};
    bk_names_keep(&names, bits);
    TEST_CHECK(!bk_names_is_used(&names, first) && bk_names_is_used(&names, second));
    TEST_CHECK(bk_names_add(&names, name_of("third")) == first);
    TEST_CHECK(bk_names_is_used(&names, first));
}

static void the_blanks_and_the_units_of_a_text(void) {
    TEST_CHECK(bk_name_blanks((bk_name){.text = NULL}) == 0);
    TEST_CHECK(bk_name_blanks(name_of("one")) == 0);
    TEST_CHECK(bk_name_blanks(name_of(" \t one two")) == 3);
    TEST_CHECK(bk_name_blanks(name_of(" \t ")) == 3);
    TEST_CHECK(bk_name_blanks(name_of(" \n ")) == 1); // Only spaces and tabs.
    TEST_CHECK(bk_name_units((bk_name){.text = NULL}) == 0);
    TEST_CHECK(bk_name_units(name_of("one")) == 3);
    TEST_CHECK(bk_name_units(name_of("\xC3\xA9\xE4\xB8\x80")) == 2);
    TEST_CHECK(bk_name_units(name_of("a\xF0\x9F\x98\x80")) == 3); // A pair of UTF-16.
}

static void ask_for_one_that_is_not_there(void) {
    const bk_names names = names_open();
    (void)bk_names_at(&names, ID_FIRST);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(ask_for_one_that_is_not_there, "names->count_top");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_is_the_same_as_a_list),
        TEST_CASE(one_that_was_forgotten_is_not_used),
        TEST_CASE(the_blanks_and_the_units_of_a_text),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
