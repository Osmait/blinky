// The pairs that Insert mode closes with BLK_VIM_CLOSES_PAIRS. What each letter does is of the
// editor, so the same keys in an editor without Vim have to give the same text.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"
#include "blinky_grammars.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_MAX 4096U

static void pairs_open(vim_world *self, const blk_grammar *grammar, const char *text) {
    const vim_world_size size = {.grammar = grammar, .flags = BLK_VIM_CLOSES_PAIRS};
    vim_world_open(self, vim_piece(text), 0, size);
    const blk_editor_settings settings = {
        .size = sizeof(settings), .tab_size = 4, .indent_size = 4};
    TEST_CHECK(blk_editor_settings_set(self->editor, &settings) == BLK_OK);
    TEST_CHECK(vim_world_command(self, "set ts=4 sw=4 et") == BLK_OK);
}

/// The text after some keys, with a `|` where the cursor is.
static void check_at(vim_world *world, const char *expected) {
    char without[256];
    const char *mark = strchr(expected, '|');
    TEST_CHECK(mark != NULL && strlen(expected) < sizeof(without));
    const size_t cursor = (size_t)(mark - expected);
    (void)memcpy(without, expected, cursor);
    (void)memcpy(without + cursor, mark + 1, strlen(mark + 1) + 1U);
    vim_world_check(world, without, cursor);
}

static void gives(const char *text, const char *keys, const char *expected) {
    vim_world world;
    pairs_open(&world, blk_grammar_cpp(), text);
    TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    check_at(&world, expected);
    vim_world_close(&world);
}

static void what_opens_closes(void) {
    gives("", "i(", "(|)");
    gives("", "i{", "{|}");
    gives("", "i[", "[|]");
    gives("", "i\"", "\"|\"");
    gives("", "i'", "'|'");
    gives("", "if([{", "f([{|}])");
    gives("", "i(a<Esc>", "(|a)");
    // Not before a letter, nor a quote after one.
    gives("abc", "i(", "(|abc");
    gives("", "idon'", "don'|");
    gives(";", "i(", "(|);");
}

static void what_closes_is_typed_over(void) {
    gives("", "if(a);", "f(a);|");
    gives("", "if([{}])", "f([{}])|");
    gives("", "i\"a\";", "\"a\";|");
    // Only what was closed here: the one of the text stays.
    gives(")", "ia)", "a)|)");
    // Also after leaving the insert and coming back inside of it.
    gives("", "if(a<Esc>ab)", "f(ab)|");
}

static void backspace_deletes_both(void) {
    gives("", "if(<BS>", "f|");
    gives("", "i([<BS>", "(|)");
    gives("", "i([<BS><BS>", "|");
    gives("", "i\"<BS>x", "x|");
    gives("()", "a<BS>", "|)"); // Nobody closed it here.
    gives("", "i(a<BS><BS>", "|");
}

static void enter_opens_a_block(void) {
    gives("", "iint f() {<CR>", "int f() {\n    |\n}");
    gives("", "iint f() {<CR>a;<CR>if (b) {<CR>c;<Esc>",
        "int f() {\n    a;\n    if (b) {\n        c|;\n    }\n}");
    gives("", "if(<CR>x", "f(\n    x|\n)");
    // Without letters its indentation goes away.
    gives("", "i{<CR><Esc>", "{\n|\n}");
    gives("", ":set nosi<CR>i{<CR>", "{\n|}");
    gives("  {}", "f{a<CR>", "  {\n    |\n  }");
}

static void other_commands_do_the_same(void) {
    gives("\n", "if(a)<Esc>j.", "f(a)\nf(a|)");
    gives("\n", "if(a<Esc>j.", "f(a)\nf(|a)");
    gives("\n\n", "qqif(a);<Esc>jq@q", "f(a);\nf(a);\n|");
    gives("", "3if()<Esc>", "f()f()f(|)");
    gives("a b", "cwf(x<Esc>", "f(|x) b");
    // One step of undo.
    gives("ab", "A(x)<Esc>u", "a|b");
    gives("", "if(x<Esc>u<C-r>", "|f(x)");
    // What does not come key by key is written as it is.
    gives("", ":let @a=\"(\"<CR>", "|");
    gives("(", "yli<C-r>\"", "(|(");
}

static void some_modes_close_nothing(void) {
    gives("abcd", "R(", "(|bcd");
    gives("a\nb", "<C-v>jI(<Esc>", "|(a\n(b");
    vim_world world;
    vim_world_open(&world, vim_piece(""), 0, (vim_world_size){.flags = BLK_VIM_CLOSES_PAIRS});
    TEST_CHECK(vim_world_keys(&world, "i(") == BLK_OK);
    check_at(&world, "(|"); // Without a language.
    vim_world_close(&world);
    vim_world_open(&world, vim_piece(""), 0, (vim_world_size){.grammar = blk_grammar_cpp()});
    TEST_CHECK(vim_world_keys(&world, "i({<CR>") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    check_at(&world, "({\n\tx|"); // Without the flag.
    vim_world_close(&world);
}

static void the_settings_of_the_editor_say_which(void) {
    vim_world world;
    pairs_open(&world, blk_grammar_cpp(), "");
    const blk_editor_settings settings = {
        .size = sizeof(settings), .tab_size = 4, .close_quotes = BLK_CLOSE_NEVER};
    TEST_CHECK(blk_editor_settings_set(world.editor, &settings) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "i(\"") == BLK_OK);
    check_at(&world, "(\"|)");
    vim_world_close(&world);
}

/// The model: the same letters in an editor without Vim.
static void model_type(blk_editor *editor, uint32_t letter) {
    const uint8_t byte = (uint8_t)letter;
    blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS,
        .text = &byte,
        .text_bytes = 1};
    if (letter == '\b') {
        command = (blk_editor_command){.size = sizeof(command), .kind = BLK_DO_DELETE_LEFT};
    }
    const blk_result result = blk_editor_do(editor, &command, NULL);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
}

static void letters_are_as_without_vim(uint32_t seed) {
    static const char letters[] = "((()))[[]]{{}}\"\"''\b\b\b\b ;,ab\\";
    vim_world world;
    vim_world model;
    pairs_open(&world, blk_grammar_cpp(), "");
    pairs_open(&model, blk_grammar_cpp(), "");
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    char typed[80] = {0};
    uint32_t state = seed;
    for (uint32_t step = 0; step + 1U < sizeof(typed); step += 1) {
        state = (state * 1103515245U) + 12345U;
        const uint32_t letter = (uint8_t)letters[(state >> 16U) % (sizeof(letters) - 1U)];
        typed[step] = letter == '\b' ? '<' : (char)letter;
        const uint32_t key = letter == '\b' ? BLK_VIM_KEY_BACKSPACE : letter;
        world.time += 1;
        TEST_CHECK(blk_vim_key(world.vim, world.window, key, world.time, NULL) == BLK_OK);
        model_type(model.editor, letter);
        char here[TEXT_MAX];
        char there[TEXT_MAX];
        (void)vim_world_text(&world, here, sizeof(here));
        (void)vim_world_text(&model, there, sizeof(there));
        blk_selection mine = {.anchor = 0};
        blk_selection other = {.anchor = 0};
        TEST_CHECK(blk_editor_selections(world.editor, &mine, 1) == 1);
        TEST_CHECK(blk_editor_selections(model.editor, &other, 1) == 1);
        const bool is_same = strcmp(here, there) == 0 && mine.cursor == other.cursor;
        if (!is_same) {
            (void)printf("seed %u, `%s`:\n  %s\n  %s\n", seed, typed, here, there);
        }
        TEST_CHECK(is_same);
    }
    vim_world_close(&model);
    vim_world_close(&world);
}

static void any_letters_are_as_without_vim(void) {
    for (uint32_t seed = 1; seed <= 300; seed += 1) letters_are_as_without_vim(seed);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_opens_closes),
        TEST_CASE(what_closes_is_typed_over),
        TEST_CASE(backspace_deletes_both),
        TEST_CASE(enter_opens_a_block),
        TEST_CASE(other_commands_do_the_same),
        TEST_CASE(some_modes_close_nothing),
        TEST_CASE(the_settings_of_the_editor_say_which),
        TEST_CASE(any_letters_are_as_without_vim),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
