#include "edit/indent.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "edit/tokens.h"
#include "json.h"
#include "parity/grammar_record.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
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
    const bk_indent_plan plan = bk_indent_enter(editor, &moves, range, false);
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
// The first recorded language named `name`.
static bk_languages *language_read(app_memory *memory, const char *name) {
    static char line[RECORD_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static blk_grammar grammar;
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/cursor-languages.jsonl", "r");
    TEST_CHECK(file != NULL);
    json record = {.nodes = nodes, .nodes_max = NODES_MAX};
    bool is_found = false;
    while (!is_found && fgets(line, sizeof(line), file) != NULL) {
        record = (json){.text = line,
            .text_bytes = (uint32_t)strlen(line),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        is_found = json_is_text(&record, json_member(&record, 0, "name"), name);
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(is_found);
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
    bk_languages *languages = language_read(&memory, "indentRulesLanguage");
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

// The tests of `indentationLineProcessor.test.ts`, by hand: they ask the classes of Monaco
// directly. An editor of the language `ts-test` of `indentation.test.ts`, whose lines have the
// tokens that the test gives.
typedef struct processed {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
    bk_token tokens[8];
    uint32_t first[4];
    bk_reader reader;
    bk_moves moves;
} processed;

static void processed_open(processed *self, const char *text) {
    self->memory = (app_memory){.allocations = 0};
    self->languages = language_read(&self->memory, "ts-test");
    self->document = app_document(&self->memory, text, 4096);
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 16,
        .text_bytes_max = 256,
        .undo_groups_max = 4,
        .undo_selections_max = 16,
        .line_bytes_max = 128,
        .pattern_ways_max = limits.ways_max,
        .pattern_marks_words = limits.marks_words,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .auto_indent = BK_LEVEL_FULL}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    const bk_name name = {.text = (const uint8_t *)"ts-test", .size = 7};
    bk_editor_language(&self->editor, self->languages, bk_languages_find(self->languages, name));
    self->reader = bk_document_reader(self->document);
    self->moves = (bk_moves){.reader = &self->reader, .tab_size = 4};
}

// The tokens of each line: their starts and kinds, and how many each line has.
static void processed_tokens(
    processed *self, const uint32_t (*tokens)[2], const uint32_t *counts, uint32_t lines) {
    uint32_t at = 0;
    for (uint32_t line = 0; line < lines; line += 1) {
        self->first[line] = at;
        for (uint32_t index = 0; index < counts[line]; index += 1) {
            self->tokens[at] = (bk_token){.start = tokens[at][0],
                .language = BK_INDEX_NONE,
                .kind = tokens[at][1],
                .has_brackets = true};
            at += 1;
        }
    }
    self->first[lines] = at;
    self->editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = self->document->version,
        .tokens = self->tokens,
        .line_first = self->first,
        .lines_count = lines,
        .is_complete = true};
}

static void processed_is(
    processed *self, uint32_t line, uint32_t from, uint32_t to, const char *expected) {
    bk_editor *editor = &self->editor;
    const bk_byte start = {bk_line_start(self->moves.reader, (bk_line){line}).of[BK_SUM_BYTES]};
    TEST_CHECK(to - from <= editor->line_bytes_max);
    (void)bk_reader_copy(self->moves.reader, (bk_byte){start.at + from}, editor->lines, to - from);
    bk_name text = {.text = editor->lines, .size = to - from};
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = self->document};
    TEST_CHECK(bk_indent_process(editor, (bk_line){line}, from, &text));
    TEST_CHECK(text.size == strlen(expected));
    TEST_CHECK(memcmp(text.text, expected, text.size) == 0);
}

static void processed_close(processed *self) {
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

// `brackets inside of string`, `of comment` and `of regex`: the text before a range, after it, and
// the line before it, without the brackets of strings, comments and regular expressions.
static void brackets_inside_strings_comments_and_regexes(void) {
    processed self;
    processed_open(&self, "const someVar = \"{some text}\"");
    const uint32_t string[][2] = {{0, BK_CODE_PLAIN}, {16, BK_CODE_STRING}, {28, BK_CODE_STRING}};
    const uint32_t one[] = {3};
    processed_tokens(&self, string, one, 1);
    processed_is(&self, 0, 0, 22, "const someVar = \"some");
    processed_is(&self, 0, 22, 29, " text\"");
    processed_close(&self);
    processed_open(&self, "const someVar2 = /*(a])*/\n"
                          "const someVar = /* [()] some other t{e}xt() */ \"some text\"");
    const uint32_t comment[][2] = {{0, BK_CODE_PLAIN}, {17, BK_CODE_COMMENT}, {0, BK_CODE_PLAIN},
        {16, BK_CODE_COMMENT}, {46, BK_CODE_PLAIN}, {47, BK_CODE_STRING}};
    const uint32_t two[] = {2, 4};
    processed_tokens(&self, comment, two, 2);
    processed_is(&self, 1, 0, 28, "const someVar = /*  some");
    processed_is(&self, 1, 34, 58, " text */ \"some text\"");
    processed_is(&self, 0, 0, 25, "const someVar2 = /*a*/");
    processed_close(&self);
    processed_open(
        &self, "const someRegex2 = /(()))]/;\nconst someRegex = /()a{h}{s}[(a}87(9a9()))]/;");
    const uint32_t regex[][2] = {{0, BK_CODE_PLAIN}, {19, BK_CODE_REGEX}, {27, BK_CODE_PLAIN},
        {0, BK_CODE_PLAIN}, {18, BK_CODE_REGEX}, {44, BK_CODE_PLAIN}};
    const uint32_t three[] = {3, 3};
    processed_tokens(&self, regex, three, 2);
    processed_is(&self, 0, 0, 24, "const someRegex2 = /");
    processed_is(&self, 1, 32, 45, "879a9/;");
    processed_close(&self);
}

static uint32_t processed_rules(processed *self, uint32_t line) {
    uint32_t indents = 0;
    self->editor.ask = (bk_tokens_ask){.tokens = &self->editor.tokens, .document = self->document};
    TEST_CHECK(bk_indent_rules_at(&self->editor, &self->moves, BK_INDENT_NO_CUT, line, &indents));
    return indents;
}

static void processed_rules_are(processed *self, uint32_t indent, bool first, bool second) {
    TEST_CHECK(((processed_rules(self, 0) & indent) != 0) == first);
    TEST_CHECK(((processed_rules(self, 1) & indent) != 0) == second);
    TEST_CHECK((processed_rules(self, 2) & indent) == 0);
}

// `should increase`, `should decrease` and `should increase next line`: the rules see a line
// without the brackets of its strings, comments and regular expressions.
static void rules_read_lines_without_those_brackets(void) {
    processed self;
    processed_open(&self, "const someVar = {\nconst someVar2 = \"{\"\nconst someVar3 = /*{*/");
    const uint32_t more[][2] = {{0, BK_CODE_PLAIN}, {0, BK_CODE_PLAIN}, {17, BK_CODE_STRING},
        {0, BK_CODE_PLAIN}, {17, BK_CODE_COMMENT}};
    const uint32_t counts[] = {1, 2, 2};
    processed_tokens(&self, more, counts, 3);
    processed_rules_are(&self, BK_LINE_INDENTS_MORE, true, false);
    processed_close(&self);
    processed_open(&self, "}\n\"])some text}\"\n])*/");
    const uint32_t less[][2] = {{0, BK_CODE_PLAIN}, {0, BK_CODE_STRING}, {0, BK_CODE_COMMENT}};
    const uint32_t ones[] = {1, 1, 1};
    processed_tokens(&self, less, ones, 3);
    processed_rules_are(&self, BK_LINE_INDENTS_LESS, true, false);
    processed_close(&self);
    processed_open(&self, "if()\nconst someString = \"if()\"\nconst someRegex = /if()/");
    const uint32_t next[][2] = {{0, BK_CODE_PLAIN}, {0, BK_CODE_PLAIN}, {19, BK_CODE_STRING},
        {0, BK_CODE_PLAIN}, {18, BK_CODE_REGEX}};
    processed_tokens(&self, next, counts, 3);
    processed_rules_are(&self, BK_LINE_INDENTS_NEXT, true, false);
    processed_close(&self);
}

static void processed_type(processed *self, const char *text) {
    const bk_do command = {.kind = BK_DO_TYPE,
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text),
        .is_keyboard = true};
    TEST_CHECK(bk_editor_do(&self->editor, &command).result == BK_OK);
}

// `normalizeIndentation 1` and `2`: what Enter writes for the indentation of the line above.
static void the_indentation_is_normalized(void) {
    static const struct {
        const char *blank;
        const char *tabs;
        const char *spaces;
    } rows[] = {
        {"\t", "\t", "    "},
        {"    ", "\t", "    "},
        {"   ", "   ", "   "},
        {"  ", "  ", "  "},
        {" ", " ", " "},
        {"", "", ""},
        {" \t    ", "\t\t", "        "},
        {" \t   ", "\t   ", "       "},
        {" \t  ", "\t  ", "      "},
        {" \t ", "\t ", "     "},
        {" \t", "\t", "    "},
    };
    for (uint32_t row = 0; row < 4U * sizeof(rows) / sizeof(rows[0]); row += 1) {
        const bool is_blank = row % 2U == 0;
        const bool has_tabs = row % 4U < 2U;
        const char *blank = rows[row / 4U].blank;
        const char *after = has_tabs ? rows[row / 4U].tabs : rows[row / 4U].spaces;
        char text[64];
        char wanted[64];
        TEST_CHECK(snprintf(text, sizeof(text), "%s%s", blank, is_blank ? "" : "a") >= 0);
        TEST_CHECK(snprintf(wanted, sizeof(wanted), "%s\n%s", text, after) > 0);
        processed self;
        processed_open(&self, text);
        self.editor.settings.auto_indent = BK_LEVEL_KEEP;
        self.editor.settings.is_inserting_spaces = !has_tabs;
        const uint32_t end = (uint32_t)strlen(text);
        const bk_selection place = {.anchor = {.column = end}, .place = {.column = end}};
        (void)bk_editor_select(&self.editor, &place, 1);
        processed_type(&self, "\n");
        self.reader = bk_document_reader(self.document);
        app_text_check(&self.reader, wanted);
        processed_close(&self);
    }
}

// `issue #6862`: an edit of the app somewhere else leaves the indentation that Enter added.
static void edits_of_the_app_leave_the_added_indentation(void) {
    processed self;
    processed_open(&self, "function foo (params: string) {}");
    self.editor.settings.is_trimming = true;
    const bk_selection place = {.anchor = {.column = 31}, .place = {.column = 31}};
    (void)bk_editor_select(&self.editor, &place, 1);
    processed_type(&self, "\n");
    self.reader = bk_document_reader(self.document);
    app_text_check(&self.reader, "function foo (params: string) {\n    \n}");
    const blk_edit space = {.start = 12, .end = 13};
    const bk_do format = {.kind = BK_DO_EDITS, .edits = &space, .edits_count = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &format).result == BK_OK);
    self.reader = bk_document_reader(self.document);
    app_text_check(&self.reader, "function foo(params: string) {\n    \n}");
    processed_close(&self);
}

// With its brackets gone, the whitespace after one that starts a comment is of the indentation.
static void a_bracket_of_a_comment_leaves_its_whitespace(void) {
    static const char *const expected[] = {"  {   a\n     ", "  {   a\n    "};
    for (uint32_t is_plain = 0; is_plain < 2; is_plain += 1) {
        processed self;
        processed_open(&self, "  {   a");
        const uint32_t kinds[][2] = {{0, is_plain == 1 ? BK_CODE_PLAIN : BK_CODE_COMMENT}};
        const uint32_t one[] = {1};
        processed_tokens(&self, kinds, one, 1);
        const bk_do end = {.kind = BK_DO_LINE_END};
        (void)bk_editor_do(&self.editor, &end);
        processed_type(&self, "\n");
        self.reader = bk_document_reader(self.document);
        app_text_check(&self.reader, expected[is_plain]);
        processed_close(&self);
    }
}

// A line that moves is read with the brackets of its comment gone, also where the rules get its
// text with a new indentation: `if (a)` of a comment does not indent the line after it.
static void a_moved_line_of_a_comment_indents_nothing(void) {
    static const char *const expected[] = {"if (a)\nx;", "if (a)\n    x;"};
    for (uint32_t is_plain = 0; is_plain < 2; is_plain += 1) {
        processed self;
        processed_open(&self, "x;\nif (a)");
        const uint32_t kinds[][2] = {
            {0, BK_CODE_PLAIN}, {0, is_plain == 1 ? BK_CODE_PLAIN : BK_CODE_COMMENT}};
        const uint32_t ones[] = {1, 1};
        processed_tokens(&self, kinds, ones, 2);
        const bk_do down = {.kind = BK_DO_MOVE_LINES, .is_down = true};
        TEST_CHECK(bk_editor_do(&self.editor, &down).result == BK_OK);
        self.reader = bk_document_reader(self.document);
        app_text_check(&self.reader, expected[is_plain]);
        processed_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(indentation_as_the_settings_want),
        TEST_CASE(enter_keeps_the_indentation),
        TEST_CASE(long_lines_get_no_rules),
        TEST_CASE(brackets_inside_strings_comments_and_regexes),
        TEST_CASE(rules_read_lines_without_those_brackets),
        TEST_CASE(the_indentation_is_normalized),
        TEST_CASE(edits_of_the_app_leave_the_added_indentation),
        TEST_CASE(a_bracket_of_a_comment_leaves_its_whitespace),
        TEST_CASE(a_moved_line_of_a_comment_indents_nothing),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
