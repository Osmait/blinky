#include "view/widths.h"

#include "base/arena.h"
#include "base/result.h"
#include "test.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LETTERS_MAX 200U
#define NAMES 300U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_widths[65536];

// What a list knows, without a table.
typedef struct model_letter {
    char text[8];
    bk_font font;
    uint32_t width;
    bool is_known;
} model_letter;

static model_letter letters[LETTERS_MAX];
static uint32_t letters_count;

static bk_widths widths_open(uint32_t letters_max) {
    bk_arena arena = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    return bk_widths_create(&arena, letters_max);
}

static bk_result width_set(
    bk_widths *widths, bk_font font, const char *text, uint32_t width, bool *is_other) {
    return bk_widths_set(
        widths, font, (const uint8_t *)text, (uint32_t)strlen(text), width, is_other);
}

static bk_width_state width_find(
    bk_widths *widths, bk_font font, const char *text, uint32_t *width) {
    return bk_widths_find(widths, font, (const uint8_t *)text, (uint32_t)strlen(text), width);
}

// One of 94 letters of ASCII, or one of Greek and Cyrillic, which have two bytes.
static void name_make(uint32_t name, char *text) {
    if (name < 94) {
        text[0] = (char)('!' + name);
        text[1] = 0;
        return;
    }
    const uint32_t point = 0x391U + (name - 94U);
    text[0] = (char)(0xC0U | (point >> 6U));
    text[1] = (char)(0x80U | (point & 0x3FU));
    text[2] = 0;
}

static model_letter *model_find(const char *text, bk_font font) {
    for (uint32_t at = 0; at < letters_count; at += 1) {
        if (letters[at].font == font && strcmp(letters[at].text, text) == 0) return &letters[at];
    }
    return NULL;
}

static model_letter *model_add(const char *text, bk_font font) {
    if (letters_count == LETTERS_MAX) return NULL;
    model_letter *letter = &letters[letters_count];
    *letter = (model_letter){.font = font};
    memcpy(letter->text, text, strlen(text) + 1U);
    letters_count += 1;
    return letter;
}

static void missing_check(const bk_widths *widths) {
    const bk_letter_width *missing = NULL;
    uint32_t count = 0;
    for (uint32_t at = 0; at < letters_count; at += 1) {
        if (letters[at].is_known) continue;
        missing = bk_widths_missing(widths, missing);
        TEST_CHECK(missing != NULL);
        TEST_CHECK(missing->font == (uint8_t)letters[at].font);
        TEST_CHECK(missing->bytes == strlen(letters[at].text));
        TEST_CHECK(memcmp(missing->text, letters[at].text, missing->bytes) == 0);
        count += 1;
    }
    TEST_CHECK(count == 0 || bk_widths_missing(widths, missing) == NULL);
    TEST_CHECK(widths->missing_count == count);
}

static void random_steps_are_as_in_a_list(void) {
    test_random random = {.state = 5};
    bk_widths widths = widths_open(LETTERS_MAX);
    letters_count = 0;
    uint32_t left_out = 0;
    for (uint32_t step = 0; step < 40000; step += 1) {
        char text[8];
        name_make((test_random_next(&random) >> 8U) % NAMES, text);
        const bk_font font = (bk_font)((test_random_next(&random) >> 8U) % BK_FONTS);
        const uint32_t kind = (test_random_next(&random) >> 8U) % 64U;
        model_letter *letter = model_find(text, font);
        uint32_t width = (test_random_next(&random) >> 8U) % 3U;
        if (kind == 0 && letters_count == LETTERS_MAX) {
            bk_widths_clear(&widths);
            letters_count = 0;
            left_out = 0;
        } else if (kind < 32) {
            bool is_other = false;
            const bk_result result = width_set(&widths, font, text, width, &is_other);
            const bool has_other = letter != NULL && letter->is_known && letter->width != width;
            TEST_CHECK(is_other == has_other);
            if (letter == NULL) letter = model_add(text, font);
            TEST_CHECK(result == (letter == NULL ? BK_LIMIT_REACHED : BK_OK));
            if (letter == NULL) continue;
            letter->is_known = true;
            letter->width = width;
        } else {
            const bk_width_state state = width_find(&widths, font, text, &width);
            if (letter == NULL && model_add(text, font) == NULL) {
                TEST_CHECK(state == BK_WIDTH_LEFT_OUT);
                left_out += 1;
            } else if (letter == NULL || !letter->is_known) {
                TEST_CHECK(state == BK_WIDTH_MISSING);
            } else {
                TEST_CHECK(state == BK_WIDTH_KNOWN);
                TEST_CHECK(width == letter->width);
            }
        }
        TEST_CHECK(widths.left_out == left_out);
        TEST_CHECK(widths.letters_count == letters_count);
        if (step % 16U == 0) missing_check(&widths);
    }
}

static void only_one_letter_has_a_width(void) {
    bk_widths widths = widths_open(8);
    bool is_other = false;
    static const char *const wrong[] = {"", "ab", " ", "\t", "\n", "\xFF", "\xE4\xBD"};
    for (uint32_t at = 0; at < sizeof(wrong) / sizeof(wrong[0]); at += 1) {
        TEST_CHECK(width_set(&widths, BK_FONT_NORMAL, wrong[at], 1, &is_other) == BK_INVALID);
    }
    TEST_CHECK(width_set(&widths, BK_FONT_NORMAL, "a", BK_WRAPPING_WIDTH_MAX + 1U, &is_other) ==
               BK_INVALID);
    TEST_CHECK(widths.letters_count == 0);
    static const char *const right[] = {
        "a", "e\xCC\x81", " \xCC\x81", "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"};
    for (uint32_t at = 0; at < sizeof(right) / sizeof(right[0]); at += 1) {
        TEST_CHECK(width_set(&widths, BK_FONT_NORMAL, right[at], at, &is_other) == BK_OK);
        uint32_t width = 99;
        TEST_CHECK(width_find(&widths, BK_FONT_NORMAL, right[at], &width) == BK_WIDTH_KNOWN);
        TEST_CHECK(width == at);
    }
}

// A letter with 30 accents is as one with the first 15.
static void a_long_letter_is_as_its_start(void) {
    bk_widths widths = widths_open(8);
    char text[80] = "e";
    for (uint32_t at = 0; at < 30; at += 1) memcpy(&text[1U + (at * 2U)], "\xCC\x81", 3);
    uint32_t width = 0;
    TEST_CHECK(width_find(&widths, BK_FONT_BOLD, text, &width) == BK_WIDTH_MISSING);
    const bk_letter_width *missing = bk_widths_missing(&widths, NULL);
    TEST_CHECK(missing->bytes == 31);
    TEST_CHECK(bk_widths_set(&widths, BK_FONT_BOLD, missing->text, missing->bytes, 7, &(bool){0}) ==
               BK_OK);
    TEST_CHECK(width_find(&widths, BK_FONT_BOLD, text, &width) == BK_WIDTH_KNOWN);
    TEST_CHECK(width == 7);
}

// The last ones that were asked for go, and the others are found as before.
static void the_last_ones_may_be_dropped(void) {
    bk_widths widths = widths_open(60);
    bool is_other = false;
    char text[8];
    uint32_t width = 0;
    for (uint32_t name = 80; name < 110; name += 1) {
        name_make(name, text);
        TEST_CHECK(width_set(&widths, BK_FONT_NORMAL, text, name, &is_other) == BK_OK);
    }
    for (uint32_t name = 60; name < 140; name += 1) {
        name_make(name, text);
        const bool fits = bk_widths_add(
            &widths, BK_FONT_NORMAL, (const uint8_t *)text, (uint32_t)strlen(text));
        TEST_CHECK(fits == (name < 110 + 10));
    }
    TEST_CHECK(widths.letters_count == 60 && widths.missing_count == 30);
    bk_widths_drop(&widths, 30);
    TEST_CHECK(widths.letters_count == 30 && widths.missing_count == 0);
    TEST_CHECK(widths.left_out == 0);
    TEST_CHECK(bk_widths_missing(&widths, NULL) == NULL);
    for (uint32_t name = 80; name < 110; name += 1) {
        name_make(name, text);
        TEST_CHECK(width_find(&widths, BK_FONT_NORMAL, text, &width) == BK_WIDTH_KNOWN);
        TEST_CHECK(width == name);
    }
    name_make(60, text);
    TEST_CHECK(width_find(&widths, BK_FONT_NORMAL, text, &width) == BK_WIDTH_MISSING);
}

static void the_widest_is_known_when_all_are(void) {
    bk_widths widths = widths_open(400);
    bool is_other = false;
    for (uint32_t name = 0; name < 94; name += 1) {
        TEST_CHECK(bk_widths_plain_widest(&widths, BK_FONT_ITALIC) == 0);
        char text[8];
        name_make(name, text);
        TEST_CHECK(
            width_set(&widths, BK_FONT_ITALIC, text, name == 40 ? 9 : 5, &is_other) == BK_OK);
        TEST_CHECK(
            width_set(&widths, BK_FONT_ITALIC, text, name == 40 ? 9 : 5, &is_other) == BK_OK);
    }
    TEST_CHECK(bk_widths_plain_widest(&widths, BK_FONT_ITALIC) == 9);
    TEST_CHECK(bk_widths_plain_widest(&widths, BK_FONT_NORMAL) == 0);
    bk_widths_clear(&widths);
    TEST_CHECK(width_set(&widths, BK_FONT_ITALIC, "a", 5, &is_other) == BK_OK);
    TEST_CHECK(widths.plain_count[BK_FONT_ITALIC] == 1);
    TEST_CHECK(bk_widths_plain_widest(&widths, BK_FONT_ITALIC) == 0);
}

// As every object, over an arena that only counts first.
static void it_asks_for_what_it_uses(void) {
    bk_arena measured = bk_arena_measure();
    (void)bk_widths_create(&measured, 100);
    TEST_CHECK(measured.used_bytes > 0);
    TEST_CHECK(measured.used_bytes <= sizeof(memory_of_widths));
    bk_arena arena = bk_arena_open(memory_of_widths, measured.used_bytes);
    const bk_widths widths = bk_widths_create(&arena, 100);
    TEST_CHECK(arena.used_bytes == measured.used_bytes);
    TEST_CHECK(widths.letters_max == 100);
}

static void han_make(uint32_t point, uint8_t *text) {
    text[0] = (uint8_t)(0xE0U | (point >> 12U));
    text[1] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
    text[2] = (uint8_t)(0x80U | (point & 0x3FU));
}

// All of them as wide as the first one, but one of each 50, and some that are not known.
static void letters_of_han_are_found_together(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_han[1U << 20U];
    bk_arena arena = bk_arena_open(memory_of_han, sizeof(memory_of_han));
    bk_widths widths = bk_widths_create(&arena, 8000);
    static uint8_t text[3U * 3000U];
    test_random random = {.state = 5};
    bool is_other = false;
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        for (uint32_t index = 0; index < 3000; index += 1) {
            // A bit before the first one and after the last one, too.
            const uint32_t point = 0x4DF0U + (test_random_next(&random) % 0x5230U);
            uint8_t *letter = &text[(size_t)index * 3U];
            han_make(point, letter);
            const uint32_t width = index % 50U == 49U ? 21U + turn : 20U;
            if (index % 70U != 69U) {
                TEST_CHECK(
                    bk_widths_set(&widths, BK_FONT_NORMAL, letter, 3, width, &is_other) == BK_OK);
            }
        }
        uint32_t together = 0;
        for (uint32_t index = 0; index < 3000; index += 1) {
            uint32_t each = 0;
            const uint32_t left = 3U * (3000U - index);
            const uint32_t count = bk_widths_han_run(
                &widths, &text[(size_t)index * 3U], left, 40, &each);
            TEST_CHECK(count <= 40);
            TEST_CHECK(index + count < 3000);
            together += count;
            for (uint32_t next = index; next < index + count; next += 1) {
                uint32_t width = 0;
                TEST_CHECK(bk_widths_find(&widths, BK_FONT_NORMAL, &text[(size_t)next * 3U], 3,
                               &width) == BK_WIDTH_KNOWN);
                TEST_CHECK(width == each);
            }
        }
        TEST_CHECK(together > 10000);
    }
    // In bold they are other ones, and after another font nothing is known.
    uint32_t each = 0;
    bk_widths_clear(&widths);
    TEST_CHECK(bk_widths_han_run(&widths, text, sizeof(text), 9, &each) == 0);
    han_make(0x5B57, text);
    han_make(0x5B57, &text[3]);
    TEST_CHECK(bk_widths_set(&widths, BK_FONT_BOLD, text, 3, 30, &is_other) == BK_OK);
    TEST_CHECK(bk_widths_han_run(&widths, text, 6, 9, &each) == 0);
    TEST_CHECK(bk_widths_set(&widths, BK_FONT_NORMAL, text, 3, 25, &is_other) == BK_OK);
    TEST_CHECK(bk_widths_han_run(&widths, text, 6, 9, &each) == 1);
    TEST_CHECK(each == 25);
    TEST_CHECK(bk_widths_set(&widths, BK_FONT_NORMAL, text, 3, 26, &is_other) == BK_OK);
    TEST_CHECK(bk_widths_han_run(&widths, text, 6, 9, &each) == 0);
}

static void the_letters_of_ascii_are_in_a_table(void) {
    bk_widths widths = widths_open(200);
    bool is_other = false;
    for (uint32_t letter = 0; letter < 128; letter += 1) {
        TEST_CHECK(bk_widths_plain(&widths, BK_FONT_ITALIC)[letter] == BK_WIDTH_UNKNOWN);
    }
    TEST_CHECK(width_set(&widths, BK_FONT_ITALIC, "a", 5, &is_other) == BK_OK);
    TEST_CHECK(width_set(&widths, BK_FONT_ITALIC, "a\xCC\x81", 9, &is_other) == BK_OK);
    TEST_CHECK(bk_widths_plain(&widths, BK_FONT_ITALIC)['a'] == 5);
    TEST_CHECK(bk_widths_plain(&widths, BK_FONT_NORMAL)['a'] == BK_WIDTH_UNKNOWN);
    bk_widths_clear(&widths);
    TEST_CHECK(bk_widths_plain(&widths, BK_FONT_ITALIC)['a'] == BK_WIDTH_UNKNOWN);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_steps_are_as_in_a_list),
        TEST_CASE(only_one_letter_has_a_width),
        TEST_CASE(a_long_letter_is_as_its_start),
        TEST_CASE(the_last_ones_may_be_dropped),
        TEST_CASE(the_widest_is_known_when_all_are),
        TEST_CASE(it_asks_for_what_it_uses),
        TEST_CASE(letters_of_han_are_found_together),
        TEST_CASE(the_letters_of_ascii_are_in_a_table),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
