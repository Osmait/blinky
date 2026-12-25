#include "base/bidi.h"

#include "base/arena.h"
#include "base/bidi_model.h"
#include "base/utf8.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ROOM 256U
#define PAIRS_DEEP 70U   // Each one is two levels.
#define ROOM_BYTES 2560U // Ten for each one.

static _Alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[ROOM * 16U];

static bk_bidi bidi_make(void) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    return bk_bidi_create(&arena, ROOM);
}

// The levels of the letters, one figure each.
static void levels_check(const bk_bidi *bidi, const char *expected) {
    uint32_t count = 0;
    for (uint32_t at = 0; at < bidi->bytes; at += 1) {
        if (bk_utf8_is_tail(bidi->text[at])) continue;
        TEST_CHECK(expected[count] != '\0');
        TEST_CHECK(bk_bidi_level(bidi, at) == (uint32_t)(expected[count] - '0'));
        count += 1;
    }
    TEST_CHECK(expected[count] == '\0');
}

static void line_check(const char *text, uint32_t base, const char *expected) {
    bk_bidi bidi = bidi_make();
    bk_bidi_open(&bidi, (const uint8_t *)text, (uint32_t)strlen(text), false);
    bk_bidi_resolve(&bidi, base);
    levels_check(&bidi, expected);
}

static void random_lines_equal_the_model(void) {
    test_random random = {.state = 41};
    static uint8_t actions[600];
    for (uint32_t round = 0; round < 6000; round += 1) {
        // Most lines are short, where each case is seen more often.
        const uint32_t count = 2U + (test_random_next(&random) % (round % 50U == 0 ? 598U : 24U));
        for (uint32_t at = 0; at < count; at += 1) {
            actions[at] = (uint8_t)test_random_next(&random);
        }
        bidi_model_run(actions, count);
    }
}

// The same, with more of what goes together: brackets inside of brackets, and isolates.
static void few_letters_equal_the_model(void) {
    test_random random = {.state = 42};
    static uint8_t actions[400];
    for (uint32_t round = 0; round < 6000; round += 1) {
        uint8_t some[6];
        for (uint32_t index = 0; index < sizeof(some); index += 1) {
            some[index] = (uint8_t)test_random_next(&random);
        }
        const uint32_t count = 2U + (test_random_next(&random) % (round % 20U == 0 ? 398U : 30U));
        for (uint32_t at = 0; at < count; at += 1) {
            actions[at] = some[test_random_next(&random) % sizeof(some)];
        }
        bidi_model_run(actions, count);
    }
}

static void lines_of_a_person(void) {
    line_check("abc", 0, "000");
    line_check("abc", 1, "222");
    line_check("ab אב cd", 0, "00011000");
    line_check("אב 12", 0, "11122");
    line_check("אב (cd)", 1, "1111221");
    // The blanks before a tab, and the tab, go with the line.
    line_check("אב \tאב", 0, "110011");
}

// `["א", "ב"]` keeps its order only if each word is apart from the others.
static void a_part_is_an_isolate(void) {
    const char *text = "\"א\", \"ב\"";
    line_check(text, 0, "01111110");
    bk_bidi bidi = bidi_make();
    bk_bidi_open(&bidi, (const uint8_t *)text, (uint32_t)strlen(text), false);
    bk_bidi_cut(&bidi, 4);
    bk_bidi_cut(&bidi, 6);
    bk_bidi_resolve(&bidi, 0);
    levels_check(&bidi, "23200232");
}

// U+202E turns the letters after it around, and can hide what a program does.
// A part that is too deep to be ordered starts with a letter that nobody sees, which goes with the
// one before the part.
static void a_part_that_is_too_deep(void) {
    static uint8_t text[(PAIRS_DEEP * 6U) + 8U];
    static _Alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t room[sizeof(text) * 12U];
    uint32_t bytes = 0;
    for (uint32_t pair = 0; pair < PAIRS_DEEP; pair += 1) {
        bytes += bk_utf8_write(0x202A, &text[bytes]);
        bytes += bk_utf8_write(0x2067, &text[bytes]);
    }
    const uint32_t letter = bytes;
    bytes += bk_utf8_write('a', &text[bytes]);
    const uint32_t part = bytes;
    bytes += bk_utf8_write(0x200B, &text[bytes]);
    const uint32_t alef = bytes;
    bytes += bk_utf8_write(0x05D0, &text[bytes]);
    bk_arena arena = bk_arena_open(room, sizeof(room));
    bk_bidi bidi = bk_bidi_create(&arena, sizeof(text));
    bk_bidi_open(&bidi, text, bytes, false);
    bk_bidi_cut(&bidi, part);
    bk_bidi_resolve(&bidi, 0);
    TEST_CHECK(bk_bidi_level(&bidi, letter) == BK_BIDI_DEPTH_MAX + 1U);
    TEST_CHECK(bk_bidi_level(&bidi, part) == BK_BIDI_DEPTH_MAX + 1U);
    TEST_CHECK(bk_bidi_level(&bidi, alef) == BK_BIDI_DEPTH_MAX);
}

static void what_is_shown_moves_nothing(void) {
    // NOLINTNEXTLINE(misc-misleading-bidirectional): it is what the test is about.
    const char *text = "a\xE2\x80\xAE"
                       "bc";
    line_check(text, 0, "0011");
    bk_bidi bidi = bidi_make();
    bk_bidi_open(&bidi, (const uint8_t *)text, (uint32_t)strlen(text), true);
    bk_bidi_resolve(&bidi, 0);
    levels_check(&bidi, "0000");
}

static bool is_needed(const char *text) {
    return bk_bidi_is_needed((const uint8_t *)text, (uint32_t)strlen(text));
}

static void most_texts_need_nothing(void) {
    TEST_CHECK(!is_needed(""));
    TEST_CHECK(!is_needed("int main(void) {\t}"));
    TEST_CHECK(!is_needed("\xC3\xA9 \xE4\xB8\xAD\xE6\x96\x87 \xF0\x9F\x98\x80"));
    TEST_CHECK(is_needed("// א"));
    TEST_CHECK(is_needed("\xD9\xA1")); // A number of Arabic.
    // NOLINTNEXTLINE(misc-misleading-bidirectional): the same letter.
    TEST_CHECK(is_needed("a\xE2\x80\xAE"));
}

// No letter from right to left has a first byte that is left behind.
static void every_letter_from_right_to_left_is_seen(void) {
    for (uint32_t point = 1; point <= 0x10FFFFU; point += 1) {
        if (point >= 0xD800U && point <= 0xDFFFU) continue;
        const bk_bidi_class kind = bk_bidi_classify(point);
        const bool is_right = kind == BK_BIDI_R || kind == BK_BIDI_AL || kind == BK_BIDI_AN ||
                              kind == BK_BIDI_RLE || kind == BK_BIDI_RLO || kind == BK_BIDI_RLI;
        uint8_t text[BK_UTF8_LETTER_BYTES_MAX];
        const uint32_t bytes = bk_utf8_write(point, text);
        TEST_CHECK(bk_bidi_is_needed(text, bytes) == is_right);
    }
}

static void the_first_strong_letter(void) {
    static const struct {
        uint32_t points[5];
        bool is_found;
        bool is_from_right;
    } all[] = {{{'1', '(', 0x05D0, 'a'}, true, true}, {{' ', 'a', 0x05D0}, true, false},
        {{0x2067, 0x05D0, 0x2069, 'a'}, true, false}, {{0x2067, 0x05D0}, false, false},
        {{0x2069, 0x0627}, true, true}, {{'1', '2'}, false, false}};
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        bk_bidi_seek seek = {.is_found = false};
        for (uint32_t at = 0; at < 5U && all[index].points[at] != 0; at += 1) {
            bk_bidi_seek_add(&seek, all[index].points[at]);
        }
        TEST_CHECK(seek.is_found == all[index].is_found);
        TEST_CHECK(seek.is_from_right == all[index].is_from_right);
    }
}

static void two_that_are_the_same_bracket(void) {
    bk_bidi_bracket left;
    bk_bidi_bracket right;
    TEST_CHECK(bk_bidi_bracket_find(0x2329, &left));
    TEST_CHECK(bk_bidi_bracket_find(0x3009, &right));
    TEST_CHECK(left.is_open && !right.is_open && left.key == right.key);
    TEST_CHECK(!bk_bidi_bracket_find('<', &left));
    TEST_CHECK(!bk_bidi_bracket_find(0x10FFFF, &left));
}

static void no_memory_is_nothing(void) {
    bk_arena arena = bk_arena_measure();
    const bk_bidi bidi = bk_bidi_create(&arena, 0);
    TEST_CHECK(arena.used_bytes == 0 && bidi.bytes_max == 0);
    (void)bk_bidi_create(&arena, ROOM);
    // With ASan there is something between two pieces.
    TEST_CHECK(arena.used_bytes >= ROOM_BYTES && arena.used_bytes < ROOM_BYTES + ROOM);
}

static void too_long(void) {
    static uint8_t text[ROOM + 1U];
    bk_bidi bidi = bidi_make();
    bk_bidi_open(&bidi, text, sizeof(text), false);
}

static void a_level_past_the_end(void) {
    bk_bidi bidi = bidi_make();
    bk_bidi_open(&bidi, (const uint8_t *)"a", 1, false);
    bk_bidi_resolve(&bidi, 0);
    (void)bk_bidi_level(&bidi, 1);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(too_long, "bytes <= own->bytes_max");
    TEST_CHECK_ASSERTS(a_level_past_the_end, "at < own->bytes");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_lines_equal_the_model),
        TEST_CASE(few_letters_equal_the_model),
        TEST_CASE(lines_of_a_person),
        TEST_CASE(a_part_is_an_isolate),
        TEST_CASE(a_part_that_is_too_deep),
        TEST_CASE(what_is_shown_moves_nothing),
        TEST_CASE(most_texts_need_nothing),
        TEST_CASE(every_letter_from_right_to_left_is_seen),
        TEST_CASE(the_first_strong_letter),
        TEST_CASE(two_that_are_the_same_bracket),
        TEST_CASE(no_memory_is_nothing),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
