#include "edit/indent.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "json.h"
#include "parity/grammar_record.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 16U)
#define NODES_MAX (1U << 14U)

static bk_editor editor_with(uint32_t tab_size, uint32_t indent_size, bool is_inserting_spaces) {
    return (bk_editor){
        .settings = {.tab_size = tab_size,
            .indent_size = indent_size,
            .is_inserting_spaces = is_inserting_spaces,
            .auto_indent = BK_LEVEL_FULL},
        .language = BK_INDEX_NONE,
    };
}

// `normalizeIndentation`, written the way Monaco writes it: as many tabs as fit, then spaces.
static void indentation_as_the_settings_want(void) {
    uint8_t text[64];
    for (uint32_t size = 1; size <= 8; size += 1) {
        for (uint32_t width = 0; width < 40; width += 1) {
            const bk_editor spaces = editor_with(size, size, true);
            TEST_CHECK(bk_indent_text(&spaces.settings, width, text) == width);
            for (uint32_t at = 0; at < width; at += 1) TEST_CHECK(text[at] == ' ');
            const bk_editor tabs = editor_with(size, size, false);
            const uint32_t bytes = bk_indent_text(&tabs.settings, width, text);
            TEST_CHECK(bytes == width / size + width % size);
            for (uint32_t at = 0; at < bytes; at += 1) {
                TEST_CHECK(text[at] == (at < width / size ? '\t' : ' '));
            }
        }
    }
}

static bk_indent_plan plan_in(const char *text, bk_editor *editor, bk_selection range) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bk_indent_plan plan = bk_indent_enter(editor, &moves, range);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return plan;
}

static bk_selection between(uint32_t line, uint32_t anchor, uint32_t place) {
    return (bk_selection){
        .anchor = {.line = {line}, .column = anchor}, .place = {.line = {line}, .column = place}};
}

// Without a language, the new line has the whitespace of the line up to the cursor, a tab
// counting up to the next stop of the indentation.
static void enter_keeps_the_indentation(void) {
    bk_editor editor = editor_with(4, 4, true);
    TEST_CHECK(plan_in("\t  x", &editor, between(0, 3, 3)).width == 6);
    TEST_CHECK(plan_in("\t  x", &editor, between(0, 1, 1)).width == 4);
    TEST_CHECK(plan_in("\t  x", &editor, between(0, 4, 1)).width == 4);
    TEST_CHECK(plan_in("  \t", &editor, between(0, 3, 3)).width == 4);
    TEST_CHECK(plan_in("x  ", &editor, between(0, 3, 3)).width == 0);
    const bk_indent_plan plan = plan_in("  x", &editor, between(0, 3, 3));
    TEST_CHECK(plan.second == BK_INDEX_NONE);
    TEST_CHECK(plan.after == BK_AFTER_END);
    TEST_CHECK(plan.rest.size == 0);
    editor.settings.auto_indent = BK_LEVEL_NONE;
    TEST_CHECK(plan_in("\t  x", &editor, between(0, 3, 3)).width == 0);
    editor.settings.auto_indent = BK_LEVEL_KEEP;
    TEST_CHECK(plan_in("\t  x", &editor, between(0, 3, 3)).width == 6);
}

// A language of the tests of Monaco, as the recorder wrote it: line `place` of the file.
static bk_languages *language_read(app_memory *memory, uint32_t place) {
    static char line[RECORD_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static blk_grammar grammar;
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/cursor-languages.jsonl", "r");
    TEST_CHECK(file != NULL);
    for (uint32_t index = 0; index <= place; index += 1) {
        TEST_CHECK(fgets(line, sizeof(line), file) != NULL);
    }
    TEST_CHECK(fclose(file) == 0);
    json record = {
        .text = line, .text_bytes = (uint32_t)strlen(line), .nodes = nodes, .nodes_max = NODES_MAX};
    TEST_CHECK(json_parse(&record));
    TEST_CHECK(json_is_text(&record, json_member(&record, 0, "name"), "indentRulesLanguage"));
    grammar_record_read(&record, 0, 0, &grammar);
    const blk_grammar *grammars[] = {&grammar};
    const blk_allocator allocator = app_allocator(memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &languages) == BK_OK);
    return languages;
}

// Enter at the end of a line, in an editor that copies lines of so many bytes at most.
static void enter_after(const char *text, uint32_t line_bytes_max, const char *expected) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = language_read(&memory, 2);
    bk_document *document = app_document(&memory, text, 4096);
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    const bk_editor_options options = {.document = document,
        .cursors_max = 4,
        .edits_max = 16,
        .text_bytes_max = 256,
        .undo_groups_max = 4,
        .undo_selections_max = 16,
        .line_bytes_max = line_bytes_max,
        .pattern_ways_max = limits.ways_max,
        .pattern_marks_words = limits.marks_words,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .is_trimming = true,
            .auto_indent = BK_LEVEL_FULL}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    const uint64_t bytes = arena.used_bytes;
    void *place = aligned_alloc(64, (size_t)((bytes + 63U) / 64U * 64U));
    TEST_CHECK(place != NULL);
    arena = bk_arena_open(place, bytes);
    bk_editor editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    const bk_name name = {.text = (const uint8_t *)"indentRulesLanguage", .size = 19};
    bk_editor_language(&editor, languages, bk_languages_find(languages, name));
    const bk_do end = {.kind = BK_DO_LINE_END};
    (void)bk_editor_do(&editor, &end);
    const bk_do enter = {
        .kind = BK_DO_TYPE, .text = (const uint8_t *)"\n", .text_bytes = 1, .is_keyboard = true};
    TEST_CHECK(bk_editor_do(&editor, &enter).result == BK_OK);
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, expected);
    bk_memory_allow(place, bytes);
    free(place);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    bk_languages_destroy(languages);
}

// The rules of the language indent after an open brace, unless the line is too long to read.
// The indentation is the one of the line and a tab, which goes to the next stop: two spaces and a
// tab are four columns, as `normalizeIndentation` counts them.
static void long_lines_get_no_rules(void) {
    enter_after("if (true) {", 64, "if (true) {\n    ");
    enter_after("  if (true) {", 64, "  if (true) {\n    ");
    enter_after("if (true) {", 8, "if (true) {\n");
    enter_after("  if (true) {", 8, "  if (true) {\n  ");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(indentation_as_the_settings_want),
        TEST_CASE(enter_keeps_the_indentation),
        TEST_CASE(long_lines_get_no_rules),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
