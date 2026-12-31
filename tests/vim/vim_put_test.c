// `:put` and `:iput`, row by row, as Neovim 0.13 does them, and what waits for the clipboard of the
// app while one of them asks for it.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_BYTES 4096U
#define CHECK_ROWS(rows) check_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))

/// Some keys over a text. `says` is how the message starts, or NULL if none says that it failed.
typedef struct put_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
    const char *says;
} put_row;

static bool row_is_right(const put_row *row, const blk_vim_state *state, const char *after) {
    if (strcmp(after, row->after) != 0 || state->cursor != row->cursor) return false;
    if (row->says == NULL) return state->message_level != BLK_VIM_FAILS;
    const size_t size = strlen(row->says);
    return state->message.text_bytes >= size && memcmp(state->message.text, row->says, size) == 0;
}

static void check_rows(const put_row *rows, uint32_t count) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const put_row *row = &rows[index];
        char after[TEXT_BYTES];
        vim_world world;
        vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, row->keys);
        (void)vim_world_text(&world, after, sizeof(after));
        const blk_vim_state state = vim_world_state(&world);
        if (!row_is_right(row, &state, after)) {
            wrong += 1;
            (void)fprintf(stderr, "[%s] %s\n  gives [%s] at %u, and not [%s] at %u: %.*s\n",
                row->text, row->keys, after, (uint32_t)state.cursor, row->after,
                (uint32_t)row->cursor, (int)state.message.text_bytes,
                (const char *)state.message.text);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

#define THREE "one\ntwo\nthree"

static void a_register_goes_in_lines_of_its_own(void) {
    static const put_row rows[] = {
        {THREE, "yl:put<CR>", "one\no\ntwo\nthree", 4, NULL},
        {THREE, "yy:put<CR>", "one\none\ntwo\nthree", 4, NULL},
        {THREE, "yy:pu!<CR>", "one\none\ntwo\nthree", 0, NULL},
        {THREE, "l<C-v>jly:put<CR>", "one\nne\nwo\ntwo\nthree", 7, NULL},
        {THREE, "l<C-v>jly:put!<CR>", "ne\nwo\none\ntwo\nthree", 3, NULL},
        {THREE, "lvjy:put<CR>", "one\nne\ntw\ntwo\nthree", 7, NULL},
        {"  one\ntwo\n  three", "yyj:put<CR>", "  one\ntwo\n  one\n  three", 12, NULL},
        {THREE, "2yyG$:put<CR>jix<Esc>", "one\ntwo\nthree\none\nxtwo", 18, NULL},
        {"", ":let @a=\"x\"<CR>:put a<CR>", "\nx", 1, NULL},
        // An area that is selected is its lines.
        {THREE, "ylVj:put<CR>", "one\ntwo\no\nthree", 8, NULL},
        {THREE, "ylVj:put!<CR>", "one\no\ntwo\nthree", 4, NULL},
        {THREE, "yyi<C-o>:put<CR>x<Esc>", "one\nxone\ntwo\nthree", 4, NULL},
        {THREE, "yyd:put<CR>", THREE, 0, NULL},
    };
    CHECK_ROWS(rows);
}

static void the_line_may_be_the_one_before_the_first(void) {
    static const put_row rows[] = {
        {THREE, "yyj:0put<CR>", "one\none\ntwo\nthree", 0, NULL},
        {THREE, "yyj:0put!<CR>", "one\none\ntwo\nthree", 0, NULL},
        {THREE, "yyj:$put<CR>", "one\ntwo\nthree\none", 14, NULL},
        {THREE, "yyj:1,2put<CR>", "one\ntwo\none\nthree", 8, NULL},
        {THREE, "yy:/th/put<CR>", "one\ntwo\nthree\none", 14, NULL},
        {THREE, "yyj:.-1put<CR>", "one\none\ntwo\nthree", 4, NULL},
        {"  one\ntwo", "yl:-put<CR>", " \n  one\ntwo", 0, NULL},
        {"  one\ntwo", "yl:0,1put<CR>", "  one\n \ntwo", 6, NULL},
        {"  one\ntwo", "yl:0,0put<CR>", " \n  one\ntwo", 0, NULL},
        {"  one\ntwo", "yl:0;+1put<CR>", "  one\n \ntwo", 6, NULL},
        {"  one\ntwo", "yl:-2put<CR>", "  one\ntwo", 0, "E16"},
        {THREE, "yy:5put<CR>", THREE, 0, "E16"},
        {"", ":let @a=\"x\"<CR>:0put a<CR>", "x\n", 0, NULL},
    };
    CHECK_ROWS(rows);
}

static void the_name_of_a_register_may_come_after_it(void) {
    static const put_row rows[] = {
        {THREE, "\"ayyj:pu a<CR>", "one\ntwo\none\nthree", 8, NULL},
        {THREE, "\"ayyj:put!a<CR>", "one\none\ntwo\nthree", 4, NULL},
        {THREE, "\"ayl:put A<CR>", "one\no\ntwo\nthree", 4, NULL},
        {THREE, "x:put -<CR>", "ne\no\ntwo\nthree", 3, NULL},
        {THREE, "yl:d<CR>:put 1<CR>", "two\none\nthree", 4, NULL},
        {THREE, "/tw<CR>:put /<CR>", "one\ntwo\ntw\nthree", 8, NULL},
        {THREE, "\"ayyj:puta<CR>", THREE, 4, "E492"},
        {THREE, "\"ayyj:put ab<CR>", THREE, 4, "E488: Trailing characters: b"},
        {THREE, "\"ayyj:put a b<CR>", THREE, 4, "E488: Trailing characters: b"},
        {THREE, "yl:put ;<CR>", THREE, 0, "E488: Trailing characters: ;"},
        {THREE, "yl:put !<CR>", THREE, 0, "E488: Trailing characters: !"},
        // What comes after a quote says nothing.
        {THREE, "\"ayl:put a \"xx<CR>", "one\no\ntwo\nthree", 4, NULL},
        {THREE, "\"ayl:put a\"xx<CR>", "one\no\ntwo\nthree", 4, NULL},
        {THREE, "yl:put \"a<CR>", "one\no\ntwo\nthree", 4, NULL},
        {THREE, "yl:put =1+1<CR>", THREE, 0, "E15: Invalid expression: 1+1"},
    };
    CHECK_ROWS(rows);
}

/// One that has nothing in it is an empty line, and one that nobody wrote is an error.
static void an_empty_register_is_an_empty_line(void) {
    static const put_row rows[] = {
        {THREE, ":let @a=\"\"<CR>:put a<CR>", "one\n\ntwo\nthree", 4, NULL},
        {"\ntwo", "yl:put<CR>", "\n\ntwo", 1, NULL},
        {"\ntwo", "\"ayl:put a<CR>", "\n\ntwo", 1, NULL},
        {THREE, ":put _<CR>", "one\n\ntwo\nthree", 4, NULL},
        {THREE, ":put b<CR>", THREE, 0, "E353: Nothing in register b"},
        {THREE, "l:3put b<CR>", THREE, 9, "E353: Nothing in register b"},
        {THREE, "yl:put b|put<CR>", THREE, 0, "E353: Nothing in register b"},
        {THREE, ":put .<CR>", THREE, 0, "E29: No inserted text yet"},
        {"    one two\nend", "$:put .<CR>", "    one two\nend", 4, "E29: No inserted text yet"},
        {"one\n    two\nend", "$:2put! .<CR>", "one\n    two\nend", 8, "E29"},
        // As nobody has typed a line before this one, nor searched.
        {THREE, ":put :<CR>", THREE, 0, "E30: No previous command line"},
        {THREE, "l:$put! :<CR>", THREE, 9, "E30: No previous command line"},
        {THREE, ":put /<CR>", THREE, 0, "E35: No previous regular expression"},
        {THREE, ":iput /<CR>", THREE, 0, "E35: No previous regular expression"},
        {THREE, ":put /|put :<CR>", THREE, 0, "E35: No previous regular expression"},
        {THREE, ":let @/=\"\"<CR>:put /<CR>", THREE, 0, "E35: No previous regular expression"},
    };
    CHECK_ROWS(rows);
}

/// Who yanked nothing puts nothing, and what comes after goes on. As Neovim 0.13.
static void a_put_of_nothing_is_no_error(void) {
    static const put_row rows[] = {
        {"1,\"a\"\n2,\"\"\n3,\"c\"", "qqyi\"$pj0q2@q", "1,\"a\"a\n2,\"\"\n3,\"c\"c", 17, NULL},
        {"1,\"a\"\n2,\"\"\n3,\"c\"", ":nnoremap Q yi\"$p:s/$/;/<lt>CR>j<CR>QQQ",
            "1,\"a\"a;\n2,\"\";\n3,\"c\"c;", 14, NULL},
        {"\nabcdef gh", "\"ay$jl:normal viw\"apx<CR>", "\ngh", 1, NULL},
        {"\nabcdef gh\nxy", "\"ay$jl:normal V\"apx<CR>", "\n\nxy", 1, NULL},
        {"\nabcdef gh\nxyzz", "\"ay$jl:normal <C-v>j\"apx<CR>", "\nabcdef gh\nxzz", 12, NULL},
        // It is a step of undo.
        {"\nabcdef", "\"ay$jlx3l\"apu", "\nacdef", 5, NULL},
        {"\nabcdef", "\"ay$jlx3l\"apuu", "\nabcdef", 2, NULL},
        // What nobody wrote ends the keys.
        {"\nabcdef", "jl:normal \"zpx<CR>", "\nabcdef", 2, "E353: Nothing in register z"},
        {"\nabcdef", "jl:normal viw\"zpx<CR>", "\n", 1, "E353: Nothing in register z"},
        {"\nabcdef", "jl:normal \".px<CR>", "\nabcdef", 2, "E29: No inserted text yet"},
        {"\nabcdef", "jl:normal v\".px<CR>", "\nabcdef", 2, "E29: No inserted text yet"},
        {"\nabcdef", "jl:normal \":px<CR>", "\nabcdef", 2, "E30: No previous command line"},
        {"\nabcdef", "jl:normal \"/px<CR>", "\nabcdef", 2, "E35: No previous regular expression"},
        {"\nabcdef", "jl:normal i<C-v><C-r>/x<CR>", "\nabcdef", 1, "E35"},
        {"\nabcdef", "jl:nmap Q :s/a/<lt>C-r>/<lt>CR>x<CR>Q<Esc>", "\nabcdef", 2, "E35"},
        {"\nabcdef", "jl:normal i<C-v><C-a>x<CR>", "\nabcdef", 1, "E29: No inserted text yet"},
        {"\nabcdef", "jl:normal i<C-v><C-r>.x<CR>", "\nabcdef", 1, "E29: No inserted text yet"},
        {"\nabcdef", "jl:imap Q <lt>C-a>x<CR>iQy<Esc>", "\naybcdef", 2, ""},
        {"\nabcdef", "jl:imap Q <lt>C-r>.x<CR>iQy<Esc>", "\naybcdef", 2, ""},
        {"\nabcdef", "jli<C-a>x<Esc>", "\naxbcdef", 2, ""},
        {"\nabcdef", "jl:nmap Q :s/a/<lt>C-r>./<lt>CR>x<CR>Q<Esc>", "\nabcdef", 2, "E29"},
        {"\nabcdef", "jl:s/a/x<C-r>.y/<CR>", "\nxybcdef", 1, "E29"},
        {"\nabcdef", "jl:normal @yx<CR>", "\nabcdef", 2, NULL},
        {"\nabcdef", "\"ay$jl:normal @ax<CR>", "\nacdef", 2, NULL},
        {"\nabcdef", "jl:normal @_x<CR>", "\nacdef", 2, NULL},
    };
    CHECK_ROWS(rows);
}

/// The area goes away also if the register says an error, and `.` does it again: over what the
/// first one left in the register.
static void an_area_that_took_nothing_is_repeated(void) {
    static const put_row rows[] = {
        {"abc\nde\nfg", "lVp", "de\nfg", 0, "E353: Nothing in register \""},
        {"abc\nde\nfg", "lVp.", "abc\nfg", 0, ""},
        {"abc\nde\nfg", "lvp.", "ab\nde\nfg", 1, ""},
        {"abc\nde\nfg", "lV\"zp.", "fg", 0, "E353: Nothing in register z"},
        {"abc\nde\nfg\nhi", "lVjp.", "abc\nde", 0, ""},
        {"abc\nde\nfg\nhi", "l<C-v>jp.", "ab\nde\nfg\nhi", 1, ""},
        // The keys of a macro end there.
        {"abc\nde\nfg", "l:normal Vpx<CR>", "de\nfg", 0, "E353: Nothing in register \""},
    };
    CHECK_ROWS(rows);
}

/// The rule: after a register that has nothing, in any way, a put changes nothing and what is typed
/// after it in a macro is done.
static void every_put_of_nothing_goes_on(void) {
    static const char *const yanks[] = {
        "y$", "\"ay$", "yiw", "jjyi(", "jjyi\"", ":let @a=\"\"<CR>", ":let @\"=\"\"<CR>", "qaq"};
    static const char *const registers[] = {"", "\"a", "", "", "", "\"a", "", "\"a"};
    static const char *const puts[] = {"p", "P", "gp", "gP", "]p", "[p", "3p", "\"_p"};
    static const char text[] = "\nabc\nd()\"\"";
    for (uint32_t index = 0; index < 8U * 8U; index += 1) {
        char keys[64];
        const char *put = puts[index % 8U];
        const int size = snprintf(keys, sizeof(keys), "%sgg0j:normal %s%six<CR>", yanks[index / 8U],
            put[0] == '"' ? "" : registers[index / 8U], put);
        TEST_CHECK(size > 0 && size < (int)sizeof(keys));
        vim_world world;
        char after[TEXT_BYTES];
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        (void)vim_world_text(&world, after, sizeof(after));
        const bool is_good = strcmp(after, "\nxabc\nd()\"\"") == 0;
        if (!is_good) (void)fprintf(stderr, "%s gives [%s]\n", keys, after);
        TEST_CHECK(is_good);
        vim_world_close(&world);
    }
}

/// The last insert is typed again: a Backspace of it deletes. No line gets an indentation.
static void the_last_insert_is_typed_again(void) {
    static const put_row rows[] = {
        {"one\ntwo", "a<Esc>:put .<CR>", "one\n\ntwo", 4, NULL}, // An insert of nothing.
        {"one\ntwo", "ax<Esc>a<Esc>:put! .<CR>", "\noxne\ntwo", 0, NULL},
        {"one\ntwo", "ax<BS><Esc>:put .<CR>", "one\n\ntwo", 4, NULL},
        {THREE, "ixy<Esc>:put .<CR>", "xyone\nxy\ntwo\nthree", 6, NULL},
        {"  one\ntwo", "Aab<Esc>:put .<CR>", "  oneab\nab\ntwo", 8, NULL},
        {"  one\ntwo", "Aab<BS>c<Esc>:put .<CR>", "  oneac\nac\ntwo", 8, NULL},
        {"  one\ntwo", "Aab<CR>c<Esc>:put .<CR>", "  oneab\n  c\nab\nc\ntwo", 12, NULL},
        {"  one\ntwo", "Aab<C-w>c<Esc>:put .<CR>", "  onec\nc\ntwo", 7, NULL},
        {"  one\ntwo", "oab<Esc>k:put! .<CR>", "ab\n  one\n  ab\ntwo", 0, NULL},
        {"  one\ntwo", "ixy<Esc>:put .|s/x/z/<CR>", "xy  one\nzy\ntwo", 8, NULL},
        {"  one\ntwo", "A <Esc>:g/o/put .<CR>", "  one \n \ntwo\n ", 13, NULL},
        {"  one\ntwo", "Aab<Esc>:put .<CR>u", "  oneab\ntwo", 6, NULL},
        {"  one\ntwo", "Aab<Esc>:iput .<CR>", "  oneab\nab\ntwo", 8, NULL},
    };
    CHECK_ROWS(rows);
}

static void it_goes_with_other_commands(void) {
    static const put_row rows[] = {
        {THREE, "yl:g/o/put<CR>", "one\no\ntwo\no\nthree", 10, NULL},
        {THREE, "yl:g/o/put!<CR>", "o\none\no\ntwo\nthree", 6, NULL},
        {THREE, "yl:g/o/put<CR>u", THREE, 0, NULL},
        {THREE, "yy:g/./put<CR>", "one\none\ntwo\none\nthree\none", 22, NULL},
        {THREE, "2yy:put|s/o/X/<CR>", "one\none\ntwX\ntwo\nthree", 8, NULL},
        {"  one\ntwo", "yl:put|put<CR>", "  one\n \n \ntwo", 8, NULL},
        {"  one\ntwo", "yl:put|undo<CR>", "  one\ntwo", 0, NULL},
        {THREE, "yy:nnoremap Q :put<lt>CR>A!<lt>Esc><CR>Q", "one\none!\ntwo\nthree", 7, NULL},
        {THREE, "yyqa:put<CR>q2@a", "one\none\none\none\ntwo\nthree", 12, NULL},
        {THREE, "yy:put<CR>2@:", "one\none\none\none\ntwo\nthree", 12, NULL},
        // It is no change for the dot.
        {THREE, "xj:put<CR>.", "ne\ntwo\n\nthree", 7, NULL},
        {THREE, "yyj:put<CR>u<C-r>", "one\ntwo\none\nthree", 4, NULL},
        {THREE, "yyj:put<CR>`]ix<Esc>", "one\ntwo\nonxe\nthree", 10, NULL},
        {THREE, "jjyl:put<CR>u", THREE, 8, NULL},
    };
    CHECK_ROWS(rows);
}

static void iput_has_the_indentation_of_the_line(void) {
    static const put_row rows[] = {
        {"  one\ntwo\n  three", "yyj:iput<CR>", "  one\ntwo\none\n  three", 10, NULL},
        {"  one\ntwo\n  three", "yyj:ip!<CR>", "  one\none\ntwo\n  three", 6, NULL},
        {"  one\ntwo\n  three", "jyyk:iput<CR>", "  one\n  two\ntwo\n  three", 8, NULL},
        {"  one\ntwo\n  three", "jyyk:0iput<CR>", "  two\n  one\ntwo\n  three", 2, NULL},
        {"  one\n\ttwo\n  three", "yjj:iput<CR>", "  one\n\ttwo\n\tone\n\t      two\n  three", 23,
            NULL},
        {"  one\n\ttwo\n  three", "jylk:iput<CR>", "  one\n  \n\ttwo\n  three", 7, NULL},
        {"  one\ntwo", "lvj\"by:iput b<CR>", "  one\n  one\n tw\ntwo", 13, NULL},
        {"  one\n\n    x\ny", "3yyjjj:iput<CR>", "  one\n\n    x\ny\none\n\n  x", 22, NULL},
        {"  one\ntwo", ":iput c<CR>", "  one\ntwo", 0, "E353: Nothing in register c"},
        {"  one\ntwo", "yyj:g/o/iput<CR>", "  one\n  one\ntwo\none", 16, NULL},
    };
    CHECK_ROWS(rows);
}

// The clipboard ----------------------------------------------------------------------------------

/// The next request of the clipboard, or zero if there is none.
static uint32_t clipboard_asked(vim_world *world) {
    blk_vim_event event = {.size = sizeof(event)};
    uint32_t number = 0;
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        if (event.kind != BLK_VIM_EVENT_REQUEST) continue;
        if (event.request == BLK_VIM_REQUEST_CLIPBOARD_WRITE) continue; // Of an `x`.
        TEST_CHECK(event.request == BLK_VIM_REQUEST_CLIPBOARD_READ);
        TEST_CHECK(event.reg == '+' || event.reg == '*');
        TEST_CHECK(number == 0 && (event.flags & BLK_VIM_EVENT_WAITS) != 0);
        number = event.request_number;
    }
    return number;
}

/// Some keys that ask for the clipboard, each time with another text: `1`, `2`...
typedef struct clipboard_row {
    const char *keys;
    const char *after;
    uint64_t cursor;
    uint32_t asks;
} clipboard_row;

/// All that comes after it waits: the rest of the line, the lines of a `:g`, and what was typed.
static void what_comes_after_waits_for_the_clipboard(void) {
    static const clipboard_row rows[] = {
        {":put +<CR>", "one\n1\ntwo", 4, 1},
        {":put! +<CR>x", "\none\ntwo", 0, 1},
        {":0put +<CR>jx", "1\nne\ntwo", 2, 1},
        {":s/o/x/|put +|s/1/&a/|s/a/b/<CR>x", "xne\nb\ntwo", 4, 1},
        {":g/o/put +<CR>x", "one\n1\ntwo\n", 10, 2},
        {":g/o/put +|s/$/a/<CR>x", "one\n1a\ntwo\na", 11, 2},
        {":set cb=unnamedplus<CR>:put<CR>x", "one\n\ntwo", 4, 1},
        {":set cb=unnamedplus<CR>:put \"<CR>x", "one\n\ntwo", 4, 1},
        {":nnoremap Q :put +<lt>CR>A!<lt>Esc><CR>Qx", "one\n1\ntwo", 4, 1},
        {":put +<CR>u", "one\ntwo", 0, 1},
        {":iput +<CR>", "one\n1\ntwo", 4, 1},
        {"i<C-o>:put +<CR>x<Esc>", "one\nx1\ntwo", 4, 1},
        {"qa:put +<CR>q@a", "one\n1\n2\ntwo", 6, 2},
        {":normal! ix<CR>:put +<CR>", "xone\n1\ntwo", 5, 1},
        // The operator goes from where the line was opened to the last line that was put.
        {"d:put +<CR>", "1\ntwo", 0, 1},
        {"gU:put +<CR>", "ONE\n1\ntwo", 0, 1},
    };
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const clipboard_row *row = &rows[index];
        char after[TEXT_BYTES];
        char text[2] = "0";
        uint32_t asks = 0;
        vim_world world;
        vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, row->keys);
        for (uint32_t number = clipboard_asked(&world); number != 0;
            number = clipboard_asked(&world)) {
            TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0);
            asks += 1;
            TEST_CHECK(asks < 9U);
            text[0] = (char)('0' + asks);
            const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece(text)};
            TEST_CHECK(blk_vim_answer(world.vim, number, &reply, 5000) == BLK_OK);
        }
        (void)vim_world_text(&world, after, sizeof(after));
        const blk_vim_state state = vim_world_state(&world);
        if (strcmp(after, row->after) != 0 || state.cursor != row->cursor || asks != row->asks) {
            wrong += 1;
            (void)fprintf(stderr, "%s gives [%s] at %u with %u asked, and not [%s] at %u\n",
                row->keys, after, (uint32_t)state.cursor, asks, row->after, (uint32_t)row->cursor);
        }
        TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) == 0 && state.mode == BLK_VIM_NORMAL);
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// An app that has no clipboard says why. The command ends there, with the rest of its line, and
/// what was typed after it goes on, as after `"+p`.
static void a_clipboard_that_is_refused_ends_the_command(void) {
    static const char *const keys[] = {
        ":put +<CR>", ":put +|d<CR>", ":g/o/put +<CR>", "d:put +<CR>"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        for (uint32_t way = 0; way < 2; way += 1) {
            vim_world world;
            vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
            (void)vim_world_keys(&world, keys[index]);
            const uint32_t number = clipboard_asked(&world);
            TEST_CHECK(number != 0);
            if (way == 1) TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
            const blk_vim_reply reply = {
                .size = sizeof(reply), .is_failed = 1, .message = vim_piece("Not allowed")};
            TEST_CHECK(blk_vim_answer(world.vim, number, &reply, 5000) == BLK_OK);
            TEST_CHECK(clipboard_asked(&world) == 0);
            const blk_vim_state state = vim_world_state(&world);
            TEST_CHECK(state.mode == BLK_VIM_NORMAL && (state.flags & BLK_VIM_STATE_WAITING) == 0);
            vim_world_check(&world, way == 0 ? "one\ntwo" : "ne\ntwo", 0);
            if (way == 0) {
                TEST_CHECK(state.message_level == BLK_VIM_FAILS);
                TEST_CHECK(state.message.text_bytes == 11);
                TEST_CHECK(memcmp(state.message.text, "Not allowed", 11) == 0);
            }
            // The next one asks again.
            TEST_CHECK(vim_world_keys(&world, "gg:put +<CR>") == BLK_OK);
            TEST_CHECK(clipboard_asked(&world) != 0);
            TEST_CHECK(blk_vim_escape(world.vim, world.window, 6000) == BLK_OK);
            TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
            vim_world_close(&world);
        }
    }
}

/// A line of the app waits too, whatever the mode was.
static void a_line_of_the_app_waits_too(void) {
    static const char *const modes[] = {"", "ix", "v", "R", ":s/a", "d"};
    for (uint32_t index = 0; index < sizeof(modes) / sizeof(modes[0]); index += 1) {
        vim_world world;
        char after[TEXT_BYTES];
        vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, modes[index]) == BLK_OK);
        TEST_CHECK(clipboard_asked(&world) == 0);
        TEST_CHECK(blk_vim_command(world.vim, world.window, vim_piece("put +"), 5000) == BLK_OK);
        const uint32_t number = clipboard_asked(&world);
        TEST_CHECK(number != 0);
        const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece("1")};
        TEST_CHECK(blk_vim_answer(world.vim, number, &reply, 5000) == BLK_OK);
        (void)vim_world_text(&world, after, sizeof(after));
        TEST_CHECK(strcmp(after, index == 1 ? "xone\n1\ntwo" : "one\n1\ntwo") == 0);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        vim_world_close(&world);
    }
}

/// The app answers with a text, or that it has none.
static void clipboard_give(vim_world *world, uint32_t number, const char *text) {
    blk_vim_reply reply = {.size = sizeof(reply), .is_failed = text == NULL ? 1U : 0U};
    if (text != NULL) reply.text = vim_piece(text);
    TEST_CHECK(number != 0);
    TEST_CHECK(blk_vim_answer(world->vim, number, &reply, world->time) == BLK_OK);
}

static void click(vim_world *world, uint64_t place, bool is_told) {
    if (is_told) {
        vim_world_click(world, place);
    } else {
        vim_world_select(world, place, place);
    }
}

/// Both have the same, and say so after each key.
static void worlds_same(vim_world *one, vim_world *other, const char *start, const char *keys) {
    char text[TEXT_BYTES];
    char text_other[TEXT_BYTES];
    const blk_vim_state state = vim_world_state(one);
    const blk_vim_state state_other = vim_world_state(other);
    (void)vim_world_text(one, text, sizeof(text));
    (void)vim_world_text(other, text_other, sizeof(text_other));
    if (strcmp(text, text_other) == 0 && state.cursor == state_other.cursor &&
        state.mode == state_other.mode && state.flags == state_other.flags) {
        return;
    }
    (void)fprintf(stderr, "%s, and after %s: [%s] at %u, and not [%s] at %u\n", start, keys, text,
        (uint32_t)state.cursor, text_other, (uint32_t)state_other.cursor);
    TEST_CHECK(false);
}

/// A person clicks before the app has its clipboard. The register goes there, and all is as if the
/// click had come before CTRL-R: the text, undo, `.` and where CTRL-W stops.
static void a_click_while_it_waits_is_one_of_before(void) {
    static const char *const starts[] = {
        "i", "iab", "Aab", "Rx", "oz", "3ix", "<C-v>jI", "a<Left>x"};
    static const char *const names[] = {
        "<C-r>+", "<C-r><C-r>+", "<C-r><C-o>+", "<C-r><C-p>+", "<C-r>*"};
    static const uint64_t places[] = {0, 3, 6};
    static const char *const after[] = {"c d<C-w>", "Z<Esc>", "u", "u", "<C-r>", "."};
    const uint32_t starts_count = sizeof(starts) / sizeof(starts[0]);
    const uint32_t names_count = sizeof(names) / sizeof(names[0]);
    for (uint32_t index = 0; index < starts_count * names_count; index += 1) {
        const char *start = starts[index / names_count];
        const char *name = names[index % names_count];
        const uint64_t place = places[(index + (index / names_count)) % 3U];
        vim_world late;
        vim_world early;
        vim_world_open(&late, vim_piece("one\ntwo"), 1, (vim_world_size){0});
        vim_world_open(&early, vim_piece("one\ntwo"), 1, (vim_world_size){0});
        (void)vim_world_keys(&late, start);
        (void)vim_world_keys(&late, name);
        click(&late, place, index % 2U == 0);
        clipboard_give(&late, clipboard_asked(&late), "x y");
        (void)vim_world_keys(&early, start);
        click(&early, place, true);
        (void)vim_world_keys(&early, name);
        clipboard_give(&early, clipboard_asked(&early), "x y");
        worlds_same(&late, &early, start, name);
        for (uint32_t step = 0; step < sizeof(after) / sizeof(after[0]); step += 1) {
            (void)vim_world_keys(&late, after[step]);
            (void)vim_world_keys(&early, after[step]);
            const uint32_t number = clipboard_asked(&late); // `.` puts it again.
            const uint32_t number_early = clipboard_asked(&early);
            TEST_CHECK((number != 0) == (number_early != 0));
            if (number != 0) clipboard_give(&late, number, "x y");
            if (number != 0) clipboard_give(&early, number_early, "x y");
            worlds_same(&late, &early, start, after[step]);
        }
        vim_world_close(&late);
        vim_world_close(&early);
    }
}

/// Its Escape was typed already, so a click ends an insert that is written again for its count.
static void a_click_ends_an_insert_with_a_count(void) {
    static const char *const keys[] = {"3i<C-r><C-o>+ab<Esc>", "I<C-o>3i<C-r><C-o>+ab<Esc><Esc>",
        "3o<C-r><C-p>+<Esc>", "3A<C-r><C-o>+<Esc>", "3R<C-r><C-o>+<Esc>"};
    for (uint32_t index = 0; index < 4U * sizeof(keys) / sizeof(keys[0]); index += 1) {
        char text[TEXT_BYTES];
        char after[TEXT_BYTES];
        vim_world world;
        vim_world_open(&world, vim_piece("one two"), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, keys[index / 4U]);
        clipboard_give(&world, clipboard_asked(&world), "xy");
        const uint32_t number = clipboard_asked(&world);
        (void)vim_world_text(&world, text, sizeof(text));
        click(&world, 5, index % 2U == 0);
        clipboard_give(&world, number, index % 4U < 2U ? "xy" : NULL);
        (void)vim_world_text(&world, after, sizeof(after));
        TEST_CHECK(strcmp(text, after) == 0);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(state.mode == BLK_VIM_NORMAL && (state.flags & BLK_VIM_STATE_WAITING) == 0);
        // The answer was for nobody, so the next command asks again.
        (void)vim_world_keys(&world, "\"+p");
        TEST_CHECK(clipboard_asked(&world) != 0);
        vim_world_close(&world);
    }
}

/// So does a snippet of the app, as a proposal that is accepted with the mouse, also if it selects
/// nothing or comes after a click (#779).
static void a_snippet_ends_an_insert_with_a_count(void) {
    static const char *const keys[] = {"3i<C-r><C-o>+<Esc>", "3ia<C-r><C-p>+b<Esc>",
        "3o<C-r><C-p>+<Esc>", "3R<C-r><C-o>+<Esc>", "I<C-o>3i<C-r><C-o>+<Esc><Esc>"};
    static const char *const snippets[] = {"${1:one}", "f($1, ${2:n})$0", "one$1", "${1:one}\n$0"};
    const uint32_t keys_count = sizeof(keys) / sizeof(keys[0]);
    const uint32_t kinds = keys_count * (sizeof(snippets) / sizeof(snippets[0]));
    for (uint32_t index = 0; index < kinds * 8U; index += 1) {
        const uint32_t moment = index / kinds;
        char text[TEXT_BYTES];
        char after[TEXT_BYTES];
        vim_world world;
        vim_world_open(&world, vim_piece("ab\ncd"), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, keys[index % keys_count]);
        clipboard_give(&world, clipboard_asked(&world), "xy");
        const uint32_t number = clipboard_asked(&world);
        TEST_CHECK(number != 0);
        if (moment % 2U != 0) click(&world, 4, moment % 4U == 1U);
        const blk_snippet snippet = {
            .size = sizeof(snippet), .text = vim_piece(snippets[index % kinds / keys_count])};
        TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
        if (moment >= 4U) {
            TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        }
        (void)vim_world_text(&world, text, sizeof(text));
        clipboard_give(&world, number, moment / 2U % 2U == 0 ? "xy" : NULL);
        (void)vim_world_text(&world, after, sizeof(after));
        TEST_CHECK(strcmp(text, after) == 0);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(state.mode == BLK_VIM_NORMAL && (state.flags & BLK_VIM_STATE_WAITING) == 0);
        vim_world_close(&world);
    }
}

/// CTRL-R waits for no name after the app says that it has no clipboard, nor after the insert ended
/// for an area that the app selected.
static void nothing_waits_for_the_name_of_a_register(void) {
    static const vim_row rows[] = {{"one", "i<C-r>+", "abone", 2},
        {"one", "R<C-r><C-o>+", "abe", 2}, {"one", "ix<C-r><C-p>+", "xabone", 3},
        {"one", ":s/o/<C-r>+", "abne", 0}};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(rows[index].text), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, rows[index].keys);
        clipboard_give(&world, clipboard_asked(&world), NULL);
        (void)vim_world_keys(&world, "ab");
        if (vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE) {
            (void)vim_world_keys(&world, "<CR>");
        }
        vim_world_check(&world, rows[index].after, rows[index].cursor);
        vim_world_close(&world);
    }
    vim_world world;
    vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
    (void)vim_world_keys(&world, "i<C-r>+");
    const uint32_t number = clipboard_asked(&world);
    vim_world_select(&world, 0, 2);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
    clipboard_give(&world, number, "xy");
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(state.mode == BLK_VIM_VISUAL && state.anchor == 0 && state.cursor == 1);
    (void)vim_world_keys(&world, "\"+p");
    clipboard_give(&world, clipboard_asked(&world), "z");
    vim_world_check(&world, "ze\ntwo", 0);
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_register_goes_in_lines_of_its_own),
        TEST_CASE(the_line_may_be_the_one_before_the_first),
        TEST_CASE(the_name_of_a_register_may_come_after_it),
        TEST_CASE(an_empty_register_is_an_empty_line),
        TEST_CASE(an_area_that_took_nothing_is_repeated), TEST_CASE(a_put_of_nothing_is_no_error),
        TEST_CASE(every_put_of_nothing_goes_on), TEST_CASE(the_last_insert_is_typed_again),
        TEST_CASE(it_goes_with_other_commands), TEST_CASE(iput_has_the_indentation_of_the_line),
        TEST_CASE(what_comes_after_waits_for_the_clipboard),
        TEST_CASE(a_clipboard_that_is_refused_ends_the_command),
        TEST_CASE(a_line_of_the_app_waits_too), TEST_CASE(a_click_while_it_waits_is_one_of_before),
        TEST_CASE(a_click_ends_an_insert_with_a_count),
        TEST_CASE(a_snippet_ends_an_insert_with_a_count),
        TEST_CASE(nothing_waits_for_the_name_of_a_register)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
