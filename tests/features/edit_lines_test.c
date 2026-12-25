#include "features/edit_lines.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/edit_lines_model.h"
#include "features/edit_piece.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PIECES_MAX 4U
#define MEMORY_BYTES 8192U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];

static bk_edit_lines lines_open(uint32_t lines, uint32_t text_bytes) {
    const bk_edit_lines_limits limits = {
        .pieces = PIECES_MAX, .lines = lines, .text_bytes = text_bytes};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    return bk_edit_lines_create(&arena, &limits);
}

static bk_edit_piece piece_of(uint32_t start, uint32_t end, const char *text) {
    return (bk_edit_piece){.edit = {.start = {start},
                               .end = {end},
                               .text = {(const uint8_t *)text, (uint32_t)strlen(text)}}};
}

static bool line_is(const bk_edit_lines *lines, uint32_t line, const char *expected) {
    const bk_name text = bk_edit_lines_get(lines, line);
    return text.size == strlen(expected) && memcmp(text.text, expected, text.size) == 0;
}

static void one_edit(const char *text, bk_edit_piece piece, bk_edit_lines *lines) {
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    *lines = lines_open(8, 256);
    TEST_CHECK(bk_edit_lines_set(lines, &reader, &piece, 1));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void which_lines(void) {
    bk_edit_lines lines;
    one_edit("one\ntwo\nsix", piece_of(5, 6, "WW"), &lines);
    TEST_CHECK(lines.first == 1 && lines.old_count == 1 && lines.new_count == 1);
    TEST_CHECK(line_is(&lines, 0, "tWWo"));
    TEST_CHECK(lines.changes[0].start == 1 && lines.changes[0].end == 3);
    // A line that goes in after another one does not change it.
    one_edit("one\ntwo\nsix", piece_of(3, 3, "\nnew"), &lines);
    TEST_CHECK(lines.first == 1 && lines.old_count == 0 && lines.new_count == 1);
    TEST_CHECK(line_is(&lines, 0, "new"));
    // Nor does one that goes in before.
    one_edit("one\ntwo\nsix", piece_of(4, 4, "new\n"), &lines);
    TEST_CHECK(lines.first == 1 && lines.old_count == 0 && lines.new_count == 1);
    TEST_CHECK(line_is(&lines, 0, "new"));
    // A whole line goes out.
    one_edit("one\ntwo\nsix", piece_of(4, 8, ""), &lines);
    TEST_CHECK(lines.first == 1 && lines.old_count == 1 && lines.new_count == 0);
    one_edit("one\ntwo\nsix", piece_of(3, 7, ""), &lines);
    TEST_CHECK(lines.first == 1 && lines.old_count == 1 && lines.new_count == 0);
}

static void what_does_not_fit(void) {
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, "one\ntwo\nsix", 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_edit_lines lines = lines_open(2, 8);
    const bk_edit_piece two = piece_of(0, 3, "a\nb");
    TEST_CHECK(bk_edit_lines_set(&lines, &reader, &two, 1));
    const bk_edit_piece three = piece_of(0, 3, "a\nb\nc");
    TEST_CHECK(!bk_edit_lines_set(&lines, &reader, &three, 1));
    TEST_CHECK(lines.new_count == 0 && lines.old_count == 0);
    const bk_edit_piece many = piece_of(0, 3, "\n\n\n\n\n\n");
    TEST_CHECK(!bk_edit_lines_set(&lines, &reader, &many, 1));
    // What stays in the line counts too.
    const bk_edit_piece full = piece_of(3, 3, "12345");
    TEST_CHECK(bk_edit_lines_set(&lines, &reader, &full, 1));
    const bk_edit_piece longer = piece_of(3, 3, "123456");
    TEST_CHECK(!bk_edit_lines_set(&lines, &reader, &longer, 1));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void by_chance(void) {
    test_random random = {.state = 20261225};
    uint8_t data[128];
    for (uint32_t round = 0; round < 20000; round += 1) {
        const uint32_t size = test_random_next(&random) % (uint32_t)sizeof(data);
        for (uint32_t at = 0; at < size; at += 1) data[at] = (uint8_t)test_random_next(&random);
        edit_lines_model_play(data, size);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(which_lines),
        TEST_CASE(what_does_not_fit),
        TEST_CASE(by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
