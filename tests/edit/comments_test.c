#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 512U
#define LINES_MAX 6U
#define ROUNDS 2000U

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

// The languages of every test, made once: making them takes longer than a test.
static app_memory languages_memory;
static bk_languages *languages;

static bk_languages *languages_of_tests(void) {
    if (languages != NULL) return languages;
    const blk_grammar *grammars[] = {blk_grammar_c(), blk_grammar_html()};
    const blk_allocator allocator = app_allocator(&languages_memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 2, &languages) == BK_OK);
    return languages;
}

// An editor of C, which has marks of lines and of blocks, or of HTML, which only has blocks, or of
// no language with `language` NULL.
static void world_open(world *self, const char *text, const char *language, uint32_t line_max) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 32,
        .text_bytes_max = 64,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = line_max,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .is_comment_spaced = true,
            .is_comment_skipping_blank = true}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    if (language == NULL) return;
    const bk_name name = {.text = (const uint8_t *)language, .size = (uint32_t)strlen(language)};
    bk_languages *all = languages_of_tests();
    bk_editor_language(&self->editor, all, bk_languages_find(all, name));
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_selection between(uint32_t anchor_line, uint32_t anchor, uint32_t line, uint32_t place) {
    return (bk_selection){.anchor = {.line = {anchor_line}, .column = anchor},
        .place = {.line = {line}, .column = place}};
}

static bk_result world_do(world *self, bk_selection selection, bk_do_kind kind) {
    (void)bk_editor_select(&self->editor, &selection, 1);
    const bk_do command = {.kind = kind, .comment_way = BK_COMMENT_TOGGLE};
    return bk_editor_do(&self->editor, &command).result;
}

static void selection_check(const world *self, bk_selection wanted) {
    const bk_selection have = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(bk_spot_is_same(have.anchor, wanted.anchor));
    TEST_CHECK(bk_spot_is_same(have.place, wanted.place));
}

// The marks go at the column of the least indented line, and the same action takes them away.
static void line_comments_come_and_go(void) {
    world wide;
    world_open(&wide, "int a;\n\n  int b;", "c", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 2, 8), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "// int a;\n\n//   int b;");
    TEST_CHECK(world_do(&wide, between(0, 0, 2, 11), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "int a;\n\n  int b;");
    world_close(&wide);
}

// Marks of blocks go around a selection and stay out of it, and go again.
static void block_comments_come_and_go(void) {
    world wide;
    world_open(&wide, "abc", "c", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 1, 0, 2), BK_DO_BLOCK_COMMENT) == BK_OK);
    app_text_check(&reader, "a/* b */c");
    selection_check(&wide, between(0, 4, 0, 5));
    TEST_CHECK(world_do(&wide, between(0, 4, 0, 5), BK_DO_BLOCK_COMMENT) == BK_OK);
    app_text_check(&reader, "abc");
    selection_check(&wide, between(0, 1, 0, 2));
    // An empty selection gets both marks, and the cursor goes between them.
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_BLOCK_COMMENT) == BK_OK);
    app_text_check(&reader, "abc/*  */");
    selection_check(&wide, between(0, 6, 0, 6));
    world_close(&wide);
}

// A language without line comments takes the line in a block, and without a language nothing
// changes.
static void without_marks_of_lines(void) {
    world wide;
    world_open(&wide, "  x", "html", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "  <!-- x -->");
    world_close(&wide);
    world_open(&wide, "  x", NULL, 64);
    const bk_reader plain = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_LINE_COMMENT) == BK_NOTHING_TO_DO);
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_BLOCK_COMMENT) == BK_NOTHING_TO_DO);
    app_text_check(&plain, "  x");
    world_close(&wide);
}

// Marks of blocks are looked for in whole lines, so a line longer than `line_bytes_max` changes
// nothing.
static void a_long_line_is_a_limit(void) {
    world wide;
    world_open(&wide, "0123456789 0123456789", "html", 16);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 0, 3), BK_DO_LINE_COMMENT) == BK_LIMIT_REACHED);
    TEST_CHECK(world_do(&wide, between(0, 0, 0, 3), BK_DO_BLOCK_COMMENT) == BK_LIMIT_REACHED);
    app_text_check(&reader, "0123456789 0123456789");
    world_close(&wide);
}

// Random lines without marks: a comment of all of them, and another, leave them as they were, and
// so does undo.
static void two_toggles_change_nothing(void) {
    static const char *const pieces[] = {"a", "b c", " ", "\t", "  ", "x;"};
    uint32_t state = 7;
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[TEXT_MAX] = "";
        size_t size = 0;
        state = (state * 1103515245U) + 12345U;
        const uint32_t lines = 1U + ((state >> 8U) % LINES_MAX);
        for (uint32_t line = 0; line < lines; line += 1) {
            if (line > 0) text[size++] = '\n';
            state = (state * 1103515245U) + 12345U;
            for (uint32_t count = (state >> 8U) % 4U; count > 0; count -= 1) {
                state = (state * 1103515245U) + 12345U;
                const char *piece = pieces[(state >> 8U) % 6U];
                const size_t bytes = strlen(piece);
                if (size + bytes + 2U > TEXT_MAX) abort();
                (void)memcpy(&text[size], piece, bytes);
                size += bytes;
            }
        }
        text[size] = '\0';
        world wide;
        world_open(&wide, text, "c", 64);
        const bk_reader reader = bk_document_reader(wide.document);
        const char *last = strrchr(text, '\n');
        const size_t last_bytes = last == NULL ? size : size - (size_t)(last - text) - 1U;
        const bk_selection all = between(0, 0, lines - 1U, (uint32_t)last_bytes);
        TEST_CHECK(world_do(&wide, all, BK_DO_LINE_COMMENT) == BK_OK);
        TEST_CHECK(world_do(&wide, all, BK_DO_LINE_COMMENT) == BK_OK);
        app_text_check(&reader, text);
        const bk_do undo = {.kind = BK_DO_UNDO};
        (void)bk_editor_do(&wide.editor, &undo);
        (void)bk_editor_do(&wide.editor, &undo);
        app_text_check(&reader, text);
        world_close(&wide);
    }
}

// `_normalizeInsertionPoint`: the column of the mark in each line, which starts at the first text
// of it, or at its end if it is blank, and goes back to the least visible column of all of them.
static void the_marks_of_lines_are_aligned(void) {
    static const struct {
        const char *text;
        uint32_t tab_size;
        uint32_t columns[5];
    } rows[] = {
        {"  XX\n    YY\n", 4, {0, 0}},
        {"\t\t\tXX\n    \tYY\n        ZZ\n\t\tTT\n", 4, {2, 5, 8, 2}},
        {"\t\t\t   XX\n    \t\t\t\tYY\n        ZZ\n\t\t    TT\n", 4, {2, 5, 8, 2}},
        {"\t\t\n\t\t\t\n\t\t\t\t\n\t\t\t\n", 4, {2, 2, 2, 2}},
        {"\t\t\n\t\t\t\n\t\t\t\t\n\t\t\t\n    \n", 2, {2, 2, 2, 2, 4}},
        {"\t\t\n\t\t\t\n\t\t\t\t\n\t\t\t\n    \n", 4, {1, 1, 1, 1, 4}},
        {" \t\n  \t\n   \t\n    \n\t\n", 4, {2, 3, 4, 4, 1}},
        {" \t\t\n  \t\t\n   \t\t\n    \t\n\t\n", 4, {2, 3, 4, 4, 1}},
        {"\t\n    \n", 4, {1, 4}},
        {"\t\n   \n", 4, {0, 0}},
        {"\t\n  \n", 4, {0, 0}},
        {"\t\n \n", 4, {0, 0}},
        {"\t\n\n", 4, {0, 0}},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        world wide;
        world_open(&wide, rows[row].text, "c", 64);
        wide.editor.settings.tab_size = rows[row].tab_size;
        wide.editor.settings.indent_size = rows[row].tab_size;
        wide.editor.settings.is_comment_spaced = false;
        wide.editor.settings.is_comment_skipping_blank = false;
        char wanted[TEXT_MAX];
        uint32_t size = 0;
        uint32_t line = 0;
        uint32_t column = 0;
        for (const char *at = rows[row].text; *at != '\0'; at += 1) {
            if (column == rows[row].columns[line]) {
                wanted[size] = '/';
                wanted[size + 1U] = '/';
                size += 2U;
            }
            wanted[size] = *at;
            size += 1U;
            column += 1U;
            if (*at == '\n') {
                line += 1U;
                column = 0;
            }
            if (*at == '\n' && at[1] == '\0') break;
        }
        wanted[size] = '\0';
        TEST_CHECK(world_do(&wide, between(0, 0, line, 0), BK_DO_LINE_COMMENT) == BK_OK);
        const bk_reader reader = bk_document_reader(wide.document);
        app_text_check(&reader, wanted);
        world_close(&wide);
    }
}

// `_analyzeLines`: blank lines say nothing, and the marks go only if every other line has one.
static void lines_with_marks_and_without(void) {
    world wide;
    world_open(&wide, "\t\t\n    \n    c\n\t\td", "c", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 3, 3), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "\t\t\n    \n    // c\n\t// \td");
    world_close(&wide);
    world_open(&wide, "\t\t\n    // \n    // c\n\t\t//d", "c", 64);
    const bk_reader marked = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 3, 5), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&marked, "\t\t\n    \n    c\n\t\td");
    world_close(&wide);
}

// Between the marks of `/* */`, Monaco counts the one space for both, and one unit more goes at
// each side. Here it is a whole letter, or none when half of it would go at the end.
static void a_space_of_both_marks(void) {
    static const struct {
        const char *text;
        uint32_t place;
        const char *left;
    } rows[] = {
        {"a/* */b", 3, " "},
        {"\xC3\xA9/* */\xC3\xB1", 4, " "},
        {"x\xF0\x9F\x98\x80/* */\xF0\x9F\x98\x80y", 7, "x \xF0\x9F\x98\x80y"},
        {"/* */", 2, " "},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        world wide;
        world_open(&wide, rows[row].text, "c", 64);
        const bk_selection place = between(0, rows[row].place, 0, rows[row].place);
        TEST_CHECK(world_do(&wide, place, BK_DO_BLOCK_COMMENT) == BK_OK);
        const bk_reader reader = bk_document_reader(wide.document);
        app_text_check(&reader, rows[row].left);
        world_close(&wide);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(line_comments_come_and_go),
        TEST_CASE(block_comments_come_and_go),
        TEST_CASE(without_marks_of_lines),
        TEST_CASE(a_long_line_is_a_limit),
        TEST_CASE(two_toggles_change_nothing),
        TEST_CASE(the_marks_of_lines_are_aligned),
        TEST_CASE(lines_with_marks_and_without),
        TEST_CASE(a_space_of_both_marks),
    };
    const int code = test_run(cases, sizeof(cases) / sizeof(cases[0]));
    if (languages != NULL) bk_languages_destroy(languages);
    return code;
}
