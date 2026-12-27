#include "text/search.h"

#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES_MAX 400U
#define PATTERN_BYTES_MAX 24U

// Few letters, so that there are many matches. The last ones are not of a word.
static const char *const letters[] = {
    "a", "b", "ab", "aab", "\xC3\xB1", "\xF0\x9F\x98\x80", "-", " ", "\n", "\xC2\xBF"};
// Letters that are the same in another case, some of them with another size.
static const char *const forms[] = {"a", "A", "b", "B", "k", "K", "\xE2\x84\xAA", "s", "S",
    "\xC5\xBF", "\xC3\xB1", "\xC3\x91", "\xC3\x9F", "\xE1\xBA\x9E", "\xE2\xB1\xA5", "\xC8\xBA",
    "\xCE\xB8", "\xCF\x91", "\xCE\x98", "\xCF\xB4", "-", "\n", "\xF0\x90\x90\x80",
    "\xF0\x90\x90\xA8"};
// The first one of `forms` that is the same letter.
static const uint8_t forms_same[] = {
    0, 0, 2, 2, 4, 4, 4, 7, 7, 7, 10, 10, 12, 12, 14, 14, 16, 16, 16, 16, 20, 21, 22, 22};
#define FORMS ((uint32_t)(sizeof(forms) / sizeof(forms[0])))

static const uint8_t separators[] = "-\xC2\xBF";

typedef struct plain {
    char text[TEXT_BYTES_MAX + 8U];
    uint32_t size;
} plain;

// Whether the letter that starts at a place is not of a word. A line break only ends one from
// outside of the match.
static bool plain_is_separator(const plain *text, uint32_t start, bool is_inside) {
    const char letter = text->text[start];
    if (letter == '\n') return !is_inside;
    if (letter == '-' || letter == ' ') return true;
    return strncmp(&text->text[start], "\xC2\xBF", 2) == 0;
}

static bool plain_is_edge(
    const plain *text, uint32_t byte, const bk_search_options *options, bool is_end) {
    if (byte == 0 || byte == text->size) return true;
    if (options->is_start_apart && byte == options->start.at) return true;
    if (options->is_end_apart && byte == options->end.at) return true;
    uint32_t before = byte - 1U;
    while (((uint8_t)text->text[before] & 0xC0U) == 0x80U) before -= 1;
    return plain_is_separator(text, before, is_end) || plain_is_separator(text, byte, !is_end);
}

static uint32_t plain_case(const char *text, uint32_t *size) {
    for (uint32_t index = 0; index < FORMS; index += 1) {
        *size = (uint32_t)strlen(forms[index]);
        if (strncmp(text, forms[index], *size) == 0) return forms_same[index];
    }
    TEST_CHECK(false); // Another letter.
    return 0;
}

// How many bytes the match at a place has, letter by letter, or zero.
static uint32_t plain_match(const plain *text, const bk_search_options *options, uint32_t at) {
    if (!options->ignores_case) {
        const uint32_t size = options->pattern_bytes;
        const bool fits = at + size <= options->end.at;
        return fits && memcmp(&text->text[at], options->pattern, size) == 0 ? size : 0;
    }
    if (((uint8_t)text->text[at] & 0xC0U) == 0x80U) return 0;
    uint32_t end = at;
    for (uint32_t letter = 0; letter < options->pattern_bytes;) {
        if (end >= options->end.at) return 0;
        uint32_t size = 0;
        uint32_t wanted_size = 0;
        const uint32_t wanted = plain_case((const char *)&options->pattern[letter], &wanted_size);
        if (plain_case(&text->text[end], &size) != wanted) return 0;
        end += size;
        letter += wanted_size;
    }
    return end <= options->end.at ? end - at : 0;
}

// As `indexOf` in a loop: after a match, it goes on where it ends, also if it was not a word.
static bool plain_next(
    const plain *text, const bk_search_options *options, uint32_t *at, uint32_t *start) {
    while (*at < options->end.at) {
        const uint32_t size = plain_match(text, options, *at);
        if (size == 0) {
            *at += 1;
            continue;
        }
        *start = *at;
        *at += size;
        if (options->separators == NULL) return true;
        const bool is_word = plain_is_edge(text, *start, options, false) &&
                             plain_is_edge(text, *at, options, true);
        if (is_word) return true;
    }
    return false;
}

static void plain_fill(plain *self, test_random *random, uint32_t size_max, bool has_cases) {
    self->size = 0;
    const uint32_t goal = test_random_next(random) % size_max;
    const uint32_t kinds = 2U + (test_random_next(random) % 9U);
    const uint32_t first = test_random_next(random) % (FORMS - 2U);
    while (self->size < goal) {
        const uint32_t any = test_random_next(random) % kinds;
        const char *letter = has_cases ? forms[(first + any) % FORMS] : letters[any];
        const uint32_t size = (uint32_t)strlen(letter);
        (void)memcpy(&self->text[self->size], letter, size);
        self->size += size;
    }
    self->text[self->size] = '\0';
}

static bk_byte plain_place(const plain *self, uint32_t byte) {
    uint32_t place = byte;
    while (((uint8_t)self->text[place] & 0xC0U) == 0x80U) place -= 1;
    return (bk_byte){place};
}

static void search_check(const bk_reader *reader, const plain *text,
    const bk_search_options *options, uint32_t work_bytes, bool is_careful) {
    bk_search search;
    TEST_CHECK(bk_search_open(reader, options, &search) == BK_OK);
    if (is_careful) bk_search_careful(&search);
    uint32_t at = options->start.at;
    uint32_t start = 0;
    for (uint32_t step = 0; step < 4U * TEXT_BYTES_MAX; step += 1) {
        bk_match match;
        const bk_search_state state = bk_search_next(&search, work_bytes, &match);
        if (state == BK_SEARCH_MORE) continue;
        const bool is_found = plain_next(text, options, &at, &start);
        TEST_CHECK(is_found == (state == BK_SEARCH_FOUND));
        if (!is_found) return;
        TEST_CHECK(match.start.at == start);
        TEST_CHECK(match.end.at == at);
    }
    TEST_CHECK(false); // It never ended.
}

static void every_match_equals_a_simple_version(void) {
    test_random random = {.state = 4};
    for (uint32_t round = 0; round < 4000; round += 1) {
        plain text;
        plain pattern;
        const bool ignores_case = round % 3U == 0;
        plain_fill(&text, &random, TEXT_BYTES_MAX - 8U, ignores_case);
        do {
            plain_fill(&pattern, &random, round % 8U == 0 ? PATTERN_BYTES_MAX : 6U, ignores_case);
        } while (pattern.size == 0);
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, text.text, 4096);
        // The same text again, in some places, so that there are many pieces.
        for (uint32_t cut = test_random_next(&random) % 40U; cut > 0 && text.size > 0; cut -= 1) {
            const bk_byte start = plain_place(&text, test_random_next(&random) % text.size);
            uint32_t end = start.at + 1U;
            while (((uint8_t)text.text[end] & 0xC0U) == 0x80U) end += 1;
            char letter[8] = "";
            (void)memcpy(letter, &text.text[start.at], end - start.at);
            app_edit(document, start.at, end, letter);
        }
        bk_byte start = plain_place(&text, test_random_next(&random) % (text.size + 1U));
        bk_byte end = plain_place(&text, test_random_next(&random) % (text.size + 1U));
        if (round % 2U == 0 || start.at > end.at) {
            start.at = 0;
            end.at = text.size;
        }
        const bool is_word = test_random_next(&random) % 2U == 0;
        const bk_search_options options = {
            .pattern = (const uint8_t *)pattern.text,
            .pattern_bytes = pattern.size,
            .ignores_case = ignores_case,
            .separators = is_word ? separators : NULL,
            .separators_bytes = is_word ? sizeof(separators) - 1U : 0,
            .start = start,
            .end = end,
            .is_start_apart = test_random_next(&random) % 2U == 0,
            .is_end_apart = test_random_next(&random) % 2U == 0,
        };
        const bk_reader reader = bk_document_reader(document);
        search_check(&reader, &text, &options, test_random_next(&random) % 60U, false);
        search_check(&reader, &text, &options, UINT32_MAX, false);
        search_check(&reader, &text, &options, test_random_next(&random) % 60U, true);
        search_check(&reader, &text, &options, UINT32_MAX, true);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

static void what_comes_from_outside_is_checked(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\xC3\xB1", 4096);
    const bk_reader reader = bk_document_reader(document);
    static const struct {
        const char *pattern;
        uint32_t start;
        uint32_t end;
    } wrong[] = {{"", 0, 3}, {"\xC3", 0, 3}, {"a", 0, 2}, {"a", 2, 3}, {"a", 0, 4}, {"a", 1, 0}};
    for (uint32_t index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index += 1) {
        const bk_search_options options = {
            .pattern = (const uint8_t *)wrong[index].pattern,
            .pattern_bytes = (uint32_t)strlen(wrong[index].pattern),
            .start = {wrong[index].start},
            .end = {wrong[index].end},
        };
        bk_search search;
        TEST_CHECK(bk_search_open(&reader, &options, &search) == BK_INVALID);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Every place almost has the pattern. Each call has to stop soon, or the app would stop too: after
// the work that it was told, it ends the place where it is. And all of them together read the text
// a few times, and not once for each letter of the pattern (#672).
#define TOLD_BYTES 20000U
#define PLACE_LETTERS 2000U // What one place may read of the pattern, or twice as much.

static void a_call_does_not_work_more_than_it_was_told(void) {
    static char text[20001];
    static char pattern[2001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    (void)memset(pattern, 'a', sizeof(pattern) - 1U);
    pattern[1000] = 'b';
    app_memory memory = {.allocations = 0};
    // With a large limit the pieces are larger than the pattern.
    bk_document *document = app_document(&memory, text, 1U << 24U);
    const bk_reader reader = bk_document_reader(document);
    TEST_CHECK(bk_reader_chunk_after(&reader, (bk_byte){0}).size_bytes > 4000);
    const bk_search_options options = {
        .pattern = (const uint8_t *)pattern, .pattern_bytes = 2000, .start = {0}, .end = {20000}};
    bk_search search;
    TEST_CHECK(bk_search_open(&reader, &options, &search) == BK_OK);
    uint32_t calls = 0;
    bk_match match;
    bk_search_state state = BK_SEARCH_MORE;
    while (state == BK_SEARCH_MORE) {
        const uint64_t before = search.done_bytes;
        state = bk_search_next(&search, TOLD_BYTES, &match);
        TEST_CHECK(search.done_bytes - before <= TOLD_BYTES + (2U * 32U * PLACE_LETTERS));
        calls += 1;
    }
    TEST_CHECK(state == BK_SEARCH_END);
    TEST_CHECK(calls >= 10 && calls <= 300);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static uint32_t calls_of(const char *text, const char *pattern, bool ignores_case) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 1U << 24U);
    const bk_reader reader = bk_document_reader(document);
    const bk_search_options options = {.pattern = (const uint8_t *)pattern,
        .pattern_bytes = (uint32_t)strlen(pattern),
        .ignores_case = ignores_case,
        .start = {0},
        .end = {(uint32_t)strlen(text)}};
    bk_search search;
    TEST_CHECK(bk_search_open(&reader, &options, &search) == BK_OK);
    uint32_t calls = 1;
    bk_match match;
    while (bk_search_next(&search, 65536, &match) == BK_SEARCH_MORE) calls += 1;
    TEST_CHECK(search.options.end.at - search.at < search.bytes_min);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return calls;
}

// Places that only have the first letter and the last one of the pattern are a few steps, however
// long it is (#571). And they are some, however short it is: a call took fifty times what it says.
static void the_work_is_what_is_compared(void) {
    static char text[60001];
    static char pattern[16001];
    (void)memset(text, 'x', sizeof(text) - 1U);
    (void)memset(pattern, 'y', sizeof(pattern) - 1U);
    for (size_t at = 0; at < sizeof(text) - 1U; at += 10) text[at] = 'a';
    pattern[0] = 'a';
    pattern[sizeof(pattern) - 2U] = 'x';
    for (uint32_t ignores_case = 0; ignores_case < 2; ignores_case += 1) {
        const uint32_t calls = calls_of(text, pattern, ignores_case == 1);
        TEST_CHECK(calls > 1 && calls < 32); // It was more than a thousand.
        (void)memset(text, 'a', sizeof(text) - 1U);
        TEST_CHECK(calls_of(text, "aba", ignores_case == 1) > 100); // It was four.
        (void)memset(text, 'x', sizeof(text) - 1U);
        for (size_t at = 0; at < sizeof(text) - 1U; at += 10) text[at] = 'a';
    }
}

static void open_without_a_place_for_it(void) {
    const bk_search_options options = {.pattern_bytes = 0};
    TEST_CHECK(bk_search_open(NULL, &options, NULL) == BK_INVALID);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(open_without_a_place_for_it, "opened != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_match_equals_a_simple_version),
        TEST_CASE(what_comes_from_outside_is_checked),
        TEST_CASE(a_call_does_not_work_more_than_it_was_told),
        TEST_CASE(the_work_is_what_is_compared),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
