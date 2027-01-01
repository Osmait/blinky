#include "text/graphemes.h"

#include "base/grapheme.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/letters.h"
#include "text/reader.h"
#include "text/spelled.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LETTERS 60U

// At least one letter of each class. The order makes flags, families and joined consonants common.
static const char *const letters[] = {"a", "\n", "\xE2\x80\x8B", "\xCC\x88", "\xE2\x80\x8C",
    "\xE2\x80\x8D", "\xE2\x80\x8D", "\xF0\x9F\x87\xA6", "\xF0\x9F\x87\xA6", "\xF0\x9F\x87\xA6",
    "\xD8\x80", "\xE0\xA4\x83", "\xE1\x84\x80", "\xE1\x85\xA0", "\xE1\x86\xA8", "\xEA\xB0\x80",
    "\xEA\xB0\x81", "\xF0\x9F\x98\x80", "\xF0\x9F\x98\x80", "\xE0\xA4\x95", "\xE0\xA4\x95",
    "\xE0\xA5\x8D", "\xE0\xA5\x8D", "\xF0\x91\xA8\xBA"};

// Where the graphemes start, always from the start of the text.
static void simple_starts(const uint8_t *text, uint32_t size, bool *starts) {
    bk_grapheme state = {.has_last = false};
    (void)memset(starts, 0, (size_t)size + 1U);
    starts[0] = true;
    starts[size] = true;
    uint32_t at = 0;
    while (at < size) {
        const uint32_t bytes = bk_utf8_letter_bytes(&text[at], size - at);
        uint8_t letter[BK_UTF8_LETTER_BYTES_MAX] = {0};
        (void)memcpy(letter, &text[at], bytes);
        if (bk_grapheme_next(&state, bk_utf8_point(letter))) starts[at] = true;
        at += bytes;
    }
}

static void places_check(const bk_document *document, const char *text) {
    const uint32_t size = (uint32_t)strlen(text);
    static bool starts[(LETTERS * 4U) + 1U];
    simple_starts((const uint8_t *)text, size, starts);
    const bk_reader reader = bk_document_reader(document);
    const bk_letters_source *source = spelled_source(text);
    uint32_t last = 0;
    uint32_t last_before = 0; // The one before `last`.
    for (uint32_t byte = 0; byte <= size; byte += 1) {
        if (!bk_reader_is_place(&reader, byte)) continue;
        if (starts[byte] && byte > 0) {
            TEST_CHECK(bk_grapheme_after(&reader, (bk_byte){last}).at == byte);
            last_before = last;
            last = byte;
        }
        TEST_CHECK(bk_grapheme_start(&reader, (bk_byte){byte}).at == last);
        TEST_CHECK(bk_grapheme_start_near(&reader, (bk_byte){byte}).at == last);
        TEST_CHECK(bk_grapheme_before_near(&reader, (bk_byte){byte}).at ==
                   bk_grapheme_before(&reader, (bk_byte){byte}).at);
        const uint32_t expected = starts[byte] ? last_before : last;
        TEST_CHECK(bk_grapheme_before(&reader, (bk_byte){byte}).at == expected);
        // The same for a text that is not of a document.
        const bk_letters here = bk_letters_open_text(source, 7, (bk_byte){byte});
        TEST_CHECK(bk_grapheme_start_at(&here).at == last);
        TEST_CHECK(bk_grapheme_before_at(&here).at == expected);
        const uint32_t after = bk_grapheme_after(&reader, (bk_byte){byte}).at;
        const bk_byte end = bk_grapheme_end(&reader, (bk_byte){byte});
        TEST_CHECK(end.at == bk_grapheme_after(&reader, (bk_byte){last}).at);
        TEST_CHECK(bk_grapheme_after_at(&here).at == after);
    }
    TEST_CHECK(bk_grapheme_after(&reader, (bk_byte){size}).at == size);
}

static void text_add(char *text, const char *added) {
    const size_t size = strlen(text);
    const size_t added_size = strlen(added);
    TEST_CHECK(size + added_size <= (size_t)LETTERS * 4U);
    (void)memcpy(&text[size], added, added_size + 1U);
}

static void any_place_equals_going_from_the_start(void) {
    test_random random = {.state = 3};
    for (uint32_t round = 0; round < 2000; round += 1) {
        char text[(LETTERS * 4U) + 1U] = {0};
        char last[(LETTERS * 4U) + 1U] = {0};
        const uint32_t count = test_random_next(&random) % LETTERS;
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t chosen = test_random_next(&random) %
                                    (uint32_t)(sizeof(letters) / sizeof(letters[0]));
            text_add(index < count / 2U ? text : last, letters[chosen]);
        }
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, text, 4096);
        const uint32_t middle = (uint32_t)strlen(text);
        if (last[0] != '\0') app_edit(document, middle, middle, last); // Another piece.
        text_add(text, last);
        places_check(document, text);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// 200,000 flags, or 200,000 accents over one letter. Each step ends, and the cursor moves.
static void a_text_made_on_purpose_has_a_limit(void) {
    static char text[800001];
    static const char *const parts[] = {"\xF0\x9F\x87\xA6", "\xCC\x88\xCC\x88"};
    for (uint32_t part = 0; part < 2; part += 1) {
        for (uint32_t at = 0; at < 800000; at += 1) text[at] = parts[part][at % 4U];
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, text, 1U << 20U);
        const bk_reader reader = bk_document_reader(document);
        const uint32_t before = bk_grapheme_before(&reader, (bk_byte){800000}).at;
        TEST_CHECK(before < 800000);
        TEST_CHECK(before + BK_GRAPHEME_LOOK_BYTES_MAX + 4U >= 800000);
        const uint32_t after = bk_grapheme_after(&reader, (bk_byte){0}).at;
        TEST_CHECK(after > 0);
        TEST_CHECK(after <= BK_GRAPHEME_LOOK_BYTES_MAX + 4U);
        // Near its start the place inside of a letter goes there, and far from it nobody knows.
        TEST_CHECK(bk_grapheme_start_near(&reader, (bk_byte){4}).at == 0);
        TEST_CHECK(bk_grapheme_start_near(&reader, (bk_byte){BK_GRAPHEME_NEAR_BYTES - 4U}).at <
                   BK_GRAPHEME_NEAR_BYTES - 4U);
        TEST_CHECK(bk_grapheme_start_near(&reader, (bk_byte){400004}).at == 400004);
        const uint32_t near = bk_grapheme_before_near(&reader, (bk_byte){400000}).at;
        TEST_CHECK(part == 0 ? near == 399992 : near < 400000);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(any_place_equals_going_from_the_start),
        TEST_CASE(a_text_made_on_purpose_has_a_limit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
