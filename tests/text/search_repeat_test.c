// The search letter by letter against a simple version, with texts and patterns that repeat a short
// piece: there a mistake in a period skips a match. And how many letters it reads.
#include "text/search_repeat.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LETTERS_MAX 300U
#define ROUNDS 6000U

// Each letter, and the one that is the same in another case, which may have another size.
static const char *const forms[] = {
    "a", "A", "b", "B", "k", "\xE2\x84\xAA", "\xC3\xB1", "\xC3\x91", "s", "\xC5\xBF"};

typedef struct word {
    uint32_t letters[LETTERS_MAX]; // Of `forms`.
    uint32_t starts[LETTERS_MAX + 1U];
    char text[(4U * LETTERS_MAX) + 1U];
    uint32_t count;
} word;

static void word_add(word *self, uint32_t letter) {
    const size_t size = strlen(forms[letter]);
    TEST_CHECK(self->count < LETTERS_MAX);
    (void)memcpy(&self->text[self->starts[self->count]], forms[letter], size);
    self->letters[self->count] = letter;
    self->count += 1;
    self->starts[self->count] = self->starts[self->count - 1U] + (uint32_t)size;
    self->text[self->starts[self->count]] = '\0';
}

// A short piece, many times, and some letters that are others.
static void word_fill(
    word *self, test_random *random, const uint32_t *piece, uint32_t piece_count, uint32_t count) {
    const uint32_t one_in = 2U + (test_random_next(random) % 40U);
    const uint32_t from = test_random_next(random) % piece_count;
    self->count = 0;
    self->starts[0] = 0;
    while (self->count < count) {
        uint32_t letter = piece[(from + self->count) % piece_count];
        if (test_random_next(random) % one_in == 0) letter = test_random_next(random) % 4U;
        word_add(self, letter);
    }
}

static bool word_is_there(const word *text, const word *pattern, uint32_t at, bool ignores_case) {
    if (at + pattern->count > text->count) return false;
    for (uint32_t index = 0; index < pattern->count; index += 1) {
        const uint32_t one = text->letters[at + index];
        const uint32_t two = pattern->letters[index];
        const bool is_same = ignores_case ? one / 2U == two / 2U : one == two;
        if (!is_same) return false;
    }
    return true;
}

static uint32_t word_find(const word *text, const word *pattern, uint32_t from, bool ignores_case) {
    for (uint32_t at = from; at < text->count; at += 1) {
        if (word_is_there(text, pattern, at, ignores_case)) return at;
    }
    return text->count;
}

// Every match, in parts of some letters. Answers how many letters it read.
static uint64_t matches_check(
    const word *text, const word *pattern, bool ignores_case, uint32_t letters_max) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text->text, 4096);
    const bk_reader reader = bk_document_reader(document);
    const uint8_t *bytes = (const uint8_t *)pattern->text;
    const bk_search_repeat repeat = bk_search_repeat_of(
        bytes, pattern->starts[pattern->count], ignores_case);
    TEST_CHECK(repeat.letters == pattern->count);
    uint64_t letters = 0;
    const bk_search_try self = {.reader = &reader,
        .repeat = &repeat,
        .pattern = bytes,
        .end = text->starts[text->count],
        .ignores_case = ignores_case,
        .letters_read = &letters};
    bk_search_walk walk = {.at = BK_SEARCH_NOWHERE};
    uint32_t at = 0;
    uint32_t from = 0;
    while (at < self.end) {
        const uint32_t before = at;
        const uint32_t start = bk_search_repeat_next(&self, &walk, &at, letters_max);
        TEST_CHECK(at > before);
        if (start == BK_SEARCH_NOWHERE) continue;
        const uint32_t wanted = word_find(text, pattern, from, ignores_case);
        TEST_CHECK(wanted < text->count);
        TEST_CHECK(start == text->starts[wanted]);
        from = wanted + pattern->count;
        TEST_CHECK(at == text->starts[from]);
    }
    TEST_CHECK(word_find(text, pattern, from, ignores_case) == text->count);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return letters;
}

static void what_repeats_equals_a_simple_version(void) {
    static word text;
    static word pattern;
    test_random random = {.state = 672};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        uint32_t piece[5];
        const uint32_t piece_count = 1U + (test_random_next(&random) % 5U);
        const uint32_t kinds = 2U + (test_random_next(&random) % 9U);
        for (uint32_t index = 0; index < piece_count; index += 1) {
            piece[index] = test_random_next(&random) % kinds;
        }
        const uint32_t long_max = round % 4U == 0 ? 40U : 9U;
        word_fill(
            &pattern, &random, piece, piece_count, 1U + (test_random_next(&random) % long_max));
        word_fill(&text, &random, piece, piece_count,
            1U + (test_random_next(&random) % (LETTERS_MAX - 1U)));
        (void)matches_check(
            &text, &pattern, round % 2U == 0, 1U + (test_random_next(&random) % 50U));
    }
}

// However long it is, and with another letter in any place of it.
static void each_letter_is_read_a_few_times(void) {
    static word text;
    static word pattern;
    static const uint32_t pieces[][3] = {{0, 0, 0}, {0, 0, 2}, {0, 2, 4}};
    for (uint32_t which = 0; which < 3; which += 1) {
        for (uint32_t other = 0; other <= 60; other += 1) {
            text.count = 0;
            pattern.count = 0;
            for (uint32_t at = 0; at < LETTERS_MAX; at += 1)
                word_add(&text, pieces[which][at % 3U]);
            for (uint32_t at = 0; at < 60; at += 1) {
                word_add(&pattern, at == other ? 6U : pieces[which][at % 3U]);
            }
            const uint64_t letters = matches_check(&text, &pattern, other % 2U == 0, 7);
            TEST_CHECK(letters <= (uint64_t)5U * LETTERS_MAX);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_repeats_equals_a_simple_version),
        TEST_CASE(each_letter_is_read_a_few_times),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
