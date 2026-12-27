#include "language/indents.h"

#include "blinky.h"
#include "blinky_grammars.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "language/heads.h"
#include "language/indents_model.h"
#include "rules/grammar.h"
#include "rules/pattern.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define ACTIONS 1024U
#define SEEDS 300U
#define MEMORY_BYTES (1U << 20U)
#define LINES_MAX 4096U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_indents[MEMORY_BYTES];
static uint8_t actions[ACTIONS];
static char long_text[2U * BK_HEAD_BLANKS_MAX];

static bk_indents indents_open(void) {
    const bk_indents_limits limits = {.lines_max = LINES_MAX,
        .line_bytes_max = BK_HEAD_BLANKS_MAX,
        .pattern_ways_max = 256,
        .pattern_marks_words = 1024};
    bk_arena measure = bk_arena_measure();
    (void)bk_indents_create(&measure, &limits);
    bk_arena arena = bk_arena_open(memory_of_indents, sizeof(memory_of_indents));
    bk_indents indents = bk_indents_create(&arena, &limits);
    TEST_CHECK(arena.used_bytes == measure.used_bytes);
    TEST_CHECK(indents.document == NULL);
    return indents;
}

static void head_check(bk_indents *indents, uint32_t line, bk_head_kind kind, uint32_t depth) {
    const bk_reader reader = bk_document_reader(indents->document);
    const bk_head head = bk_indents_at(indents, &reader, (bk_line){line});
    TEST_CHECK(head.kind == kind);
    TEST_CHECK(head.depth == depth);
}

static void test_each_line_is_as_deep_as_its_blanks(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\n  b\n \tc\n\t d\n   \n\n#region", 4096);
    bk_indents indents = indents_open();
    const bk_indents_rules rules = {.tab_size = 4};
    TEST_CHECK(bk_indents_attach(&indents, document, &rules) == BK_OK);
    // The same before the lines are known and after it.
    for (uint32_t round = 0; round < 2; round += 1) {
        head_check(&indents, 0, BK_HEAD_TEXT, 0);
        head_check(&indents, 1, BK_HEAD_TEXT, 2);
        head_check(&indents, 2, BK_HEAD_TEXT, 4);
        head_check(&indents, 3, BK_HEAD_TEXT, 5);
        head_check(&indents, 4, BK_HEAD_BLANK, 0);
        head_check(&indents, 5, BK_HEAD_BLANK, 0);
        head_check(&indents, 6, BK_HEAD_TEXT, 0);
        TEST_CHECK(bk_indents_step(&indents) == (round == 0));
    }
    bk_indents_detach(&indents);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// `getIndentLevel` of `model.line.test.ts`. A line without letters is -1 there and blank here.
static void test_lines_are_as_deep_as_in_monaco(void) {
    static const char text[] = "\n \n   \t\nHello\n Hello\n   Hello\n\tHello\n \tHello\n  \tHello\n"
                               "   \tHello\n    \tHello\n     \tHello\n\t Hello\n\t \tHello";
    static const uint32_t depths[] = {0, 1, 3, 4, 4, 4, 4, 8, 8, 5, 8};
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    bk_indents indents = indents_open();
    const bk_indents_rules rules = {.tab_size = 4};
    TEST_CHECK(bk_indents_attach(&indents, document, &rules) == BK_OK);
    for (uint32_t line = 0; line < 3U; line += 1) head_check(&indents, line, BK_HEAD_BLANK, 0);
    for (uint32_t index = 0; index < sizeof(depths) / sizeof(depths[0]); index += 1) {
        head_check(&indents, 3U + index, BK_HEAD_TEXT, depths[index]);
    }
    bk_indents_detach(&indents);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void test_a_letter_after_the_blanks_changes_nothing(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\n  b\n", 4096);
    bk_indents indents = indents_open();
    const bk_indents_rules rules = {.tab_size = 4};
    TEST_CHECK(bk_indents_attach(&indents, document, &rules) == BK_OK);
    while (bk_indents_step(&indents)) continue;
    const uint64_t version = indents.version;
    app_edit(document, 5, 5, "xyz");
    TEST_CHECK(indents.version == version);
    app_edit(document, 2, 2, " ");
    TEST_CHECK(indents.version > version);
    head_check(&indents, 1, BK_HEAD_TEXT, 3);
    bk_indents_detach(&indents);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void test_a_line_with_too_many_blanks_has_text(void) {
    app_memory memory = {.allocations = 0};
    memset(long_text, ' ', sizeof(long_text) - 1U);
    bk_document *document = app_document(&memory, long_text, 1U << 20U);
    bk_indents indents = indents_open();
    const bk_indents_rules rules = {.tab_size = 4};
    TEST_CHECK(bk_indents_attach(&indents, document, &rules) == BK_OK);
    head_check(&indents, 0, BK_HEAD_TEXT, BK_HEAD_DEPTH_MAX);
    // With as many as are looked at, it is blank.
    app_edit(document, BK_HEAD_BLANKS_MAX, sizeof(long_text) - 1U, "");
    head_check(&indents, 0, BK_HEAD_BLANK, 0);
    app_edit(document, BK_HEAD_BLANKS_MAX, BK_HEAD_BLANKS_MAX, "x");
    head_check(&indents, 0, BK_HEAD_TEXT, BK_HEAD_DEPTH_MAX);
    app_edit(document, 0, BK_HEAD_BLANKS_MAX - 100U, "");
    head_check(&indents, 0, BK_HEAD_TEXT, 100);
    bk_indents_detach(&indents);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void test_the_mark_of_a_very_long_line_is_not_seen(void) {
    app_memory memory = {.allocations = 0};
    static const char mark[] = "  #region ";
    memset(long_text, 'x', sizeof(long_text) - 1U);
    for (uint32_t at = 0; mark[at] != 0; at += 1) long_text[at] = mark[at];
    bk_document *document = app_document(&memory, long_text, 1U << 20U);
    bk_indents indents = indents_open();
    const bk_indents_rules rules = heads_rules(HEADS_CSHARP, 4);
    TEST_CHECK(bk_indents_attach(&indents, document, &rules) == BK_OK);
    head_check(&indents, 0, BK_HEAD_TEXT, 2);
    app_edit(document, BK_HEAD_BLANKS_MAX + 1U, sizeof(long_text) - 1U, "");
    head_check(&indents, 0, BK_HEAD_TEXT, 2);
    // With one letter less, it is.
    app_edit(document, BK_HEAD_BLANKS_MAX, BK_HEAD_BLANKS_MAX + 1U, "");
    head_check(&indents, 0, BK_HEAD_OPENS, 2);
    bk_indents_detach(&indents);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// C#, but the mark that opens a region has a letter before it, and is not at the start of the line.
static bk_languages *languages_with_a_mark_inside(app_memory *memory) {
    static uint8_t text[1U << 15U];
    static const char mark[] = "^\\s*#region\\b";
    blk_grammar grammar = *blk_grammar_csharp();
    TEST_CHECK(grammar.text_bytes <= sizeof(text));
    uint32_t found = 0;
    for (uint32_t at = 0; at < grammar.text_bytes; at += 1) {
        text[at] = grammar.text[at];
        if (at + sizeof(mark) > grammar.text_bytes) continue;
        if (memcmp(&grammar.text[at], mark, sizeof(mark) - 1U) != 0) continue;
        text[at] = '.';
        found += 1;
    }
    TEST_CHECK(found == 1);
    grammar.text = text;
    const blk_grammar *const pointer = &grammar;
    const blk_allocator allocator = app_allocator(memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, &pointer, 1, &languages) == BK_OK);
    return languages;
}

static void test_a_mark_may_be_inside_of_the_line(void) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_with_a_mark_inside(&memory);
    bk_document *document = app_document(
        &memory, "ab #region\n#region\n  #endregion #region\n #region", 4096);
    bk_indents indents = indents_open();
    const bk_indents_rules rules = {.languages = languages, .tab_size = 4};
    TEST_CHECK(bk_indents_attach(&indents, document, &rules) == BK_OK);
    head_check(&indents, 0, BK_HEAD_OPENS, 0);
    head_check(&indents, 1, BK_HEAD_TEXT, 0);
    // The first one of the line wins.
    head_check(&indents, 2, BK_HEAD_CLOSES, 2);
    head_check(&indents, 3, BK_HEAD_OPENS, 1);
    // With other flags Monaco cannot look for both at once, and the one that opens wins.
    const bk_language *language = bk_indents_language(&indents);
    language->own_sources[language->own.fold_close - 1U].flags = BK_PATTERN_IGNORES_CASE;
    bk_indents_rules_set(&indents, &rules);
    head_check(&indents, 0, BK_HEAD_OPENS, 0);
    head_check(&indents, 2, BK_HEAD_OPENS, 2);
    bk_indents_detach(&indents);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    bk_languages_destroy(languages);
}

// Each letter was typed alone, and in another order, so the line is in as many pieces and only its
// start is read first. The mark is before the end of that start, over it and after it.
static void test_a_line_in_many_pieces_has_its_mark(void) {
    static const char *const ends[] = {
        "#region x", "\xc3\xa9 #region", "#regions", "", "#endregion"};
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_with_a_mark_inside(&memory);
    for (uint32_t round = 0; round < 5U * 100U; round += 1) {
        const char *end = ends[round % 5U];
        const uint32_t before = round / 5U;
        const uint32_t size = before + (uint32_t)strlen(end);
        memset(long_text, ' ', before);
        for (uint32_t at = before; at <= size; at += 1) long_text[at] = end[at - before];
        bk_document *whole = app_document(&memory, long_text, 4096);
        bk_document *pieces = app_document(&memory, "", 4096);
        for (uint32_t at = size; at > 0; at -= 1) {
            if (bk_utf8_is_tail((uint8_t)long_text[at - 1U])) continue;
            const uint32_t bytes = (uint8_t)long_text[at - 1U] >= 0x80U ? 2U : 1U;
            char letter[3] = {long_text[at - 1U], bytes == 2U ? long_text[at] : (char)0, 0};
            app_edit(pieces, 0, 0, letter);
        }
        const bk_indents_rules rules = {.languages = languages, .tab_size = 4};
        bk_head heads[2];
        for (uint32_t way = 0; way < 2U; way += 1) {
            bk_document *document = way == 0 ? whole : pieces;
            bk_indents indents = indents_open();
            TEST_CHECK(bk_indents_attach(&indents, document, &rules) == BK_OK);
            const bk_reader reader = bk_document_reader(document);
            heads[way] = bk_indents_at(&indents, &reader, (bk_line){0});
            bk_indents_detach(&indents);
        }
        TEST_CHECK(heads[0].kind == heads[1].kind);
        TEST_CHECK(heads[0].depth == heads[1].depth);
        if (round % 5U == 1U) TEST_CHECK(heads[1].kind == BK_HEAD_OPENS);
        if (round % 5U == 4U) TEST_CHECK(heads[1].kind == BK_HEAD_CLOSES);
        TEST_CHECK(bk_document_destroy(whole) == BK_OK);
        TEST_CHECK(bk_document_destroy(pieces) == BK_OK);
    }
    bk_languages_destroy(languages);
}

static void test_any_edits_leave_what_the_text_says(void) {
    test_random random = {.state = 11};
    for (uint32_t seed = 0; seed < SEEDS; seed += 1) {
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        indents_model_run(actions, ACTIONS);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_each_line_is_as_deep_as_its_blanks),
        TEST_CASE(test_lines_are_as_deep_as_in_monaco),
        TEST_CASE(test_a_letter_after_the_blanks_changes_nothing),
        TEST_CASE(test_a_line_with_too_many_blanks_has_text),
        TEST_CASE(test_the_mark_of_a_very_long_line_is_not_seen),
        TEST_CASE(test_a_mark_may_be_inside_of_the_line),
        TEST_CASE(test_a_line_in_many_pieces_has_its_mark),
        TEST_CASE(test_any_edits_leave_what_the_text_says),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
