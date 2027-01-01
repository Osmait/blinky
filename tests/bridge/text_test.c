// The places of a language against a slow and simple model: a list of where each letter starts.
#include "bridge/bridge.h"
#include "help.h"
#include "odd.h"
#include "test.h"

#include <blinky.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 400U
#define ROUNDS 300U

// What a letter that starts with this byte counts, written in another way than in the bridge.
static uint32_t letter_counts(uint8_t first, uint32_t counts) {
    const uint32_t bytes = first < 0x80U ? 1U : first < 0xE0U ? 2U : first < 0xF0U ? 3U : 4U;
    if (counts == BLK_BRIDGE_COUNTS_BYTES) return bytes;
    return counts == BLK_BRIDGE_COUNTS_UNITS && bytes == 4U ? 2U : 1U;
}

static uint32_t letter_bytes(uint8_t first) {
    return letter_counts(first, BLK_BRIDGE_COUNTS_BYTES);
}

static bool is_good(uint32_t counts, uint32_t bytes, uint32_t past) {
    return past == 0 || (counts == BLK_BRIDGE_COUNTS_BYTES && past == bytes);
}

// Every place of the text, also the ones inside of a letter and the one after the end.
static void places_check(const blk_bridge_text *text, const uint8_t *bytes, uint32_t count) {
    uint64_t place = 0;
    uint32_t at = 0;
    while (at < count) {
        const uint32_t width = letter_counts(bytes[at], text->counts);
        for (uint32_t past = 0; past < width; past += 1) {
            uint64_t byte = UINT64_MAX;
            const blk_result result = blk_bridge_text_byte(text, place + past, &byte);
            TEST_CHECK((result == BLK_OK) == is_good(text->counts, width, past));
            if (result == BLK_OK) TEST_CHECK(byte == at);
            const blk_piece piece = {.text = bytes, .text_bytes = count};
            uint32_t of_string = 0;
            const uint32_t asked = (uint32_t)place + past;
            const bool is_there = blk_bridge_count_byte(piece, text->counts, asked, &of_string);
            // In bytes each byte is a place of a string: the text is who refuses it.
            const bool is_byte = text->counts == BLK_BRIDGE_COUNTS_BYTES;
            TEST_CHECK(is_there == (past == 0 || is_byte));
            if (past == 0) TEST_CHECK(of_string == at);
        }
        uint64_t again = 0;
        TEST_CHECK(blk_bridge_text_count(text, at, &again) == BLK_OK && again == place);
        place += width;
        at += letter_bytes(bytes[at]);
    }
    uint64_t byte = 0;
    TEST_CHECK(blk_bridge_text_byte(text, place, &byte) == BLK_OK && byte == count);
    TEST_CHECK(blk_bridge_text_byte(text, place + 1U, &byte) == BLK_INVALID);
    TEST_CHECK(blk_bridge_text_byte(text, UINT64_MAX, &byte) == BLK_INVALID);
    TEST_CHECK(blk_bridge_count(bytes, count, text->counts) == place);
}

static void places_are_as_the_model(void) {
    test_random random = {.state = 1};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[TEXT_MAX + 1U] = "";
        const uint32_t pieces = 1U + test_random_next(&random) % 12U;
        const uint32_t made = odd_make(&random, pieces, (uint8_t *)text, TEXT_MAX);
        text[made] = '\0';
        if (strlen(text) != made) continue; // An odd text may have a zero.
        blk_bridge_document *document = document_of(text, "c", round % 3U);
        enter(document);
        // One that was not UTF-8 is another text now, and all the line breaks are `\n`.
        const blk_bridge_text own = blk_bridge_document_text(document);
        const uint32_t bytes = (uint32_t)blk_text_end(own.text).byte;
        blk_bridge_bytes copy = {.used = 0};
        TEST_CHECK(blk_bridge_bytes_grow(&copy, bytes + 1U));
        blk_bridge_text_copy(&own, (blk_range){.end = bytes}, copy.items);
        places_check(&own, copy.items, bytes);
        blk_bridge_bytes_free(&copy);
        TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    }
    memory_is_back();
}

static void a_part_is_whole_letters(void) {
    blk_bridge_document *document = document_of(
        "a\xF0\x9F\x98\x80 b", "c", BLK_BRIDGE_COUNTS_UNITS);
    enter(document);
    const blk_bridge_text text = blk_bridge_document_text(document);
    blk_range range = {.start = 0};
    TEST_CHECK(blk_bridge_text_range(&text, 1, 3, &range) == BLK_OK);
    TEST_CHECK(range.start == 1U && range.end == 5U);
    TEST_CHECK(blk_bridge_text_range(&text, 1, 2, &range) == BLK_INVALID);
    TEST_CHECK(blk_bridge_text_range(&text, 3, 1, &range) == BLK_INVALID);
    TEST_CHECK(blk_bridge_text_line(&text, 0, &range) == BLK_OK);
    TEST_CHECK(range.start == 0 && range.end == 5U);
    TEST_CHECK(blk_bridge_text_line(&text, 1, &range) == BLK_INVALID);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static void a_search_finds_places(void) {
    blk_bridge_document *document = document_of(
        "\xC3\xB1 one One\nbone\n", "c", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    const blk_bridge_text text = blk_bridge_document_text(document);
    blk_bridge_bytes found = {.used = 0};
    TEST_CHECK(blk_bridge_text_search(&text, piece_of("one"), 0, &found) == BLK_OK);
    const blk_range *ranges = (const blk_range *)(const void *)found.items;
    TEST_CHECK(found.used == 2U * sizeof(blk_range));
    TEST_CHECK(ranges[0].start == 2U && ranges[1].start == 11U && ranges[1].end == 14U);
    found.used = 0;
    const uint32_t all = BLK_BRIDGE_SEARCH_IGNORES_CASE | BLK_BRIDGE_SEARCH_WHOLE_WORDS;
    TEST_CHECK(blk_bridge_text_search(&text, piece_of("ONE"), all, &found) == BLK_OK);
    TEST_CHECK(found.used == 2U * sizeof(blk_range));
    TEST_CHECK(ranges[0].start == 2U && ranges[1].start == 6U);
    TEST_CHECK(blk_bridge_text_search(&text, piece_of(""), 0, &found) == BLK_INVALID);
    blk_bridge_bytes_free(&found);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void a_position_is_exact(void) {
    // U+1F600 has two units of UTF-16.
    blk_bridge_document *document = document_of(
        "a\xF0\x9F\x98\x80\nb", "plaintext", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    const blk_bridge_text text = blk_bridge_document_text(document);
    static const struct {
        blk_position position;
        bool is_there;
        uint64_t place;
    } cases[] = {{{0, 0}, true, 0}, {{0, 1}, true, 1}, {{0, 2}, false, 0}, {{0, 3}, true, 2},
        {{0, 4}, false, 0}, {{1, 1}, true, 4}, {{2, 0}, false, 0}};
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        uint64_t place = 0;
        const blk_result result = blk_bridge_text_position_find(
            &text, cases[index].position, BLK_ENCODING_UTF16, &place);
        TEST_CHECK(result == (cases[index].is_there ? BLK_OK : BLK_INVALID));
        TEST_CHECK(place == cases[index].place);
    }
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(places_are_as_the_model),
        TEST_CASE(a_part_is_whole_letters), TEST_CASE(a_search_finds_places),
        TEST_CASE(a_position_is_exact)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
