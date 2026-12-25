// The indentation of new lines by the rules of a language, which Vim has in `'indentexpr'`.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"
#include "blinky_grammars.h"

#include "test.h"
#include "vim_world.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void indent_open(vim_world *self, const blk_grammar *grammar, const char *text) {
    vim_world_open(self, vim_piece(text), 0, (vim_world_size){.grammar = grammar});
    const blk_editor_settings settings = {.size = sizeof(settings), .tab_size = 4};
    TEST_CHECK(blk_editor_settings_set(self->editor, &settings) == BLK_OK);
    TEST_CHECK(vim_world_command(self, "set ts=4 sw=4 et") == BLK_OK);
}

/// The text after some keys, with a `|` before the letter of the cursor.
static void gives(
    const blk_grammar *grammar, const char *text, const char *keys, const char *expected) {
    char without[256];
    const char *mark = strchr(expected, '|');
    TEST_CHECK(mark != NULL && strlen(expected) < sizeof(without));
    const size_t cursor = (size_t)(mark - expected);
    (void)memcpy(without, expected, cursor);
    (void)memcpy(without + cursor, mark + 1, strlen(mark + 1) + 1U);
    vim_world world;
    indent_open(&world, grammar, text);
    TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    vim_world_check(&world, without, cursor);
    vim_world_close(&world);
}

static void enter_after_what_opens(void) {
    const blk_grammar *python = blk_grammar_python();
    gives(python, "", "idef f():<CR>x<CR>y<Esc>", "def f():\n    x\n    |y");
    gives(python, "def f():\n", "ox<Esc>", "def f():\n    |x\n");
    gives(python, "def f():\n    a\n", "jOx<Esc>", "def f():\n    |x\n    a\n");
    const blk_grammar *c = blk_grammar_cpp();
    gives(c, "", "iint f() {<CR>a;<CR>if (b) {<CR>c;<CR>}<CR>}<Esc>",
        "int f() {\n    a;\n    if (b) {\n        c;\n    }\n|}");
    // The bracket that closes goes to its own line, without the one that Monaco adds.
    gives(c, "    f({});", "f{a<CR>x<Esc>", "    f({\n    |x});");
}

static void what_closes_goes_back(void) {
    const blk_grammar *c = blk_grammar_cpp();
    gives(c, "f(\n    a\n", "jo)<Esc>", "f(\n    a\n|)\n");
    gives(c, "a[\n    b\n", "jo]<Esc>", "a[\n    b\n|]\n");
    gives(c, "  {\n    '{';\n", "jo}<Esc>", "  {\n    '{';\n  |}\n");
    // Not after a letter, nor if nothing opened it.
    gives(c, "{\n", "oa}<Esc>", "{\n    a|}\n");
    gives(c, "    a\n", "o}<Esc>", "    a\n    |}\n");
    // It is one step of undo, and `.` does the same.
    gives(c, "{\n", "oa<CR>}<Esc>u", "|{\n");
    gives(c, "{\n{\n", "oa<CR>}<Esc>j.", "{\n    a\n}\n{\n    a\n|}\n");
}

static void a_line_above(void) {
    const blk_grammar *python = blk_grammar_python();
    // Where the language says nothing, it is as the line that was there.
    gives(python, "def f():\n    a\nb\n", "jjOx<Esc>", "def f():\n    a\n|x\nb\n");
    gives(python, "    a\n", "Ox<Esc>", "    |x\n    a\n");
    // And under a line without text.
    gives(
        blk_grammar_ruby(), "if a\n\n        b\n", "jjOx<Esc>", "if a\n\n        |x\n        b\n");
}

static void indentation_that_nobody_typed_after_goes_away(void) {
    const blk_grammar *python = blk_grammar_python();
    gives(python, "def f():\n", "o<Esc>", "def f():\n|\n");
    gives(python, "def f():\n", "o<CR>x<Esc>", "def f():\n\n    |x\n");
}

static void it_can_be_turned_off(void) {
    const blk_grammar *c = blk_grammar_cpp();
    gives(c, "  {\n", ":set nosmartindent<CR>oa<CR>}<Esc>", "  {\n  a\n  |}\n");
    gives(c, "  {\n", ":set noautoindent<CR>oa<Esc>", "  {\n|a\n");
    gives(c, "    {\n", ":set nosi si<CR>oa<Esc>", "    {\n        |a\n");
    gives(c, "{\n", ":set noet<CR>oa<Esc>", "{\n\t|a\n");
}

/// A bracket that opened far away is not looked for: a key takes no longer in a large file.
static void what_opened_far_away_is_not_found(void) {
    static char text[20000];
    static char after[sizeof(text) + 8U];
    static const uint32_t rows[] = {4000, 6000};
    for (uint32_t run = 0; run < 2; run += 1) {
        (void)memcpy(text, "{\n", 3);
        for (uint32_t row = 0; row < rows[run]; row += 1)
            (void)memcpy(&text[2U + (row * 2U)], "a\n", 3);
        vim_world world;
        indent_open(&world, blk_grammar_cpp(), text);
        TEST_CHECK(vim_world_keys(&world, "Go  }") == BLK_OK);
        const uint32_t size = vim_world_text(&world, after, sizeof(after));
        TEST_CHECK(strcmp(&after[size - 4U], run == 0 ? "a\n\n}" : "\n  }") == 0);
        vim_world_close(&world);
    }
}

/// Without a language it is as before, with `'smartindent'` on.
static void without_a_language_nothing_changes(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("  {\n"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "oa<CR>}<Esc>") == BLK_OK);
    vim_world_check(&world, "  {\n  a\n  }\n", 10);
    vim_world_close(&world);
}

/// What looks for the bracket that opens has little room: the letter goes in all the same.
static void a_search_without_room_keeps_the_letter(void) {
    static char text[200000];
    for (uint32_t at = 0; at + 2U < sizeof(text); at += 1) text[at] = at == 0 ? '{' : 'a';
    text[sizeof(text) - 2U] = '\n';
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0,
        (vim_world_size){
            .document_bytes = 1U << 20U, .work_bytes = 1U << 16U, .grammar = blk_grammar_cpp()});
    TEST_CHECK(vim_world_keys(&world, "ix<Esc>Go }") == BLK_OK);
    static char after[sizeof(text) + 8U];
    const uint32_t size = vim_world_text(&world, after, sizeof(after));
    TEST_CHECK(after[size - 1U] == '}' || after[size - 2U] == '}');
    vim_world_close(&world);
}

/// The app does not hear `:set`, so the sizes of the editor may be other ones.
static void the_sizes_are_the_ones_of_vim(void) {
    static const struct {
        uint32_t tab_size; // Of the editor.
        uint32_t indent_size;
        const char *line;
        const char *text;
        const char *keys;
        const char *after;
    } cases[] = {
        {8, 0, "set ts=4 sw=4", "\tif (a) {", "ox<Esc>", "\tif (a) {\n\t\tx"},
        {4, 0, "set ts=4 et sw=2", "  if (a) {", "ox<Esc>", "  if (a) {\n    x"},
        {4, 0, "setlocal ts=2 sw=0 sts=-1 et", "  if (a) {", "ox<Esc>", "  if (a) {\n    x"},
        {4, 0, "set ts=8 sw=4", "\tif (a) {", "ox<Esc>", "\tif (a) {\n\t    x"},
        {4, 0, "set ts=8 sw=4", "\tif (a) {", "A<CR>x<Esc>", "\tif (a) {\n\t    x"},
        {4, 0, "set ts=8 sw=4", "\tif (a) {\n\t}", "jOx<Esc>", "\tif (a) {\n\t    x\n\t}"},
        {8, 4, "set ts=8 sw=4", "\tif (a) {", "ox<Esc>", "\tif (a) {\n\t    x"},
        {8, 0, "set ts=8 sw=4", "\t    b;\n", "ox<Esc>", "\t    b;\n\t    x\n"},
        {2, 0, "set ts=4 sw=4", "\t{\n\t\ta", "jox<CR>}<Esc>", "\t{\n\t\ta\n\t\tx\n\t}"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(cases[index].text), 0,
            (vim_world_size){.grammar = blk_grammar_cpp()});
        const blk_editor_settings settings = {.size = sizeof(settings),
            .tab_size = cases[index].tab_size,
            .indent_size = cases[index].indent_size,
            .flags = BLK_SETTING_TABS};
        TEST_CHECK(blk_editor_settings_set(world.editor, &settings) == BLK_OK);
        TEST_CHECK(vim_world_command(&world, cases[index].line) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        static char after[256];
        (void)vim_world_text(&world, after, sizeof(after));
        TEST_CHECK(strcmp(after, cases[index].after) == 0);
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(enter_after_what_opens),
        TEST_CASE(what_closes_goes_back), TEST_CASE(a_line_above),
        TEST_CASE(indentation_that_nobody_typed_after_goes_away), TEST_CASE(it_can_be_turned_off),
        TEST_CASE(the_sizes_are_the_ones_of_vim), TEST_CASE(what_opened_far_away_is_not_found),
        TEST_CASE(without_a_language_nothing_changes),
        TEST_CASE(a_search_without_room_keeps_the_letter)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
