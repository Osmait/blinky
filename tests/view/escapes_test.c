// What is kept of long lines against reading all of them, with random edits.
#include "view/escapes.h"

#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES 6U
#define LINE_BYTES 6000U
#define STEPS 4000U

static bk_escapes escapes;

static uint8_t byte_at(const bk_reader *reader, uint32_t at) {
    return bk_reader_chunk_after(reader, (bk_byte){at}).text[0];
}

// As `lineBreaksComputer` of Monaco: a quote somewhere, and the two letters somewhere.
static bool model_has(const bk_reader *reader, bk_line_bytes bytes) {
    static uint8_t line[LINES * LINE_BYTES * 2U];
    const uint32_t size = bytes.end - bytes.start;
    TEST_CHECK(size < sizeof(line));
    (void)bk_reader_copy(reader, (bk_byte){bytes.start}, line, size);
    line[size] = 0;
    return strchr((const char *)line, '"') != NULL && strstr((const char *)line, "\\n") != NULL;
}

static void follow(const bk_reader *reader, const bk_change *change) {
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    const uint32_t removed = change->end_old.of[BK_SUM_BREAKS] - line;
    const uint32_t added = change->end_new.of[BK_SUM_BREAKS] - line;
    if (removed > 0 || added > 0) {
        bk_escapes_lines_change(&escapes, line, removed, added);
        return;
    }
    const uint32_t start = bk_line_start(reader, (bk_line){line}).of[BK_SUM_BYTES];
    const bk_escapes_edit edit = {.line = line,
        .start = change->start.of[BK_SUM_BYTES] - start,
        .end_old = change->end_old.of[BK_SUM_BYTES] - start,
        .end_new = change->end_new.of[BK_SUM_BYTES] - start};
    bk_escapes_change(&escapes, &edit);
}

// Some place, and most times where something of the two is.
static uint32_t any_place(const bk_reader *reader, test_random *random) {
    const uint32_t size = bk_reader_end(reader).of[BK_SUM_BYTES];
    uint32_t place = test_random_next(random) % (size + 1U);
    if (test_random_next(random) % 3U == 0) return place;
    for (uint32_t tries = 0; tries < 3000 && place < size; tries += 1) {
        const uint8_t byte = byte_at(reader, place);
        if (byte == '"' || byte == '\\') return place + (test_random_next(random) % 2U);
        place += 1U;
    }
    return place < size ? place : size;
}

static void edit_once(bk_document *document, test_random *random) {
    static const char *const texts[] = {"", "", "", "\"", "\\", "n", "\\n", "x", "\n", "a\\nb\"c"};
    const bk_reader reader = bk_document_reader(document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const uint32_t start = any_place(&reader, random);
    const uint32_t left = size - start;
    const uint32_t bytes = test_random_next(random) % 3U;
    const char *text = texts[test_random_next(random) % (sizeof(texts) / sizeof(texts[0]))];
    const blk_edit edit = {.start = start,
        .end = start + (bytes < left ? bytes : left),
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    const bk_reader after = bk_document_reader(document);
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        follow(&after, &document->changes[index]);
    }
}

static void random_edits(void) {
    static char text[(LINES * LINE_BYTES) + 1U];
    (void)memset(text, 'a', sizeof(text) - 1U);
    for (uint32_t line = 1; line < LINES; line += 1) {
        text[(size_t)line * LINE_BYTES] = '\n';
    }
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 1U << 22U);
    test_random random = {.state = 31};
    bk_escapes_clear(&escapes);
    uint32_t with = 0;
    for (uint32_t step = 0; step < STEPS; step += 1) {
        edit_once(document, &random);
        const bk_reader reader = bk_document_reader(document);
        // Not each line after each edit: what is waiting to be read adds up.
        for (uint32_t line = 0; line < bk_line_count(&reader); line += 1) {
            if (test_random_next(&random) % 4U != 0) continue;
            const bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){line});
            const bool has = bk_escapes_has(&escapes, &reader, line, bytes);
            TEST_CHECK(has == model_has(&reader, bytes));
            TEST_CHECK(has == bk_escapes_has(NULL, &reader, line, bytes));
            with += has ? 1U : 0U;
        }
    }
    TEST_CHECK(with > 100);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// A key in a line that was read looks at the letters next to it, and at nothing else.
static void only_what_changed_is_read(void) {
    bk_escapes_clear(&escapes);
    escapes.lines[0] = (bk_escapes_line){
        .line = 3, .quote = 10, .escape = UINT32_MAX, .is_used = true};
    const bk_escapes_edit after = {.line = 3, .start = 500, .end_old = 500, .end_new = 501};
    bk_escapes_change(&escapes, &after);
    TEST_CHECK(escapes.lines[0].quote == 10);
    TEST_CHECK(escapes.lines[0].from == 499 && escapes.lines[0].to == 502);
    const bk_escapes_edit before = {.line = 3, .start = 2, .end_old = 3, .end_new = 7};
    bk_escapes_change(&escapes, &before);
    TEST_CHECK(escapes.lines[0].quote == 14);
    TEST_CHECK(escapes.lines[0].from == 1 && escapes.lines[0].to == 506);
    // What nobody asked for yet waits together, also with something in the middle.
    const bk_escapes_edit far = {.line = 3, .start = 800, .end_old = 800, .end_new = 802};
    bk_escapes_change(&escapes, &far);
    TEST_CHECK(escapes.lines[0].from == 1 && escapes.lines[0].to == 803);
    const bk_escapes_edit over = {.line = 3, .start = 14, .end_old = 15, .end_new = 14};
    bk_escapes_change(&escapes, &over);
    TEST_CHECK(escapes.lines[0].from == 0 && escapes.lines[0].to == UINT32_MAX);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_edits),
        TEST_CASE(only_what_changed_is_read),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
