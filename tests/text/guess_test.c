#include "text/guess.h"

#include "base/result.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX 8192U
#define NODES_MAX 64U
#define TEXT_BYTES_MAX 4096U
#define LONG_LINES 10010U
#define LONG_BYTES (LONG_LINES * 4U)

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

static bk_guess guess_of(const json *record, const char *key) {
    const uint32_t list = json_member(record, 0, key);
    int64_t tab_size = 0;
    int64_t spaces = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, 0), &tab_size));
    TEST_CHECK(json_integer(record, json_item(record, list, 1), &spaces));
    return (bk_guess){.tab_size = (uint32_t)tab_size, .is_inserting_spaces = spaces == 1};
}

static bool guess_is(const bk_reader *reader, bk_guess usual, bk_guess expected) {
    const bk_guess guess = bk_guess_indentation(reader, usual);
    return guess.tab_size == expected.tab_size &&
           guess.is_inserting_spaces == expected.is_inserting_spaces;
}

// Each text whole, and then in pieces, which cut its lines.
static void the_guesses_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/guess.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    uint32_t failures = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        static char text[TEXT_BYTES_MAX];
        const uint32_t size = json_text(
            &record, json_member(&record, 0, "text"), text, TEXT_BYTES_MAX);
        TEST_CHECK(size < TEXT_BYTES_MAX);
        text[size] = '\0';
        const bk_guess usual = guess_of(&record, "usual");
        const bk_guess expected = guess_of(&record, "guess");
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, text, TEXT_BYTES_MAX);
        bk_reader reader = bk_document_reader(document);
        const bool is_right = guess_is(&reader, usual, expected);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
        document = app_document(&memory, "", TEXT_BYTES_MAX);
        for (uint32_t end = size; end > 0;) {
            uint32_t start = end > 3U ? end - 3U : 0U;
            while (start > 0 && ((uint8_t)text[start] & 0xC0U) == 0x80U) start -= 1;
            TEST_CHECK(end < TEXT_BYTES_MAX);
            text[end] = '\0';
            app_edit(document, 0, 0, &text[start]);
            end = start;
        }
        reader = bk_document_reader(document);
        if (!is_right || !guess_is(&reader, usual, expected)) {
            failures += 1;
            if (failures < 10) (void)fprintf(stderr, "another guess: %s", record_text);
        }
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count > 1500);
    TEST_CHECK(failures == 0);
}

// The lines after the first 10,000 say nothing: here they are the only ones with tabs.
static void only_the_first_lines_count(void) {
    static char text[LONG_BYTES + 1U];
    uint32_t size = 0;
    for (uint32_t line = 0; line < LONG_LINES; line += 1) {
        const char *piece = line < BK_GUESS_LINES_MAX ? "x\n" : "\tx\n";
        const uint32_t bytes = (uint32_t)strlen(piece);
        (void)memcpy(&text[size], piece, bytes + 1U);
        size += bytes;
    }
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, LONG_BYTES * 2U);
    const bk_guess usual = {.tab_size = 3, .is_inserting_spaces = true};
    bk_reader reader = bk_document_reader(document);
    TEST_CHECK(guess_is(&reader, usual, usual));
    // One line less before them, and the first of them counts.
    app_edit(document, 0, 2, "");
    reader = bk_document_reader(document);
    TEST_CHECK(guess_is(&reader, usual, (bk_guess){.tab_size = 3, .is_inserting_spaces = false}));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_guesses_of_monaco),
        TEST_CASE(only_the_first_lines_count),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
