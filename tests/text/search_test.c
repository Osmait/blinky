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
static const uint8_t separators[] = "-\xC2\xBF";

typedef struct plain {
    char text[TEXT_BYTES_MAX + 8U];
    uint32_t size;
} plain;

// Whether the letter that starts or ends at a place is not of a word.
static bool plain_is_separator(const plain *text, uint32_t start) {
    const char letter = text->text[start];
    if (letter == '-' || letter == ' ' || letter == '\n') return true;
    return strncmp(&text->text[start], "\xC2\xBF", 2) == 0;
}

static bool plain_is_edge(const plain *text, uint32_t byte, const blk_search_options *options) {
    if (byte == 0 || byte == text->size) return true;
    if (options->is_apart && (byte == options->start.at || byte == options->end.at)) return true;
    uint32_t before = byte - 1U;
    while (((uint8_t)text->text[before] & 0xC0U) == 0x80U) before -= 1;
    return plain_is_separator(text, before) || plain_is_separator(text, byte);
}

// As `indexOf` in a loop: after a match, it goes on where it ends, also if it was not a word.
static bool plain_next(
    const plain *text, const blk_search_options *options, uint32_t *at, uint32_t *start) {
    const uint32_t size = options->pattern_bytes;
    while (*at + size <= options->end.at) {
        if (memcmp(&text->text[*at], options->pattern, size) != 0) {
            *at += 1;
            continue;
        }
        *start = *at;
        *at += size;
        if (options->separators == NULL) return true;
        if (plain_is_edge(text, *start, options) && plain_is_edge(text, *at, options)) return true;
    }
    return false;
}

static void plain_fill(plain *self, test_random *random, uint32_t size_max) {
    self->size = 0;
    const uint32_t goal = test_random_next(random) % size_max;
    const uint32_t kinds = 2U + (test_random_next(random) % 9U);
    while (self->size < goal) {
        const char *letter = letters[test_random_next(random) % kinds];
        const uint32_t size = (uint32_t)strlen(letter);
        (void)memcpy(&self->text[self->size], letter, size);
        self->size += size;
    }
    self->text[self->size] = '\0';
}

static blk_byte plain_place(const plain *self, uint32_t byte) {
    uint32_t place = byte;
    while (((uint8_t)self->text[place] & 0xC0U) == 0x80U) place -= 1;
    return (blk_byte){place};
}

static void search_check(const blk_reader *reader, const plain *text,
    const blk_search_options *options, uint32_t work_bytes) {
    blk_search search;
    TEST_CHECK(blk_search_open(reader, options, &search) == BLK_OK);
    uint32_t at = options->start.at;
    uint32_t start = 0;
    for (uint32_t step = 0; step < 4U * TEXT_BYTES_MAX; step += 1) {
        blk_match match;
        const blk_search_state state = blk_search_next(&search, work_bytes, &match);
        if (state == BLK_SEARCH_MORE) continue;
        const bool is_found = plain_next(text, options, &at, &start);
        TEST_CHECK(is_found == (state == BLK_SEARCH_FOUND));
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
        plain_fill(&text, &random, TEXT_BYTES_MAX - 8U);
        do plain_fill(&pattern, &random, round % 8U == 0 ? PATTERN_BYTES_MAX : 6U);
        while (pattern.size == 0);
        app_memory memory = {.allocations = 0};
        blk_document *document = app_document(&memory, text.text, 4096);
        // The same text again, in some places, so that there are many pieces.
        for (uint32_t cut = test_random_next(&random) % 40U; cut > 0 && text.size > 0; cut -= 1) {
            const blk_byte start = plain_place(&text, test_random_next(&random) % text.size);
            uint32_t end = start.at + 1U;
            while (((uint8_t)text.text[end] & 0xC0U) == 0x80U) end += 1;
            char letter[8] = "";
            (void)memcpy(letter, &text.text[start.at], end - start.at);
            app_edit(document, start.at, end, letter);
        }
        blk_byte start = plain_place(&text, test_random_next(&random) % (text.size + 1U));
        blk_byte end = plain_place(&text, test_random_next(&random) % (text.size + 1U));
        if (round % 2U == 0 || start.at > end.at) {
            start.at = 0;
            end.at = text.size;
        }
        const bool is_word = test_random_next(&random) % 2U == 0;
        const blk_search_options options = {
            .pattern = (const uint8_t *)pattern.text,
            .pattern_bytes = pattern.size,
            .separators = is_word ? separators : NULL,
            .separators_bytes = is_word ? sizeof(separators) - 1U : 0,
            .start = start,
            .end = end,
            .is_apart = test_random_next(&random) % 2U == 0,
        };
        const blk_reader reader = blk_document_reader(document);
        search_check(&reader, &text, &options, test_random_next(&random) % 60U);
        search_check(&reader, &text, &options, UINT32_MAX);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    }
}

static void what_comes_from_outside_is_checked(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "a\xC3\xB1", 4096);
    const blk_reader reader = blk_document_reader(document);
    static const struct {
        const char *pattern;
        uint32_t start;
        uint32_t end;
    } wrong[] = {{"", 0, 3}, {"\xC3", 0, 3}, {"a", 0, 2}, {"a", 2, 3}, {"a", 0, 4}, {"a", 1, 0}};
    for (uint32_t index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index += 1) {
        const blk_search_options options = {
            .pattern = (const uint8_t *)wrong[index].pattern,
            .pattern_bytes = (uint32_t)strlen(wrong[index].pattern),
            .start = {wrong[index].start},
            .end = {wrong[index].end},
        };
        blk_search search;
        TEST_CHECK(blk_search_open(&reader, &options, &search) == BLK_INVALID);
    }
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// Every place almost has the pattern. Each call has to stop soon, or the app would stop too.
static void a_call_does_not_work_more_than_it_was_told(void) {
    static char text[20001];
    static char pattern[2001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    (void)memset(pattern, 'a', sizeof(pattern) - 1U);
    pattern[1000] = 'b';
    app_memory memory = {.allocations = 0};
    // With a large limit the pieces are larger than the pattern.
    blk_document *document = app_document(&memory, text, 1U << 24U);
    const blk_reader reader = blk_document_reader(document);
    TEST_CHECK(blk_reader_chunk_after(&reader, (blk_byte){0}).size_bytes > 4000);
    const blk_search_options options = {
        .pattern = (const uint8_t *)pattern, .pattern_bytes = 2000, .start = {0}, .end = {20000}};
    blk_search search;
    TEST_CHECK(blk_search_open(&reader, &options, &search) == BLK_OK);
    uint32_t calls = 0;
    blk_match match;
    blk_search_state state = BLK_SEARCH_MORE;
    while (state == BLK_SEARCH_MORE) {
        const uint32_t at = search.at;
        state = blk_search_next(&search, 20000, &match);
        TEST_CHECK(search.at - at <= 20);
        calls += 1;
    }
    TEST_CHECK(state == BLK_SEARCH_END);
    TEST_CHECK(calls >= 900);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void open_without_a_place_for_it(void) {
    const blk_search_options options = {.pattern_bytes = 0};
    TEST_CHECK(blk_search_open(NULL, &options, NULL) == BLK_INVALID);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(open_without_a_place_for_it, "opened != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_match_equals_a_simple_version),
        TEST_CASE(what_comes_from_outside_is_checked),
        TEST_CASE(a_call_does_not_work_more_than_it_was_told),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
