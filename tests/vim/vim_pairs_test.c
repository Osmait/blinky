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

static void pairs_open_with(
    vim_world *self, const blk_grammar *grammar, const char *text, vim_world_size size) {
    size.grammar = grammar;
    vim_world_open(self, vim_piece(text), 0, size);
    const blk_editor_settings settings = {
        .size = sizeof(settings), .tab_size = 4, .indent_size = 4};
    TEST_CHECK(blk_editor_settings_set(self->editor, &settings) == BLK_OK);
    TEST_CHECK(vim_world_command(self, "set ts=4 sw=4 et") == BLK_OK);
}

static void pairs_open_as(
    vim_world *self, const blk_grammar *grammar, const char *text, uint32_t flags) {
    pairs_open_with(self, grammar, text, (vim_world_size){.flags = flags});
}

static void pairs_open(vim_world *self, const blk_grammar *grammar, const char *text) {
    pairs_open_as(self, grammar, text, BLK_VIM_CLOSES_PAIRS);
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
    gives("ab", "A(x)<Esc>u", "|ab");
    gives("", "if(x<Esc>u<C-r>", "|f(x)");
    // What does not come key by key is written as it is.
    gives("", ":let @a=\"(\"<CR>", "|");
    gives("(", "yli<C-r>\"", "(|(");
}

static void a_text_that_comes_whole_closes_nothing(void) {
    static const char block[] = "if (a) {\n    b;\n}";
    static const char three[] = "if (a) {\n    b;\n}\nif (a) {\n        b;\n}\n|";
    gives(block, "V2jyGo<C-r>\"<Esc>", three);
    gives("a\nb", ":let @a='f(x'<CR>A<C-r>a<Esc>j.", "af(x\nbf(|x");
    gives("", ":let @a='f(x'<CR>2i<C-r>a, <Esc>", "f(x, f(x,| ");
    gives("", ":let @\"='f(x'<CR>i<C-r>\"<Esc>", "f(|x");
    // What is typed around it still closes, also when it is typed again.
    gives("\n", ":let @a='f(x'<CR>i<C-r>a(<Esc>j.", "f(x()\nf(x|()");
    gives("\n", ":let @\"='(}'<CR>i{<C-r>\"<Esc>j.", "{(}}\n{(|}}");
}

/// Nor does who reads `".` see where a paste starts and ends.
static void a_paste_is_only_its_letters(void) {
    gives("", ":let @a='f(x'<CR>i<C-r>a<Esc>:s/$/<C-r>./<CR>", "|f(xf(x");
    vim_world world;
    pairs_open(&world, blk_grammar_cpp(), "");
    TEST_CHECK(vim_world_keys(&world, ":let @a='f(x'<CR>i\xC3\x80<C-r>a<Esc>:reg .<CR>") == BLK_OK);
    const blk_piece said = vim_world_state(&world).message;
    static const char expected[] = "Type Name Content\n  c  \".   \xC3\x80"
                                   "f(x";
    TEST_CHECK(said.text_bytes == strlen(expected));
    TEST_CHECK(memcmp(said.text, expected, strlen(expected)) == 0);
    vim_world_close(&world);
}

/// The model of a paste: the same keys in an engine that closes nothing.
static void model_paste(uint32_t seed) {
    static const char *const pieces[] = {
        "(", ")", "[", "]", "{", "}", "\"", "'", "\n", "\t", "  ", "a", ";", "f(x", "{\n", "\n}"};
    static const char *const texts[] = {"", "()", "{}\n[]", "a {}", "  (\n  )\n", "\"\" ''"};
    static const char *const keys[] = {"i<C-r>\"<Esc>", "i<C-r>a<Esc>", "a<C-r><C-r>\"<Esc>.",
        "a<C-r>\"<Esc>j.", "a<C-r>a<Esc>j.", "2a<C-r>\"<Esc>", "3a<C-r>a, <Esc>",
        "o<C-r>\"<Esc>u<C-r>.", "2o<C-r>a<Esc>", "a<C-r>\"<Esc>a<C-a><Esc>",
        "a<C-r>a<Esc>a<C-r>.<Esc>", "qqa<C-r>\"<Esc>q@q", "qqa<C-r>a<Esc>jq2@q",
        "a<C-r><C-o>\"<Esc>.", "a<C-r><C-p>a<Esc>.", "S<C-r>\"<C-r>a<Esc>.", "R<C-r>\"<Esc>.",
        "aZ<Esc>", "aZ<Esc>j.", "2aZ<Esc>", "qqaZ<Esc>q@q", "aZ<Esc>a<C-a><Esc>"};
    char pasted[64] = "";
    uint32_t state = seed;
    for (uint32_t index = 0; index < 1U + (seed % 6U); index += 1) {
        state = (state * 1103515245U) + 12345U;
        const char *piece = pieces[(state >> 16U) % (sizeof(pieces) / sizeof(pieces[0]))];
        (void)strncat(pasted, piece, sizeof(pasted) - strlen(pasted) - 1U);
    }
    const char *typed = keys[seed % (sizeof(keys) / sizeof(keys[0]))];
    state = (state * 1103515245U) + 12345U;
    const char *text = texts[(state >> 16U) % (sizeof(texts) / sizeof(texts[0]))];
    char now[2][TEXT_MAX];
    uint64_t cursors[2];
    for (uint32_t closes = 0; closes < 2; closes += 1) {
        vim_world world;
        pairs_open_as(&world, blk_grammar_cpp(), text, closes * BLK_VIM_CLOSES_PAIRS);
        TEST_CHECK(blk_vim_register_set(world.vim, '"', vim_piece(pasted), 0) == BLK_OK);
        TEST_CHECK(blk_vim_register_set(world.vim, 'a', vim_piece(pasted), 0) == BLK_OK);
        // `Z` is where the app pastes.
        const char *mark = strchr(typed, 'Z');
        char before[64] = "";
        if (mark != NULL) (void)memcpy(before, typed, (size_t)(mark - typed));
        if (mark != NULL) {
            TEST_CHECK(vim_world_keys(&world, before) == BLK_OK);
            world.time += 1;
            TEST_CHECK(
                blk_vim_text(world.vim, world.window, vim_piece(pasted), world.time) == BLK_OK);
        }
        TEST_CHECK(vim_world_keys(&world, mark != NULL ? mark + 1 : typed) == BLK_OK);
        (void)vim_world_text(&world, now[closes], TEXT_MAX);
        cursors[closes] = vim_world_state(&world).cursor;
        vim_world_close(&world);
    }
    const bool is_same = strcmp(now[0], now[1]) == 0 && cursors[0] == cursors[1];
    if (!is_same) {
        (void)printf("seed %u, `%s` with [%s] in [%s]:\n[%s]\n[%s]\n", seed, typed, pasted, text,
            now[0], now[1]);
    }
    TEST_CHECK(is_same);
}

static void any_paste_is_as_without_pairs(void) {
    for (uint32_t seed = 1; seed <= 500; seed += 1) model_paste(seed);
}

/// A snippet with its first place selected between two brackets, its own ones or some that closed,
/// and a text over it. The cursor is after all of the text, and what comes next goes there (#830).
/// Without the flag of the module the editor still knows the pairs of the snippet.
static void a_text_goes_over_a_place_inside_a_pair(void) {
    static const char *const texts[] = {
        "x", "hello", "\xC3\xA9", "\xE2\x80\x8B", "a\nb", "\xE6\x97\xA5\xE6\x9C\xAC", "\"done\""};
    static const struct {
        const char *keys;
        const char *body;
        const char *before;
        const char *after;
        bool has_pair;
    } cases[] = {{"i(", "${1:b}", "(", ")", true}, {"i(", "${1:some}, ${2:c}", "(", ", c)", true},
        {"i", "foo(${1:b})", "foo(", ")", true},
        {"i", "[${1:some}, ${2:c}];$0", "[", ", c];", true}, {"i", "(a) ${1:b}", "(a) ", "", true},
        {"i", "foo(${1:name})$0", "foo(", ")", true},
        {"i", "foo($1, ${2:b})$0", "foo(", ", b)", true},
        {"i", "console.log($1);$0", "console.log(", ");", true}, {"i", "${1:b};", "", ";", false}};
    const uint32_t texts_count = sizeof(texts) / sizeof(texts[0]);
    const uint32_t count = 2U * texts_count * (uint32_t)(sizeof(cases) / sizeof(cases[0]));
    for (uint32_t index = 0; index < count; index += 1) {
        const bool closes = index % 2U == 0;
        const char *text = texts[index / 2U % texts_count];
        const uint32_t which = index / 2U / texts_count;
        // Without the flag nothing closes what is typed.
        if (!closes && cases[which].keys[1] != 0) continue;
        char expected[64];
        const int size = snprintf(
            expected, sizeof(expected), "%s%s!%s", cases[which].before, text, cases[which].after);
        TEST_CHECK(size > 0 && (size_t)size < sizeof(expected));
        vim_world world;
        pairs_open_as(&world, blk_grammar_cpp(), "", closes ? BLK_VIM_CLOSES_PAIRS : 0U);
        TEST_CHECK(vim_world_keys(&world, cases[which].keys) == BLK_OK);
        const blk_snippet snippet = {.size = sizeof(snippet), .text = vim_piece(cases[which].body)};
        TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
        TEST_CHECK((blk_editor_pairs_count(world.editor) > 0) == cases[which].has_pair);
        TEST_CHECK(blk_vim_text(world.vim, world.window, vim_piece(text), world.time) == BLK_OK);
        const uint64_t end = strlen(cases[which].before) + strlen(text);
        TEST_CHECK(vim_world_state(&world).cursor == end);
        TEST_CHECK(vim_world_keys(&world, "!") == BLK_OK);
        vim_world_check(&world, expected, end + 1U);
        vim_world_close(&world);
    }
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
    const test_part part = test_part_asked();
    for (uint32_t seed = 1 + part.at; seed <= 300; seed += part.count) {
        letters_are_as_without_vim(seed);
    }
}

#define SAME_RUNS 900U
#define SAME_KEYS 9U
#define SAME_SAFE 16U
#define SAME_BYTES 1036U // The text, and what a key asks for. With one more, a later key asks.
#define SAME_ROOMS 40U
#define SAME_ROOMS_MIN 100U // How many of the runs have to wait, at least.

/// How the same keys are given.
typedef enum same_way {
    SAME_APART,   // One call for each one, as a person types.
    SAME_AT_ONCE, // One call for all.
    SAME_WAITS,   // One call, and the document has little room.
    SAME_MAPPING, // A key that types all of them.
    SAME_WAYS,
} same_way;

/// Some keys of an insert that closes pairs, and then its repeats, given in several ways. The
/// editor remembers a pair until its cursor leaves it, and it hears where the cursor is at the end
/// of each call: the text is the same in any case (#807).
static void any_keys_are_the_same_in_one_call(void) {
    const test_part part = test_part_asked();
    // The ones after the first `SAME_SAFE` may fail, and then a mapping ends there, as in Vim.
    static const char *const keys[] = {"\"", "\"", "\"", "\"x", "(", ")", "{", "}", "x", "<CR>",
        "<CR>", "<Esc>a", "<Esc>A", "<Esc>o", "<Esc>O", "<Esc>I", "<BS>", "<C-w>", "<C-u>",
        "<Left>", "<Right>", "<Esc>2.i", "<Esc>.a", "<Esc>j.i", "<C-o>2.", "<C-o>l", "<C-o>0"};
    static const char *const firsts[] = {"i", "2i", "3a", "o", "2o", "A", "2O", "cw"};
    static const char *const lasts[] = {"<Esc>", "<Esc>2.", "<Esc>.", "<Esc>3.", "<Esc>j0."};
    static char texts[SAME_WAYS][WORLD_DOCUMENT_BYTES + 1U];
    test_random random = {.state = 807U};
    uint32_t rooms = 0;
    uint32_t wrong = 0;
    for (uint32_t run = 0; run < SAME_RUNS; run += 1) {
        const char *typed[SAME_KEYS + 2U];
        char all[128] = {0};
        const bool is_safe = run % 2U == 0;
        const uint32_t which = is_safe ? SAME_SAFE : sizeof(keys) / sizeof(keys[0]);
        const uint32_t ways = is_safe ? SAME_WAYS : SAME_MAPPING;
        for (uint32_t index = 0; index < SAME_KEYS + 2U; index += 1) {
            const uint32_t chance = test_random_next(&random);
            typed[index] = index == 0 ? firsts[chance % (sizeof(firsts) / sizeof(firsts[0]))]
                           : index <= SAME_KEYS
                               ? keys[chance % which]
                               : lasts[chance % (sizeof(lasts) / sizeof(lasts[0]))];
            test_text_add(all, sizeof(all), typed[index]);
        }
        if (run % part.count != part.at) continue;
        uint64_t cursors[SAME_WAYS] = {0};
        for (uint32_t way = 0; way < ways; way += 1) {
            vim_world world;
            const uint32_t room = SAME_BYTES + (run % SAME_ROOMS);
            pairs_open_with(&world, blk_grammar_cpp(), "int a;\nint b;",
                (vim_world_size){.flags = BLK_VIM_CLOSES_PAIRS,
                    .document_bytes = way == SAME_WAITS ? room : 0U});
            world.gives_room = true;
            if (way == SAME_MAPPING) {
                char line[sizeof(all) + 16U] = "nnoremap Q ";
                test_text_add(line, sizeof(line), all);
                TEST_CHECK(vim_world_command(&world, line) == BLK_OK);
            }
            for (uint32_t index = 0; way == SAME_APART && index < SAME_KEYS + 2U; index += 1) {
                (void)vim_world_keys(&world, typed[index]);
            }
            if (way == SAME_MAPPING) (void)vim_world_keys(&world, "Q");
            if (way == SAME_AT_ONCE || way == SAME_WAITS) (void)vim_world_keys(&world, all);
            (void)vim_world_text(&world, texts[way], sizeof(texts[way]));
            cursors[way] = vim_world_state(&world).cursor;
            if (way == SAME_WAITS) rooms += world.rooms_given;
            vim_world_close(&world);
            const bool is_same = strcmp(texts[way], texts[SAME_APART]) == 0 &&
                                 cursors[way] == cursors[SAME_APART];
            if (!is_same) {
                (void)fprintf(stderr, "%s in the way %u is [%s] at %u, and key by key [%s] at %u\n",
                    all, way, texts[way], (uint32_t)cursors[way], texts[SAME_APART],
                    (uint32_t)cursors[SAME_APART]);
            }
            wrong += is_same ? 0U : 1U;
        }
    }
    rooms *= part.count;
    if (rooms < SAME_ROOMS_MIN) (void)fprintf(stderr, "only %u waited for room\n", rooms);
    TEST_CHECK(rooms >= SAME_ROOMS_MIN);
    TEST_CHECK(wrong == 0);
}

// The first ones are slow, and do only the part that BLINKY_TEST_PART asks for. The other ones are
// in its first part.
#define DIVIDED_CASES 2U

int main(void) {
    static const test_case cases[] = {TEST_CASE(any_keys_are_the_same_in_one_call),
        TEST_CASE(any_letters_are_as_without_vim), TEST_CASE(what_opens_closes),
        TEST_CASE(what_closes_is_typed_over), TEST_CASE(backspace_deletes_both),
        TEST_CASE(enter_opens_a_block), TEST_CASE(other_commands_do_the_same),
        TEST_CASE(a_text_that_comes_whole_closes_nothing), TEST_CASE(a_paste_is_only_its_letters),
        TEST_CASE(any_paste_is_as_without_pairs), TEST_CASE(a_text_goes_over_a_place_inside_a_pair),
        TEST_CASE(some_modes_close_nothing), TEST_CASE(the_settings_of_the_editor_say_which)};
    const bool is_first = test_part_asked().at == 0;
    return test_run(cases, is_first ? sizeof(cases) / sizeof(cases[0]) : DIVIDED_CASES);
}
