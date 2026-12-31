// What the commands of `:` and the searches do, row by row, as Neovim does it.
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
#include <stdlib.h>
#include <string.h>

#define ANYWHERE UINT64_MAX
#define CHECK_ROWS(rows) check_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))

/// Some keys over a text. `says` is how the message has to start, or NULL if it does not matter.
/// Without letters, there is none that says that something failed.
typedef struct commands_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
    const char *says;
} commands_row;

static bool row_says(const blk_vim_state *state, const char *says) {
    if (says == NULL) return true;
    if (says[0] == 0) return state->message_level != BLK_VIM_FAILS;
    const size_t size = strlen(says);
    return state->message.text_bytes >= size && memcmp(state->message.text, says, size) == 0;
}

static void check_rows(const commands_row *rows, uint32_t count) {
    static char after[WORLD_DOCUMENT_BYTES + 1U];
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const commands_row *row = &rows[index];
        vim_world world;
        vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
        world.gives_room = true; // And it answers the commands that are not here.
        (void)vim_world_keys(&world, row->keys);
        (void)vim_world_text(&world, after, sizeof(after));
        const blk_vim_state state = vim_world_state(&world);
        const bool is_right = strcmp(after, row->after) == 0 &&
                              (row->cursor == ANYWHERE || row->cursor == state.cursor) &&
                              row_says(&state, row->says);
        if (!is_right) {
            wrong += 1;
            (void)fprintf(stderr, "[%s] %s\n  gives [%s] at %u, and not [%s] at %d: %.*s\n",
                row->text, row->keys, after, (uint32_t)state.cursor, row->after, (int)row->cursor,
                (int)state.message.text_bytes, (const char *)state.message.text);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// Whoever goes on by hand is at the match that was asked last, if it was not changed.
static void a_question_ends_where_it_asked(void) {
#define FOUR_LINES "one a\ntwo a\nthree a\nfour"
#define ASK ":%s/a/X/gc<CR>"
    static const commands_row rows[] = {
        {FOUR_LINES, ASK "q", FOUR_LINES, 4, ""},
        {FOUR_LINES, ASK "nnq", FOUR_LINES, 18, ""},
        {FOUR_LINES, ASK "nn<Esc>", FOUR_LINES, 18, ""},
        {FOUR_LINES, ASK "n<C-c>", FOUR_LINES, 10, ""},
        {FOUR_LINES, ASK "nnn", FOUR_LINES, 18, ""},
        {FOUR_LINES, ASK "nyn", "one a\ntwo X\nthree a\nfour", 18, ""},
        {FOUR_LINES, ASK "ynq", "one X\ntwo a\nthree a\nfour", 18, ""},
        {FOUR_LINES, "G" ASK "nnn", FOUR_LINES, 18, ""},
        {FOUR_LINES, ASK "nnnjix<Esc>", "one a\ntwo a\nthree a\nxfour", 20, ""},
        {FOUR_LINES, ASK "nnn``ix<Esc>", "xone a\ntwo a\nthree a\nfour", 0, ""},
        {FOUR_LINES, ":%s/$/X/gc<CR>nnnn", FOUR_LINES, 23, ""},
        {"a a a", ":s/a/X/gc<CR>nyn", "a X a", 4, ""},
        {FOUR_LINES, ":g/a/s/a/X/gc<CR>nnn", FOUR_LINES, 18, ""},
        {FOUR_LINES, ":%s/a/X/gc|s/o/Z/<CR>nyn", "one a\ntwo X\nthree a\nfour", 18, NULL},
        // `j` goes to the column of before the command.
        {FOUR_LINES, "3l" ASK "nnnjix<Esc>", "one a\ntwo a\nthree a\nfouxr", 23, ""},
        {FOUR_LINES, "3l" ASK "yyyjix<Esc>", "one X\ntwo X\nthree X\nfouxr", 23, NULL},
        {FOUR_LINES, "$" ASK "nyqkix<Esc>", "one a\ntwo xX\nthree a\nfour", 10, ""},
        // A `:g` that changed something ends at a first letter, and not where it asked.
        {"  a b\n  a b\nend", ":g/b/s/b/X/gc<CR>nn", "  a b\n  a b\nend", 10, ""},
        {"  a b\n  a b\nend", ":g/b/s/b/X/gc<CR>yn", "  a X\n  a b\nend", 8, ""},
        {"  a b\n  a b\nend", ":g/b/s/a/X/|s/b/Y/c<CR>nn", "  X b\n  X b\nend", 8, ""},
        {"a\n\tone", ":g/./s/a/X/<CR>", "X\n\tone", 3, ""},
        // A line break that is written takes the cursor down with it.
        {"one a b\ntwo a b\nend", ":%s/a/\\r/c<CR>yy", "one \n b\ntwo \n b\nend", 13, NULL},
        {"one a b\ntwo a b\nend", ":%s/a/\\r/c<CR>l", "one \n b\ntwo a b\nend", 5, ""},
        // An `a` does the others as if nobody had asked: at the first letter.
        {"  a b\n  a b\nend", "4l:%s/b/X/gc<CR>ajix<Esc>", "  a X\n  a X\nenxd", 14, ""},
        {"  a b\n  a b\nend", "4l:%s/b/X/gc<CR>ljix<Esc>", "  a X\n  a xb\nend", 10, ""},
        // After one that changed, at the start of its line.
        {FOUR_LINES, ASK "yyy", "one X\ntwo X\nthree X\nfour", 12, NULL},
        {FOUR_LINES, ASK "nny", "one a\ntwo a\nthree X\nfour", 12, ""},
        {FOUR_LINES, ASK "nl", "one a\ntwo X\nthree a\nfour", 6, ""},
        {FOUR_LINES, ASK "nna", "one a\ntwo a\nthree X\nfour", 12, ""},
    };
#undef ASK
#undef FOUR_LINES
    CHECK_ROWS(rows);
}

/// Without `g`, what is left of the line where a match ended is looked at too.
static void a_match_over_lines_is_not_found_again_inside(void) {
    static const commands_row rows[] = {
        {"a\n\n\n\nb", ":1,4s/\\n\\{3,}/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":1,4s/\\n\\n\\n\\+/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\{3,}/\\r\\r/c<CR>y", "a\n\nb", ANYWHERE, NULL},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/<CR>", "x\n}", ANYWHERE, ""},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/c<CR>y", "x\n}", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/<CR>", "x x x", ANYWHERE, ""},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/c<CR>yyy", "x x x", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/c<CR>nyn", "a\nb x a\nb", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/c<CR>a", "x x x", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/n<CR>", "a\nb a\nb a\nb", ANYWHERE, "3 matches on 3 lines"},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/<CR>", "x x x", ANYWHERE, "3 substitutions on 1 line"},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/g<CR>", "x x x", ANYWHERE, "3 substitutions on 1 line"},
        {"a\nb a\nb a\nb", ":1,2s/a\\nb/x/<CR>", "x x a\nb", ANYWHERE, ""},
        {"a\nb a\nb a\nb", ":1s/a\\nb/x/g<CR>", "x a\nb a\nb", ANYWHERE, ""},
        {"a\nb c c\nc c", ":%s/a\\nb\\|c/x/<CR>", "x x c\nx c", ANYWHERE,
            "3 substitutions on 2 lines"},
        {"a\nb c c\nc c", ":%s/a\\nb\\|c/x/c<CR>nyyyy", "a\nb x c\nx c", ANYWHERE, NULL},
        {"a\nb c c\nc c", ":%s/a\\nb\\|c/x/gc<CR>nyyyy", "a\nb x x\nx x", ANYWHERE, NULL},
        {"a\n\n\n\n\n\n\nb c", ":%s/\\n\\{3,4}b\\=/x/gn<CR>", "a\n\n\n\n\n\n\nb c", ANYWHERE, NULL},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/c<CR>ny", "{\nx\n}", ANYWHERE, NULL},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/n<CR>", "{\n{\n}\n}", ANYWHERE, "2 matches on 2 lines"},
        {"a a\na a", ":%s/a/x/<CR>", "x a\nx a", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

/// `s//x/` has the pattern of its `:g`.
static void a_global_over_lines_goes_line_by_line(void) {
    static const commands_row rows[] = {
        {"a,\nb\nc,\nd\ne", ":g/,\\n/s//, /<CR>", "a, b\nc, d\ne", ANYWHERE, ""},
        {"x\nfoo\nbar\ny", "/foo\\nbar<CR>:g//s//baz/<CR>", "x\nbaz\ny", ANYWHERE, ""},
        {"x\nfoo\nbar\ny", ":g/foo\\nbar/s/foo\\nbar/baz/<CR>", "x\nbaz\ny", ANYWHERE, ""},
        {"aXc\naXbc\nabX", ":s/X/b/<CR>:g/a~/s//y/<CR>", "yc\naXbc\nabX", ANYWHERE, NULL},
        {"a b\nc d\ne", ":g/b\\_sc/s//-/<CR>", "a - d\ne", ANYWHERE, ""},
        {"a\nb\na\nb", ":g/a\\_[\\x0a]/s//-/<CR>", "-b\n-b", ANYWHERE, ""},
        {"a\nb\na\nb", ":g/a\\%x0a/s//-/<CR>", "a\nb\na\nb", ANYWHERE, "Pattern not found"},
        {"a\nb\na\nb", ":g/a[\\n]/s//-/<CR>", "-b\n-b", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

/// The last line has an end too, but after it there is no other line.
static void only_one_line_break_is_the_end_of_the_text(void) {
    static const commands_row rows[] = {
        {"a\nb", ":%s/\\n\\n/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\n\\{3,}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"x\ny\n", ":1,$s/\\n\\n\\n\\+/\\r\\r/g<CR>", "x\ny\n", ANYWHERE, "E486"},
        {"a\n\n\n\nb\nc\n", ":1,$s/\\n\\{3,}/\\r\\r/g<CR>", "a\n\nb\nc\n", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\{3,}/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\n\\n\\+/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\{3,}/\\r\\r/n<CR>", "a\n\n\n\nb", ANYWHERE,
            "2 matches on 2 lines"},
        // A line that was joined with another one is no more, though that one is empty.
        {"\n\nend", ":g/$/j<CR>", "\nend", ANYWHERE, ""},
        {"x\n\nx\n\nb\nc", ":g/x/.,+1j<CR>", "x\nx\nb\nc", ANYWHERE, ""},
        {"a\nx\n\n\nb\nx\nc", ":g/x/.,+1j<CR>", "a\nx\n\nb\nx c", ANYWHERE, ""},
        {"ab\n\n\nend", ":g/$/j<CR>", "ab\nend", ANYWHERE, ""},
        {"\n\n(a, b)\n\n\nend", ":g/^/j<CR>", "\n(a, b)\nend", ANYWHERE, ""},
        {"a\n\nb", ":g/\\n\\n/d<CR>", "\nb", ANYWHERE, ""},
        {"a\n\nb", ":g/\\n\\n/normal Ax<CR>", "ax\n\nb", ANYWHERE, ""},
        {"a\nb", ":%s/\\n/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\n*/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\+/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/b\\n/-/g<CR>", "a\n-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\{2}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\n\nb\n", ":1,$s/\\n\\{2}/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\{-2,}/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\(\\n\\)\\{2,}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\n\nb\n", ":1,$s/\\(\\n\\)\\{2,}/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\(\\n\\)\\{1,}/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\%(\\%(\\n\\)\\{2}\\)\\{2}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\n\n\nb\n\n\n", ":1,$s/\\%(\\%(\\n\\)\\{2}\\)\\{2}/-/g<CR>", "a\n\n\nb-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\_s/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\(\\n\\|x\\)\\n/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\n\\%(\\n\\|x\\)/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\n\\%(\\n\\|x*\\)/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\=\\n/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\{0,2}\\n/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\zs\\n/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\(\\n\\)\\1/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\(x*\\)\\n\\1/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/b\\n\\@=/-/<CR>", "a\n-", ANYWHERE, ""},
        {"a\nb", ":%s/b\\n\\@=\\n/-/<CR>", "a\n-", ANYWHERE, ""},
        {"a\nb", ":%s/b\\ze\\n/-/<CR>", "a\n-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n$/-/<CR>", "a\nb-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\c/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\%(x*\\)\\c\\n\\%(x*\\)\\c/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\v(\\n)+/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\v\\n{2}/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\n", ":1,$s/\\n\\n/-/<CR>", "a-", ANYWHERE, ""},
        {"\n", ":1,$s/\\n/-/<CR>", "--", ANYWHERE, ""},
        {"a\nb", ":%s/\\n.*\\&\\n\\n\\=/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", "/\\n\\n<CR>", "a\nb", 0, "E486"},
    };
    CHECK_ROWS(rows);
}

/// What moves the letters of the screen makes `j` and `k` measure their column again, but for `$`.
static void an_option_that_moves_letters_measures_the_column(void) {
    static const commands_row rows[] = {
        {"abcdefgh\nab", "fgj:set nu<CR>k", "abcdefgh\nab", 1, NULL},
        {"abcdefgh\nab", "fgj:set nornu<CR>k", "abcdefgh\nab", 1, NULL},
        {"abcdefgh\nab", "fgj:set nowrap<CR>k", "abcdefgh\nab", 1, NULL},
        {"abcdefgh\nab", "fgj:set list<CR>k", "abcdefgh\nab", 1, NULL},
        {"abcdefgh\nab", "fgj:set scl=yes<CR>k", "abcdefgh\nab", 1, NULL},
        {"abcdefgh\nab", "fgj:set ts=8<CR>k", "abcdefgh\nab", 1, NULL},
        {"abcdefgh\nab", "fgj:setg ts=4 sw=2<CR>k", "abcdefgh\nab", 1, NULL},
        {"abcdefgh\nab", "fgj:set ts=0<CR>k", "abcdefgh\nab", 6, "E487"},
        {"abcdefgh\nab", "fgj:set ts? sw=2 cul cc=3 ic<CR>k", "abcdefgh\nab", 6, NULL},
        {"abcdefgh\nab", "$j:set nu<CR>k", "abcdefgh\nab", 7, NULL},
        {"\txyz\nabcdefghijkl", ":set ts=4<CR>j", "\txyz\nabcdefghijkl", 8, NULL},
        {"\txyz\nabcdefghijkl", "$:set ts=4<CR>j", "\txyz\nabcdefghijkl", 16, NULL},
    };
    CHECK_ROWS(rows);
}

static void an_option_has_limits(void) {
    static const commands_row rows[] = {
        {"a", ":set shiftwidth=65536<CR>>>", "\ta", ANYWHERE, NULL},
        {"a", ":set shiftwidth=65536<CR>", "a", ANYWHERE,
            "E474: Invalid argument: shiftwidth=65536"},
        {"a", ":set softtabstop=70000<CR>", "a", ANYWHERE, "E474"},
        {"a", ":set softtabstop=-70000<CR>", "a", ANYWHERE, "E474"},
        {"a", ":set tabstop=10000<CR>", "a", ANYWHERE, "E474"},
        {"\t\t", ":set tabstop=2147483648<CR>", "\t\t", ANYWHERE, "E474"},
        {"a", ":set tabstop=99999999999999999999<CR>", "a", ANYWHERE, "E474"},
        {"a", ":set tabstop=9999<CR>", "a", ANYWHERE, ""},
        {"a", ":set tabstop=0<CR>", "a", ANYWHERE, "E487: Argument must be positive: tabstop=0"},
        {"a", ":set ts-=9<CR>", "a", ANYWHERE, "E487"},
        {"a", ":set sw=-1<CR>", "a", ANYWHERE, "E487"},
        {"a", ":set sw=x<CR>", "a", ANYWHERE, "E521"},
        {"a", ":set sw=9 sw^=9999<CR>", "a", ANYWHERE, "E474"},
        {"a", ":set selection=invalid<CR>", "a", ANYWHERE, "E474: Invalid argument: selection"},
        {"a", ":set tabstop!<CR>", "a", ANYWHERE, "E488: Trailing characters: tabstop!"},
        {"a", ":set selection!<CR>", "a", ANYWHERE, "E488"},
        {"a", ":set invtabstop<CR>", "a", ANYWHERE, "E"},
        {"a", ":set sts=-2 sts+=1 sts?<CR>", "a", ANYWHERE, "  softtabstop=-1"},
        {"a", ":set sts=-2 sts-=1 sts?<CR>", "a", ANYWHERE, "  softtabstop=-3"},
        {"a", ":set sts=-2 sts^=3 sts?<CR>", "a", ANYWHERE, "  softtabstop=-6"},
        {"a", ":set sts=2 sts-=5 sts?<CR>", "a", ANYWHERE, "  softtabstop=-3"},
    };
    CHECK_ROWS(rows);
}

/// The largest value of each number, and the keys that use it.
static void a_large_option_ends_nothing(void) {
    static const char *const values[] = {"ts=9999", "sw=65535", "sts=65535", "sts=-65535",
        "ts=9999 sw=65535 sts=65535 et", "ts=9999 sw=0 sts=-1", "ts=9999 sw=65535 sr", "ts=1 sw=1",
        "so=4294967295", "scr=4294967295", "report=4294967295", "hi=4294967295", "hi=0", "mmd=0",
        "mmd=4294967295", "tw=4294967295", "ul=4294967295", "tm=4294967295"};
    static const char *const keys[] = {">>", "9>>", "<lt><lt>", "Vj99999999>", "<C-v>jl999999>",
        "<C-v>jl999999<lt>", "i <BS>x<Tab><C-t><C-t><C-d><Esc>", "o <BS><C-t><Esc>", "yyj]p",
        "$gE99999999|", "<C-v>j$A<Tab>x<Esc>", "<C-d>", "<C-u>", "<C-f>", "<C-b>", "3<C-e>", "zt",
        "zb", "zz", "gjgk", ":>>>><CR>", ":%s/a/b/<CR>", "==", "J", "R<Tab>x<Esc>"};
    static const vim_world_size sizes[] = {{0}, {.columns = 20, .rows = 4}};
    for (uint32_t run = 0; run < sizeof(values) / sizeof(values[0]); run += 1) {
        vim_world world;
        char line[80];
        vim_world_open(&world, vim_piece("a\tb\n\t\ta b\n  x\n\n a\ny\nz\n"), 0, sizes[run % 2U]);
        world.gives_room = true;
        (void)snprintf(line, sizeof(line), "set %s", values[run]);
        TEST_CHECK(vim_world_command(&world, line) == BLK_OK);
        for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
            (void)vim_world_keys(&world, keys[index]);
            (void)vim_world_keys(&world, "<Esc>"); // One that is refused may leave the insert.
            const blk_vim_state state = vim_world_state(&world);
            TEST_CHECK(state.mode == BLK_VIM_NORMAL);
            (void)vim_world_keys(&world, "u");
        }
        vim_world_close(&world);
    }
}

/// CTRL-R with the keys that Vim has after it, in the line of `:` and where something is typed.
static void ctrl_r_has_a_second_key(void) {
    static const commands_row rows[] = {
        {"aaa bbb aaa", "/aaa<CR>gg0w:%s/<C-r><C-w>/new/g<CR>", "aaa new aaa", ANYWHERE, ""},
        {"aaa bbb aaa", ":nnoremap Q :%s/<lt>C-r><lt>C-w>/new/g<lt>CR><CR>/aaa<CR>gg0wQ",
            "aaa new aaa", ANYWHERE, ""},
        {"aaa bbb", "yiw:s/<C-r><C-r>0/X/<CR>", "X bbb", ANYWHERE, ""},
        {"aaa bbb", "yiw:s/<C-r><C-o>0/X/<CR>", "X bbb", ANYWHERE, ""},
        {"aaa b.c-d", "w:s/<C-r><C-w>/X/<CR>", "aaa X.c-d", ANYWHERE, ""},
        {"aaa b.c-d", "wlll:s/<C-r><C-a>/X/<CR>", "aaa X", ANYWHERE, ""},
        {"aaa bbb", "w:s/<C-r><C-l>/X/<CR>", "X", ANYWHERE, ""},
        {"aaa (b/c.d) c", "w:s!<C-r><C-f>!X!<CR>", "aaa (X) c", ANYWHERE, ""},
        {"see http://a.org/b?c=1&d. x", "w:s!<C-r><C-f>!X!<CR>", "see X. x", ANYWHERE, ""},
        {"a\\ b.c d", ":s!^!<C-r><C-f>!<CR>", "a b.ca\\ b.c d", ANYWHERE, ""},
        {"see a:b.c. and", "wll:s!<C-r><C-f>!X!<CR>", "see a:X. and", ANYWHERE, ""},
        {"aaa bbb", ":s/<C-r><C-r><C-w>/X/<CR>", "X bbb", ANYWHERE, ""},
        {"aaa bcd", "w:set is<CR>:s/b<C-r><C-w>/X/<CR>", "aaa X", ANYWHERE, ""},
        {"aaa bcd", "w:set nois<CR>:s/b<C-r><C-w>/X/<CR>", "aaa bcd", ANYWHERE, "E486"},
        {"aaa bcd", "w:set is<CR>:s/xb<C-r><C-w>/X/<CR>", "aaa bcd", ANYWHERE, "E486"},
        {"aaa --  ", ":s/a/b/<CR>:nnoremap Q :s/<lt>C-r><lt>C-w>/X/<lt>CR><CR>$Q", "baa --  ",
            ANYWHERE, "E348"},
        {"aaa --  ", ":s/a/b/<CR>$:s/<C-r><C-w>", "baa --  ", ANYWHERE, "E348"},
        {"aaa --  ", "$:s/<C-r><C-f>", "aaa --  ", ANYWHERE, "E446"},
        {"aaa bbb", ":s/<C-r>=1+1<CR>", "aaa bbb", ANYWHERE, "E15"},
        {"aaa bbb", ":s/<C-r>=1+1<Esc>aaa/X/<CR>", "X bbb", ANYWHERE, ""},
        {"aaa bbb", ":s/<C-r>!aaa/X/<CR>", "X bbb", ANYWHERE, ""},
        {"aaa bbb", "yiwA <C-r><C-o>0<Esc>", "aaa bbb aaa", 10, ""},
        {"aaa bbb", "yiwA <C-r><C-r>0<Esc>", "aaa bbb aaa", 10, ""},
        {"aaa bbb", "yiwA <C-r><C-p>0<Esc>", "aaa bbb aaa", 10, ""},
        {"aaa bbb", "yiw2A <C-r><C-o>0<Esc>.", "aaa bbb aaa aaa aaa aaa", 22, ""},
        {"  aaa\nb", "yy:set ai<CR>jA<C-r><C-o>0x<Esc>", "  aaa\n  aaa\nxb", 12, ""},
        {"  aaa\n    bc", "yy:set ai<CR>jA<C-r><C-p>0x<Esc>", "  aaa\n    aaa\nx    bc", 14, ""},
        {"  aaa\n    bc", "yy:set ai<CR>jA<C-r><C-r>0x<Esc>", "  aaa\n    bc  aaa\n    x", 22, ""},
        {"ab\ncd", "l<C-v>jyA<C-r><C-o>\"x<Esc>", "abb\ncddx", 7, ""},
        {"aaa\nbbb", "vjyA<C-r><C-o>0y<Esc>.", "aaaaaa\nbyaaa\nby\nbbb", 14, ""},
        {"aaa\nbbb", "yyix<C-r><C-o>0y<Esc>.", "aaa\naaa\nyxyxaaa\nbbb", 8, ""},
        {"aaa\nbbb", "yy3ix<C-r><C-o>0y<Esc>", "aaa\naaa\naaa\nyyxyxxaaa\nbbb", 12, ""},
        {"aaa\nbbb", "yiw<C-v>jI<C-r><C-o>0x<Esc>", "aaaxaaa\naaaxbbb", 0, ""},
        {"aaa bbb", "yiwR<C-r><C-o>0x<Esc>", "aaaxaa bbb", 3, ""},
        {"aaa bbb\nccc", "yyR<C-r><C-o>0x<BS><BS><Esc>", "aaa bbb\naaa bbb\nccc", ANYWHERE, ""},
        // An empty one writes nothing, and what was typed before it is still the last thing (#819).
        {"abcdefghi", "qaq:set ts=4 sts=4 nosta<CR>R  <C-r><C-o>a <Tab><Esc>", "\tefghi", 0, NULL},
        {"", "qaq:set tw=8<CR>Rab cd<C-r><C-o>aefgh<Esc>", "ab\ncdefgh", 8, NULL},
        {"", "qaq:set tw=8<CR>Rab cd<C-r><C-p>aefgh<Esc>", "ab\ncdefgh", 8, NULL},
        {"abcdef", "qaqRxy<C-r><C-o>a<BS><Esc>", "xbcdef", 0, NULL},
        {"abcdef", "qaqRxy<C-r><C-p>az<BS><BS><Esc>", "xbcdef", 0, NULL},
        {"abcdef", "qaqRxy<C-r><C-o>a<C-w><Esc>", "abcdef", 0, NULL},
        {"abcdef", "qaqRxy<C-r><C-o>a<C-u><Esc>", "abcdef", 0, NULL},
        {"abcdef", ":let @a=\"\"<CR>Rxy<C-r><C-o>a<BS><Esc>", "xbcdef", 0, NULL},
        {"abcdef", "qaq3Rxy<C-r><C-o>a<Esc>", "xyxyxy", 5, NULL},
        {"abcdef", "qaqRxy<C-r><C-o>a<Esc>.", "xxydef", 2, NULL},
        {"aaa bbb", ":s/a/b/<CR>A<C-r><C-o>:x<Esc>", "baa bbbs/a/b/x", 13, ""},
        {"aaa bbb", "A<C-r><C-o>zq<Esc>", "aaa bbbq", ANYWHERE, NULL},
        {"x", "A<C-r>=1+1<CR>", "x", ANYWHERE, "E15"},
        {"x", "A<C-r>=1+1<CR><Esc>", "x", ANYWHERE, NULL},
        {"x", "A<C-r>=1+1<Esc>y<Esc>", "xy", ANYWHERE, ""},
        {"x", "A<C-r><C-x>y<Esc>", "xy", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

#define LONG_LINE_BYTES 12000U

/// Opens `waz`, a line where `w.*z` takes too long, and two times `waz`.
static void open_long(vim_world *world, char text[LONG_LINE_BYTES + 32U]) {
    static const char part[] = "word one ";
    uint32_t size = 0;
    size += (uint32_t)snprintf(text, 8, "waz\n");
    for (uint32_t at = 0; at < LONG_LINE_BYTES; at += 1) {
        text[size + at] = part[at % (sizeof(part) - 1U)];
    }
    size += LONG_LINE_BYTES;
    (void)snprintf(text + size, 16, "\nwaz\nwaz");
    vim_world_open(world, vim_piece(text), 0, (vim_world_size){0});
    world->gives_room = true;
}

/// "Nobody knows" is not "there is none": the command says it, and all is as it was.
static void a_pattern_that_takes_too_long_changes_nothing(void) {
    static const char *const all[] = {":v/w.*z/d<CR>", ":g/w.*z/d<CR>", ":%s/w.*z/X/<CR>",
        ":%s/w.*z/X/n<CR>", ":2,$s/w.*z/X/<CR>", ":%s/w.*z/X/e<CR>", ":1,/w.*z/d<CR>",
        ":/w.*z/,$d<CR>", ":%s/w.*z/X/c<CR>y", ":sort /w.*z/<CR>", ":sort! /w.*z/ r<CR>",
        ":nnoremap Q :v/w.*z/d<lt>CR>x<CR>Q"};
    static const char *const from_two[] = {"/w.*z<CR>", "2/w.*z<CR>", "d/w.*z<CR>", "n", "2n", "dn",
        "gn", "dgn", "gN", "cgn", "?w.*\\d<CR>", "N", ":?w.*\\d?d<CR>"};
    char text[LONG_LINE_BYTES + 32U];
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        vim_world world;
        open_long(&world, text);
        (void)vim_world_keys(&world, all[index]);
        const bool asks = index == 8; // The first one was put, and it is sure.
        if (asks) text[0] = 'X';
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(state.message.text_bytes >= 5);
        TEST_CHECK(memcmp(state.message.text, "E363:", 5) == 0);
        if (!asks) vim_world_check(&world, text, 0);
        vim_world_close(&world);
    }
    vim_world world;
    open_long(&world, text);
    TEST_CHECK(vim_world_keys(&world, "/w.*z<CR>") == BLK_OK); // It looks from the first line.
    for (uint32_t index = 0; index < sizeof(from_two) / sizeof(from_two[0]); index += 1) {
        TEST_CHECK(vim_world_keys(&world, "gg0j") == BLK_OK);
        (void)vim_world_keys(&world, from_two[index]);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(state.message.text_bytes >= 5);
        TEST_CHECK(memcmp(state.message.text, "E363:", 5) == 0);
        vim_world_check(&world, text, 4);
    }
    vim_world_close(&world);
}

/// The flag `u` compares the lines, and not what they are sorted by.
static void sort_takes_out_only_whole_lines(void) {
    static const commands_row rows[] = {
        {"2 pears\n1 apple\n2 plums\n10 figs\nnotes\ntotal", ":sort nu<CR>",
            "notes\ntotal\n1 apple\n2 pears\n2 plums\n10 figs", ANYWHERE, ""},
        {"0x1 a\n0x1 b", ":sort xu<CR>", "0x1 a\n0x1 b", ANYWHERE, ""},
        {"1.5 a\n1.5 b", ":sort fu<CR>", "1.5 a\n1.5 b", ANYWHERE, ""},
        {"01 a\n1 b\n01 a", ":sort ou<CR>", "01 a\n1 b\n01 a", ANYWHERE, ""},
        // The lines without the pattern go first, and one match is of the line where it starts.
        {"d\nc=2\nb\na\nz=1\ny", ":sort /=/<CR>", "d\nb\na\ny\nz=1\nc=2", ANYWHERE, ""},
        // A pattern that only says how it is written is found everywhere, and a backslash before a
        // letter that means nothing does nothing.
        {"axb\nx", ":s/\\v/-/g<CR>", "-a-x-b\nx", ANYWHERE, ""},
        {"axb\nx", "/\\v<CR>x", "ab\nx", 1, NULL},
        {"axb\nx", ":g/\\c/s/$/;/<CR>", "axb;\nx;", ANYWHERE, NULL},
        {"agb\nx0", ":%s/\\g\\|\\0/-/<CR>", "a-b\nx-", ANYWHERE, ""},
        {"axb", ":s/\\%#=1x\\%C/-/<CR>", "a-b", 0, ""},
        {"axxb", ":s/x\\{1001,}/-/e|s/x\\{,65534}b/-/<CR>", "a-", 0, ""},
        {"axxb", ":s/\\(x\\)\\{1001,}/-/<CR>", "axxb", 0, NULL},
        // A `\|` stays as it is in the pattern, which any sign that is no letter may open.
        {"b=2\na:9\nd:0", ":sort /=\\|:/<CR>", "d:0\nb=2\na:9", 0, ""},
        {"b=2\na:9\nd:0", ":sort! #=\\|:#<CR>", "a:9\nb=2\nd:0", 0, ""},
        {"b=2\na:9\nd:0", ":sort n?=\\|:?|s/$/X/<CR>", "d:0X\nb=2\na:9", 0, ""},
        {"b=2\na:9\nd:0", ":sort 1=1<CR>", "a:9\nd:0\nb=2", 0, ""},
        {"b=2\na:9\nd:0", ":sort /=<CR>", "b=2\na:9\nd:0", 0,
            "E682: Invalid search pattern or delimiter"},
        {"b=2\na:9\nd:0", ":sort /=/ /:/<CR>", "b=2\na:9\nd:0", 0, NULL},
        {"b=2\na:9", ":let @/='=\\|:'<CR>nx", "b2\na:9", 1, NULL},
        {"b", ":let @a='x\\|y' | let @b=\"p|q\"<CR>\"ap\"bp", "bx\\|yp|q", ANYWHERE, NULL},
        {"d\nc=2\nb\na\nz=1\ny", ":sort /=./ r<CR>", "d\nb\na\ny\nz=1\nc=2", ANYWHERE, ""},
        {"d\nc=2\nb\na\nz\ny", ":sort /b\\na/<CR>", "d\nc=2\nb\na\nz\ny", ANYWHERE, ""},
        {"x1a\nY1A\nz2", ":sort iu /^./<CR>", "x1a\nY1A\nz2", ANYWHERE, ""},
        {"b 1\na 1\na 1", ":sort u<CR>", "a 1\nb 1", ANYWHERE, ""},
        {"2 a\n1\n2 b\n2 a\n2 a", ":sort nu<CR>", "1\n2 a\n2 b\n2 a", ANYWHERE, ""},
        {"2 a\n1\n2 a\n2 A\n2 b", ":sort niu<CR>", "1\n2 a\n2 b", ANYWHERE, ""},
        {"aB\nab\nAB\nb", ":sort iu<CR>", "aB\nb", ANYWHERE, ""},
        {"aB\nab\nAB\nb", ":sort! iu<CR>", "b\nAB", ANYWHERE, ""},
        {"2 a\n2 a\n1\n2 b", ":sort! nu<CR>", "2 b\n2 a\n1", ANYWHERE, ""},
        {"ax\nbx\nax\ncx", ":sort u /./<CR>", "ax\nbx\nax\ncx", ANYWHERE, ""},
        {"ax\nbx\nax\nax", ":sort u /./<CR>", "ax\nbx\nax", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

/// `/x/e` and the others, and then `n`, or an operator.
static void a_search_goes_on_with_its_offset(void) {
    static const commands_row rows[] = {
        {"one abc two abc end", "/abc<CR>c//e<CR>X<Esc>", "one X two abc end", 4, ""},
        {"abc abc abc abc", "/abc/e<CR>", "abc abc abc abc", 2, ""},
        {"abc abc abc abc", "/abc/e<CR>n", "abc abc abc abc", 6, ""},
        {"abc abc abc abc", "/abc/e<CR>nn", "abc abc abc abc", 10, ""},
        {"abc abc abc abc", "/abc/e<CR>nnN", "abc abc abc abc", 6, ""},
        {"abc abc abc abc", "/abc/e<CR>N", "abc abc abc abc", 14, ""},
        {"abc abc abc abc", "$?abc?e<CR>", "abc abc abc abc", 10, ""},
        {"abc abc abc abc", "$?abc?e<CR>n", "abc abc abc abc", 6, ""},
        {"abc abc abc abc", "$?abc?e<CR>N", "abc abc abc abc", 14, ""},
        {"abc abc abc abc", "/abc/s+1<CR>", "abc abc abc abc", 1, ""},
        {"abc abc abc abc", "/abc/s+1<CR>n", "abc abc abc abc", 5, ""},
        {"abc abc abc abc", "/abc/s+1<CR>N", "abc abc abc abc", 13, ""},
        {"abc abc abc abc", "/abc/s-1<CR>n", "abc abc abc abc", 7, ""},
        {"abc abc abc abc", "/abc/s-1<CR>nN", "abc abc abc abc", 3, ""},
        {"abc abc abc abc", "/abc/e+1<CR>nn", "abc abc abc abc", 11, ""},
        {"abc abc abc abc", "/abc/e-1<CR>nn", "abc abc abc abc", 9, ""},
        {"abc abc abc abc", "/abc/e<CR>/<CR>", "abc abc abc abc", 6, ""},
        {"abc abc abc abc", "/abc/e<CR>//<CR>", "abc abc abc abc", 4, ""},
        {"abc abc abc abc", "/abc/e<CR>/abc<CR>", "abc abc abc abc", 4, ""},
        {"abc abc abc abc", "/abc/e<CR>?<CR>", "abc abc abc abc", 14, ""},
        {"abc abc abc abc", "/abc/e<CR>?\?<CR>", "abc abc abc abc", 0, ""},
        {"abc abc abc abc", "/abc/e<CR>*n", "abc abc abc abc", 8, ""},
        {"abc abc abc abc", "/abc/e<CR>#n", "abc abc abc abc", 8, ""},
        {"abc abc abc abc", "/abc/e<CR>g*n", "abc abc abc abc", 8, ""},
        {"abc abc abc abc", "/abc/e<CR>:s/abc/x/<CR>n", "x abc abc abc", 4, ""},
        {"abc abc abc abc", "2/abc/e<CR>", "abc abc abc abc", 6, ""},
        {"abc abc abc abc", "/abc/e<CR>2n", "abc abc abc abc", 10, ""},
        {"abc abc abc abc", "/abc/e<CR>5n", "abc abc abc abc", 6, ""},
        {"abc abc abc abc", "d/abc/e<CR>", " abc abc abc", 0, ""},
        {"abc abc abc abc", "/abc<CR>d//e<CR>", "abc  abc abc", 4, ""},
        {"abc abc abc abc", "/abc<CR>y//e<CR>P", "abc abcabc abc abc", 6, ""},
        {"abc abc abc abc", "/abc/e<CR>dn", "ab abc abc", 2, ""},
    };
    CHECK_ROWS(rows);
}

/// `/x/+1`, and offsets that go over the ends of the lines.
static void an_offset_may_be_in_lines(void) {
    static const commands_row rows[] = {
        {"abc abc abc abc", "/abc/e<CR>dN", "ab", 1, ""},
        {"abc abc abc abc", "/abc/e<CR>vnd", "ab abc abc", 2, ""},
        {"abc abc abc abc", "/abc/s+1<CR>dn", "abc abc abc", 1, ""},
        {"abc abc abc abc", "/abc/e<CR>x..", "abbc abc abc", 2, ""},
        {"abc abc abc abc", "/abc/e<CR>rXn.n.", "abX abX abX abc", 10, ""},
        {"a\nb\n  c", "/b/+1<CR>x", "a\nb\n c", 4, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/+1<CR>nx", "a\nb\n  c\nb\n d\n e", 10, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/+1<CR>Nx", "a\nb\n c\nb\n  d\n e", 4, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/1<CR>nx", "a\nb\n  c\nb\n d\n e", 10, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/-1<CR>nx", "\nb\n  c\nb\n  d\n e", 0, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/+<CR>nx", "a\nb\n  c\nb\n d\n e", 10, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/-<CR>nx", "\nb\n  c\nb\n  d\n e", 0, ""},
        {"a\nb\n  c\nb\n  d\n e", "d/b/+1<CR>", "b\n  d\n e", 0, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/+9<CR>x", "a\nb\n  c\nb\n  d\ne", 14, ""},
        {"a\nb\n  c\nb\n  d\n e", "/b/-9<CR>nx", "\nb\n  c\nb\n  d\n e", 0, ""},
        {"a\nb\n  c\nb\n  d\n e", "G?b?-1<CR>nx", "\nb\n  c\nb\n  d\n e", 0, ""},
        {"a\nb\n  c\nb\n  d\n e", "G?b?+1<CR>nx", "a\nb\n  c\nb\n d\n e", 10, ""},
        {"ab\nab\nab", "/ab/e+1<CR>", "ab\nab\nab", 3, ""},
        {"ab\nab\nab", "/ab/e+1<CR>n", "ab\nab\nab", 6, ""},
        {"ab\nab\nab", "/ab/e+1<CR>nn", "ab\nab\nab", 7, ""},
        {"ab\nab\nab", "/ab/s-1<CR>", "ab\nab\nab", 1, ""},
        {"ab\nab\nab", "/ab/s-1<CR>n", "ab\nab\nab", 4, ""},
        {"ab\nab\nab", "/ab/s-1<CR>nn", "ab\nab\nab", 0, ""},
        {"ab\nab\nab", "/ab/e+2<CR>nn", "ab\nab\nab", 4, ""},
        {"ab\nab\nab", "/ab/b+1<CR>n", "ab\nab\nab", 4, ""},
        {"aéb aéb aéb", "/éb/e<CR>n", "aéb aéb aéb", 8, ""},
        {"aéb aéb aéb", "/a/s+1<CR>n", "aéb aéb aéb", 6, ""},
        {"aéb aéb aéb", "/a/s+2<CR>n", "aéb aéb aéb", 8, ""},
        {"aéb aéb aéb", "/aé/e<CR>nN", "aéb aéb aéb", 1, ""},
        {"a\nb\nc a\nb\nc", "/a\\nb/e<CR>n", "a\nb\nc a\nb\nc", 8, ""},
        {"a\nb\nc a\nb\nc", "/a\\nb/e<CR>nN", "a\nb\nc a\nb\nc", 2, ""},
        {"a\nb\nc a\nb\nc", "/a\\n/e<CR>n", "a\nb\nc a\nb\nc", 6, ""},
    };
    CHECK_ROWS(rows);
}

/// At the ends of the text, and after other commands.
static void an_offset_stays_for_the_next_searches(void) {
    static const commands_row rows[] = {
        {"a b a b", "/\\ze b/e<CR>n", "a b a b", 1, ""},
        {"a b a b", "/$/e<CR>n", "a b a b", 6, ""},
        {"abc abc abc abc", "/abc;/abc/e<CR>", "abc abc abc abc", 0, "E486"},
        {"abc abc abc abc", "/abc/e<CR>gnd", " abc abc abc", 0, ""},
        {"abc abc abc abc", "/abc/z<CR>n", "abc abc abc abc", 8, ""},
        {"abc abc abc abc", "/abc/e3x<CR>n", "abc abc abc abc", 9, ""},
        {"abc abc abc abc", ":set nowrapscan<CR>/abc/e<CR>nnnn", "abc abc abc abc", 14, "E385"},
        {"abc abc abc abc", ":set nowrapscan<CR>$/abc/e<CR>", "abc abc abc abc", 14, "E385"},
        {"abc abc abc abc", ":set nowrapscan<CR>?abc?e<CR>", "abc abc abc abc", 0, "E384"},
        {"abc abc abc abc", "/abc/e<CR>:let @/='b'<CR>n", "abc abc abc abc", 5, ""},
        {"abc abc abc abc", "qa/abc/e<CR>rXq@a@a", "abX abX abX abc", 10, ""},
        {"abc abc abc abc", "/abc/e<CR>:s/abc/x/<CR>n", "x abc abc abc", 4, ""},
        {"abc abc abc abc", "/abc/e<CR>:g/abc/s//x/<CR>n", "x abc abc abc", 4, ""},
        {"abc abc abc abc", "/abc/e<CR>:g/abc/normal 0<CR>n", "abc abc abc abc", 2, ""},
        {"abc abc\nabc abc", "/abc/e<CR>:let @/='abc'<CR>n", "abc abc\nabc abc", 4, ""},
        {"abc abc\nabc abc", "/abc/e<CR>:sort /abc/<CR>n", "abc abc\nabc abc", 2, ""},
        {"abc abc\nabc abc", "/abc/e<CR>:noh<CR>n", "abc abc\nabc abc", 6, ""},
        {"a\nb\nc a\nb\nc", "/a\\nb/e<CR>2n", "a\nb\nc a\nb\nc", 2, ""},
        {"a\nb\nc a\nb\nc", "G$?a\\nb?e<CR>2n", "a\nb\nc a\nb\nc", 8, ""},
        {"a\nb\nc a\nb\nc", "G$?a\\nb?e<CR>n", "a\nb\nc a\nb\nc", 2, ""},
        {"abc abc abc abc", "$?abc?e<CR>2n", "abc abc abc abc", 2, ""},
        {"abc", "/abc/e<CR>nn", "abc", 2, ""},
        {"abc", "/abc/e+1<CR>nn", "abc", 2, ""},
        {"abc abc", "/abc/e+9<CR>nn", "abc abc", 6, ""},
        {"abc abc", "/abc/s-9<CR>nn", "abc abc", 0, ""},
        {"abc abc", "$?abc?s-9<CR>nn", "abc abc", 0, ""},
        {"abc abc", "$?abc?e+9<CR>nn", "abc abc", 6, ""},
        {"abc abc", "d/abc/e+9<CR>", "", 0, ""},
        {"abc abc", "$d?abc?e-1<CR>", "abc a", 4, ""},
        {"abc abc", "$d?abc?b+1<CR>", "abc ac", 5, ""},
    };
    CHECK_ROWS(rows);
}

/// The letters, `gv` and the mappings that move lines up and down.
static void marks_go_with_the_lines_of_m(void) {
    static const commands_row rows[] = {
        {"a\nb\nc\nd\ne", "jVj:m '>+1<CR>gvd", "a\nd\ne", 4, ""},
        {"a\nb\nc\nd\ne", ":vnoremap J :m '>+1<lt>CR>gv<CR>jVjJJd", "a\nd\ne", 4, ""},
        {"a\nb\nc\nd\ne", ":vnoremap K :m '<lt>-2<lt>CR>gv<CR>jjVjKd", "a\nb\ne", 2, ""},
        {"a\nb\nc\nd\ne", ":vnoremap J :m '>+1<lt>CR>gv=gv<CR>jVjJJd", "a\nd\ne", 4, ""},
        {"a\nb\nc\nd\ne", "jma:m$<CR>'ax", "a\nc\nd\ne\n", 8, ""},
        {"a\nb\nc\nd\ne", "jma:m0<CR>'ax", "\na\nc\nd\ne", 0, ""},
        {"a\nb\nc\nd\ne", "jma:m$<CR>u'ax", "a\n\nc\nd\ne", 2, ""},
        {"a\nb\nc\nd\ne", "jma:m$<CR>u<C-r>'ax", "a\nc\nd\ne\n", 8, ""},
        {"a\nb\nc\nd\ne", "jma:m2<CR>'ax", "a\n\nc\nd\ne", 2, ""},
        {"a\nb\nc\nd\ne", "jjma:2m3<CR>'ax", "a\n\nb\nd\ne", 2, ""},
        {"a\nb\nc\nd\ne", "Gma:2m$<CR>'ax", "a\nc\nd\n\nb", 6, ""},
        {"a\nb\nc\nd\ne", "Gma:m0<CR>'ax", "\na\nb\nc\nd", 0, ""},
        {"a\nb\nc\nd\ne", "Gma:m1<CR>'ax", "a\n\nb\nc\nd", 2, ""},
        {"a\nb\nc\nd\ne", "ma:m$<CR>'ax", "b\nc\nd\ne\n", 8, ""},
        {"a\nb\nc\nd\ne", "3Gma:4m0<CR>'ax", "d\na\nb\n\ne", 6, ""},
        {"abc\nabcd\nabcde\nd\ne", "jllma:m$<CR>`ax", "abc\nabcde\nd\ne\nabd", 16, ""},
        {"abc\nabcd\nabcde\nd\ne", "jllma:2,3m0<CR>`ax", "abd\nabcde\nabc\nd\ne", 2, ""},
        {"abc\nabcd\nabcde\nd\ne", "jjlllma:2,3m0<CR>`ax", "abcd\nabce\nabc\nd\ne", 8, ""},
        {"abc\nabcd\nabcde\nd\ne", "jj$ma:2,3m$<CR>`ax", "abc\nd\ne\nabcd\nabcd", 16, ""},
        {"abc\nabcd\nabcde\nd\ne", "Glma:$m0<CR>gg`ax", "\nabc\nabcd\nabcde\nd", 0, ""},
        {"abc\nabcd\nabcde\nd\nefg", "G$ma:4,$m0<CR>gg`ax", "d\nef\nabc\nabcd\nabcde", 3, ""},
        {"abc\nabcd\nabcde\nd\nefg", ":2,3m$<CR>'[x", "abc\nd\nefg\nbcd\nabcde", 10, ""},
        {"abc\nabcd\nabcde\nd\nefg", ":2,3m$<CR>gg']x", "abc\nd\nefg\nabcd\nbcde", 15, ""},
        {"abc\nabcd\nabcde\nd\nefg", ":3,4m0<CR>G'[x", "bcde\nd\nabc\nabcd\nefg", 0, ""},
        {"abc\nabcd\nabcde\nd\nefg", ":3,4m0<CR>G']x", "abcde\n\nabc\nabcd\nefg", 6, ""},
        {"abc\nabcd\nabcde\nd\nefg", ":3,$m0<CR>G']x", "abcde\nd\nfg\nabc\nabcd", 8, ""},
        {"abc\nabcd\nabcde\nd\nefg", "jllvjh:m$<CR>gvd", "abc\nd\nefg\nabcde", 12, ""},
        {"abc\nabcd\nabcde\nd\nefg", "jl<C-v>jl:m$<CR>gvd", "abc\nd\nefg\nad\nade", 11, ""},
        {"abc\nabcd\nabcde\nd\nefg", "jlixx<Esc>gg:2m$<CR>gg`.x", "abc\nbcde\nd\nefg\naxxbcd", 4,
            ""},
        {"abc\nabcd\nabcde\nd\nefg", "jlixx<Esc>gg:2m$<CR>gg`^x", "abc\nabcde\nd\nefg\naxxcd", 19,
            ""},
    };
    CHECK_ROWS(rows);
}

/// And the marks of the change, the jumps, and texts with empty lines.
static void marks_come_back_with_the_undo_of_m(void) {
    static const commands_row rows[] = {
        {"abc\nabcd\nabcde\nd\nefg", "jlixx<Esc>gg:2m$<CR>gg'.x", "abc\nbcde\nd\nefg\naxxbcd", 4,
            ""},
        {"abc\nabcd\nabcde\nd\nefg", "2GG:2m0<CR><C-o>x", "abcd\nbc\nabcde\nd\nefg", 5, ""},
        {"abc\nabcd\nabcde\nd\nefg", "2GG:2m3<CR><C-o>x", "bc\nabcde\nabcd\nd\nefg", 0, ""},
        {"abc\nabcd\nabcde\nd\nefg", "jma:g/./m0<CR>'ax", "efg\nd\nabcde\nbcd\nabc", 12, ""},
        {"\n\na\n", "jma:m$<CR>'aix<Esc>", "\na\n\nx", 4, ""},
        {"\n\na\n", "Gma:m0<CR>'aix<Esc>", "x\n\n\na", 0, ""},
        {"\n\na\n", "jma:m0<CR>'aix<Esc>", "x\n\na\n", 0, ""},
        {"\nb\na\n", "jma:$m0<CR>'aix<Esc>", "\n\nxb\na", 2, ""},
        {"a\nb\nc\nd\ne", "jma:m$<CR>uu<C-r>u'ax", "a\n\nc\nd\ne", 2, ""},
        {"a\nb\nc\nd\ne", "Gma:m0<CR>u'ax", "a\nb\nc\nd\n", 8, ""},
        {"a\nb\nc\nd\ne", "Gma:m0<CR>u<C-r>'ax", "\na\nb\nc\nd", 0, ""},
        {"a\nb\nc\nd\ne", "jjma:2m3<CR>u'ax", "a\nb\n\nd\ne", 4, ""},
        {"a\nb\nc\nd\ne", "jVjma:m '>+1<CR>gv:m '>+1<CR>uugvd", "a\nd\ne", 2, ""},
        {"a\nb\nc\nd\ne", ":2m$<CR>gg`.x", "a\n\nd\ne\nb", 2, ""},
        {"a\nb\nc\nd\ne", ":4m0<CR>G`.x", "\na\nb\nc\ne", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// Asks for the matches of many parts of a text, forward and back. The slow model is all of them,
/// and the ones that touch the part.
static void check_parts(vim_world *world, uint64_t size) {
    static blk_vim_match all[2000];
    static blk_vim_match part[2000];
    const uint32_t count = blk_vim_matches(world->vim, world->window, 0, size + 1U, all, 2000);
    TEST_CHECK(count > 10 && count <= 2000);
    uint32_t seed = 7;
    for (uint32_t round = 0; round < 400; round += 1) {
        seed = (seed * 1103515245U) + 12345U;
        const uint64_t start = (seed >> 8U) % size;
        const uint64_t end = start + ((seed >> 4U) % 60U);
        const uint32_t found = blk_vim_matches(world->vim, world->window, start, end, part, 2000);
        uint32_t next = 0;
        for (uint32_t index = 0; index < count; index += 1) {
            const blk_vim_match *match = &all[index];
            const bool is_empty = match->start == match->end;
            if (match->start >= end) break;
            if (match->end <= start && !(is_empty && match->start >= start)) continue;
            TEST_CHECK(next < found);
            TEST_CHECK(part[next].start == match->start);
            TEST_CHECK(part[next].end == match->end);
            TEST_CHECK(part[next].is_current == match->is_current);
            next += 1;
        }
        TEST_CHECK(next == found);
        if (round % 40U != 39U) continue;
        TEST_CHECK(vim_world_keys(world, "n") == BLK_OK); // Now another one is the current one.
        TEST_CHECK(blk_vim_matches(world->vim, world->window, 0, size + 1U, all, 2000) == count);
    }
}

/// A frame starts from what the one before found, and it says the same as one that starts again.
static void a_part_has_the_matches_of_the_whole(void) {
    static const char *const patterns[] = {
        "one", "o*", "\\<\\w", "ne\\n\\?", "e \\zs\\w", "\\(one \\)\\@<=o", "$", "x*$"};
    static char text[4000];
    uint32_t size = 0;
    for (uint32_t index = 0; index < 400; index += 1) { // Two long lines, and some short ones.
        const char *word = index == 180 || index > 390 ? "one\n" : index % 3U == 0 ? "wo " : "one ";
        while (*word != 0) {
            text[size] = *word;
            word += 1;
            size += 1;
        }
    }
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "set hlsearch") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "/") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, patterns[index]) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "<CR>") == BLK_OK);
        check_parts(&world, size);
        // Another text of the same size, and then another pattern.
        TEST_CHECK(vim_world_keys(&world, "ggxp") == BLK_OK);
        check_parts(&world, size);
        TEST_CHECK(vim_world_keys(&world, "/ <CR>") == BLK_OK);
        check_parts(&world, size);
        vim_world_close(&world);
    }
}

/// An app that draws again when there are events would never rest.
static void a_look_at_the_matches_says_nothing(void) {
    static char text[12001];
    for (uint32_t index = 0; index < 12000; index += 1) text[index] = index % 5U == 4U ? ' ' : 'w';
    static const char *const typed[] = {"/w.*z", "/\\(", "/[a", "/w\\{2", "?\\)"};
    for (uint32_t index = 0; index < sizeof(typed) / sizeof(typed[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "set hlsearch incsearch") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, typed[index]) == BLK_OK);
        blk_vim_event event = {.size = sizeof(event)};
        while (blk_vim_event_next(world.vim, &event) == BLK_OK) TEST_CHECK(event.kind != 0);
        for (uint32_t frame = 0; frame < 3; frame += 1) {
            blk_vim_match match;
            TEST_CHECK(blk_vim_matches(world.vim, world.window, 9000, 9100, &match, 1) == 0);
            TEST_CHECK(blk_vim_event_next(world.vim, &event) == BLK_NOTHING_TO_DO);
        }
        vim_world_close(&world);
    }
}

/// And CTRL-H is Backspace, and Delete takes a digit of the count away.
static void a_substitution_is_a_jump(void) {
    static const commands_row rows[] = {
        {"a\nb\nc", "jj:1s/a/x/<CR>''rZ", "x\nb\nZ", 4, ""},
        {"a\nb\nc", "jj:1s/a/x/<CR>``rZ", "x\nb\nZ", 4, ""},
        {"a\nb\nc", "jj:1s/z/x/<CR>''rZ", "Z\nb\nc", 0, NULL},
        {"a\nb\nc", "jj:1s/z/x/e<CR>''rZ", "Z\nb\nc", 0, ""},
        {"a\nb\nc", "jj:1s/a/x/n<CR>''rZ", "Z\nb\nc", 0, NULL},
        {"a\nb\nc", "jj:s/c/x/<CR>k''rZ", "Z\nb\nx", 0, ""},
        {"aa\nb\nc", "l:s/a/x/<CR>''rZ", "Za\nb\nc", 0, ""},
        {"aa\nb\ncc", "jjl:g/a/s/a/x/<CR>``rZ", "xa\nb\ncZ", 6, ""},
        {"aa\nb\ncc", "jjl:g/a/s//x/<CR>``rZ", "xa\nb\ncZ", 6, ""},
        {"aa\nba\ncc", "jjl:g/a/s/a/x/ge<CR>``rZ", "xx\nbx\ncZ", 7, ""},
        {"aa\nba\ncc", "jjl:1s/a/x/|2s/a/y/<CR>``rZ", "Za\nby\ncc", 0, ""},
        {"aa\nba\ncc", "jjlma:s/c/x/<CR>``rZ", "aa\nba\nxZ", 7, ""},
        {"abc\ndef", "j<C-h>rZ", "abZ\ndef", 2, ""},
        {"abc\ndef", "jl<C-h>rZ", "abc\nZef", 4, ""},
        {"abc\ndef", "jd<C-h>", "abcdef", 3, ""},
        {"abc\ndef", "jl2<C-h>rZ", "abZ\ndef", 2, ""},
        {"abc\ndef", "jd2<C-h>", "abdef", 2, ""},
        {"abc\ndef", "jv<C-h>d", "abcef", 3, ""},
        {"abc\ndef", "j<BS>rZ", "abZ\ndef", 2, ""},
        {"abcde", "2<Del>x", "bcde", 0, ""},
        {"abcde", "23<Del>x", "cde", 0, ""},
        {"abcde", "2<Del>3x", "de", 0, ""},
        {"abcde", "d2<Del>l", "bcde", 0, ""},
        {"abcde", "2d3<Del>l", "cde", 0, ""},
        {"abcde", "2d<Del>", "abcde", 0, ""},
        {"abcde", "<Del>", "bcde", 0, ""},
        {"abcde", "d<Del>l", "abcde", 1, ""},
        {"abcde", "3<Del><Del>", "bcde", 0, ""},
        {"abcde", "\"a2<Del>x\"ap", "bacde", 1, ""},
        {"abcde", "v2<Del>l", "abcde", 1, ""},
        {"abcde", "v2<Del>d", "bcde", 0, ""},
        {"abcde", "12<Del><Del>x", "bcde", 0, ""},
        {"abcdefghijkl", "10<Del>x", "bcdefghijkl", 0, ""},
        {"abcde", "2<Del>:s/a/b/<CR>", "bbcde", 0, ""},
        {"abcde", "2g<Del>x", "bcde", 0, ""},
        {"aa\nba\ncc", "jjl:g/a/d<CR>``rZ", "cZ", 1, ""},
        {"aa\nba\ncc", "jjl:g/z/d<CR>``rZ", "Za\nba\ncc", 0, NULL},
        {"aa\nba\ncc", "jjl:g/a/normal x<CR>``rZ", "a\na\ncZ", 5, ""},
        {"aa\nba\ncc", "jjl:g/b/normal Gx<CR>``rZ", "Za\nba\nc", 0, ""},
        // `j` wants the column where the `:normal` of the line before left the cursor.
        {"fo\nxo bar\nx1*", "l:g/o/normal jrx<CR>", "fo\nxx bar\nxx*", 11, ""},
        {"aa\nba\ncc", "jjl:g/a/t.<CR>``rZ", "aa\naa\nba\nba\ncZ", 13, ""},
        {"aa\nba\ncc", "jjl:g/a/>/<CR>", "aa\nba\ncc", 0, "E488"},
        // The message is gone, and its level stays without it: only the jump is looked at.
        {"aa\nba\ncc", "jjl:g/a/>/<CR>``rZ", "aa\nba\ncZ", 7, NULL},
        {"aa\nba\ncc", "jjl:v/a/s/c/x/<CR>``rZ", "aa\nba\nxZ", 7, ""},
    };
    CHECK_ROWS(rows);
}

/// Whatever its commands do.
static void a_global_is_one_jump(void) {
    static const commands_row rows[] = {
        {"aa\nba\ncc", "l:g/c/s/c/x/<CR>``rZ", "aZ\nba\nxc", 1, ""},
        {"aa\nba\ncc", "jjl:g/a/p<CR>``rZ", "aa\nba\ncZ", 7, ""},
        {"aa\nba\ncc", "jjl:1>|3s/c/x/<CR>``rZ", "\tZa\nba\nxc", 1, ""},
        {"aa\nba\ncc", "jjl:%s/a\\|c/x/c<CR>q``rZ", "aa\nba\ncZ", 7, ""},
        {"aa\nba\ncc", "jjl:%s/a\\|c/x/c<CR>nnq``rZ", "aa\nba\ncZ", 7, ""},
        {"aa\nba\ncc", "jjl:%s/a\\|c/x/c<CR>y<Esc>``rZ", "xa\nba\ncZ", 7, ""},
        {"aa\nba\ncc", "jjl:%s/a/x\\r/<CR>``rZ", "x\na\nbx\n\ncZ", 9, ""},
        {"aa\nba\ncc", "l:2,3s/c/x\\r/<CR>``rZ", "aZ\nba\nx\nc", 1, ""},
        {"aa\nba\ncc", "jjl:1,2s/\\n//<CR>``rZ", "Zabacc", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// `'[` and `']` after a shift, `:s` and an insert.
static void a_change_sets_its_marks(void) {
    static const commands_row rows[] = {
        {"abc", ">>`]rZ", "\tabZ", 3, ""},
        {"abc", ">>`[rZ", "Zabc", 0, ""},
        {"abc\ndef\nghi", "jddgg>>`]rZ", "\tabZ\nghi", 3, ""},
        {"abc\ndef\nghi", ">jG`]rZ", "\tabc\n\tdeZ\nghi", 8, ""},
        {"abc\ndef\nghi", ">jG`[rZ", "Zabc\n\tdef\nghi", 0, ""},
        {"abc\ndef\nghi", ">jG'[rZ", "\tZbc\n\tdef\nghi", 1, ""},
        {"abc\n\nghi", ">jG`]rZ", "\tabc\n\nghi", 5, ""},
        {"abc\n\nghi", ">GG`]rZ", "\tabc\n\n\tghZ", 9, ""},
        {"\n\nghi", ">jG`]rZ", "\n\nghi", 1, ""},
        {"\tabc\ndef\nghi", "<jG`]rZ", "abc\ndeZ\nghi", 6, ""},
        {"\tabc\ndef\nghi", "<jG`[rZ", "Zbc\ndef\nghi", 0, ""},
        {"abc\ndef\nghi", ":1,2><CR>G`]rZ", "\tabc\n\tdeZ\nghi", 8, ""},
        {"abc\ndef\nghi", ":1,2><CR>G`[rZ", "Zabc\n\tdef\nghi", 0, ""},
        {"abc\ndef\nghi", "Vj>G`]rZ", "\tabc\n\tdeZ\nghi", 8, ""},
        {"abc\ndef\nghi", "jV>gg`]rZ", "abc\n\tdeZ\nghi", 7, ""},
        {"abc\ndef\nghi", "jV>gg`.rZ", "abc\nZdef\nghi", 4, ""},
        {"abc\ndef\nghi", "j<C-v>j>gg`]rZ", "abc\n\tdef\n\tghZ", 12, ""},
        {"abc\ndef\nghi", "jl<C-v>jl>gg`]rZ", "abc\nd\t ef\ng\t hZ", 14, ""},
        {"abc\ndef\nghi", "jl<C-v>jl>gg`[rZ", "abc\ndZ ef\ng\t hi", 5, ""},
        {"abc\ndef\nghi", "jl<C-v>jl<lt>gg`[rZ", "abc\ndZf\nghi", 5, ""},
        {"abc\ndef\nghi", "j:s/e/xyz/<CR>gg`]rZ", "abc\nZxyzf\nghi", 4, ""},
        {"abc\ndef\nghi", "j:s/e/xyz/<CR>gg`[rZ", "abc\nZxyzf\nghi", 4, ""},
        {"abc\ndef\nghi", ":%s/[eg]/xyz/<CR>gg`]rZ", "abc\ndxyzf\nZyzhi", 10, ""},
        {"abc\ndef\nghi", ":%s/[eg]/xyz/<CR>G`[rZ", "Zbc\ndxyzf\nxyzhi", 0, ""},
        {"abc\ndef\nghi", ":%s/e/x\\\\ry/<CR>gg`]rZ", "abc\ndx\\ryf\nZhi", 11, ""},
        {"abc\ndef\nghi", ":%s/e/x\\\\ry/<CR>G`[rZ", "Zbc\ndx\\ryf\nghi", 0, ""},
        {"abc\ndef\nghi", ":%s/c\\\\n/x/<CR>G`[rZ", "abc\ndef\nZhi", 8, "E20"},
        {"abc\ndef\nghi", ":%s/c\\\\n/x/<CR>G`]rZ", "abc\ndef\nZhi", 8, "E20"},
        {"abc\ndef\nghi", ":g/e/s//x/<CR>G`[rZ", "abc\nZxf\nghi", 4, ""},
        {"abc\ndef\nghi", ":g/[eh]/s//x/<CR>gg`]rZ", "abc\ndxf\nZxi", 8, ""},
        {"abc\ndef\nghi", ":g/[eh]/s//x/<CR>gg`[rZ", "abc\ndxf\nZxi", 8, ""},
        {"abc\ndef\nghi", ":2s/z/x/<CR>gg`]rZ", "Zbc\ndef\nghi", 0, "E20"},
        {"abc\ndef\nghi", "jAxyz<Esc>gg`]rZ", "abc\ndefxyZ\nghi", 9, ""},
        {"abc\ndef\nghi", "jAxyz<Esc>gg`[rZ", "abc\ndefZyz\nghi", 7, ""},
        {"abc\ndef\nghi", "jlixyz<Esc>gg`]rZ", "abc\ndxyzZf\nghi", 8, ""},
        {"abc\ndef\nghi", "jlixyz<Esc>gg`[rZ", "abc\ndZyzef\nghi", 5, ""},
        {"abc\ndef\nghi", "jlix<CR>yz<Esc>gg`]rZ", "abc\ndx\nyzZf\nghi", 9, ""},
        {"abc\ndef\nghi", "jlix<CR>yz<Esc>gg`[rZ", "abc\ndZ\nyzef\nghi", 5, ""},
        {"abc\ndef\nghi", "joxyz<Esc>gg`]rZ", "abc\ndef\nxyZ\nghi", 10, ""},
        {"abc\ndef\nghi", "joxyz<Esc>gg`[rZ", "abc\ndef\nZyz\nghi", 8, ""},
        {"abc\ndef\nghi", "jOxyz<Esc>gg`[rZ", "abc\nZyz\ndef\nghi", 4, ""},
        {"abc\ndef\nghi", "jcwxyz<Esc>gg`]rZ", "abc\nxyZ\nghi", 6, ""},
        {"abc\ndef\nghi", "jcwxyz<Esc>gg`[rZ", "abc\nZyz\nghi", 4, ""},
        {"abc\ndef\nghi", "j3ixy<Esc>gg`[rZ", "abc\nZyxyxydef\nghi", 4, ""},
        {"abc\ndef\nghi", "j3ixy<Esc>gg`]rZ", "abc\nxyxyxyZef\nghi", 10, ""},
        {"abc\ndef\nghi", "jli<Esc>gg`]rZ", "abc\ndZf\nghi", 5, ""},
        {"abc\ndef\nghi", "jli<Esc>gg`[rZ", "abc\ndZf\nghi", 5, ""},
        {"abc\ndef\nghi", "jlixy<BS><BS><Esc>gg`]rZ", "abc\ndZf\nghi", 5, ""},
        {"abc\ndef\nghi", "jlix<Left>yz<Esc>gg`]rZ", "abc\ndyzZef\nghi", 7, ""},
        {"abc\ndef\nghi", "jlix<Left>yz<Esc>gg`[rZ", "abc\ndZzxef\nghi", 5, ""},
        {"abc\ndef\nghi", "jRxy<Esc>gg`]rZ", "abc\nxyZ\nghi", 6, ""},
        {"abc\ndef\nghi", "jRxy<Esc>gg`[rZ", "abc\nZyf\nghi", 4, ""},
        {"abc\ndef\nghi", "jl<C-v>jIxy<Esc>gg`]rZ", "abc\ndxyef\ngxyZi", 13, ""},
        {"abc\ndef\nghi", "jl<C-v>jIxy<Esc>gg`[rZ", "abc\ndZyef\ngxyhi", 5, ""},
        {"abc\ndef\nghi", "jl<C-v>jAxy<Esc>gg`]rZ", "abc\ndexyf\nghxyZ", 14, ""},
        {"abc\ndef\nghi", "jlx.ixy<Esc>j.gg`]rZ", "abc\nxyd\ngxyZi", 11, ""},
        {"abc\ndef\nghi", "jrxgg`]rZ", "abc\nZef\nghi", 4, ""},
        {"abc\ndef\nghi", "j~gg`]rZ", "abc\nZef\nghi", 4, ""},
        {"abc\ndef\nghi", "jccxy<Esc>gg`]rZ", "abc\nxZ\nghi", 5, ""},
        {"abc\ndef\nghi", "jccxy<Esc>gg`[rZ", "abc\nZy\nghi", 4, ""},
    };
    CHECK_ROWS(rows);
}

/// The same, with blocks, breaks, questions and the keys of an insert.
static void a_change_of_many_lines_sets_its_marks(void) {
    static const commands_row rows[] = {
        {"abc\ndef\nghi", "l>lG`[rZ", "\tZbc\ndef\nghi", 1, ""},
        {"abc\ndef\nghi", "lvl>G`[rZ", "\tZbc\ndef\nghi", 1, ""},
        {"abc\ndef\nghi", "lvj>G`[rZ", "\tZbc\n\tdef\nghi", 1, ""},
        {"abc\ndef\nghi", "lvj>G`]rZ", "\tabc\n\tdeZ\nghi", 8, ""},
        {"abc\ndef\nghi", "ll:1,2><CR>G`[rZ", "Zabc\n\tdef\nghi", 0, ""},
        {"abc\ndef\nghi", "llVj>G`[rZ", "Zabc\n\tdef\nghi", 0, ""},
        {"abc\ndef\nghi", "jl>kG`[rZ", "\tZbc\n\tdef\nghi", 1, ""},
        {"abc\ndef\nghi", "jl>kG`]rZ", "\tabc\n\tdeZ\nghi", 8, ""},
        {"abc\ndef\nghi", "jl<C-v>k>G`[rZ", "aZ bc\nd\t ef\nghi", 1, ""},
        {"abc\ndef\nghi", "jl<C-v>k>G`]rZ", "a\t bc\nd\t eZ\nghi", 10, ""},
        {"abc\ndef\nghi", "jll<C-v>kh>G`[rZ", "aZ bc\nd\t ef\nghi", 1, ""},
        {"abc\ndef\nghi", "jll<C-v>kho>G`[rZ", "aZ bc\nd\t ef\nghi", 1, ""},
        {"abc\ndef\nghi", "l>jgg.G`]rZ", "\t\tabc\n\t\tdeZ\nghi", 10, ""},
        {"abc\n\nghi", "jl<C-v>k>G`]rZ", "\tabc\n\nghi", 5, ""},
        {"abc\ndef\nghi", ":%s/c\\n/x/<CR>G`[rZ", "Zbxdef\nghi", 0, ""},
        {"abc\ndef\nghi", ":%s/c\\n/x/<CR>gg`]rZ", "abxdef\nZhi", 7, ""},
        {"abc\ndef\nghi", ":1s/c\\n/x/<CR>gg`]rZ", "Zbxdef\nghi", 0, ""},
        {"abc\ndef\nghi", ":%s/e/x\\ry/<CR>gg`]rZ", "abc\ndx\nyf\nZhi", 10, ""},
        {"abc\ndef\nghi", ":2s/e/x\\ry/<CR>gg`]rZ", "abc\ndx\nZf\nghi", 7, ""},
        {"abc\ndef\nghi", ":2s/e/x\\ry/<CR>G`[rZ", "abc\nZx\nyf\nghi", 4, ""},
        {"abc\ndef\nghi", ":2s/e/x\\ry\\rz/<CR>gg`]rZ", "abc\ndx\ny\nZf\nghi", 9, ""},
        {"abc\ndef\nghi", ":g/e/s//x\\ry/<CR>gg`]rZ", "abc\ndx\nZf\nghi", 7, ""},
        {"abc\ndef\nghi", ":%s/[eg]/x/c<CR>ynG`[rZ", "Zbc\ndxf\nghi", 0, ""},
        {"abc\ndef\nghi", ":%s/[eg]/x/c<CR>yngg`]rZ", "abc\ndxf\nZhi", 8, ""},
        {"abc\ndef\nghi", ":%s/[eg]/x/c<CR>nngg`]rZ", "Zbc\ndef\nghi", 0, "E20"},
        {"abc\ndef\nghi", ":%s/[eg]/x/n<CR>gg`]rZ", "abc\ndef\nZhi", 8, ""},
        {"abc\ndef\nghi", "jx:%s/z/x/e<CR>gg`]rZ", "abc\nZf\nghi", 4, ""},
        {"abc\ndef\nghi", "jx:%s/i/x/n<CR>gg`]rZ", "abc\nef\nZhi", 7, ""},
        {"abc\ndef\nghi", "j&gg`]rZ", "Zbc\ndef\nghi", 0, "E20"},
        {"abc\ndef\nghi", ":%s/\\n/-/<CR>`]rZ", "Zbc-def-ghi-", 0, ""},
        {"abc\ndef\nghi", "jlixy<Left><Esc>gg`]rZ", "abc\ndxyZf\nghi", 7, ""},
        {"abc\ndef\nghi", "jlixy<Left><Esc>gg`[rZ", "abc\ndZyef\nghi", 5, ""},
        {"abc\ndef\nghi", "jlixy<Left>z<Left><Esc>gg`]rZ", "abc\ndxzZef\nghi", 7, ""},
        {"abc\ndef\nghi", "jlixy<Up>z<Esc>G`]rZ", "abcZ\ndxyef\nghi", 3, ""},
        {"abc\ndef\nghi", "jlixy<Up>z<Esc>G`[rZ", "abcZ\ndxyef\nghi", 3, ""},
        {"abc\ndef\nghi", "jli<BS>x<Esc>G`[rZ", "abc\nxZf\nghi", 5, ""},
        {"abc\ndef\nghi", "jlixy<C-o>lz<Esc>gg`[rZ", "abc\ndxyeZf\nghi", 8, ""},
        {"abc\ndef\nghi", "jlixy<C-o>lz<Esc>gg`]rZ", "abc\ndxyezZ\nghi", 9, ""},
        {"abc\ndef\nghi", "jlixy<Esc>j.gg`[rZ", "abc\ndxyef\nghZyi", 12, ""},
        {"abc\ndef\nghi", "jl3oxy<Esc>gg`[rZ", "abc\ndef\nZy\nxy\nxy\nghi", 8, ""},
        {"abc\ndef\nghi", "jl3oxy<Esc>gg`]rZ", "abc\ndef\nxy\nxy\nxZ\nghi", 15, ""},
        {"abc\ndef\nghi", "jlcwxy<Esc>gg`[rZ", "abc\ndZy\nghi", 5, ""},
        {"abc\ndef\nghi", "jlcwxy<Esc>gg`]rZ", "abc\ndxZ\nghi", 6, ""},
        {"abc\ndef\nghi", "jccxy<Esc>gg`[rZ", "abc\nZy\nghi", 4, ""},
        {"abc\ndef\nghi", "jl<C-v>jcxy<Esc>gg`[rZ", "abc\ndZyf\ngxyi", 5, ""},
        {"abc\ndef\nghi", "jl<C-v>jcxy<Esc>gg`]rZ", "abc\ndxyZ\ngxyi", 7, ""},
        {"abc\ndef\nghi", "jl<C-v>j$Axy<Esc>gg`]rZ", "abc\ndefxy\nghixZ", 14, ""},
        {"abc\ndef\nghi", "jl<C-v>j$Axy<Esc>gg`[rZ", "abc\ndefZy\nghixy", 7, ""},
        {"abc\ndef\nghi", "jRxyzw<Esc>gg`]rZ", "abc\nxyzZ\nghi", 7, ""},
        {"abc\ndef\nghi", "jRx<BS><Esc>gg`]rZ", "abc\nZef\nghi", 4, ""},
        {"  abc\n  def", "jA<CR>x<Esc>gg`[rZ", "  abc\n  deZ\n  x", 10, ""},
        {"  abc\n  def", "jox<Esc>gg`[rZ", "  abc\n  def\nZ x", 12, ""},
        {"  abc\n  def", "jo<Esc>gg`[rZ", "  abc\n  def\n", 12, ""},
        {"  abc\n  def", "jo<Esc>gg`]rZ", "  abc\n  def\n", 12, ""},
        {"abc\ndef\nghi", "jl~gg`[rZ", "abc\ndZf\nghi", 5, ""},
        {"abc\ndef\nghi", "j2~gg`]rZ", "abc\nDZf\nghi", 5, ""},
        {"abc\ndef\nghi", "j9~gg`]rZ", "abc\nDZF\nghi", 5, ""},
        {"abc\ndef\nghi", "jg~wgg`]rZ", "abc\nDEZ\nghi", 6, ""},
    };
    CHECK_ROWS(rows);
}

/// And where other operators end.
static void a_motion_starts_the_marks_of_a_shift(void) {
    static const commands_row rows[] = {
        {"abc\ndef\nghi", "jvl~gg`]rZ", "abc\nDZf\nghi", 5, ""},
        {"abc\ndef", "jv<C-h>d", "abcef", 3, ""},
        {"abc\ndef", "jv<BS>d", "abcef", 3, ""},
        {"abc\ndef", "j<BS>rZ", "abZ\ndef", 2, ""},
        {"abc\ndef", "j3<BS>rZ", "Zbc\ndef", 0, ""},
        {"abc\ndef", "l>jG`[rZ", "\tZbc\n\tdef", 1, ""},
        {"abc\ndef", "l>>G`[rZ", "\tZbc\ndef", 1, ""},
        {"abc\ndef", "l>GG`[rZ", "\tZbc\n\tdef", 1, ""},
        {"abc\ndef", "jll>kG`[rZ", "\taZc\n\tdef", 2, ""},
        {"abc\ndef", "jll>ggG`[rZ", "\taZc\n\tdef", 2, ""},
        {"abc\na", "jlk2l>jG`[rZ", "\taZc\n\ta", 2, ""},
        {"abc\n\n\nx", "jj>kG`]rZ", "abc\n\n\nx", 5, ""},
        {"a b\nc\n\nd", ">}G`[rZ", "Za b\n\tc\n\nd", 0, ""},
        {"a b\nc\n\nd", "l>apG`[rZ", "Za b\n\tc\n\nd", 0, ""},
        {"abc\ndef", "jll<lt>kG`[rZ", "abZ\ndef", 2, ""},
        {"abc\ndef", "lg~jG`[rZ", "ZBC\nDEF", 0, ""},
        {"abc\ndef", "lg~jG`]rZ", "ABC\nDEZ", 6, ""},
        {"abc\ndef", "lgUUgg`]rZ", "ABZ\ndef", 2, ""},
        {"abc\ndef\nx", "lvjugg`]rZ", "abc\ndZf\nx", 5, ""},
        {"abc\ndef\nx", "l<C-v>jugg`]rZ", "abc\ndZf\nx", 5, ""},
        {"abc\ndef\nx", "l<C-v>j~G`[rZ", "aZc\ndEf\nx", 1, ""},
        {"abc\ndef\nx", "g?jG`]rZ", "nop\nqrZ\nx", 6, ""},
        {"abc", "~`]rZ", "Zbc", 0, ""},
        {"a\nb", "~`]rZ", "Z\nb", 0, ""},
        {"abc\ndef", "ixy<Esc>:normal Ozz<CR>G`[rZ", "Zz\nxyabc\ndef", 0, ""},
        {"abc\ndef", ":g/./normal Axx<CR>gg`]rZ", "abcxx\ndefxZ", 10, ""},
        {"abc\ndef", "yyp`[ixy<Esc>`]rZ", "abc\nxyZbc\ndef", 6, ""},
        {"abc\ndef", "yyP:s/a/b/<CR>`]p", "bbc\nabc\nabc\ndef", 4, ""},
        // The last insert is typed again, with its corrections.
        {"x y", "A helo<BS><BS>lo<Esc>\".p", "x y helo helo", 12, ""},
        {"x y", "A one two<C-w>three<Esc>\".p", "x y one three one three", 22, ""},
        {"x y", "A helo<BS><BS>lo<Esc>0viw\".P", " helo y helo", 4, ""},
        {"x y", "\".p", "x y", 0, "E29: No inserted text yet"},
        // Without room for so many, the lines are not deleted.
        {"abc\ndef", "ixy<Esc>V99999999\".p", "xyabc\ndef", ANYWHERE, "Too large"},
        // A last line with nothing in it is one with what comes after, and so is its indentation.
        {"one\n    a b", "v$yj$]P`]iX<Esc>", "one\n    a one\n   X b", 17, ""},
        {"one\n    a b", "v$yjl2]P`]iX<Esc>", "one\n one\n one\nX    a b", 14, ""},
        {"one\n    a b", "v$yj$i<C-r><C-p>\"Z<Esc>", "one\n    a one\n    Zb", 18, ""},
    };
    CHECK_ROWS(rows);
}

/// The marks of a change at the end of a line, and in empty ones.
static void marks_stay_in_the_line(void) {
    static const commands_row rows[] = {
        {"abc", "$~`]rZ", "aZC", 1, ""},
        {"abc", "$~`[rZ", "abZ", 2, ""},
        {"abc", "$9~`]rZ", "aZC", 1, ""},
        {"abc\n\ndef", "jg~~`]rZ", "abc\n\ndef", 4, ""},
        {"abc\n\ndef", "l<C-v>jj~gg`]rZ", "aBc\n\ndZf", 6, ""},
        {"\tabc", "$<lt><lt>`[rZ", "abZ", 2, ""},
        {"\ta", "$<lt><lt>`[rZ", "Z", 0, ""},
        {"\t", "<lt><lt>`[ix<Esc>", "x", 0, ""},
        {"abc", "$i<Esc>`[rZ", "abZ", 2, ""},
        {"abc", ":s/abc//<CR>`[ix<Esc>", "x", 0, ""},
        {"abc\ndef", ":%s/c\\ndef/<CR>`]rZ", "Zb", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// What the review of 2026-12-28 found by hand, with the answers of Neovim.
static void small_things_of_a_line(void) {
    static const commands_row rows[] = {
        {"a\nbb\nc\nd\ne", "jlVj<Esc>:'<,'>%d<CR>", "a\nd\ne", 2, NULL},
        {"a\nbb\nc\nd\ne", ":1,2%d<CR>", "c\nd\ne", 0, NULL},
        {"a\nbb\nc\nd\ne", ":%1d<CR>", "", 0, NULL},
        {"a\nbb\nc\nd\ne", ":2%d<CR>", "a\nc\nd\ne", 2, NULL},
        {"aaa\naaa\naaa", ":s/a/b/<CR>j:sg<CR>", "baa\nbbb\naaa", 4, NULL},
        {"aaa\naaa\naaa", ":s/a/b/<CR>j:sr<CR>", "baa\nbaa\naaa", 4, NULL},
        {"aaa\naaa\naaa", ":s/a/b/<CR>j:sI<CR>", "baa\nbaa\naaa", 4, NULL},
        {"aaa\naaa\naaa", ":s/a/b/<CR>j:sge<CR>", "baa\nbbb\naaa", 4, NULL},
        {"aaa\naaa\naaa", ":s/a/b/<CR>j:sg 2<CR>", "baa\nbbb\nbbb", 8, NULL},
        {"aaa\naaa", ":s/a/b/<CR>:s&g<CR>", "baa\naaa", 0, NULL},
        {"aaa\naaa", ":s&a&c&g|s/c/d/<CR>", "dcc\naaa", 0, NULL},
        {"aaa\naaa", ":s/a/b/<CR>:s\"g<CR>", "bba\naaa", 0, NULL},
        {"aaa\naaa", ":s/a/b/g 2 \"note<CR>", "bbb\nbbb", 4, NULL},
        {"ab\nab\nc", ":%s/\\_[ab]/X/g<CR>", "XX\nXX\ncX", 6, NULL},
        {"a\nab\nb\nc", ":%s/[b\\n]/X/g<CR>", "aXaX\nX\ncX", 7, NULL},
        {"ab\nab\nc", ":%s/\\_[^a]/X/g<CR>", "aX\naX\nX", 6, NULL},
        {"ab\nab\nc", ":%s/[]\\n]/X/g<CR>", "abXabXcX", 0, NULL},
        {"ab\nab\nc", ":%s/b\\|\\n/X/g<CR>", "aXXaXXcX", 0, NULL},
        {"ab\nab\nc", ":g/a/s/\\_[ab]/X/g<CR>", "XX\nXX\nc", 3, NULL},
    };
    CHECK_ROWS(rows);
}

/// `z10<CR>` waits for its Enter, an `e` counts for the next search, and a sharp s has a capital.
/// The answers are of Neovim 0.13.
static void what_goes_after_a_range_is_skipped(void) {
#define FIVE "a\nb\nc\nd\ne"
    static const commands_row rows[] = {
        {FIVE, "jVj:%s/b/x/<CR>", FIVE, 2, NULL},
        {FIVE, "jVj:%g/b/d<CR>", FIVE, 2, NULL},
        {FIVE, "jVj:%v/b/d<CR>", FIVE, 2, NULL},
        {FIVE, ":1,2%g/c/d<CR>n", FIVE, 4, NULL},
        {FIVE, "/b<CR>:1,2%s/c/d/<CR>nn", FIVE, 2, NULL},
        {FIVE, "jVj:.,$d<CR>", "a\nd\ne", 2, NULL},
        {FIVE, ":1,2.d<CR>", "c\nd\ne", 0, NULL},
        {FIVE, "j:2%<CR>", FIVE, 2, NULL},
        {FIVE, ":1,2/c/d<CR>", "d\ne", 0, NULL},
        {FIVE, ":1,1 1d<CR>", "c\nd\ne", 0, NULL},
        {FIVE, "jma:2'ad<CR>", "a\nc\nd\ne", 2, NULL},
        {FIVE, ":%$d<CR>", "", 0, NULL},
        {FIVE, ":1,%d<CR>", "", 0, NULL},
        {FIVE, "jVj:%t.<CR>", "a\nb\nb\nc\nc\nd\ne", 6, NULL},
    };
#undef FIVE
    CHECK_ROWS(rows);
}

/// The answers are of Neovim 0.13.
static void a_comment_ends_a_command(void) {
#define THREE "foo bar\nx\ny"
    static const commands_row rows[] = {
        {THREE, ":s/foo/Z/ \"old | d<CR>", "Z bar\nx\ny", 0, NULL},
        {"abc\ndef\nghi", ":1,2s/\\n//<CR>x", "abcdefhi", 6, NULL},
        {"abc\ndef\nghi", ":1,2s/\\n// \"old<CR>x", "bcdefghi", 0, NULL},
        {THREE, ":s/o/Z/<CR>:&& \"old | d<CR>", "fZZ bar\nx\ny", 0, NULL},
        {THREE, ":s/o/Z/<CR>:sg \"old | d<CR>", "fZZ bar\nx\ny", 0, NULL},
        {THREE, ":g/x/s/x/Z/ \"a|d<CR>", "foo bar\nZ\ny", 8, NULL},
        {THREE, ":d \"a note<CR>", "x\ny", 0, NULL},
        {THREE, ":d a \"b | d<CR>", "x\ny", 0, NULL},
        {THREE, ":> \"a note<CR>", "\tfoo bar\nx\ny", 1, NULL},
        {THREE, ":j \"x | d<CR>", "foo bar x\ny", 0, NULL},
        {THREE, "jj:m0 \"x | d<CR>", "y\nfoo bar\nx", 0, NULL},
        {THREE, ":t. \"x | d<CR>", "foo bar\nfoo bar\nx\ny", 8, NULL},
        {THREE, ":y a \"x | d<CR>\"ap", "foo bar\nfoo bar\nx\ny", 8, NULL},
        {"c\"b\na\"c", ":sort /\"/ \"x | d<CR>", "c\"b\na\"c", 0, NULL},
        {THREE, "x:u \"x | d<CR>", THREE, 0, NULL},
        {THREE, "yy:pu \"x | d<CR>", "foo bar\nfoo bar\nx\ny", 8, NULL},
        {THREE, ":norm x\"ayy<CR>\"ap", "oo bar\noo bar\nx\ny", 7, NULL},
        {"foo\"bar\nx", ":s/\"/\"\" | d/<CR>", "foo\"\" | dbar\nx", 0, NULL},
        {THREE, ":let @a=\"x|y\"<CR>\"ap", "fx|yoo bar\nx\ny", 3, NULL},
    };
#undef THREE
    CHECK_ROWS(rows);
}

static void small_things_of_the_keys(void) {
    static const commands_row rows[] = {
        {"ab foo b c", "d/foo/e;/b/<CR>", " c", 0, NULL},
        {"ab foo b c", "d/foo/;/b/<CR>", "b c", 0, NULL},
        {"ab foo b c", "d/foo/e;/b/+1<CR>", "", 0, NULL},
        {"a\n  b\nc\nd\ne", "jz3<CR>rZ", "a\nZ b\nc\nd\ne", 2, NULL},
        {"a\n  b\nc\nd\ne", "jz10jx", "a\n b\nc\nd\ne", 2, NULL},
        {"a\nb\nc\nd", "z1<Esc>x", "\nb\nc\nd", 0, NULL},
        {"a\xC3\x9F\nb", "gUU", "A\xE1\xBA\x9E\nb", 0, NULL},
        {"a\xC3\x9F\nb", "gUUguu", "a\xC3\x9F\nb", 0, NULL},
        {"a\xC3\x9F\nb", "l~", "a\xE1\xBA\x9E\nb", 1, NULL},
        {"a\xC3\x9F\nb", ":s/.*/\\U&/<CR>", "A\xE1\xBA\x9E\nb", 0, NULL},
    };
    CHECK_ROWS(rows);
}

/// `:y` leaves the column that `j` goes to, and `:mark` measures it again, as in Neovim.
static void the_column_of_j_after_a_line(void) {
    static const commands_row rows[] = {
        {"abcdef\nabcdef\nabcdefghi", "$:y<CR>G", "abcdef\nabcdef\nabcdefghi", 22, NULL},
        {"abcdef\nabcdef\nabcdefghi", "$:2y<CR>jj", "abcdef\nabcdef\nabcdefghi", 22, NULL},
        {"abcdef\nab\nabcdef", "4lj:1,3y<CR>j", "abcdef\nab\nabcdef", 14, NULL},
        {"abcdef\nab\nabcdef", "4lj:ka<CR>j", "abcdef\nab\nabcdef", 11, NULL},
        {"abcdef\nabcdef\nabcdefghi", "$:mark a<CR>G", "abcdef\nabcdef\nabcdefghi", 19, NULL},
        {"xx aa bb\n  aa cc\nzzzzzzz\n   aa ddd", "5l:g/aa/ka<CR>k",
            "xx aa bb\n  aa cc\nzzzzzzz\n   aa ddd", 17, NULL},
        {"xx aa bb\n  aa cc\nzzzzzzz\n   aa ddd", "5l:g/aa/ka<CR>gg",
            "xx aa bb\n  aa cc\nzzzzzzz\n   aa ddd", 0, NULL},
        {"xx aa bb\n  aa cc\nzzzzzzz\n   aa ddd", "5l:g/aa/y A<CR>k",
            "xx aa bb\n  aa cc\nzzzzzzz\n   aa ddd", 22, NULL},
    };
    CHECK_ROWS(rows);
}

/// `'{`, `'}`, `'(` and `')` are always there: where the paragraph and the sentence of the cursor
/// start and end. Nobody sets one nor deletes it. The answers are the ones of Neovim 0.13.
static void marks_around_the_cursor(void) {
    static const commands_row rows[] = {
        {"a\n\nb\nc\n\nd", "jj:'{,'}s/$/;/<CR>", "a\n;\nb;\nc;\n;\nd", 10, NULL},
        {"a\n\nb\nc\n\nd", "jjd'}", "a\n\nd", 3, NULL},
        {"a b. c d.", "d`)", "c d.", 0, NULL},
        {"a\n\nb\nc\n\nd", "jjjd`{", "a\nc\n\nd", 2, NULL},
        {"a b. c d. e f.", "07ly'(P", "a b. c d. e f.\na b. c d. e f.", 0, NULL},
        {"a\n\nb\nc\n\nd", "jjv'}d", "a\n\nd", 3, NULL},
        {"a\n\nb\nc", "jj:'{,'}d<CR>", "a", 0, NULL},
        {"a\nb\nc", "j:'{,'}d<CR>", "", 0, NULL},
        {"a\nbc\ncd", "j`}rZ", "a\nbc\ncZ", 6, NULL},
        {"a\nbc\ncd", "jd`}", "a\nd", 2, NULL},
        {"a b. c d. e f.", "07l`(rZ", "a b. Z d. e f.", 5, NULL},
        {"a b. c d. e f.", "07l`)rZ", "a b. c d. Z f.", 10, NULL},
        {"a b. c d. e f.", "05l`(rZ", "Z b. c d. e f.", 0, NULL},
        {"a b. c d. e f.", "05ld`(", "c d. e f.", 0, NULL},
        {"a b. c d. e f.", "012ld`)", "a b. c d. e .", 12, NULL},
        {"a b. c d. e f.", "012l`)rZ", "a b. c d. e fZ", 13, NULL},
        {"  a\n\n  b\n  c\n\n  d", "jj03l'{rZ", "  a\n\n  b\n  c\n\n  d", 4, NULL},
        {"a b.\nc d.\n\ne f.", ":'(,')s/$/;/<CR>", "a b.;\nc d.;\n\ne f.", 6, NULL},
        {"a\n\nb\nc\n\nd", "jj'}x''rZ", "a\n\nZ\nc\n\nd", 3, NULL},
        {"a\n\nb\nc\n\nd", "jj:'{,'}normal A;<CR>", "a\n;\nb;\nc;\n;\nd", 10, NULL},
        {"a\n\nb\nc\n\nd", "jjc'}Z<Esc>", "a\n\nZ\nd", 3, NULL},
        {"a\n\nb\nc\n\nd", "jj:2ka<CR>:'a,'}s/^/;/<CR>", "a\n;\n;b\n;c\n;\nd", 10, NULL},
        {"ab cd", "02li<C-o>d`)Z<Esc>", "abZ", 2, NULL},
        {"ab cd\nab", "0l<C-v>`)rZ", "aZZcd\naZ", 1, NULL},
        {"ab cd", "02ldg`)\"1P", "abd", 2, NULL},
        {"ab cd", "02ld`)\"1P", "ab cd", 3, NULL},
        {"a\nb", ":mark {<CR>", "a\nb", 0, "E191"},
        {"a\nb", ":k )<CR>", "a\nb", 0, "E191"},
        {"a\nb", ":mark .<CR>", "a\nb", 0, "E191"},
        {"a\nb", "ma:delmarks }<CR>", "a\nb", 0, "E475: Invalid argument: }"},
        {"a\nb", "ma:delmarks a(<CR>j'arZ", "a\nZ", 2, "E20"},
        {"a\nb", "ma:delmarks c-a<CR>", "a\nb", 0, "E475: Invalid argument: c-a"},
        {"a\nb", "ma:delmarks c-a<CR>j'arZ", "Z\nb", 0, NULL},
        {"a\nb", "ma:delmarks a-<CR>", "a\nb", 0, "E475: Invalid argument: a-"},
        {"a\nb", "ma:delmarks a-<CR>j'arZ", "Z\nb", 0, NULL},
        {"a\nb", "ma:delmarks a-c 1 : <lt><CR>j'arZ", "a\nZ", 2, "E20"},
    };
    CHECK_ROWS(rows);
}

/// Vim does the keys for a number of line after another, whatever they do to the lines. When there
/// are not so many left, it is the last one. As Vim 9.1 and Neovim write the file. The cursor is
/// anywhere where a key of the last line goes to the empty one after it.
static void a_normal_goes_over_the_numbers_of_the_lines(void) {
    static const commands_row rows[] = {
        {"1\n2\n3\n4", ":%norm J<CR>", "1 2\n3 4", 4, NULL},
        {"1\n2\n3\n4", ":%norm yyp<CR>", "1\n1\n1\n1\n1\n2\n3\n4", 8, ""},
        {"1\n2\n3\n4", ":1,2norm ddp<CR>", "2\n3\n1\n4", 4, ""},
        {"1\n2\n3\n4", ":1,2norm Oz<CR>", "z\nz\n1\n2\n3\n4", 2, ""},
        {"1\n2\n3\n4\n", ":%normal J<CR>", "1 2\n3 4\n", 4, NULL},
        {"1\n2\n3\n4\n", ":%normal JA;<CR>", "1 2;\n3 4;\n", 5, NULL},
        {"1\n2\n3\n4\n", ":%normal dd<CR>", "", 0, NULL},
        {"1\n2\n3\n4", ":%normal ddAx<CR>", "x", 0, NULL},
        {"1\n2\n3\n4\n", ":%normal Ax<CR>", "1x\n2x\n3x\n4x\n", 10, NULL},
        {"1\n2\n3\n4\n", ":%normal yyp<CR>", "1\n1\n1\n1\n1\n2\n3\n4\n", 8, NULL},
        {"1\n2\n3\n4", ":%normal ddp<CR>", "2\n3\n4\n1", 6, NULL},
        {"1\n2\n3\n4\n", ":%normal Oz<CR>", "z\nz\nz\nz\n1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4\n", ":%normal oz<CR>", "1\nz\nz\nz\nz\n2\n3\n4\n", 8, NULL},
        {"1\n2\n3\n4\n", ":2,3normal dd<CR>", "1\n3\n", ANYWHERE, NULL},
        {"1\n2\n3\n4\n", ":3,4normal dd<CR>", "1\n2\n", ANYWHERE, NULL},
        {"1\n2\n3\n4", ":3,4normal ddix<CR>", "1\nx2", 2, NULL},
        {"1\n2\n3\n4\n", ":2,4normal ggdd<CR>", "4\n", 0, NULL},
        {"1\n2\n3\n4\n", ":%normal :1,2dix<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"\n", ":%normal Ax<CR>", "x\n", 0, NULL},
        {"1\n2\n3\n4\n5\n", ":%normal J<CR>", "1 2\n3 4\n5\n", 8, NULL},
        {"1\n2\n3\n4\n5\n", ":g/./normal J<CR>", "1 2\n3 4\n5\n", 8, NULL},
        {"1\n2\n3\n4", ":%normal 2dd<CR>", "3\n4", 2, NULL},
        {"1\n2\n3\n4\n", ":%normal ddk<CR>", "", 0, NULL},
        {"1\n2\n3\n4\n", ":%normal ggOz<CR>", "z\nz\nz\nz\n1\n2\n3\n4\n", 0, NULL},
        {"1\n2\n3\n4\n", ":%normal jx<CR>", "1\n\n\n\n", ANYWHERE, NULL},
        {"1\n2\n3\n4\n", ":%normal u<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4\n", ":%normal V<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4\n", ":%normal d<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4", ":%normal J<CR>", "1 2\n3 4", 4, NULL},
        {"1\n2\n3\n4", ":%normal dd<CR>", "", 0, NULL},
    };
    CHECK_ROWS(rows);
}

/// The blanks at the end are keys of `:normal`, and text of a `:s` without its last sign.
static void a_global_keeps_the_blanks_of_its_command(void) {
#define WORDS "foo a\nb foo\nfoo foo"
    static const commands_row rows[] = {
        {WORDS, ":g/foo/norm I# <CR>", "# foo a\n# b foo\n# foo foo", 17, ""},
        {WORDS, ":g/a/norm I# <CR>", "# foo a\nb foo\nfoo foo", 1, ""},
        {WORDS, ":v/a/norm A <CR>", "foo a\nb foo \nfoo foo ", 20, ""},
        {WORDS, ":v/a/norm A ; <CR>", "foo a\nb foo ; \nfoo foo ; ", 24, ""},
        {WORDS, ":g/foo/normal! I  <CR>", "  foo a\n  b foo\n  foo foo", 17, ""},
        {WORDS, ":g/foo/norm I<C-v><Tab><CR>", "\tfoo a\n\tb foo\n\tfoo foo", 14, ""},
        {WORDS, ":silent g/foo/norm I# <CR>", "# foo a\n# b foo\n# foo foo", 17, ""},
        {WORDS, ":g/a/g/foo/norm A <CR>", "foo a \nb foo\nfoo foo", 5, ""},
        {WORDS, ":g/foo/s/$/ <CR>", "foo a \nb foo \nfoo foo ", 14, ""},
        {WORDS, ":g/foo/s/o/x <CR>", "fx o a\nb fx o\nfx o foo", 14, ""},
        {WORDS, ":g/foo/s/o/x/|s/$/ <CR>", "fxo a \nb fxo \nfxo foo ", 14, ""},
        // The other commands do not see them.
        {WORDS, ":g/foo/d <CR>", "", 0, ""},
        {WORDS, ":g/foo/  t.  <CR>", "foo a\nfoo a\nb foo\nb foo\nfoo foo\nfoo foo", 32, ""},
        {WORDS, ":g/foo/m0 <CR>", "foo foo\nb foo\nfoo a", 0, ""},
        {WORDS, ":g/foo/s/o/x/g <CR>", "fxx a\nb fxx\nfxx fxx", 12, ""},
        {WORDS, ":g/foo/ <CR>", WORDS, 12, ""},
    };
#undef WORDS
    CHECK_ROWS(rows);
}

/// The empty line after the last line break is not one of "all the lines", and a range without it
/// does not take that line break away. As Vim 9.1 and Neovim write the file.
static void the_end_of_the_text_stays(void) {
    static const commands_row rows[] = {
        {"1\n2\n3\n4\n", ":%s/\\n//<CR>", "1234\n", 3, NULL},
        {"1\n2\n3\n4\n", ":%s/\\n/,/<CR>", "1,2,3,4,\n", 0, NULL},
        {"1\n2\n3\n4\n", ":%s/\\n/;\\r/<CR>", "1;\n2;\n3;\n4;\n\n", 12, NULL},
        {"1\n2\n3\n4\n", ":%s/$/;/<CR>", "1;\n2;\n3;\n4;\n", 9, NULL},
        {"1\n2\n3\n4\n", ":%s/\\n\\n//<CR>", "1\n2\n3\n4\n", 0, NULL},
        {"1\n2\n3\n4\n", ":%j<CR>", "1 2 3 4\n", 0, NULL},
        {"1\n2\n3\n4\n", ":%d<CR>", "", 0, NULL},
        {"1\n2\n3\n4\n", ":%m0<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4\n", ":%><CR>", "\t1\n\t2\n\t3\n\t4\n", 10, NULL},
        {"1\n2\n3\n4\n", ":g/^$/d<CR>", "1\n2\n3\n4\n", 0, NULL},
        {"1\n2\n3\n4\n", ":v/[13]/d<CR>", "1\n3\n", 2, NULL},
        {"1\n2\n3\n4\n", ":g/./m0<CR>", "4\n3\n2\n1\n", 0, NULL},
        {"1\n2\n3\n4\n", ":g/./d<CR>", "", 0, NULL},
        {"1\n2\n3\n4\n", ":g/$/s/$/x/<CR>", "1x\n2x\n3x\n4x\n", 9, NULL},
        {"1\n2\n3\n4\n", ":g/4/j<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4\n", ":g/3/j<CR>", "1\n2\n3 4\n", 4, NULL},
        {"1\n2\n3\n4\n", ":g/\\n/s/\\n/,/<CR>", "1,2\n3,4\n", 4, NULL},
        {"1\n2\n3\n4\n", ":sort!<CR>", "4\n3\n2\n1\n", 0, NULL},
        {"b\n\na\n", ":sort<CR>", "\na\nb\n", 0, NULL},
        {"b\n\na\n", ":sort u<CR>", "\na\nb\n", 0, NULL},
        {"b\n\n\n", ":g/^$/d<CR>", "b\n", 0, NULL},
        {"b\n\n\n", ":%s/^$/x/<CR>", "b\nx\nx\n", 4, NULL},
        {"b\n\n\n", ":sort<CR>", "\n\nb\n", 0, NULL},
        {"\n", ":%s/^/x/<CR>", "x\n", 0, NULL},
        {"b\n", ":%j<CR>", "b\n", 0, NULL},
        {"b\n", ":%s/\\n//<CR>", "b\n", 0, NULL},
        {"1\n2\n3\n4\n5\n", ":g/\\n/s/\\n/,/<CR>", "1,2\n3,4\n5,\n", 8, NULL},
        {"1\n2\n3\n4\n", ":4s/\\n//<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4\n", ":4s/\\n/,/<CR>", "1\n2\n3\n4,\n", 6, NULL},
        {"1\n2\n3\n4\n", ":4j<CR>", "1\n2\n3\n4\n", 6, NULL},
        {"1\n2\n3\n4\n", ":3,4j<CR>", "1\n2\n3 4\n", 4, NULL},
        {"b\na\n", ":sort<CR>", "a\nb\n", 0, ""},
        // After a `y`, Escape leaves the cursor where the question was, on a letter.
        {"one a b\none b a\nb a one\n", ":%s/\\n\\+/\\r/gc<CR>y<Esc>",
            "one a b\none b a\nb a one\n", 14, ""},
        {"one a b\none b a\nb a one\n", ":%s/\\n\\+/\\r/gc<CR>ny<Esc>",
            "one a b\none b a\nb a one\n", 22, ""},
        {"1\n2\n3\n4\n", ":v/[13]/.d<CR>", "1\n3\n", 2, ""},
        {"b\n\n\n", ":g/^$/.d<CR>", "b\n", 0, ""},
        {"abc\ndef\n", "ll:2s/\\n//<CR>", "abc\ndef\n", 6, ""},
        {"b\na\n", ":%s/^/# /<CR>", "# b\n# a\n", 4, ""},
        {"a\nb\n", ":%s/\\n\\n\\+/\\r\\r/g<CR>", "a\nb\n", 0, "E486"},
        {"a\n\n\n\nb\n", ":%s/\\n\\n\\+/\\r\\r/g<CR>", "a\n\nb\n", 3, ""},
        {"a\n\nb\n", ":%s/\\n\\{2}/-/g<CR>", "a-b\n", 0, ""},
        {"a\n\n\n", ":%s/\\n\\+\\%$//<CR>", "a\n", 0, ""},
        {"a\nb\n", ":%s/b\\%$/x/<CR>", "a\nx\n", 2, ""},
        {"a\nb\n", ":%s/b\\_s*/x/<CR>", "a\nx\n", 2, ""},
        {"a\nb\n", ":g/\\n\\n/d<CR>", "a\nb\n", 0, "Pattern not found"},
        {"a \n\nb \n", ":%s/\\s\\+$//<CR>", "a\n\nb\n", 3, ""},
        {"1\n2\n", ":%s/\\n/,/c<CR>a", "1,2,\n", 0, NULL},
        {"1\n2\n", ":%s/\\n/,/c<CR>yy", "1,2,\n", 0, NULL},
        {"1\n2\n", ":%s/\\n/,/gc<CR>ny", "1\n2,\n", 2, NULL},
        {"1\n2\n", ":%s/2\\n/x/<CR>", "1\nx\n", 2, ""},
        {"1\n2\n", ":%s/2\\n/x/gc<CR>y", "1\nx\n", 2, NULL},
    };
    CHECK_ROWS(rows);
}

/// Who names the empty line, with `$` or its number, has it. The keys count it too.
static void the_empty_line_at_the_end_may_be_named(void) {
    static const commands_row rows[] = {
        {"b\na\n", ":1,$sort<CR>", "\na\nb", ANYWHERE, ""},
        {"b\na\n", ":3s/^/x/<CR>", "b\na\nx", ANYWHERE, ""},
        {"b\na\n", ":1,$normal Ax<CR>", "bx\nax\nx", ANYWHERE, ""},
        {"b\na\n", ":1,$s/\\n/,/<CR>", "b,a,,", ANYWHERE, ""},
        {"b\na\n", ":2,3j<CR>", "b\na", ANYWHERE, ""},
        {"b\na\n", "jJ", "b\na", ANYWHERE, ""},
        {"b\na\n", "j:normal J<CR>", "b\na", ANYWHERE, ""},
        {"b\na\n", "ggVG:sort<CR>", "\na\nb", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

/// One line is left, and it is not a text without lines.
static void an_empty_line_is_left_by_a_global(void) {
    static const commands_row rows[] = {
        {"\nx", ":g/x/d<CR>ddp", "\n", 1, ""},
        {"\nx", ":g/x/.d<CR>ddp", "\n", 1, ""},
        {"\nx\nx", ":g/x/d<CR>ddp", "\n", 1, ""},
        {"\n\nx", ":g/x/d<CR>ddp", "\n", 1, ""},
        {"\nx", ":v/^$/d<CR>ddp", "\n", 1, ""},
        {"x", ":g/x/d<CR>ddp", "\nx", 1, ""},
        {"x\nx", ":g/x/d<CR>ddp", "\nx", 1, ""},
        {"\n\n", ":g/^$/d<CR>ddp", "\n", 1, ""},
        {"\nx", ":2d<CR>ddp", "\n", 1, ""},
        {"\nx", ":%d<CR>ddp", "\n\nx", 1, ""},
        {"\nx", ":g/x/d<CR>yyp", "\n", 1, ""},
    };
    CHECK_ROWS(rows);
}

/// The right side is mapped too, unless it starts with all of the left one (#825).
static void a_mapping_calls_one_with_the_same_first_key(void) {
#define ROWS "a1 b1\na2 b2\na3 b3"
    static const commands_row rows[] = {
        {ROWS, ":let mapleader=\" \"|nmap <lt>leader>a <lt>leader>b|nnoremap <lt>leader>b dd<CR> a",
            "a2 b2\na3 b3", 0, ""},
        {ROWS, ":nmap ,a ,b|nnoremap ,b dd<CR>,a", "a2 b2\na3 b3", 0, ""},
        {ROWS, ":nmap ,a ,b|nmap ,b ,c|nnoremap ,c x<CR>,a", "1 b1\na2 b2\na3 b3", 0, ""},
        {ROWS, ":xmap ,a ,b|xnoremap ,b d<CR>V,a", "a2 b2\na3 b3", 0, ""},
        {ROWS, ":omap ia ib|onoremap ib w<CR>dia", "b1\na2 b2\na3 b3", 0, ""},
        {ROWS, ":imap ;a ;b|inoremap ;b Z<CR>i;a<Esc>", "Za1 b1\na2 b2\na3 b3", 0, ""},
        {ROWS, ":cmap ;a ;b|cnoremap ;b x<CR>:s/a/;a/<CR>", "x1 b1\na2 b2\na3 b3", 0, ""},
        {ROWS, ":nmap yy yjp|nmap y Y<CR>yy", "a1 b1\na2 b2\na1 b1\na3 b3", 12, ""},
        {ROWS, ":nmap ab aZ<lt>Esc>|nnoremap a x<CR>ab", "1 b1\na2 b2\na3 b3", 0, ""},
        // These start with all of it, and one is not mapped at all.
        {ROWS, ":nmap dd ddx<CR>dd", "2 b2\na3 b3", 0, ""},
        {ROWS, ":nmap j jx<CR>j", "a1 b1\n2 b2\na3 b3", 6, ""},
        {ROWS, ":nmap jj jjx|nmap j x<CR>jj", "a1 b1\n b2\na3 b3", 6, ""},
        {ROWS, ":nnoremap ,a ,b|nnoremap ,b dd<CR>,a", ROWS, 0, NULL},
    };
#undef ROWS
    CHECK_ROWS(rows);
}

/// CTRL-A in an empty line does nothing, and what comes after it goes on. In one that has letters
/// and no number it fails, and that ends a macro (#826).
static void an_empty_line_has_no_number_to_miss(void) {
#define COLUMN "5\n6\n\n7\n8"
    static const commands_row rows[] = {{COLUMN, "qa<C-a>jq9@a", "6\n7\n\n8\n9", ANYWHERE, NULL},
        {COLUMN, "qa<C-x>jq9@a", "4\n5\n\n6\n7", ANYWHERE, NULL},
        {COLUMN, "qa5<C-a>jq9@a", "10\n11\n\n12\n13", ANYWHERE, NULL},
        {"5\n6\nx\n7\n8", "qa<C-a>jq9@a", "6\n7\nx\n7\n8", 4, NULL},
        {"5\n6\n \n7\n8", "qa<C-a>jq9@a", "6\n7\n \n7\n8", 4, NULL},
        {COLUMN, ":nnoremap Q <lt>C-a>iX<lt>Esc><CR>jjQ", "5\n6\nX\n7\n8", 4, ""},
        {"", ":nnoremap Q <lt>C-x>iX<lt>Esc><CR>Q", "X", 0, ""},
        {COLUMN, ":%normal <C-v><C-a>A;<CR>", "6;\n7;\n;\n8;\n9;", ANYWHERE, NULL},
        {"5\n\nx\n7", ":%normal <C-v><C-a>A;<CR>", "6;\n;\nx\n8;", ANYWHERE, NULL},
        // It is what `.` does again.
        {"55 b\n\n7 c", "xj<C-a>j.", "5 b\n\n8 c", 5, NULL},
        {"55 b\n\n7 c", "xj<C-x>gg3.", "2 b\n\n7 c", 0, NULL}};
#undef COLUMN
    CHECK_ROWS(rows);
}

/// And one with a backslash or a CTRL-V before is of the mapping.
static void a_bar_ends_a_mapping(void) {
    static const commands_row rows[] = {
        {"a b a", ":nmap Q ix<lt>Esc>|nmap W iy<lt>Esc><CR>QW", "yxa b a", 0, ""},
        {"a b a", ":nmap Q :s/a/b/\\|d<lt>CR><CR>Q", "", 0, ""},
        {"a b a", ":nnoremap Q :s/a/b/\\|s/b/c/<lt>CR><CR>Q", "c b a", 0, ""},
        {"a b a", ":nmap Q :s/a/b/<lt>Bar>s/b/c/<lt>CR><CR>Q", "c b a", 0, ""},
        {"a b a", ":imap Q x|imap W y<CR>iQW<Esc>", "xya b a", 1, ""},
        {"a b a", ":inoremap Q x\\|y<CR>iQ<Esc>", "x|ya b a", 2, ""},
        {"a b a", ":map Q x|map W x<CR>QW", "b a", 0, ""},
        {"a b a", ":nmap Q x\\\\|nmap W x<CR>QW", " b a", 1, ""},
        {"a b a", ":onoremap Q w|omap W w<CR>dQdW", "a", 0, ""},
        {"a b a", ":cnoremap Q x|cmap W y<CR>:s/a/QW/<CR>", "xy b a", 0, ""},
        {"a b a", ":vmap Q d|xmap W d<CR>vQvW", "b a", 0, ""},
        {"a b a", ":nmap \\| x<CR>|", " b a", 0, ""},
        {"a b a", ":nmap <lt>Bar> x<CR>|", " b a", 0, ""},
        {"a b a", ":imap Q a<C-v>|b<CR>iQ<Esc>", "aa b a", 0, ""},
        {"a b a", ":imap Q <lt>C-v>|imap W y<CR>iW<Esc>", "ya b a", 0, ""},
        {"a b a", ":imap Q a<C-v><C-v>|b<CR>iQ<Esc>", "a|ba b a", 2, ""},
        {"a b a", ":nmap <C-v><C-v>| x<CR>|", " b a", 0, ""},
        {"a b a", ":nmap <lt>C-v> x|nmap W x<CR>W", " b a", 0, ""},
    };
    CHECK_ROWS(rows);
}

static void a_bar_ends_every_mapping_command(void) {
    static const char *const names[] = {"map", "nmap", "vmap", "xmap", "omap", "imap", "cmap",
        "noremap", "nnoremap", "vnoremap", "xnoremap", "onoremap", "inoremap", "cnoremap"};
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        const char *name = names[index];
        char keys[128];
        vim_world world;
        vim_world_open(&world, vim_piece("a b"), 0, (vim_world_size){0});
        (void)snprintf(
            keys, sizeof(keys), ":%s Q one|%s W two\\|three<CR>:%s<CR>", name, name, name);
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        const blk_vim_state state = vim_world_state(&world);
        char said[256];
        (void)snprintf(said, sizeof(said), "%.*s", (int)state.message.text_bytes,
            (const char *)state.message.text);
        const char *first = strstr(said, "one\n");
        const char *second = strstr(said, "two|three");
        TEST_CHECK(first != NULL && second != NULL && second > first);
        vim_world_close(&world);
    }
}

/// Where a match starts and ends is said by the alternative that it took.
static void each_alternative_has_its_own_cut(void) {
    static const commands_row rows[] = {
        {"ab cd", ":%s/a\\zsb\\|c\\zsd/<&>/g<CR>", "a<b> c<d>", 0, ""},
        {"ab cd", ":%s/a\\zeb\\|c\\zed/<&>/g<CR>", "<a>b <c>d", 0, ""},
        {"ab cd", ":%s/a\\zsb\\|cd/<&>/g<CR>", "a<b> <cd>", 0, ""},
        {"ab cd", ":%s/ab\\|c\\zsd/<&>/g<CR>", "<ab> c<d>", 0, ""},
        {"ab cd", ":%s/\\(a\\zsb\\|c\\zsd\\)/<&\\1>/g<CR>", "a<bab> c<dcd>", 0, ""},
        {"ab cd", ":%s/a\\zs\\zsb/<&>/g<CR>", "a<b> cd", 0, ""},
        {"abab", ":%s/a\\zsb\\(a\\zsb\\)\\=/<&>/g<CR>", "aba<b>", 0, ""},
        {"aab", ":%s/\\(a\\zs\\)*b/<&>/g<CR>", "aa<b>", 0, ""},
        {"ab cd ef", ":%s/a\\zsb\\|c\\zsd\\|e\\zsf/<&>/g<CR>", "a<b> c<d> e<f>", 0, ""},
        {"ab cd ef", ":%s/a\\zeb\\|c\\zed\\|\\zee\\zef/<&>/g<CR>", "<a>b <c>d <e>f", 0, ""},
        {"ab cd ef", ":%s/a\\zsb\\ze \\|c\\zsd\\ze /<&>/g<CR>", "a<b> c<d> ef", 0, ""},
        {"abc", ":%s/a\\zsb\\zsc/<&>/<CR>", "ab<c>", 0, ""},
        {"abc", ":%s/a\\zeb\\zec/<&>/<CR>", "<ab>c", 0, ""},
        {"abc", ":%s/\\zsa\\|b\\zs/<&>/g<CR>", "<a>b<>c", 0, ""},
        {"ab cd", "/a\\zsb\\|c\\zsd<CR>rZnrY", "aZ cY", 4, ""},
        {"ab cd", ":s/a\\zsb\\|c\\zsd//g<CR>", "a c", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// The one before may end in a cut, and then the next one starts right there.
static void a_match_after_a_cut_is_seen(void) {
    static const commands_row rows[] = {
        {"a,,,b,c", ":s/,\\zs/ /g<CR>", "a, , , b, c", 0, "4 substitutions on 1 line"},
        {"a,,,b,c", ":s/,\\zs//gn<CR>", "a,,,b,c", 0, "4 matches on 1 line"},
        {"a,,,b,c", ":%s/,\\zs/ /gc<CR>yyyy", "a, , , b, c", ANYWHERE, NULL},
        {"a,,,b,c", ":%s/,\\zs/ /gc<CR>nyny", "a,, ,b, c", ANYWHERE, NULL},
        {"a,,,b,c", ":%s/,\\zs/ /gc<CR>a", "a, , , b, c", 0, NULL},
        {"1234", ":s/\\d\\zs/ /g<CR>", "1 2 3 4 ", 0, ""},
        {"aab", ":s/a\\zs/-/g<CR>", "a-a-b", 0, ""},
        {"xaab\nyaa", ":g/a/s/a\\zs/-/g<CR>", "xa-a-b\nya-a-", 7, ""},
        {"abab", ":s/\\(a\\|b\\)\\zs/-/g<CR>", "a-b-a-b-", 0, ""},
        {"a,,\n,b", ":%s/,\\zs\\|b/-/g<CR>", "a,-,-\n,--", 6, ""},
        {"aab\naa", ":%s/a\\zs\\n\\=/-/g<CR>", "a-a-b\na-a-", 6, ""},
        {"aaa", ":s/a\\zs/-/<CR>", "a-aa", 0, ""},
        // One that is empty in all of it is not found again in its place.
        {"aabb", ":s/x*/-/g<CR>", "-a-a-b-b", 0, "4 substitutions on 1 line"},
        {"aabb", ":s/a*/-/g<CR>", "-b-b", 0, ""},
        {"aabaa", ":s/a*\\zs/-/g<CR>", "aa-baa-", 0, ""},
        {"aXbXX", ":s/X*\\zs/-/g<CR>", "-aX-bXX-", 0, ""},
        {"aab", ":s/\\zea/-/g<CR>", "-a-ab", 0, ""},
        {"aabb\n\nab", ":%s/x*/-/g<CR>", "-a-a-b-b\n-\n-a-b", 11, ""},
    };
    CHECK_ROWS(rows);
}

/// For 'smartcase', also if it has an end of line in it.
/// A backslash in `[]` is a letter if what follows it is not a digit of its base.
static void a_class_with_a_backslash_and_no_number(void) {
    static const commands_row rows[] = {
        {"\\ d o a 8", ":s/[\\da]/_/g<CR>", "_ _ o _ 8", 0, ""},
        {"\\ d o a 8 9", ":s/[\\o8]/_/g<CR>", "_ d _ a _ 9", 0, ""},
        {"\\ d o a 8 9", ":s/[\\o9]/_/g<CR>", "_ d _ a 8 _", 0, ""},
        {"\\ d x g 1", ":s/[\\xg]/_/g<CR>", "_ d _ _ 1", 0, ""},
        {"\\ d a 1 b c", ":s/[\\da-c]/_/g<CR>", "_ _ _ 1 _ _", 0, ""},
        {"\\ d a 1 2", ":s/[\\d97]/_/g<CR>", "\\ d _ 1 2", 0, ""},
        {"\\ o 1 8", ":s/[\\o18]/_/g<CR>", "\\ o 1 _", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// Vim takes the quotes the second time, but only after a letter of one byte.
static void quotes_again_after_a_letter_of_two_bytes(void) {
    static const commands_row rows[] = {
        {"\"ab\" \"bn\" c", "lvi\"oi\"i\"d", "\" \"bn\" c", 1, ""},
        {"\"\u00E9a\" \"bn\" c", "lvi\"oi\"i\"d", "\" \"bn\" c", 1, ""},
        {"\"a\u00E9\" \"bn\" c", "lvi\"oi\"i\"d", "\"\" \"bn\" c", 1, ""},
        {"\"a\u00E9\" \"bn\" c", "lvi\"i\"d", "\"\" \"bn\" c", 1, ""},
    };
    CHECK_ROWS(rows);
}

static void a_cut_that_is_only_looked_at_cuts_nothing(void) {
    static const commands_row rows[] = {
        {"ab", ":%s/\\(\\zsa\\ze\\)\\@<=b//gn<CR>", "ab", ANYWHERE, "1 match on 1 line"},
        {"ab", ":%s/\\(\\zsa\\ze\\)\\@<=b/X/g<CR>", "aX", 0, ""},
        {"ab", ":%s/\\(\\zs\\zea\\)\\@<=b/X/g<CR>", "aX", 0, ""},
        {"ab ab", ":%s/\\(\\zsa\\ze\\)\\@<=b/X/gc<CR>yy", "aX aX", ANYWHERE, NULL},
        {"a\nc\n", ":2s/\\(\\zsa\\n\\)\\@<=c/X/<CR>", "a\nX\n", 2, ""},
        {"b\nd\na\nc\n", ":2,4sort r /\\(\\zsa\\n\\)\\@<=c/<CR>", "b\nd\na\nc\n", ANYWHERE, ""},
        {"a\nc\n", ":sort r /\\(\\zsa\\n\\)\\@<=c/<CR>", "a\nc\n", ANYWHERE, ""},
        {"abc", ":%s/a\\(\\zsb\\)\\@=b/X/<CR>", "Xc", 0, ""},
        {"abcd", ":%s/a\\(bc\\ze\\)\\@=b/X/<CR>", "Xcd", 0, ""},
        {"abc", ":%s/a\\(\\(\\zsb\\)c\\)\\@=b/X/<CR>", "Xc", 0, ""},
        {"abab", ":%s/a\\(x\\ze\\)\\@!b/X/g<CR>", "XX", 0, ""},
        {"cb", ":%s/\\(a\\zs\\)\\@<!b/X/<CR>", "cX", 0, ""},
        {"abc", ":%s/\\(a\\zsb\\)\\&ab/X/<CR>", "Xc", 0, ""},
        {"abc", ":%s/ab\\ze\\&abc/X/<CR>", "X", 0, ""},
        {"abc", ":%s/\\(ab\\zec\\)\\&a\\zsb/X/<CR>", "aXc", 0, ""},
        // The ones that are outside do cut.
        {"abc", ":%s/a\\zsb\\(\\zec\\)\\@=/X/<CR>", "aXc", 0, ""},
        {"abc", ":%s/\\(\\zea\\)\\@<=b\\zsc/X/<CR>", "abX", 0, ""},
        {"abc", ":%s/\\(\\zsa\\)\\@=ab\\zec/X/<CR>", "Xc", 0, ""},
        // Vim takes the `b` here, but only if nothing comes after: docs/DIVERGENCES.md.
        {"abc", ":%s/a\\(b\\ze\\)\\@=/X/<CR>", "Xbc", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// Each edit is between the lines that a `:g` still goes to.
static void a_global_goes_with_edits_among_its_lines(void) {
    static const commands_row rows[] = {
        {"xa\nxa\nxa\nxa", ":g/x/.,+1s/a/b\\rb/<CR>", "xb\nb\nxb\nb\nxb\nb\nxb\nb", ANYWHERE,
            "E16"},
        {"xa\na\nxa\na\nxa", ":g/x/.,$s/a/aa/<CR>", "xaa\naa\nxaaa\naaa\nxaaaa", ANYWHERE, ""},
        {"xaaa\nxaaa\nxaaa", ":g/x/.,$s/a//<CR>", "xaa\nxa\nx", ANYWHERE, ""},
        {"x1\nx2\nx3\nx4", ":g/x/.,$s/$/!/<CR>", "x1!\nx2!!\nx3!!!\nx4!!!!", ANYWHERE, ""},
        {"x1\nx2\nx3", ":g/x/.,$s/^/-/<CR>", "-x1\n--x2\n---x3", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

static void a_class_is_not_a_capital(void) {
    static const commands_row rows[] = {
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\_Sar/X/g<CR>", "X X", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\Sar/X/g<CR>", "X X", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\_[B]ar/X/g<CR>", "foobar FOObar", 0, "E486"},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\_[^A]ar/X/g<CR>", "X FOObar", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\%x62ar/X/g<CR>", "X X", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo[[:alpha:]]ar/X/g<CR>", "X X", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\_Lar/X/g<CR>", "foobar FOObar", 0, "E486"},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\Lar/X/g<CR>", "foobar FOObar", 0, "E486"},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\_.ar/X/g<CR>", "X X", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/\\V\\foobar/X/g<CR>", "X X", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/\\_Uoobar/X/g<CR>", "X FOObar", 0, ""},
        {"foobar FOObar", ":set ic scs<CR>:%s/foo\\zsBar/X/g<CR>", "foobar FOObar", 0, "E486"},
    };
    CHECK_ROWS(rows);
}

/// Of every kind, and `f` reads from the start of the line.
static void sort_sees_the_sign_of_a_number(void) {
    static const commands_row rows[] = {
        {"0xa\n0x1\n-0x5\n3", ":sort x<CR>", "-0x5\n0x1\n3\n0xa", 0, ""},
        {"7\n-5\n-7\n3", ":sort o<CR>", "-7\n-5\n3\n7", 0, ""},
        {"1\n-1\n0\n-10", ":sort b<CR>", "-10\n-1\n0\n1", 0, ""},
        {"0b1\n-0b1\n0b0\n-0b10", ":sort b<CR>", "-0b10\n-0b1\n0b0\n0b1", 0, ""},
        {"b 2\na 1\nc", ":sort f<CR>", "b 2\na 1\nc", 0, ""},
        {"3.5\n-2e3\n\n1.2\nx", ":sort f<CR>", "\n-2e3\nx\n1.2\n3.5", 0, ""},
        {" 3.5\n +2\n+-1\n-+1\n- 4\n++1\n1", ":sort f<CR>", "+-1\n-+1\n- 4\n++1\n1\n +2\n 3.5", 0,
            ""},
        {"inf\n1\n-inf\nnan\nINF\n2e400\ninfinity", ":sort f<CR>",
            "-inf\n1\ninf\nnan\nINF\n2e400\ninfinity", 0, ""},
        {"0x10\n5\n1e1\n1e\n1e+\n.5\n5.\n.", ":sort f<CR>", ".\n.5\n1e\n1e+\n5\n5.\n1e1\n0x10", 0,
            ""},
        {"x1\n3\nx2\n-1", ":sort f<CR>", "-1\nx1\nx2\n3", 0, ""},
        {"x1\n3\nx2\n-1", ":sort f /x/<CR>", "3\n-1\nx1\nx2", 0, ""},
        {"x1\n3\nx2\n-1", ":sort f /x/ r<CR>", "3\n-1\nx1\nx2", 0, ""},
        {"x1.5\nx0.5\ny", ":sort f /\\d.*/ r<CR>", "y\nx0.5\nx1.5", 0, ""},
        {"a-1\na-3\na2", ":sort n<CR>", "a-3\na-1\na2", 0, ""},
        {"a-1\na-3\na2", ":sort x<CR>", "a-1\na-3\na2", 0, ""},
        {"--5\n-6\n5", ":sort n<CR>", "-6\n--5\n5", 0, ""},
        {"x\n-1\n\n5\n0", ":sort n<CR>", "x\n\n-1\n0\n5", 0, ""},
        {"x\n-1\n\n5\n0", ":sort x<CR>", "x\n\n-1\n0\n5", 0, ""},
        {"x\n-1\n\n5\n0", ":sort f<CR>", "\n-1\nx\n0\n5", 0, ""},
        {"x\n-1\n\n5\n0", ":sort! f<CR>", "5\n0\nx\n-1\n", 0, ""},
        {"1.5\n1.50\n2", ":sort fu<CR>", "1.5\n1.50\n2", 0, ""},
        {"-0\n0\n-1", ":sort f<CR>", "-1\n-0\n0", 0, ""},
        {"100000000000000000000\n2\n-100000000000000000000", ":sort f<CR>",
            "-100000000000000000000\n2\n100000000000000000000", 0, ""},
        {"\t3\n  2\n1", ":sort f<CR>", "1\n  2\n\t3", 0, ""},
        {"0x1f\n0X0a\n-0X2", ":sort x<CR>", "-0X2\n0X0a\n0x1f", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// It does not do its work as if nothing was written.
static void a_command_says_what_it_does_not_take(void) {
    static const commands_row rows[] = {
        {"1\n2\n3", "xjxjx:undo 3<CR>", "\n\n", 2, "E488"},
        {"1\n2\n3", "xjxjx:undo 9<CR>", "\n\n", 2, "E488"},
        {"1\n2\n3", "xjxjx:undo x<CR>", "\n\n", 2, "E488"},
        {"1\n2\n3", "xjxjx:undo 2x<CR>", "\n\n", 2, "E488"},
        {"1\n2\n3", "xjxjx:undo<CR>", "\n\n3", 2, ""},
        {"1\n2\n3", "xjxjxuu:redo 5<CR>", "\n2\n3", 1, "E488"},
        {"1\n2\n3", "xjxjxuu:redo<CR>", "\n\n3", 1, ""},
        {"1\n2\n3", ":noh foo<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":noh<CR>", "1\n2\n3", 0, ""},
        {"1\n2\n3", ":noh 3<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":reg a b<CR>", "1\n2\n3", 0, ""},
        {"1\n2\n3", ":= x<CR>", "1\n2\n3", 0, ""},
        {"1\n2\n3", ":p x<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":nu x<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":&& 2 x<CR>", "1\n2\n3", 0, "E35"},
        {"1\n2\n3", ":marks a<CR>", "1\n2\n3", 0, ""},
        {"1\n2\n3", ":y a b<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":j x<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":m 2 x<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":t 2 x<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":> x<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":> 2 x<CR>", "1\n2\n3", 0, "E488"},
        {"1\n2\n3", ":k ab<CR>", "1\n2\n3", 0, "E471"},
        {"1\n2\n3", ":mapclear x<CR>", "1\n2\n3", 0, "E474"},
        {"1\n2\n3", ":nmapclear x<CR>", "1\n2\n3", 0, "E474"},
        {"1\n2\n3", ":p 2<CR>", "1\n2\n3", 2, ""},
    };
    CHECK_ROWS(rows);
}

/// Vim does it. Here it is said that it is not there.
static void nobody_goes_to_the_number_of_a_change(void) {
    static const commands_row rows[] = {
        {"1\n2\n3", "xjxjx:undo 1<CR>", "\n\n", 2, "E488"},
        {"1\n2\n3", "xjxjx:undo 0<CR>", "\n\n", 2, "E488"},
        {"1\n2\n3", "xjxjxuuu:undo 2<CR>", "1\n2\n3", 0, "E488"},
    };
    CHECK_ROWS(rows);
}

/// What somebody notices of an option.
typedef enum option_shows {
    OPTION_DOES,  // The keys do something else.
    OPTION_TELLS, // The app has an event, and does it.
    OPTION_DOES_BOTH,
    OPTION_SAYS_NOTHING, // It is said that it does nothing.
} option_shows;

typedef struct option_row {
    const char *name;
    const char *set;
    const char *text;
    const char *keys;
    const char *before; // A line for both, or NULL.
    option_shows shows;
} option_row;

static const option_row option_rows[] = {
    {"ignorecase", "ic", "x a A", "/A<CR>x", NULL, OPTION_DOES},
    {"smartcase", "scs", "x a A", "/A<CR>x", "set ic", OPTION_DOES},
    {"hlsearch", "hls", "", "", NULL, OPTION_TELLS},
    {"incsearch", "is", "a b", "/b", NULL, OPTION_DOES},
    {"wrapscan", "nows", "a b", "$/a<CR>", NULL, OPTION_DOES},
    {"pcre", "pcre", "x aa a+", "/a+<CR>", NULL, OPTION_DOES},
    {"magic", "nomagic", "x aa a.", "/a.<CR>", NULL, OPTION_DOES},
    {"timeout", "noto", "a", "a", "nmap ab x", OPTION_DOES},
    {"timeoutlen", "tm=50", "a", "a", "nmap ab x", OPTION_DOES},
    {"insertModeEscKeysTimeout", "insertModeEscKeysTimeout=50", "a", "ij", "imap jk <Esc>",
        OPTION_DOES},
    {"joinspaces", "js", "a.\nb", "J", NULL, OPTION_DOES},
    {"startofline", "sol", "  ab\n  cd", "$G", NULL, OPTION_DOES},
    {"nrformats", "nf=alpha", "a", "<C-a>", NULL, OPTION_DOES},
    {"nrformats", "nf=unsigned", "", "", NULL, OPTION_SAYS_NOTHING},
    {"nrformats", "nf+=blank", "", "", NULL, OPTION_SAYS_NOTHING},
    {"whichwrap", "ww=h", "ab\ncd", "jh", NULL, OPTION_DOES},
    {"whichwrap", "ww=l", "ab\ncd", "$l", NULL, OPTION_DOES},
    {"whichwrap", "ww=<", "ab\ncd", "j<Left>", NULL, OPTION_DOES},
    {"whichwrap", "ww=>", "ab\ncd", "$<Right>", NULL, OPTION_DOES},
    {"whichwrap", "ww=~", "ab\ncd", "$~", NULL, OPTION_DOES},
    {"whichwrap", "ww=[", "ab\ncd", "ji<Left>", NULL, OPTION_DOES},
    {"whichwrap", "ww=]", "ab\ncd", "A<Right>", NULL, OPTION_DOES},
    {"whichwrap", "ww=s", "ab\ncd", "j<BS>", NULL, OPTION_DOES},
    {"whichwrap", "ww=b", "ab\ncd", "$ ", NULL, OPTION_DOES},
    {"clipboard", "cb=unnamed", "ab", "yl", NULL, OPTION_DOES},
    {"maxmapdepth", "mmd=1", "ab", "a", "nmap a b|nmap b x", OPTION_DOES},
    {"report", "report=0", "a\nb", "yy", NULL, OPTION_DOES},
    {"showcmd", "nosc", "", "", NULL, OPTION_TELLS},
    {"shiftround", "sr", " a", ">>", NULL, OPTION_DOES},
    {"undolevels", "ul=1", "", "", NULL, OPTION_SAYS_NOTHING},
    {"surroundstyle", "surroundstyle=vim", "a ", "yss)", "nmap yss <Plug>(surround-line)",
        OPTION_DOES},
    {"tildeop", "top", "ab cd", "~w", NULL, OPTION_DOES},
    {"gdefault", "gd", "aa", ":s/a/b/<CR>", NULL, OPTION_DOES},
    {"selection", "sel=exclusive", "", "", NULL, OPTION_SAYS_NOTHING},
    {"mapleader", "mapleader=,", "ab", ":nmap <lt>leader>a x<CR>,a", NULL, OPTION_DOES},
    {"history", "hi=1", "a", ":s/a/b/e<CR>:s/c/d/e<CR>:<Up><Up>", NULL, OPTION_DOES},
    {"scrolloff", "so=2", "1\n2\n3\n4\n5\n6\n7\n8\n9", "L", NULL, OPTION_DOES},
    {"number", "nu", "", "", NULL, OPTION_TELLS},
    {"relativenumber", "rnu", "", "", NULL, OPTION_TELLS},
    {"wrap", "nowrap", "", "", NULL, OPTION_TELLS},
    {"list", "list", "", "", NULL, OPTION_TELLS},
    {"cursorline", "cul", "", "", NULL, OPTION_TELLS},
    {"colorcolumn", "cc=80", "", "", NULL, OPTION_TELLS},
    {"signcolumn", "scl=yes", "", "", NULL, OPTION_TELLS},
    {"scroll", "scr=1", "1\n2\n3\n4\n5\n6\n7\n8\n9", "<C-d>", NULL, OPTION_DOES},
    {"tabstop", "ts=2", "a", ">>", NULL, OPTION_DOES_BOTH},
    {"shiftwidth", "sw=2", "a", ">>", NULL, OPTION_DOES},
    {"smarttab", "sta", "a", "i<Tab>", "set sw=2", OPTION_DOES},
    {"softtabstop", "sts=2", "a", "i<Tab>", NULL, OPTION_DOES},
    {"expandtab", "et", "a", ">>", NULL, OPTION_DOES},
    {"autoindent", "noai", "  a", "ob", NULL, OPTION_DOES},
    {"smartindent", "nosi", "{", "oa", NULL, OPTION_DOES},
    {"iskeyword", "isk=a-z", "a_b", "dw", NULL, OPTION_DOES},
    {"filetype", "ft=c", "", "", NULL, OPTION_TELLS},
    {"commentstring", "cms=#%s", "a", "gcc", "nmap gcc <Plug>(comment-line)", OPTION_DOES},
    {"textwidth", "tw=3", "ab", "A cd", NULL, OPTION_DOES},
    {"formatoptions", "fo-=t", "ab", "A cd", "set tw=3", OPTION_DOES},
    {"formatoptions", "fo+=a", "", "", NULL, OPTION_SAYS_NOTHING},
};

/// Everything that is seen after the keys goes in `seen`. True if the line of `:set` told the app.
static bool option_look(const option_row *row, bool is_set, char *seen, size_t seen_max) {
    vim_world world;
    char line[64];
    char text[256];
    blk_vim_event event = {.size = sizeof(event)};
    vim_world_open(&world, vim_piece(row->text), 0,
        (vim_world_size){.columns = 40, .rows = 6, .grammar = blk_grammar_cpp()});
    if (row->before != NULL) TEST_CHECK(vim_world_command(&world, row->before) == BLK_OK);
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) continue;
    (void)snprintf(line, sizeof(line), "set %s", row->set);
    if (is_set) {
        TEST_CHECK(blk_vim_command(world.vim, world.window, vim_piece(line), world.time) == BLK_OK);
    }
    bool has_told = false;
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
        has_told = has_told || event.kind == BLK_VIM_EVENT_OPTION ||
                   event.kind == BLK_VIM_EVENT_SEARCH;
    }
    const blk_result typed = blk_vim_keys(
        world.vim, world.window, vim_piece(row->keys), BLK_VIM_KEYS_MAP, world.time);
    // Only if it waits, for it reads the events that are looked at below.
    if (vim_world_state(&world).missing_bytes > 0) (void)vim_world_give_room(&world, typed);
    const blk_vim_state state = vim_world_state(&world);
    (void)vim_world_text(&world, text, sizeof(text));
    int size = snprintf(seen, seen_max, "[%s] %u %u [%.*s] [%.*s] %u", text, (uint32_t)state.cursor,
        state.mode, (int)state.message.text_bytes, (const char *)state.message.text,
        (int)state.line.text_bytes, (const char *)state.line.text,
        (uint32_t)(blk_vim_wait_until(world.vim) - world.time));
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
        TEST_CHECK(size > 0 && (size_t)size < seen_max);
        size += snprintf(seen + size, seen_max - (size_t)size, " %u/%u", event.kind, event.request);
    }
    vim_world_close(&world);
    return has_told;
}

/// What is added to an address that is a pattern stops at the ends of the text. As Neovim 0.13 and
/// Vim 9.
static void what_is_added_to_a_pattern_stays_in_the_text(void) {
    static const commands_row rows[] = {
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/+9d<CR>", "a1\nb2\nc3\nb4\ne5", 12, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":?a?-2,2d<CR>", "c3\nb4\ne5\nf6", 0, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":$+3d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 0, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":1-3d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 0, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/-9d<CR>", "b2\nc3\nb4\ne5\nf6", 0, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/;+9d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 3, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/;/c/+9d<CR>", "a1", 0, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/+9-2d<CR>", "a1\nb2\nc3\ne5\nf6", 9, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/-9+2d<CR>", "a1\nb2\nb4\ne5\nf6", 6, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":.+9d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 0, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/+1;+9d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 6, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/,$+1d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 0, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b//b/+9d<CR>", "a1\nb2\nc3\nb4\ne5", 12, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/+9t0<CR>", "f6\na1\nb2\nc3\nb4\ne5\nf6", 0, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":1t/b/+9<CR>", "a1\nb2\nc3\nb4\ne5\nf6\na1", 18, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":1m/b/+99<CR>", "b2\nc3\nb4\ne5\nf6\na1", 15, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/+99<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 15, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/zz/+9d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 0, "E486"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":3/b/+9d<CR>", "a1\nb2\nc3\nb4\ne5", 12, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":3/b/9d<CR>", "a1\nb2\nc3\nb4\ne5", 12, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":1;/b/+9;+1d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 15, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/+9,/b/+8d<CR>", "a1\nb2\nc3\nb4\ne5", 12, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":/b/-9,/b/d<CR>", "c3\nb4\ne5\nf6", 0, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":1,/b/+99999999999d<CR>", "", 0, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":$/a/-1d<CR>", "b2\nc3\nb4\ne5\nf6", 0, ""},
        {"a1\nb2\nc3\nb4\ne5\nf6", "/b<CR>gg:\\/+9d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 0, "E16"},
        {"a1\nb2\nc3\nb4\ne5\nf6", ":s/b/b/e<CR>gg:\\&+9d<CR>", "a1\nb2\nc3\nb4\ne5\nf6", 0, "E16"},
    };
    CHECK_ROWS(rows);
}

/// `[:lower:]` and `[:upper:]` are of all the letters, and the others are of ASCII.
static void the_letters_of_one_case_are_not_only_of_ascii(void) {
    static const commands_row rows[] = {
        {"aé Éb", ":s/[[:upper:]]/X/g<CR>", "aé Xb", 0, ""},
        {"aé Éb", ":s/[[:lower:]]/X/g<CR>", "XX ÉX", 0, ""},
        {"aé Éb", ":s/[[:alpha:]]/X/g<CR>", "Xé ÉX", 0, ""},
        {"aé Éb", ":s/[[:alnum:]]/X/g<CR>", "Xé ÉX", 0, ""},
        {"ß ǅ Σσς Жж ª", ":s/[[:upper:]]/X/g<CR>", "ß X Xσς Xж ª", 0, ""},
        {"ß ǅ Σσς Жж ª", ":s/[[:lower:]]/X/g<CR>", "X X ΣXX ЖX ª", 0, ""},
        {"ẞ ℵ ℂ Ⓐⓐ Ⅷⅷ", ":s/[[:upper:]]/X/g<CR>", "X ℵ ℂ Xⓐ Xⅷ", 0, ""},
        {"ẞ ℵ ℂ Ⓐⓐ Ⅷⅷ", ":s/[[:lower:]]/X/g<CR>", "ẞ ℵ ℂ ⒶX ⅧX", 0, ""},
        {"aB éÉ", ":s/\\l/X/g<CR>", "XB éÉ", 0, ""},
        {"aB éÉ", ":s/\\u/X/g<CR>", "aX éÉ", 0, ""},
        {"aB éÉ", ":s/[^[:upper:]]/X/g<CR>", "XBXXÉ", 0, ""},
        {"aB éÉ", ":s/[^[:lower:]]/X/g<CR>", "aXXéX", 0, ""},
        {"aB éÉ", ":s/[[:upper:]é]/X/g<CR>", "aX XX", 0, ""},
        {"aB éÉ", ":s/[[:upper:][:lower:]]/X/g<CR>", "XX XX", 0, ""},
        {"aB éÉ", ":s/[[:graph:]]/X/g<CR>", "XX éÉ", 0, ""},
        {"aB éÉ", ":s/[[:print:]]/X/g<CR>", "XXXXX", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// Without `'wrapscan'`, the message says which end of the text it was.
static void a_search_says_which_end_it_hit(void) {
    static const commands_row rows[] = {
        {"a1\nb2\nc3", ":set nows<CR>j?zz<CR>", "a1\nb2\nc3", 3, "E384"},
        {"a1\nb2\nc3", ":set nows<CR>j/zz<CR>", "a1\nb2\nc3", 3, "E385"},
        {"a1\nb2\nc3", ":set nows<CR>j#", "a1\nb2\nc3", 3, "E384"},
        {"a1\nb2\nc3", ":set nows<CR>j*", "a1\nb2\nc3", 3, "E385"},
        {"a1\nb2\nc3", ":set nows<CR>:?zz?d<CR>", "a1\nb2\nc3", 0, "E384"},
        {"a1\nb2\nc3", ":set nows<CR>:/zz/d<CR>", "a1\nb2\nc3", 0, "E385"},
        {"a1\nb2\nc3", ":set nows<CR>j?c<CR>", "a1\nb2\nc3", 3, "E384"},
        {"a1\nb2\nc3", ":set nows<CR>j?a<CR>jn", "a1\nb2\nc3", 0, ""},
        {"a1\nb2\nc3", ":set nows<CR>j?a<CR>n", "a1\nb2\nc3", 0, "E384"},
        {"a1\nb2\nc3", ":set nows<CR>d?zz<CR>", "a1\nb2\nc3", 0, "E384"},
        {"a1\nb2\nc3", ":set nows<CR>:/a/d<CR>", "a1\nb2\nc3", 0, "E385"},
        {"a1\nb2\nc3", ":set nows<CR>jgN", "a1\nb2\nc3", 3, "E35"},
        {"a1\nb2\nc3", ":set nows<CR>:3;?zz?d<CR>", "a1\nb2\nc3", 6, "E384"},
    };
    CHECK_ROWS(rows);
}

/// Any two of the ways to read a number are one too many, also twice the same.
static void a_sort_reads_only_one_number(void) {
    static const char formats[] = "nfxob";
    static const char text[] = "b3\na1\nc2\nb3";
    for (uint32_t index = 0; index < 25U; index += 1) {
        for (uint32_t between = 0; between < 3U; between += 1) {
            static const char *const others[] = {"", " /./ ", "u r"};
            char keys[32];
            (void)snprintf(keys, sizeof(keys), ":sort %c%s%c<CR>", formats[index / 5U],
                others[between], formats[index % 5U]);
            const commands_row row = {text, keys, text, 0, "E474"};
            check_rows(&row, 1);
        }
    }
}

/// Nobody sets an option that is only kept without knowing it.
static void every_option_shows_something(void) {
    enum { ROWS = sizeof(option_rows) / sizeof(option_rows[0]) };
    vim_world world;
    char all[4096];
    vim_world_open(&world, vim_piece(""), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_command(&world, "set all") == BLK_OK);
    const blk_vim_state state = vim_world_state(&world);
    (void)snprintf(all, sizeof(all), "%.*s\n", (int)state.message.text_bytes,
        (const char *)state.message.text);
    vim_world_close(&world);
    // Each line starts with two blanks or `no`, and then the name.
    uint32_t names = 0;
    for (const char *line = all; *line != 0; line = strchr(line, '\n') + 1) {
        const size_t size = strcspn(line + 2, "=\n");
        uint32_t index = 0;
        while (index < ROWS && (strlen(option_rows[index].name) != size ||
                                   memcmp(option_rows[index].name, line + 2, size) != 0)) {
            index += 1;
        }
        if (index == ROWS) (void)fprintf(stderr, "no row for %.*s\n", (int)size, line + 2);
        TEST_CHECK(index < ROWS);
        names += 1;
    }
    TEST_CHECK(names == 47);
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < ROWS; index += 1) {
        const option_row *row = &option_rows[index];
        char with[1024];
        char without[1024];
        const bool has_told = option_look(row, true, with, sizeof(with));
        (void)option_look(row, false, without, sizeof(without));
        const bool says_nothing = strstr(with, "' does nothing here]") != NULL;
        const bool tells = row->shows == OPTION_TELLS || row->shows == OPTION_DOES_BOTH;
        const bool does = row->shows == OPTION_DOES || row->shows == OPTION_DOES_BOTH;
        const bool is_right = has_told == tells &&
                              says_nothing == (row->shows == OPTION_SAYS_NOTHING) &&
                              (!does || strcmp(with, without) != 0);
        if (is_right) continue;
        (void)fprintf(stderr, "%s: %s\n     and %s\n", row->set, with, without);
        wrong += 1;
    }
    TEST_CHECK(wrong == 0);
}

/// The app draws the cells, and the keys count them. An option that makes a key go to another
/// column has to be told, or what is drawn is another thing.
static void an_option_that_moves_the_columns_is_told(void) {
    static const char text[] = "\t\treturn 1;\n0123456789012345678901\n\ta\tb";
    uint32_t moved = 0;
    for (uint32_t index = 0; index < sizeof(option_rows) / sizeof(option_rows[0]); index += 1) {
        const option_row *row = &option_rows[index];
        char line[64];
        vim_world world;
        blk_vim_event event = {.size = sizeof(event)};
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 40, .rows = 6});
        TEST_CHECK(vim_world_keys(&world, "2lj") == BLK_OK);
        const uint64_t before = vim_world_state(&world).cursor;
        while (blk_vim_event_next(world.vim, &event) == BLK_OK) continue;
        (void)snprintf(line, sizeof(line), "set %s", row->set);
        TEST_CHECK(blk_vim_command(world.vim, world.window, vim_piece(line), world.time) == BLK_OK);
        bool is_told = false;
        while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
            const bool is_it = event.kind == BLK_VIM_EVENT_OPTION &&
                               event.name.text_bytes == strlen(row->name) &&
                               memcmp(event.name.text, row->name, strlen(row->name)) == 0;
            is_told = is_told || is_it;
        }
        TEST_CHECK(vim_world_keys(&world, "gg02lj") == BLK_OK);
        const bool moves = vim_world_state(&world).cursor != before;
        if (moves && !is_told) (void)fprintf(stderr, "%s: nobody is told\n", row->set);
        TEST_CHECK(is_told || !moves);
        moved += moves ? 1U : 0U;
        vim_world_close(&world);
    }
    TEST_CHECK(moved > 0); // `tabstop` does.
}

/// Each key goes over the end of a line only with its own letter.
static void whichwrap_has_the_arrows_and_the_tilde(void) {
    static const commands_row rows[] = {
        {"ab\ncd", ":set ww=<lt>,><CR>$<Right>x", "ab\nd", 3, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>j<Left>x", "a\ncd", 0, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>$lx", "a\ncd", 0, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>jhx", "ab\nd", 3, ""},
        {"ab\ncd", ":set ww=h,l<CR>$<Right>x", "a\ncd", 0, ""},
        {"ab\ncd", ":set ww=h,l<CR>j<Left>x", "ab\nd", 3, ""},
        {"ab\ncd", ":set ww=h,l<CR>$lx", "ab\nd", 3, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>$d<Right>x", "\ncd", 0, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>jd<Left>x", "abd", 2, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>j5<Left>x", "b\ncd", 0, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>3<Right>x", "ab\nc", 3, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>$v<Right>d", "acd", 1, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>jv<Left>d", "abd", 2, ""},
        {"ab\n\ncd", ":set ww=<lt>,><CR>$<Right><Right>x", "ab\n\nd", 4, ""},
        {"ab\n\ncd", ":set ww=<lt>,><CR>jj<Left><Left>x", "a\n\ncd", 0, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>$c<Right>x<Esc>", "ax\ncd", 1, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>$y<Right>P", "abb\ncd", 1, ""},
        {"ab\ncd", ":set ww=<CR>$ x", "a\ncd", 0, ""},
        {"ab\ncd", ":set ww=~<CR>$~~", "aB\nCd", 4, ""},
        {"ab\ncd", ":set ww=~<CR>4~", "AB\nCD", 4, ""},
        {"ab\ncd", ":set ww=~<CR>$3~", "aB\nCD", 4, ""},
        {"ab\n\ncd", ":set ww=~<CR>$~~~", "aB\n\nCd", 5, ""},
        {"ab\n\ncd", ":set ww=~<CR>9~", "AB\n\nCD", 5, ""},
        {"ab\ncd", ":set ww=~<CR>9~u", "ab\ncd", 0, ""},
        {"ab\ncd", ":set ww=~<CR>j$~~", "ab\ncd", 4, ""},
        {"ab\ncd", ":set ww=~<CR>$~.", "aB\nCd", 4, ""},
        {"ab\ncd", ":set ww=~<CR>4~`[rX", "XB\nCD", 0, ""},
        {"ab\ncd", ":set ww=~<CR>4~`]rX", "AB\nXD", 3, ""},
        {"ab\ncd", ":set ww=<CR>4~", "AB\ncd", 1, ""},
        {"ab\ncd", ":set ww=~<CR>$~x", "aB\nd", 3, ""},
        {"ab\ncd", ":set ww=b,s,<lt>,>,[,]<CR>$i<Right><Right>X<Esc>", "ab\nXcd", 3, ""},
        {"ab\ncd", ":set ww=<lt>,>,h,l,[,]<CR>$<Right><Left>x", "a\ncd", 0, ""},
        {"ab\ncd", ":set ww=<lt>,><CR>j$<Right>x", "ab\nc", 3, ""},
        {"ab\ncd", ":set ww=<lt>,><CR><Left>x", "b\ncd", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// And so do the others that change how a command does its work.
static void silent_goes_before_a_command(void) {
    static const commands_row rows[] = {
        {"ab\nab\ncd", ":silent s/a/x/<CR>", "xb\nab\ncd", 0, ""},
        {"ab\nab\ncd", ":silent! s/a/x/<CR>", "xb\nab\ncd", 0, ""},
        {"ab\nab\ncd", ":sil 2d<CR>", "ab\ncd", 3, ""},
        {"ab\nab\ncd", ":keeppatterns %s/a/x/<CR>", "xb\nxb\ncd", 3, ""},
        {"ab\nab\ncd", ":keepp %s/a/x/<CR>", "xb\nxb\ncd", 3, ""},
        {"ab\nab\ncd", ":keepj 3<CR>x", "ab\nab\nd", 6, ""},
        {"ab\nab\ncd", ":lockmarks 1d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":loc 1d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":noautocmd d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":noa d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":silent keepjumps keeppatterns %s/a/x/<CR>", "xb\nxb\ncd", 3, ""},
        {"ab\nab\ncd", ":silent! :keepj :s/a/x/<CR>", "xb\nab\ncd", 0, ""},
        {"ab\nab\ncd", ":g/a/silent s/a/x/<CR>", "xb\nxb\ncd", 3, ""},
        {"ab\nab\ncd", ":g/a/silent d<CR>", "cd", 0, ""},
        {"ab\nab\ncd", ":silent g/a/d<CR>", "cd", 0, ""},
        {"ab\nab\ncd", ":silent g/a/s/a/x/|s/b/y/<CR>", "xy\nxy\ncd", 3, ""},
        {"ab\nab\ncd", ":silent s/a/x/|silent s/b/y/<CR>", "xy\nab\ncd", 0, ""},
        {"ab\nab\ncd", ":silent normal! x<CR>", "b\nab\ncd", 0, ""},
        {"ab\nab\ncd", ":silent<CR>", "ab\nab\ncd", 0, ""},
        {"ab\nab\ncd", ":silent|d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":silent 9d<CR>", "ab\nab\ncd", 0, "E16"},
        {"ab\nab\ncd", ":silent foo<CR>", "ab\nab\ncd", 0, "E492"},
        {"ab\nab\ncd", ":silentx d<CR>", "ab\nab\ncd", 0, "E492"},
        {"ab\nab\ncd", ":si d<CR>", "ab\nab\ncd", 0, "E35"},
        {"ab\nab\ncd", ":keep d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":keepmarks d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":nnoremap <lt>silent> Q :silent keepp s/a/x/<lt>CR><CR>Q", "xb\nab\ncd", 0,
            ""},
        {"ab\nab\ncd", "Vj:silent s/a/x/<CR>", "xb\nxb\ncd", 3, ""},
        {"ab\nab\ncd", ":silent!d<CR>", "ab\ncd", 0, ""},
        {"ab\nab\ncd", ":silent%d<CR>", "", 0, ""},
        {"ab\nab\ncd", ":silent '<lt>d<CR>", "ab\nab\ncd", 0, "E20"},
        {"ab\nab\ncd", "Vj:silent d<CR>", "cd", 0, ""},
        {"ab\nab\ncd", ":1silent d<CR>", "ab\nab\ncd", 0, "E492"},
        {"ab\nab\ncd", ":%silent d<CR>", "ab\nab\ncd", 0, "E492"},
        {"ab\nab\ncd", "Vj:silent normal x<CR>", "b\nb\ncd", 2, ""},
    };
    CHECK_ROWS(rows);
}

/// Writes a line `fooX x` with a letter from U+0800 on, and how long it is.
static size_t emoji_line(uint32_t point, char *text, size_t text_max) {
    char letter[5] = {0};
    uint32_t at = 0;
    TEST_CHECK(point >= 0x800U);
    if (point < 0x10000U) {
        letter[at++] = (char)(0xE0U | point >> 12U);
    } else {
        letter[at++] = (char)(0xF0U | point >> 18U);
        letter[at++] = (char)(0x80U | (point >> 12U & 0x3FU));
    }
    letter[at++] = (char)(0x80U | (point >> 6U & 0x3FU));
    letter[at] = (char)(0x80U | (point & 0x3FU));
    const int size = snprintf(text, text_max, "foo%s x\n", letter);
    TEST_CHECK(size > 0 && (size_t)size < text_max);
    return (size_t)size;
}

/// The lines of all the letters that Unicode draws as an emoji. Comes back with how many.
static uint32_t emoji_lines(char *text, size_t text_max) {
    char line[1024];
    uint32_t count = 0;
    size_t size = 0;
    FILE *file = fopen(TEST_UNICODE_FOLDER "/emoji-data.txt", "r");
    TEST_CHECK(file != NULL);
    while (fgets(line, sizeof(line), file) != NULL) {
        const char *name = strstr(line, "; Emoji_Presentation");
        if (line[0] == '#' || name == NULL) continue;
        char *end = NULL;
        const uint32_t first = (uint32_t)strtoul(line, &end, 16);
        const uint32_t last = strncmp(end, "..", 2) == 0 ? (uint32_t)strtoul(end + 2, NULL, 16)
                                                         : first;
        for (uint32_t point = first; point <= last; point += 1) {
            // The colours of the skin are of the letter before them.
            if (point >= 0x1F3FBU && point <= 0x1F3FFU) continue;
            size += emoji_line(point, text + size, text_max - size);
            count += 1;
        }
    }
    TEST_CHECK(fclose(file) == 0);
    return count;
}

/// `dw` over a word deletes the word, and not the emoji after it.
static void a_word_ends_before_every_emoji(void) {
    static char text[WORLD_DOCUMENT_BYTES];
    static char after[WORLD_DOCUMENT_BYTES];
    const uint32_t count = emoji_lines(text, sizeof(text));
    TEST_CHECK(count > 1200);
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, ":%normal dw<CR>") == BLK_OK);
    const size_t left = vim_world_text(&world, after, sizeof(after));
    TEST_CHECK(strstr(after, "foo") == NULL);
    TEST_CHECK(left == strlen(text) - ((size_t)count * 3U)); // Only the words went.
    vim_world_close(&world);
}

/// The whole message, with one blank and the times.
static void a_count_of_lines_is_said_as_vim(void) {
    static const commands_row rows[] = {
        {"a\nb\nc\nd", "3yy", "a\nb\nc\nd", 0, "3 lines yanked"},
        {"a\nb\nc\nd", "Vjj3>", "\t\t\ta\n\t\t\tb\n\t\t\tc\nd", 0, "3 lines >ed 3 times"},
        {"a\nb\nc\nd", "Vjj2<lt>", "a\nb\nc\nd", 0, "3 lines <ed 2 times"},
        {"a\nb\nc\nd", ":1,3>><CR>", "\t\ta\n\t\tb\n\t\tc\nd", 10, "3 lines >ed 2 times"},
        {"a\nb\nc\nd", "<C-v>jj2>", "\t\ta\n\t\tb\n\t\tc\nd", 0, "3 lines >ed 2 times"},
        {"a\nb\nc\nd", ":set report=0<CR>yy", "a\nb\nc\nd", 0, "1 line yanked"},
        {"a\nb\nc\nd", ":set report=0<CR>>>", "\ta\nb\nc\nd", 0, "1 line >ed 1 time"},
        {"a\nb\nc\nd", "<C-v>jjy", "a\nb\nc\nd", 0, "block of 3 lines yanked"},
    };
    CHECK_ROWS(rows);
}

/// One letter becomes one letter, also if in other places it is three.
static void a_letter_has_the_simple_case(void) {
    static const commands_row rows[] = {
        {"ᾳ x", "~", "ᾼ x", 3, ""},
        {"ŉ x", "gUU", "ŉ X", 0, ""},
        {"ǰ x", "gUU", "ǰ X", 0, ""},
        {"ΐ x", "gUU", "ΐ X", 0, ""},
        {"ﬁ x", "gUU", "ﬁ X", 0, ""},
        {"ǅ x", "~", "Ǆ x", 2, ""},
        {"ẞ x", "~", "ß x", 2, ""},
        {"Aİ", ":s/.*/\\L&/<CR>", "ai", 0, ""},
        {"ᾳb", ":s/.*/\\u&/<CR>", "ᾼb", 0, ""},
        {"i İ", ":set ic<CR>/İ<CR>x", "i ", 1, ""},
        {"ᾳ ᾼ", ":set ic<CR>$/ᾳ<CR>x", " ᾼ", 0, ""},
        {"ẞ ß x", ":set ic<CR>/ß<CR>x", "ẞ  x", 4, ""},
        {"foo🫩 x", "dw", "🫩 x", 0, ""},
        {"foo😀 x", "dw", "😀 x", 0, ""},
        {"foo🛘 x", "dw", "🛘 x", 0, ""},
        {"foo🏻 x", "dw", "x", 0, ""},
        {"foo🫩🫩bar x", "wx", "foo🫩bar x", 3, ""},
        {"İ x", "guu", "i x", 0, ""},
        {"ᾼ x", "guu", "ᾳ x", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// The blanks at the end of a mapping are keys, up to a `|` too.
static void a_mapping_may_end_in_a_blank(void) {
    static const commands_row rows[] = {
        {"abc", ":inoremap Q ab <CR>iQ!<Esc>", "ab !abc", 3, ""},
        {"abc", ":imap Q ab  <CR>iQ!<Esc>", "ab  !abc", 4, ""},
        {"abc", ":imap Q ab<C-v><Tab><CR>iQ!<Esc>", "ab\t!abc", 3, ""},
        {"a b c", ":nnoremap Q f <CR>Qx", "ab c", 1, ""},
        {"a b c", ":nmap a x |nmap b p<CR>ax", "  c", 1, ""},
        {"a b c", ":nmap a x|nmap b p <CR>axb", "b  c", 2, ""},
        {"a b c", ":nmap Q x\\| <CR>Q", " b c", 1, ""},
        {"foo a", ":nnoremap Q :s/foo/x <CR>Q<CR>", "x  a", 0, ""},
        // The ones before, and the ones of other commands, are nothing.
        {"abc", ":nmap   Q   x<CR>Q", "bc", 0, ""},
        {"abc", ":nmap Q x<CR>:nmap Q <CR>Q", "bc", 0, NULL},
        {"abc", ":nmap x l<CR>:nunmap x <CR>x", "bc", 0, ""},
        {"abc", ":set nomagic <CR>:s/a*/X/<CR>", "abc", 0, NULL},
        // The value of an option may end in one, with a backslash.
        {"abc", ":set cms=//%s\\ <CR>:set cms?<CR>", "abc", 0, "  commentstring=//%s "},
        {"abc", ":set cms=//%s\\ |s/a/b/<CR>", "bbc", 0, ""},
        {"abc", ":set cms=//%s <CR>:set cms?<CR>", "abc", 0, "  commentstring=//%s"},
        {"abc", ":nmap gcc <lt>Plug>(comment-line)<CR>:set cms=//%s\\ <CR>gcc", "//abc ", 0, ""},
    };
    CHECK_ROWS(rows);
}

/// Only a name alone gets an Enter that is not there: `map-colon-rhs` of docs/DIVERGENCES.md.
static void a_mapping_may_leave_the_line_open(void) {
#define WORDS "foo a\nb foo\nfoo foo"
#define RENAME ":nnoremap Q :%s/\\<lt><lt>C-r><lt>C-w>\\>//g<lt>Left><lt>Left><CR>"
    static const commands_row rows[] = {
        {WORDS, RENAME "Q<Esc>", WORDS, 0, ""},
        {WORDS, RENAME "Qbar<CR>", "bar a\nb bar\nbar bar", 12, ""},
        {WORDS, ":nnoremap Q :%s/<CR>Qfoo/x/<CR>", "x a\nb x\nx foo", 8, ""},
        {WORDS, ":nnoremap Q :%s/foo/<CR>Qx/<CR>", "x a\nb x\nx foo", 8, ""},
        {WORDS, ":nnoremap Q :g/foo/d<CR>Q<Esc>", WORDS, 0, ""},
        {WORDS, ":nnoremap Q :g/foo/d<CR>Q<CR>", "", 0, ""},
        {WORDS, ":xnoremap Q :s/<CR>vjQfoo/x/<CR>", "x a\nb x\nfoo foo", 4, ""},
        {WORDS, ":nnoremap Q :%<CR>Qd<CR>", "", 0, ""},
        {WORDS, ":nnoremap Q :2d<CR>Q<Esc>", WORDS, 0, ""},
        // With its Enter, or a name alone, it runs.
        {WORDS, ":nnoremap Q :2d<lt>CR><CR>Q", "foo a\nfoo foo", 6, ""},
        {WORDS, ":nnoremap Q :d<CR>Q", "b foo\nfoo foo", 0, ""},
        {WORDS, ":nnoremap Q :sort!<CR>Q", "foo foo\nfoo a\nb foo", 0, ""},
    };
#undef RENAME
#undef WORDS
    CHECK_ROWS(rows);
}

/// Vim goes to the first line that changed. Neovim 0.13 answered this (#433).
static void undo_of_a_range_leaves_the_cursor(void) {
#define UNDO_TEXT "aaa\naab\nabb\nbbb\nzz"
    static const commands_row rows[] = {
        {UNDO_TEXT, "G:%s/./X/<CR>u", UNDO_TEXT, 16, ""},
        {UNDO_TEXT, "G:%s/./X/<CR>u<C-r>", "Xaa\nXab\nXbb\nXbb\nXz", 16, ""},
        {UNDO_TEXT, "G:g/a/s/a/b/<CR>u", UNDO_TEXT, 16, ""},
        {UNDO_TEXT, "G:%norm x<CR>u", UNDO_TEXT, 16, ""},
        {UNDO_TEXT, "G:1,2><CR>u", UNDO_TEXT, 16, ""},
        {UNDO_TEXT, "G:1,2j<CR>u", UNDO_TEXT, 16, ""},
        {UNDO_TEXT, "G:1m2<CR>u", UNDO_TEXT, 16, ""},
        {UNDO_TEXT, "G:1t2<CR>u", UNDO_TEXT, 16, ""},
        {UNDO_TEXT, "Gl:.-1,.s/b/X/<CR>u", UNDO_TEXT, 17, ""},
        {UNDO_TEXT, "G:sort!<CR>u", UNDO_TEXT, 16, ""},
    };
#undef UNDO_TEXT
    CHECK_ROWS(rows);
}

// As Neovim 0.13 answers them. CTRL-T changes the indentation of the first line, and only what was
// typed goes to the others.
static void a_block_gives_its_rows_what_was_typed(void) {
    static const commands_row rows[] = {
        {"one\ntwo\nthree", "0l<C-v>jjIx<C-t>y<Esc>", "\toxyne\ntxywo\ntxyhree", 1, NULL},
        {"one\ntwo\nthree", "0l:set ts=4 sw=2 et<CR><C-v>jjIx<C-t>y<Esc>",
            "  oxyne\ntxywo\ntxyhree", 1, NULL},
        {"one\ntwo\nthree", "0l:set ts=4 sw=2 et<CR><C-v>jjI<C-t><Esc>", "  one\ntwo\nthree", 2,
            NULL},
        {"one\ntwo\nthree", "0l<C-v>jjIx<C-t><C-d>y<Esc>", "oxyne\ntxywo\ntxyhree", 1, NULL},
        {"one\ntwo\nthree", "0l<C-v>jjcx<C-t>y<Esc>", "\toxye\ntxyo\ntxyree", 3, NULL},
        {"one\ntwo\nthree", "0l:set ts=4 sw=2 et<CR><C-v>jjIx<C-t>y<Esc>jj.",
            "  oxyne\ntxywo\ntxyhree", 15, NULL},
        {"\tone\n\ttwo\n\tthree", "02l:set ts=4 sw=2 et<CR><C-v>jjcx<C-t>y<Esc>",
            "      oxye\n\ttxyo\n\ttxyree", 8, NULL},
        // CTRL-T and CTRL-D with the cursor in any place of the line, or after a `0` (#791).
        {"    foo\n    bar", ":set sw=4 et<CR>wl<C-v>jcone<Home><C-t><Esc>",
            "        foneo\n    boner", 3, NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>wl<C-v>jcone<Home><C-d><Esc>", "foneo\n    boner", 0,
            NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>wl<C-v>jc0<C-d>x<Esc>", "fxo\n    bxr", 1, NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>wl<C-v>jcab0<C-d>x<Esc>", "fabxo\n    babxr", 3,
            NULL},
        {"foo\nbar", ":set sw=4 et<CR><C-v>jcone<Home><C-t><Esc>", "    oneoo\n    onear", 3, NULL},
        {"  b", ":set sw=4 et<CR>ll<C-v>cx<Home><C-d><Esc>", "x", 0, NULL},
        {"a\n    b", ":set sw=4 et<CR>j4l<C-v>Ax<Home><C-d><Esc>", "a\nbx", ANYWHERE, NULL},
        {"a\n        ", ":set sw=4 et<CR>j7l<C-v>A<C-d><C-d><C-d><Esc>", "a\n", ANYWHERE, NULL},
        {"a\n        ", ":set sw=4 et<CR>j7l<C-v>c<C-d><C-d><C-d><Esc>", "a\n", ANYWHERE, NULL},
        // Not as Vim, which puts letters of the first line too, or nothing: `block-indent-shift`.
        {"    foo\n    bar", ":set sw=4 et<CR>w<C-v>jcone<Home><C-t><Esc>",
            "        oneoo\n    onear", 3, NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>w<C-v>jcone<Left><C-t><Esc>",
            "        oneoo\n    onear", 9, NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>w<C-v>jcone<Home><C-d><Esc>", "oneoo\n    onear", 0,
            NULL},
        {"    abc\n    def", ":set sw=4 et<CR>ll<C-v>jcx<Home><C-d><Esc>", "x abc\n  x def", 0,
            NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>w<C-v>jIone<C-d><Esc>", "onefoo\n    onebar",
            ANYWHERE, NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>w<C-v>jAone<C-d><Esc>", "foneoo\n    bonear",
            ANYWHERE, NULL},
        {"    foo\n    bar", ":set sw=4 et<CR>wl<C-v>jIa^<C-d>x<Esc>", "faxoo\n    baxar", ANYWHERE,
            NULL},
        {"\tone\n\ttwo\n\tthree", "0l<C-v>jjAx<C-t>y<Esc>", "\t\toxyne\n\ttxywo\n\ttxyhree",
            ANYWHERE, NULL},
        {"    one\n    two\n    three", "05l<C-v>jjcx<C-t>y<Esc>", "\toxye\n    txyo\n    txyree",
            3, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// `A` writes blanks in a line that is too short only if there is something to write after them.
static void a_short_line_of_a_block_waits_for_text(void) {
    static const commands_row rows[] = {
        {"one two\na\nthree four\n\nfive six", "03l<C-v>3jA<Esc>",
            "one two\na\nthree four\n\nfive six", 3, NULL},
        {"one two\na\nthree four\n\nfive six", "03l<C-v>3jAx<BS><Esc>",
            "one two\na\nthree four\n\nfive six", 3, NULL},
        {"one two\na\nthree four\n\nfive six", "03l<C-v>3jA<BS><Esc>",
            "onetwo\na\nthree four\n\nfive six", 2, NULL},
        {"one two\na\nthree four\n\nfive six", "03l<C-v>3jAxy<BS><Esc>",
            "one xtwo\na   x\nthrexe four\n    x\nfive six", 0, NULL},
        {"one two\na\nthree four\n\nfive six", "03l<C-v>3jAx<C-w>yz<Esc>",
            "one yztwo\na   yz\nthreyze four\n    yz\nfive six", 0, NULL},
        {"one two\na\nthree four\n\nfive six", "03l<C-v>3jA<BS>x<Esc>",
            "onextwo\na\nthree four\n\nfive six", 3, NULL},
        {"one two\na\nthree four\n\nfive six\nb", "03l<C-v>3jAx<Esc>u",
            "one two\na\nthree four\n\nfive six\nb", 3, NULL},
        {"one two\na\nthree four\n\nfive six\nb", "03l<C-v>3jAx<BS><Esc>u",
            "one two\na\nthree four\n\nfive six\nb", 3, NULL},
        {"one two\na\nthree four\n\nfive six\nb", "03l<C-v>3j3Ax<Esc>",
            "one xxxtwo\na   xxx\nthrexxxe four\n    xxx\nfive six\nb", 0, NULL},
        {"one two\na\nthree four\n\nfive six\nb", "03l<C-v>3jAx<Esc>jj.",
            "one xtwo\na   x\ntxhrexe four\n x   x\nfxive six\nbx", 15, NULL},
        // And a tab is only cut if something is written in it.
        {"one two\na\tb\nthree", "0l<C-v>2jlA<Esc>", "one two\na\tb\nthree", 2, NULL},
        {"one two\na\tb\nthree", "0l<C-v>2jlAx<BS><Esc>", "one two\na\tb\nthree", 2, NULL},
        {"one two\na\tb\nthree", "0l<C-v>2jlAxy<Esc>", "onexy two\na  xy     b\nthrxyee", 1, NULL},
        {"one two\na\tb\nthree", "03l<C-v>2jIx<BS><Esc>", "one two\na\tb\nthree", 2, NULL},
        {"one two\na\tb\nthree", "03l<C-v>2jIxy<Esc>", "onexy two\na  xy     b\nthrxyee", 3, NULL},
        {"one two\na\tb\nthree\nc\td\ne", "0l<C-v>4jlAxy<Esc>",
            "onxye two\na xy      b\nthxyree\nc xy      d\ne xy", 1, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// What is put over it takes its place, as in a file of no bytes. A line break is a line.
static void a_text_of_nothing_leaves_no_line(void) {
    static const commands_row rows[] = {
        {"x\ny", "dGvp", "\nx\ny", 1, NULL},
        {"x\ny", "dGv2p", "\nx\ny\nx\ny", 1, NULL},
        {"x\ny", "dGvgp", "\nx\ny", 3, NULL},
        {"x\ny", "dG<C-v>p", "\nx\ny", 1, NULL},
        {"\n", ":let @a=\"x\\ny\\n\"<CR>v\"ap", "\nx\ny\n", 1, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// A line that is there and has nothing in it is a line: what is put over it leaves it below.
static void an_empty_line_is_no_text_of_nothing(void) {
    static const commands_row rows[] = {
        {"one", "S<Esc>vp", "\none\n", 1, NULL},
        {"one", "S<Esc>vgp", "\none\n", 5, NULL},
        {"one", "S<Esc>Vp", "one\n", 0, NULL},
        {"one", "S<Esc>Vgp", "one\n", 4, NULL},
        {"one", "S<Esc>V2gp", "one\none\n", 8, NULL},
        {"one", "S<Esc><C-v>P", "one\n", 0, NULL},
        {"one", "yyDVp", "one\n", 0, NULL},
        {"a", "yyddo<Esc>ddVp", "\n", 0, NULL},
        {"a\n", "yyVGp", "a", 0, NULL},
        {"\n\n", "yyVGp", "", 0, NULL},
        // The insert of a CTRL-O goes on in it, or after the last letter if no line is left there.
        {"one", "S<C-o>vgpx<Esc>", "\none\nx", 5, NULL},
        {"one", "S<C-o>Vgpx<Esc>", "one\nx", 4, NULL},
        {"one", "yyddi<C-o>vgpx<Esc>", "\nonex", 4, NULL},
        {"one", "yyddi<C-o>Vgpx<Esc>", "onex", 3, NULL},
        {"one", "yyi<C-o>Vgpx<Esc>", "onex", 3, NULL},
        {"one", "yyi<C-o>V2gpx<Esc>", "one\nonex", 7, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// But not `\\zs`, nor what is only looked at.
/// In an empty line, what goes in after it goes in where it starts too.
static void a_mark_of_an_empty_line_stays_in_it(void) {
    static const commands_row rows[] = {
        {"a\n\nb", "jmxyyp`xiX<Esc>", "a\nX\n\nb", 2, NULL},
        {"a\n\nb", "jmxyyP`xiX<Esc>", "a\n\nX\nb", 3, NULL},
        {"a\n\nb", "jmxyy2p`xiX<Esc>", "a\nX\n\n\nb", 2, NULL},
        {"a\n\nb", "jmxo<Esc>`xiX<Esc>", "a\nX\n\nb", 2, NULL},
        {"a\n\nb", "jmx:t.<CR>`xiX<Esc>", "a\nX\n\nb", 2, NULL},
        {"a\n", "Gmx:t.<CR>`xiX<Esc>", "a\nX\n", 2, NULL},
        {"a\n", "Gmx:1m$<CR>`xiX<Esc>", "X\na", 0, NULL},
        {"", "mxyyp`xiX<Esc>", "X\n", 0, NULL},
        // The lines that a `:g` still has to go to.
        {"a\n\n\nb", ":g/^$/normal yyjp<CR>", "a\n\n\n\n\nb", ANYWHERE, NULL},
        {"a\n\n\nb\n\nc", ":g/^$/normal jo<CR>", "a\n\n\n\n\nb\n\nc\n", 11, NULL},
    };
    CHECK_ROWS(rows);
}

/// The first line of a join is still there, also if it is empty.
static void a_global_goes_to_the_line_that_was_joined(void) {
    static const commands_row rows[] = {
        {"\na\n\nb", ":v/\\w/1,$-1normal gJ<CR>", "ab", 1, NULL},
        {"a\n\nb\n\nc", ":v/\\w/1,$-1normal gJ<CR>", "a\nb\nc", 4, NULL},
        {"a\n\n\nb\n\nc", ":v/\\w/1,$-1normal gJ<CR>", "abc", 2, NULL},
        {"\n\n\na", ":g/^$/1,2normal gJ<CR>", "a", 0, NULL},
    };
    CHECK_ROWS(rows);
}

/// Each line goes on in the mode where the one before ended, so the second `v` closes the area.
static void normal_leaves_an_area_open_for_the_next_line(void) {
#define LINES "one two\nthree\nfour x"
    static const commands_row rows[] = {
        {LINES, ":%normal vl<CR>d", "one two\nthree\nur x", 14, NULL},
        {LINES, ":1,2normal vl<CR>d", LINES, 9, NULL},
        {LINES, ":1,2normal V<CR>x", "one two\nhree\nfour x", 8, NULL},
        {LINES, ":1,2normal vlo<CR>", "one two\nthree\n\nfour x", 14, NULL},
        {LINES, ":g/./normal vlo<CR>d", "one two\nthree\n\nur x", 15, NULL},
        {LINES, ":g/o/normal V<CR>x", "one two\nthree\nour x", 14, NULL},
        {LINES, ":g/./normal vd<CR>", "ne two\nhree\nour x", 12, NULL},
    };
#undef LINES
    CHECK_ROWS(rows);
}

static void delmarks_with_a_bang_takes_no_names(void) {
    static const commands_row rows[] = {
        {"abc\nd", "lma0:delm! a<CR>`aiX<Esc>", "aXbc\nd", 1, NULL},
        {"abc\nd", "lma0:delm!a<CR>", "abc\nd", 0, "E474: Invalid argument"},
        {"abc\nd", "lma0:delm!<CR>`a", "abc\nd", 0, "E20"},
        {"abc\nd", "lma0:delm! |s/a/x/<CR>", "xbc\nd", 0, NULL},
    };
    CHECK_ROWS(rows);
}

static void a_place_of_a_pattern_may_be_repeated(void) {
    static const commands_row rows[] = {
        {"one two\none o", ":%s/\\_^*o/Z/<CR>", "Zne two\nZne o", 8, NULL},
        {"one two\none o", ":%s/\\%^*o/Z/<CR>", "Zne two\nZne o", 8, NULL},
        {"one two\none o", ":%s/\\_^\\{-1,}o/Z/<CR>", "Zne two\nZne o", 8, NULL},
        {"one two\none o", ":%s/\\_$\\{2}/Z/<CR>", "one twoZ\none oZ", 9, NULL},
        {"one two\none o", ":%s/\\_$*/Z/<CR>", "Zone two\nZone o", 9, NULL},
        {"one two\none o", ":%s/\\>*o/Z/<CR>", "Zne two\nZne o", 8, NULL},
        {"one two\none o", ":%s/\\<lt>\\+o/Z/<CR>", "Zne two\nZne o", 8, NULL},
        {"one two\none o", ":%s/\\(\\_^*\\)*o/Z/<CR>", "Zne two\nZne o", 8, NULL},
        {"one two\none o", ":%s/\\_^\\=o/Z/g<CR>", "Zne twZ\nZne Z", 8, NULL},
        {"one two\none o", ":%s/o\\_$\\+/Z/<CR>", "one twZ\none Z", 8, NULL},
        {"one two\none o", ":%s/o\\_$\\{0}/Z/g<CR>", "Zne twZ\nZne Z", 8, NULL},
        // The end of the line is not looked at again.
        {"ab c\nb", ":%s/\\_^*/Z/g<CR>", "ZaZbZ Zc\nZb", 9, NULL},
        {"ab c\nb", ":%s/\\_$\\=/Z/g<CR>", "ZaZbZ Zc\nZb", 9, NULL},
        {"ab c\n\nb", ":%s/[bc]*\\_$/Z/g<CR>", "ab Z\nZ\nZ", 7, NULL},
        {"ab c\n\nb", ":%s/\\_$\\n/Z/g<CR>", "ab cZZbZ", 0, NULL},
        {"o", ":s/\\zs*o/Z/<CR>", "o", 0, "E64"},
        {"o", ":s/\\(o\\)\\@=*o/Z/<CR>", "o", 0, "E64"},
        {"o", ":s/\\_^**o/Z/<CR>", "o", 0, "E61"},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// Vim saves all the lines that it shifts, also the empty ones, which do not change.
static void a_redo_goes_back_to_the_lines_of_its_command(void) {
    static const commands_row rows[] = {
        {"\n\none\ntwo\nthree\nfour", "4>>u<C-r>", "\n\n\tone\n\ttwo\nthree\nfour", 0, NULL},
        {"\n\none\ntwo\nthree\nfour", ">3ju<C-r>", "\n\n\tone\n\ttwo\nthree\nfour", 0, NULL},
        {"\n\none\ntwo\nthree\nfour", ":1,4><CR>u<C-r>", "\n\n\tone\n\ttwo\nthree\nfour", 0, NULL},
        {"\n\none\ntwo\nthree\nfour", "5j:1,4><CR>uG<C-r>", "\n\n\tone\n\ttwo\nthree\nfour", 2,
            NULL},
        {"\n\none\ntwo\nthree\nfour", "4gUUuG<C-r>", "\n\nONE\nTWO\nthree\nfour", 0, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// Only the backquote writes `"1` in one line.
static void a_mark_in_its_line_writes_the_small_register(void) {
    static const commands_row rows[] = {
        {"\tone two", "02lma$dv'a\"-P", "\tone two", 6, NULL},
        {"one two three", "4l:let @1=\"OLD\"<CR>ma$dv'a\"1P", "OLDe", 2, NULL},
        {"one two three", "4l:let @1=\"OLD\"<CR>ma$dv`a\"1P", "onetwo three ", 11, NULL},
        {"one two three", "4l:let @1=\"OLD\"<CR>ma$dv'a\"-P", "one two three", 11, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// The two marks are at the starts of the first line and of the last one that the step changed.
static void undo_leaves_its_marks_in_its_lines(void) {
    static const commands_row rows[] = {
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3lAx<Esc>u`[iZ<Esc>", "Zabcdef\ngh ij\nkl mn\nop\nqr", 0,
            NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3ljrxu`]iZ<Esc>", "abcdef\nZgh ij\nkl mn\nop\nqr", 7,
            NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3ljdju`[iZ<Esc>", "abcdef\nZgh ij\nkl mn\nop\nqr", 7,
            NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3ljdju`]iZ<Esc>", "abcdef\ngh ij\nZkl mn\nop\nqr", 13,
            NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3lv3jdu`]iZ<Esc>", "abcdef\ngh ij\nkl mn\nop\nZqr", 22,
            NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3lJu`]iZ<Esc>", "abcdef\nZgh ij\nkl mn\nop\nqr", 7, NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3l:%s/$/x/<CR>u`]iZ<Esc>",
            "abcdef\ngh ij\nkl mn\nop\nZqr", 22, NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3lyyGpu`[iZ<Esc>", "abcdef\ngh ij\nkl mn\nop\nZqr", 22,
            NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3ljdGu`[iZ<Esc>", "Zabcdef\ngh ij\nkl mn\nop\nqr", 0,
            NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3l:1,2m$<CR>u`]iZ<Esc>", "abcdef\ngh ij\nkl mn\nop\nZqr",
            22, NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3ljdju<C-r>`]iZ<Esc>", "abcdef\nZop\nqr", 7, NULL},
        {"abcdef\ngh ij\nkl mn\nop\nqr", "3ljOhh<CR>ii<Esc>u`[iZ<Esc>",
            "abcdef\nZgh ij\nkl mn\nop\nqr", 7, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// The sign of a command inside of `[...]` is a letter of its pattern, and not of what replaces it.
static void a_sign_inside_of_brackets_ends_no_pattern(void) {
    static const commands_row rows[] = {
        {"path a/b/c", ":%s/[^/]*$/END/<CR>", "path a/b/END", 0, NULL},
        {"path a/b/c", ":%s/[/]/-/g<CR>", "path a-b-c", 0, NULL},
        {"path a/bc", "/a[/]b<CR>", "path a/bc", 5, NULL},
        {"path a/b/c", "9l?b[?/]c<CR>", "path a/b/c", 7, NULL},
        {"path a/b/c\nab", ":g/[/]c/d<CR>", "ab", 0, NULL},
        {"path a/b/c", ":%s#[/#]#=#g<CR>", "path a=b=c", 0, NULL},
        {"path\na\nb/c\nd", ":/b[/]c/d<CR>", "path\na\nd", 7, NULL},
        {"b/2\na/3\nc/1", ":sort /[/]/<CR>", "c/1\nb/2\na/3", 0, NULL},
        {"b/2\na/3\nc/1", ":sort /[^/]*[/]/ | 1d<CR>", "b/2\na/3", 0, NULL},
        {"Foo one\nx foo", "d/x [f/]o<CR>", "x foo", 0, NULL},
        // The first letters of the brackets, and the names in them.
        {"path a/b/c", ":s/[]/]/X/g<CR>", "path aXbXc", 0, NULL},
        {"path a/b/c", ":s/[^]/]/X/g<CR>", "XXXXXX/X/X", 0, NULL},
        {"path a/b/c", ":s/[-/]/X/g<CR>", "path aXbXc", 0, NULL},
        {"path a/b/c", ":s/[\\]/]/X/g<CR>", "path aXbXc", 0, NULL},
        {"path a/b/c", ":s/[[:alpha:]/]/X/g<CR>", "XXXX XXXXX", 0, NULL},
        {"path a/b/c", ":s/[[:foo:]/]/X/g<CR>", "path a/b/c", 0, NULL},
        // One that nobody closes takes the rest.
        {"path a/b/c\nx arr[1 y\nend", ":g/arr[1/d<CR>", "path a/b/c\nx arr[1 y\nend", 0,
            "Pattern not found: arr[1/d"},
        // It is only a letter after these.
        {"a[/]b x", ":s/\\V[/X/g<CR>", "aX/]b x", 0, NULL},
        {"a[/]b x", ":s/\\V\\[/]/X/g<CR>", "a[X]b x", 0, NULL},
        {"a[/]b x", ":s/\\M\\v[/]/X/g<CR>", "a[X]b x", 0, NULL},
        {"path a/b/c", ":s/a/[/<CR>", "p[th a/b/c", 0, NULL},
        {"path a/b/c", ":s/x\\|[/|]/X/g | s/a/U/<CR>", "pUth aXbXc", 0, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// What says of the case is not in the text, so a `$` before it is the end of the line.
static void a_dollar_before_the_case_is_the_end(void) {
#define FOUR "Foo one\nx foo\nfoo$ y\nlast FOO"
    static const commands_row rows[] = {
        {FOUR, ":%s/foo$\\c/K/<CR>", "Foo one\nx K\nfoo$ y\nlast K", 19, NULL},
        {FOUR, "/foo$\\c<CR>", FOUR, 10, NULL},
        {FOUR, "/foo$\\C<CR>", FOUR, 10, NULL},
        {FOUR, "/foo$\\c y<CR>", FOUR, 14, NULL},
        {FOUR, ":%s/o$\\c\\|x/K/<CR>", "Foo one\nK foo\nfoo$ y\nlast FOK", 21, NULL},
        {FOUR, ":%s/\\(o$\\c\\)/K/<CR>", "Foo one\nx foK\nfoo$ y\nlast FOK", 21, NULL},
        {FOUR, "/foo$\\c\\C<CR>", FOUR, 10, NULL},
    };
#undef FOUR
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

#define ACCENT "e\xCC\x81"
#define TONE "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD"
#define FLAG "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"

// `f`, `t` and `r` take a letter with all of its code points, and so does `ct` before the insert.
// `.` repeats all of it: Neovim only its first one. Its cases are of there.
static void a_letter_of_several_code_points_is_one(void) {
    static const commands_row rows[] = {
        {"ab" TONE "c" ACCENT "d", "r" TONE, TONE "b" TONE "c" ACCENT "d", 0, ""},
        {"ab" TONE "c" ACCENT "d", "r" ACCENT, ACCENT "b" TONE "c" ACCENT "d", 0, ""},
        {"ab" TONE "c" ACCENT "d", "ct" TONE "Z<Esc>", "Z" TONE "c" ACCENT "d", 0, ""},
        {"ab" TONE "c" ACCENT "d", "ct" ACCENT "Z<Esc>", "Z" ACCENT "d", 0, ""},
        {"aebc", "ct" ACCENT "<Esc>", "aebc", 0, NULL},
        {"a" ACCENT "bcedx", "fex", "abcedx", 1, ""},
        {"a\xF0\x9F\x91\x8D"
         "b" TONE "c",
            "f" TONE "x",
            "a\xF0\x9F\x91\x8D"
            "bc",
            6, ""},
        {"a" TONE "bc" TONE "d",
            "f\xF0\x9F\x91\x8D"
            ";x",
            "a" TONE "bcd", 11, ""},
        {"a" TONE "bc" TONE "d", "$F" TONE ";x", "abc" TONE "d", 1, ""},
        {"abcd", "2r" FLAG, FLAG FLAG "cd", 8, ""},
        {"abcd", "9r" FLAG, "abcd", 0, NULL},
        {"abcd", "r" FLAG "l.", FLAG FLAG "cd", 8, ""},
        {"abcd", "r" FLAG "o<C-r>.<Esc>", FLAG "bcd\n" FLAG, ANYWHERE, ""},
        {"abcd", "vlr" TONE, TONE TONE "cd", 0, ""},
        {"abcd\nabcd", "<C-v>jlr" TONE, TONE "cd\n" TONE "cd", 0, ""},
        {"abcd\nabcd", "qar" TONE "jq@a", TONE "bcd\n" TONE "bcd", ANYWHERE, ""},
        {"abcd\nabcd", ":g/a/normal! r" TONE "<CR>", TONE "bcd\n" TONE "bcd", ANYWHERE, ""},
        {"abcd", "r" FLAG FLAG, FLAG "bcd", 0, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

// `$` goes after the last letter in Visual mode, and `%` looks from that letter on.
static void a_match_is_found_after_the_end_of_a_selected_line(void) {
#define FUNCTION "int f(void) {\n  if (a) {\n    b();\n  }\n}\nend"
    static const commands_row rows[] = {
        {FUNCTION, "V$%d", "end", 0, ""},
        {FUNCTION, "v$%d", "\nend", 0, ""},
        {FUNCTION, "jv$%d", "int f(void) {\n\n}\nend", 14, ""},
        {FUNCTION, "v$l%d", "\nend", 0, ""},
        {FUNCTION, "v$%%d", "\n  if (a) {\n    b();\n  }\n}\nend", ANYWHERE, ""},
        {"f(a)\nx", "v$%d", "a)\nx", 0, ""},
        {"\n(a)\nx", "v$%d", "(a)\nx", 0, NULL},
        {"/* a\nb */\nx", "jv$%d", "/* a\nx", ANYWHERE, NULL},
        {"(a) */\nx", "v$%<Esc>", "(a) */\nx", 5, NULL},
    };
#undef FUNCTION
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// An error with a message ends the `:g` that it is in, and one that only rings does not. The keys
/// around the `:normal` or the `:g` go on. The answers are of Neovim 0.13.
static void an_error_ends_a_global(void) {
#define ERROR_TEXT "one two\nfoo bar\none\nend"
    static const commands_row rows[] = {
        {ERROR_TEXT, ":g/o/normal ~\"zpx<CR>", "One two\nfoo bar\none\nend", 1, NULL},
        {ERROR_TEXT, ":g/o/normal ~'zx<CR>", "One two\nfoo bar\none\nend", 1, NULL},
        {ERROR_TEXT, ":g/o/normal ~:foo<C-v><CR>x<CR>", "One two\nfoo bar\none\nend", 1, NULL},
        {ERROR_TEXT, ":g/o/normal ~/QQ<C-v><CR>x<CR>", "One two\nfoo bar\none\nend", 1, NULL},
        {ERROR_TEXT, ":g/o/normal ~i<C-v><C-a>x<CR>", "One two\nfoo bar\none\nend", 0, NULL},
        {ERROR_TEXT, ":g/o/normal ~:s/q/x/<C-v><CR>x<CR>", "Oe two\nFo bar\nOe\nend", 15, NULL},
        {ERROR_TEXT, ":g/o/.,+1normal ~\"zp<CR>", "One two\nFoo bar\none\nend", 9, NULL},
        {ERROR_TEXT, ":g/o/s/o/x/|normal $~\"zp<CR>", "xne twO\nfoo bar\none\nend", 0, NULL},
        {ERROR_TEXT, ":v/foo/normal ~\"zp<CR>", "One two\nfoo bar\none\nend", 1, NULL},
        {ERROR_TEXT, ":%normal ~\"zpx<CR>", "One two\nFoo bar\nOne\nEnd", 21, NULL},
        {ERROR_TEXT, ":g/o/normal ~fQx<CR>", "One two\nFoo bar\nOne\nend", 17, NULL},
        {ERROR_TEXT, ":g/o/normal ~g;x<CR>", "ne two\noo bar\nne\nend", 14, NULL},
        {ERROR_TEXT, ":g/o/normal ~@zx<CR>", "One two\nFoo bar\nOne\nend", 17, NULL},
        {ERROR_TEXT, ":g/o/normal ~5Jx<CR>", "One two foo bar oneend", 19, NULL},
        {ERROR_TEXT, ":g/o/normal ~:s/q/x/e<C-v><CR>x<CR>", "Oe two\nFo bar\nOe\nend", 15, NULL},
        {ERROR_TEXT, ":g/o/silent! normal ~\"zpx<CR>", "Oe two\nFo bar\nOe\nend", 15, NULL},
        {ERROR_TEXT, ":silent! g/o/normal ~\"zpx<CR>", "Oe two\nFo bar\nOe\nend", 15, NULL},
        {ERROR_TEXT, ":nmap Q :g/o/normal ~\"zp<lt>CR>jx<CR>Q", "One two\nfo bar\none\nend", 9,
            NULL},
        {ERROR_TEXT, ":normal :g/o/normal ~\"zp<C-v><CR>~<CR>", "ONe two\nfoo bar\none\nend", 2,
            NULL},
        {ERROR_TEXT, ":g/o/normal \"zp<CR>:g/o/normal ~fQ<CR>", "One two\nFoo bar\nOne\nend", 17,
            NULL},
        {ERROR_TEXT, ":nmap Q :g/o/foo<lt>CR>jx<CR>Q", ERROR_TEXT, 0, NULL},
    };
#undef ERROR_TEXT
    CHECK_ROWS(rows);
}

/// What is left of a line that a `:g` or a motion that finds nothing goes through.
static void the_next_command_starts_where_vim_does(void) {
    static const commands_row rows[] = {
        // The empty line takes the place of the next one, which is not of the `:g` any more.
        {"a\n\n  \nb", ":g/^\\s*$/normal vd<CR>", "a\n  \nb", 2, ""},
        {"a\n\n  \nb", ":g/^\\s*$/normal J<CR>", "a\n\nb", 2, ""},
        // `:s` leaves the cursor at the start of the line, and the `:g` at its first letter.
        {"  c\nb", ":g/c/s/$/x/|normal vd<CR>", " cx\nb", 1, ""},
        {"  c\nb", ":s/$/x/|normal vd<CR>", "  x\nb", 2, ""},
        // Also if a command after it is an error, which ends the `:g`.
        {"\ta\n\tb", ":g/./s/$/-/|foo<CR>", "\ta-\n\tb", 1, NULL},
        {"\ta\n\tb", ":g/a/s/$/-/|.,+5s/a/x/<CR>", "\ta-\n\tb", 1, NULL},
        // With another command after it, a `:s` that joins lines is as any other.
        {"  c\nb\n  c", ":s/\\n//|normal ix<CR>", "  xcb\n  c", 2, ""},
        {"  c\nb\n  c", ":s/\\n//<CR>", "  cb\n  c", 3, ""},
        {"  c\nb\n  c", ":g/c/s/\\n//|normal ix<CR>", "x  cb\nx  c", 6, ""},
        // `U` is of the last line where an operator was, also if it had nothing under it.
        {"ab\n\nend", "xjxkU", "b\n\nend", 2, NULL},
        {"ab\ncd\nend", "xjd0kU", "b\ncd\nend", 2, NULL},
        {"ab\ncd\nend", "xjXkU", "b\ncd\nend", 2, NULL},
        {"ab\n\nend", "xjgUwkU", "b\n\nend", 2, NULL},
        {"ab\n\nend", "xjylkU", "ab\n\nend", 0, NULL},
        {"ab\n\nend", "xjDkU", "ab\n\nend", 0, NULL},
        {"ab\n\nend", "xjcc<Esc>kU", "b\n\nend", 2, NULL},
        {"ab\n\nend", "xj>>kU", "b\n\nend", 2, NULL},
        // A paragraph or a sentence that is not there forgets the end of the line.
        {"{  one  )\n[a]  #  \"a b\"\nab", "V$2}d", "[a]  #  \"a b\"\nab", 9, ""},
        {"one two\none two three", "V$9)d", "one two three", ANYWHERE, NULL},
        {"one two\none two three", "V$]]kd", "one two three", ANYWHERE, NULL},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// Checked against Neovim, but for the ones with E15: there it writes nothing in the place of the
/// match, and here the text stays as it was.
static void a_value_is_read_whole_or_refused(void) {
    static const commands_row rows[] = {
        {"foo bar foo", ":s/foo/\\='<lt>'.submatch(0).'>'/<CR>", "<foo> bar foo", 0, ""},
        {"foo bar foo", ":%s/o/\\='a'.'b'/g<CR>", "fabab bar fabab", 0, NULL},
        {"foo bar foo", ":s/\\(f\\)\\(o\\)/\\=submatch(2).submatch(1)/g<CR>", "ofo bar ofo", 0,
            NULL},
        {"foo", ":s/foo/\\= 'x' . submatch( 0 ) .. 5/<CR>", "xfoo5", 0, ""},
        {"foo", ":let @a='x'.'y'<CR>\"aP", "xyfoo", 1, NULL},
        {"foo", ":let @a='x''y'<CR>\"aP", "x'yfoo", 2, NULL},
        {"foo", ":let @a=\"x\\\"\\\\y\"<CR>\"aP", "x\"\\yfoo", 3, NULL},
        {"foo", ":let @a=\"\\x41\\101\\u00e9\\q\"<CR>\"aP", "AA\xC3\xA9qfoo", 4, NULL},
        {"foo", ":let @a=\"ixz\\<lt>BS>y\\<lt>Esc>\"<CR>@a", "xyfoo", 1, NULL},
        {"foo", "yw:let @b=@\".'-'.@@<CR>\"bP", "foo-foofoo", 6, NULL},
        {"foo", ":s/foo/\\=\"a\\rb\"/<CR>", "a\nb", 2, NULL},
        {"a foo", ":s/foo/\\=/<CR>", "a ", 0, NULL},
        {"foo", ":s/foo/\\='a\\/b~&'/<CR>", "a\\/b~&", 0, NULL},
        {"foo", ":s/foo/\\=submatch(0).toupper('x')/<CR>", "foo", 0,
            "E15: Invalid expression: submatch(0).toupper('x')"},
        {"foo", ":s/foo/\\='a'5/<CR>", "foo", 0, "E15: Invalid expression: 'a'5"},
        {"foo", ":s/foo/\\='a'./<CR>", "foo", 0, "E15: Invalid expression: 'a'."},
        {"foo", ":s/foo/\\=010/<CR>", "foo", 0, "E15: Invalid expression: 010"},
        {"foo", ":s/foo/\\=\"\\xe9\"/<CR>", "foo", 0, "E15: Invalid expression: \"\\xe9\""},
        {"foo", ":let @a='x<CR>", "foo", 0, "E15: Invalid expression: 'x"},
        {"foo", ":let @a=submatch(0)<CR>", "foo", 0, "E15: Invalid expression: submatch(0)"}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

static void a_value_ends_where_its_command_does(void) {
    static const commands_row rows[] = {{"foo\nz", ":let @\"='x'|d<CR>", "z", 0, NULL},
        {"foo\nz", ":let @a='x\\'|d<CR>\"aP", "x\\z", 1, NULL},
        {"foo\nz", ":let @a='a''|b'|d<CR>\"aP", "a'|bz", 3, NULL},
        {"foo\nz", ":let @a='x' \"note|d<CR>\"aP", "xfoo\nz", 0, NULL},
        {"foo\nz", ":let @a=5 \"note<CR>\"aP", "5foo\nz", 0, NULL},
        {"foo\nz", "yw:let @b=@\"|d<CR>\"bP", "fooz", 2, NULL},
        {"foo\nz", ":let @a='''|d<CR>", "foo\nz", 0, "E15: Invalid expression: '''|d"},
        {"foo\nz", ":s/foo/\\='x' \"y/<CR>", "x\nz", 0, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// The first lines of most `vimrc` files.
static void a_let_sets_the_leader(void) {
    static const commands_row rows[] = {
        {"abc", ":let mapleader = \" \"<CR>:nnoremap <lt>leader>x x<CR><Space>x", "bc", 0, NULL},
        {"abc", ":let mapleader=\",\"<CR>:nnoremap <lt>Leader>x x<CR>,x", "bc", 0, NULL},
        {"abc", ":let mapleader = \"\\<lt>Space>\"<CR>:nnoremap <lt>leader>x x<CR><Space>x", "bc",
            0, NULL},
        {"abc", ":let g:mapleader = ','<CR>:nnoremap <lt>leader>x x<CR>,x", "bc", 0, NULL},
        {"abc", ":let mapleader = \"\\<lt>F2>\"<CR>:nnoremap <lt>leader>x x<CR><F2>x", "bc", 0,
            NULL},
        {"abc", ":let mapleader = \"\\<lt>C-a>\"<CR>:nnoremap <lt>leader>x x<CR><C-a>x", "bc", 0,
            NULL},
        {"abc", ":let mapleader = ',' . ';'<CR>:nnoremap <lt>leader>x x<CR>,;x", "bc", 0, NULL},
        {"abc", ":let mapleader = '\xC3\xA9'<CR>:nnoremap <lt>leader>x x<CR>\xC3\xA9x", "bc", 0,
            NULL},
        {"abc", ":let mapleader = ',' | nnoremap <lt>leader>x x<CR>,x", "bc", 0, NULL},
        {"abc", ":let mapleader = ',' \" mine<CR>:nnoremap <lt>leader>x x<CR>,x", "bc", 0, NULL},
        {"abc", ":let mapleader = ','<CR>:let mapleader = ''<CR>:nnoremap <lt>leader>x x<CR>\\x",
            "bc", 0, NULL},
        {"abc", ":nnoremap <lt>leader>x x<CR>:let mapleader = ','<CR>\\x", "bc", 0, NULL},
        {"abc", ":let mapleader = ','<CR>:nnoremap Q <lt>leader>c<CR>lfcQ0Qx", "bc", 0, NULL},
        // Each one is of its own.
        {"abc", ":let maplocalleader = ','<CR>:nnoremap <lt>LocalLeader>x x<CR>,x", "bc", 0, NULL},
        {"abc", ":let maplocalleader = ','<CR>:nnoremap <lt>leader>x x<CR>\\x", "bc", 0, NULL},
        {"abc", ":let mapleader = ','<CR>:nnoremap <lt>localleader>x x<CR>\\x", "bc", 0, NULL}};
    // Here and not in Neovim, where a variable may have any name and any value.
    static const commands_row refused[] = {
        {"abc", ":let foo = 1<CR>", "abc", 0, "E15: Invalid expression: foo = 1"},
        {"abc", ":let mapleaders = ','<CR>", "abc", 0, "E15: Invalid expression: mapleaders = ','"},
        {"abc", ":let mapleader .= ','<CR>", "abc", 0, "E15: Invalid expression: mapleader .= ','"},
        {"abc",
            ":let mapleader = "
            "'aaaaaaaabbbbbbbbccccccccddddddddeeeeeeeeffffffffgggggggghhhhhhhh'<CR>",
            "abc", 0,
            "E474: Invalid argument: mapleader = "
            "'aaaaaaaabbbbbbbbccccccccddddddddeeeeeeeeffffffffgggggggghhhhhhhh'"}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
    check_rows(refused, sizeof(refused) / sizeof(refused[0]));
}

static void the_blanks_before_a_pattern_mean_nothing(void) {
    static const char *const text = "foo a foo\nb foo\nc\nfoo d\nx b";
    const commands_row rows[] = {{text, ":v /foo/ d<CR>", "foo a foo\nb foo\nfoo d", 16, NULL},
        {text, ":g!  /foo/d<CR>", "foo a foo\nb foo\nfoo d", 16, NULL},
        {text, ":g\t/foo/d<CR>", "c\nx b", 2, NULL}, {text, ":g /foo/ d<CR>", "c\nx b", 2, NULL},
        {text, ":g /a/j<CR>", "foo a foo b foo\nc\nfoo d\nx b", ANYWHERE, NULL},
        {text, ":s /foo/X/g<CR>", "X a X\nb foo\nc\nfoo d\nx b", 0, NULL},
        {text, ":%s /o a/U/|s /U/V/<CR>", "foV foo\nb foo\nc\nfoo d\nx b", 0, NULL},
        {text, ":s/foo/X/<CR>:s g<CR>", "X a X\nb foo\nc\nfoo d\nx b", 0, NULL},
        {text, ":g /foo/normal A x <CR>", "foo a foo x \nb foo x \nc\nfoo d x \nx b", ANYWHERE,
            NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// Checked against Neovim, with nothing to complete. What it writes in the text as a control
/// letter is left out here.
static void a_key_of_two_parts_takes_both(void) {
    static const commands_row rows[] = {
        {"bar foo\nz", "A one<C-x><C-o>dd<Esc>", "bar foo onedd\nz", 12, NULL},
        {"bar foo\nz", "A one<C-x><C-u><C-u>two<Esc>", "bar foo onetwo\nz", 13, NULL},
        {"bar foo\nz", "A one<C-x><C-t>two<Esc>j.", "bar foo onetwo\nz onetwo", 22, NULL},
        {"bar foo\nz", "A one<C-x><Tab>two<Esc>", "bar foo onetwo\nz", 13, NULL},
        {"bar foo\nz", "A one<C-x>stwo<Esc>", "bar foo onetwo\nz", 13, NULL},
        {"bar foo\nz", "A one<C-x><C-w>two<Esc>", "bar foo two\nz", 10, NULL},
        {"bar foo\nz", "A one<C-x><Esc>x", "bar foo on\nz", 9, NULL},
        {"bar foo\nz", "R<C-x><C-e>ab<Esc>", "abr foo\nz", 1, NULL},
        {"bar foo\nz", ":s/bar/<C-k>a:x/<CR>", "x foo\nz", 0, NULL},
        {"bar foo\nz", "A one<C-\\><C-o>x<Esc>", "bar foo onex\nz", 11, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

static void a_ctrl_backslash_leaves_every_mode(void) {
    static const commands_row rows[] = {
        {"bar foo\ntwo", "ione<C-\\><C-n>ddp", "two\nonebar foo", 4, NULL},
        {"bar foo\ntwo", "3ione<C-\\><C-g>.", "ononeoneoneebar foo\ntwo", 10, NULL},
        {"bar foo\ntwo", "Rone<C-\\><C-n>x", "on foo\ntwo", 2, NULL},
        {"bar foo\ntwo", "vw<C-\\><C-n>x", "bar oo\ntwo", 4, NULL},
        {"bar foo\ntwo", "vw<C-\\>xx", "oo\ntwo", 0, NULL},
        {"bar foo\ntwo", "3\"ad<C-\\><C-n>x", "ar foo\ntwo", 0, NULL},
        {"bar foo\ntwo", "3<C-\\>xx", "ar foo\ntwo", 0, NULL},
        {"bar foo\ntwo", "r<C-\\><C-n>x", "ar foo\ntwo", 0, NULL},
        {"bar foo\ntwo", ":s/bar/X/<C-\\><C-n>x", "ar foo\ntwo", 0, NULL},
        {"bar foo\ntwo", "d/foo<C-\\><C-n>x", "ar foo\ntwo", 0, NULL},
        {"bar foo\ntwo", "ione<C-o><C-\\><C-n>x", "onear foo\ntwo", 3, NULL},
        {"bar foo\ntwo", "2iX<C-o><C-\\><C-n>.", "XXXbar foo\ntwo", 2, NULL},
        {"bar foo\ntwo", "ione<C-o>d<C-\\><C-n>.", "oneonebar foo\ntwo", 5, NULL},
        {"bar foo\ntwo", ":inoremap jk <lt>C-\\><lt>C-n><CR>ionejkx", "onbar foo\ntwo", 2, NULL},
        {"aa aa\naa", ":%s/a/b/gc<CR>y<C-\\><C-n>x", "b aa\naa", 1, NULL},
        {"aa aa\naa", ":%s/a/b/gc<CR>y<C-\\><C-g>x", "b aa\naa", 1, NULL},
        {"aa aa\naa", ":%s/a/b/gc<CR>y<C-\\>yq", "bb aa\naa", 3, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// Checked against Neovim. An expression is never what a `~` stands for.
static void a_tilde_is_the_last_replacement_that_is_a_text(void) {
    static const commands_row rows[] = {
        {"ax bx  cx", ":s/c/K/<CR>:s/x/\\='Z'/<CR>:s/b/<lt>~>/<CR>", "aZ <K>x  Kx", 0, NULL},
        {"ax bx  cx", ":s/x/\\='Z'/<CR>:s/b/~/<CR>", "aZ x  cx", 0, NULL},
        {"ax bx  cx", ":s/c/K/<CR>:s/x/\\='Z'/<CR>:s/~/!/<CR>", "aZ bx  !x", 0, NULL},
        {"ax bx  cx", ":s/c/K/<CR>:s/x/\\='Z'/<CR>g&:s/b/~/<CR>", "aZ KK  Kx", ANYWHERE, NULL},
        {"ax bx  cx", ":s/c/K/<CR>:s/x/\\='Z'/<CR>:s/x/~/<CR>:&&<CR>", "aZ bK  KK", 0, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// Checked against Neovim and Vim. `:s` does not change what `\\/` looks for, and `:g` does.
static void a_backslash_takes_the_pattern_of_its_sign(void) {
#define FOOS "one foo\ntwo bar\nthree foo\nfour bar\nfive"
    static const char e10[] = "E10: \\ should be followed by /, ? or &";
    static const commands_row rows[] = {{FOOS, "/bar<CR>gg:s/foo/foo/<CR>:\\/d<CR>",
                                            "one foo\nthree foo\nfour bar\nfive", ANYWHERE, NULL},
        {FOOS, "/bar<CR>G:?foo?s/foo/foo/<CR>G:\\?d<CR>", "one foo\ntwo bar\nfour bar\nfive",
            ANYWHERE, NULL},
        {FOOS, "/bar<CR>gg:g/foo/s/o/o/<CR>gg:\\/d<CR>", "one foo\ntwo bar\nfour bar\nfive",
            ANYWHERE, NULL},
        {FOOS, "/bar<CR>gg:s/foo/foo/<CR>:\\&d<CR>gg:\\/d<CR>", "two bar\nfour bar\nfive", ANYWHERE,
            NULL},
        {FOOS, ":s/foo/foo/<CR>:\\/d<CR>", FOOS, ANYWHERE, "E35: No previous regular expression"},
        {FOOS, "/bar<CR>gg:s/foo/foo/<CR>:g\\/d<CR>", "one foo\nthree foo\nfive", ANYWHERE, NULL},
        {FOOS, "/bar<CR>gg:s/foo/foo/<CR>:g\\&d<CR>", "two bar\nfour bar\nfive", ANYWHERE, NULL},
        {FOOS, "/bar<CR>:g\\x\\d<CR>", FOOS, ANYWHERE, e10},
        {FOOS, "/bar/e<CR>gg:s/foo/foo/<CR>:\\/<CR>gg0nr#",
            "one fo#\ntwo bar\nthree foo\nfour bar\nfive", ANYWHERE, NULL},
        {FOOS, "?bar?e<CR>gg:s/foo/foo/<CR>:\\/<CR>gg0nr#",
            "one foo\ntwo bar\nthree fo#\nfour bar\nfive", ANYWHERE, NULL},
        {FOOS, "gg:s/foo/foo/<CR>/bar/e<CR>gg:\\&<CR>gg0nr#",
            "one fo#\ntwo bar\nthree foo\nfour bar\nfive", ANYWHERE, NULL},
        {FOOS, "gg:s/foo/foo/<CR>/bar/e<CR>gg:s\\&Q&<CR>gg0nr#",
            "one Q\ntwo ba#\nthree foo\nfour bar\nfive", ANYWHERE, NULL},
        {FOOS, ":s/foo/foo/<CR>n:s/t/t/<CR>gg:\\/d<CR>", "one foo\ntwo bar\nfour bar\nfive",
            ANYWHERE, NULL},
        {FOOS, ":s/foo/foo/<CR>gn<Esc>:s/o/o/<CR>gg:\\/d<CR>", FOOS, ANYWHERE,
            "E35: No previous regular expression"},
        {"axb", "/x<CR>:s/a/a/<CR>:s\\/Q/<CR>", "aQb", ANYWHERE, NULL},
        {"axb", "/x<CR>:s/a/a/<CR>:s \\?Q?<CR>", "aQb", ANYWHERE, NULL},
        {"axb", "/x<CR>:s/a/a/<CR>:s\\&Q&<CR>", "Qxb", ANYWHERE, NULL},
        {"axb\nz", "/x<CR>:s/a/a/<CR>:s\\/|/|d<CR>", "z", ANYWHERE, NULL},
        {"axb", ":%s \\x\\Q\\<CR>", "axb", ANYWHERE, e10}};
#undef FOOS
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// Checked against Neovim and Vim. The text is kept as it was written, so each `:&&` has a `~` of
/// its own, and an empty one is not there for a pattern.
static void a_tilde_is_the_text_of_each_time(void) {
    static const char e33[] = "E33: No previous substitute regular expression";
    static const commands_row rows[] = {
        {"abc\nabc\nabc\nabc", ":s/b/R/<CR>j:s/b/\\0~/<CR>j:&&<CR>j:&&<CR>",
            "aRc\nabRc\nabbRc\nabbbRc", ANYWHERE, NULL},
        {"abc\nabc\nabc", ":s/b/R/<CR>j:s/b/[~]/<CR>j&", "aRc\na[R]c\na[[R]]c", ANYWHERE, NULL},
        {"abc\nabc\nabc", ":s/b/R/<CR>j:s/b/[~]/<CR>j:~<CR>", "aRc\na[R]c\na[[R]]c", ANYWHERE,
            NULL},
        {"abc\nabc", ":s/b/R/<CR>u:s/b/[~]/<CR>ug&", "a[R]c\na[R]c", ANYWHERE, NULL},
        {"a~b", "/~<CR>x", "~b", ANYWHERE, NULL},
        {"abc\na~c", ":s/b/R/<CR>:s/R//<CR>j:s/~/X/<CR>", "ac\na~c", ANYWHERE, e33},
        {"abc\na~c", ":s/b//<CR>j:s/a\\|~/X/<CR>", "ac\na~c", ANYWHERE, e33},
        {"abc\na~c", ":s/b//<CR>j:s/[~]/X/<CR>", "ac\naXc", ANYWHERE, NULL},
        {"abc\nabc", ":s/b//<CR>j:s/b/[~]/<CR>", "ac\na[]c", ANYWHERE, NULL},
        {"cat\ncat", ":s~a~\\~~<CR>j:&&<CR>", "c~t\nc~t", ANYWHERE, NULL},
        {"cat", ":s&a&[\\&]&<CR>", "c[&]t", ANYWHERE, NULL},
        {"cat a", ":s=a=\\=1=<CR>", "c1t a", ANYWHERE, NULL},
        {"cat a", ":s=a=\\=1==g<CR>", "cat a", ANYWHERE, "E488: Trailing characters: =g"}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// Checked against Neovim, but for the last row: there the text goes to other columns.
static void a_block_starts_again_after_an_arrow(void) {
    static const commands_row rows[] = {
        {"one two XY\nthree four", "<C-v>jI<End>;<Esc>", "one two XY;\nthree four;", 10, NULL},
        {"one two XY\nthree four", "<C-v>jI<Right>b<Esc>", "obne two XY\ntbhree four", 1, NULL},
        {"one two XY\nthree four", "w<C-v>jI<C-Right>b<Esc>", "one two bXY\nthree fobur", 8, NULL},
        {"one two XY\nthree four", "w<C-v>jA<Home>b<Esc>", "bone two XY\nbthree four", 0, NULL},
        {"one two XY\nthree four", "w<C-v>j$A<Left>b<Esc>", "one two XbY\nthree foubr", 4, NULL},
        {"one two XY\nthree four", "w<C-v>j$A<Home>b<Esc>", "bone two XY\nthree four", 0, NULL},
        {"one two XY\nthree four", "w<C-v>jI<Right>b<Tab>c<Esc>", "one tb\tcwo XY\nthreeb\tc four",
            5, NULL},
        {"one two XY\nthree four", "w<C-v>jI<Right><Esc>", "one two XY\nthree four", 4, NULL},
        {"one two\nab\n\tx y", "<C-v>2jI<C-Right>b<Esc>", "one btwo\nab\n    b    x y", 4, NULL},
        {"one two\nabc\n\tx y", "w<C-v>2j$A<Left>b<Esc>", "one twbo\nabbc\n\tx by", ANYWHERE,
            NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// Each line gets what was typed, at the column where it was typed, and no piece of the first one.
/// In the last five Neovim writes a letter of that line, as in `thre e four`.
static void a_block_with_an_arrow_gets_only_what_was_typed(void) {
    static const commands_row rows[] = {{"abcdef ghi\nmnopqr stu", "l<C-v>jI<Right>xy<C-t>z<Esc>",
                                            "\tabxyzcdef ghi\nmnxyzopqr stu", ANYWHERE, NULL},
        {"abcdef ghi\nmnopqr stu", "l<C-v>jI<End>xy<C-t><Esc>", "\tabcdef ghixy\nmnopqr stuxy",
            ANYWHERE, NULL},
        {"abcdef ghi\nmnopqr stu", "l<C-v>jA<Home>x<C-t><Esc>", "\txabcdef ghi\n\txmnopqr stu",
            ANYWHERE, NULL},
        {"abcdef ghi\nmnopqr stu", "l<C-v>jI<Right><BS>x<Esc>", "axcdef ghi\nmnopqr stu", ANYWHERE,
            NULL},
        {"one two XY\nthree four", "w<C-v>jI<Left>b<Esc>", "oneb two XY\nthrbee four", 3, NULL},
        {"one two XY\nthree four", "w<C-v>jI<Home>b<Esc>", "bone two XY\nbthree four", 0, NULL},
        {"one two XY\nthree four", "w<C-v>jA<Right>b<Esc>", "one twbo XY\nthree bfour", ANYWHERE,
            NULL},
        {"one two XY\nthree four", "w<C-v>jc<Right>b<Esc>", "one wbo XY\nthre bfour", ANYWHERE,
            NULL},
        {"one two XY\nthree four", "w<C-v>jA<End>b<Esc>", "one two XYb\nthree fourb", ANYWHERE,
            NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// A key of a `:normal` that finds nothing ends that one, and the operator goes on, but not if
/// something was said. It is what a text object made with a mapping does when it finds nothing.
static void an_operator_goes_on_after_a_normal_that_fails(void) {
    static const commands_row rows[] = {
        {"one two\nfoo bar\nbaz one", "w:onoremap in( :<lt>C-u>normal! f(vi(<lt>CR><CR>cin(z<Esc>",
            "one ztwo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "w:onoremap in( :<lt>C-u>normal! f(vi(<lt>CR><CR>cin(dd<Esc>",
            "one ddtwo\nfoo bar\nbaz one", 5, NULL},
        {"one two\nfoo bar\nbaz one", "w:onoremap in( :<lt>C-u>normal! f(vi(<lt>CR><CR>din(x",
            "one wo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one",
            "w:onoremap in( :<lt>C-u>normal! f(vi(<lt>CR><CR>cin(z<Esc>j.",
            "one ztwo\nfoo zbar\nbaz one", 13, NULL},
        {"one two\nfoo bar\nbaz one", "w:onoremap in( :<lt>C-u>normal! f(vi(<lt>CR><CR>yin(P",
            "one two\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "w:onoremap in( :<lt>C-u>normal! f(vi(<lt>CR><CR>2cin(z<Esc>",
            "one ztwo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wc:normal! f(<CR>z<Esc>", "one ztwo\nfoo bar\nbaz one", 4,
            NULL},
        {"one two\nfoo bar\nbaz one", "wc:normal! jf(<CR>z<Esc>", "one zbar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! jf(<CR>", "one bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! f(j<CR>", "one two\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! vlf(<CR>", "one o\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! lf(<CR>", "one wo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! lf(<CR>j0.", "one wo\noo bar\nbaz one", 7, NULL},
        {"one two\nfoo bar\nbaz one", "wgU:normal! 2lf(<CR>j0.", "one TWo\nFOo bar\nbaz one", 8,
            NULL},
        {"one two\nfoo bar\nbaz one", "wc:s/q/z/<CR>z<Esc>", "one two\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wc:foo<CR>z<Esc>", "one two\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:1,2normal! lf(<CR>", "one oo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:g/o/normal! wf(<CR>", "one one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:foo\\<lt>CR><CR>", "one wo\nfoo bar\nbaz one",
            4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! wd<CR>", "one \nfoo bar\nbaz one", 3, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! @z<CR>", "one two\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wc:normal! l/zzz<CR>z<Esc>", "one zwo\nfoo bar\nbaz one", 4,
            NULL},
        {"one two\nfoo bar\nbaz one", "w:nnoremap Q c:normal! f(<lt>CR>zz<lt>Esc><CR>Q",
            "one zztwo\nfoo bar\nbaz one", 5, NULL},
        {"one two\nfoo bar\nbaz one", "wqac:normal! f(<CR>z<Esc>jq@a",
            "one ztwo\nfoo zbar\nbaz one", 22, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! lf(|foo<CR>", "one wo\nfoo bar\nbaz one", 4,
            NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! lci(<CR>", "one wo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wc:normal! ci(<CR>z<Esc>", "one ztwo\nfoo bar\nbaz one", 4,
            NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! 9l<CR>", "one o\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! 9j<CR>", "one one", 4, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// The same with other lines inside of the `:normal`, and with errors that are said.
static void an_operator_waits_for_all_of_a_normal(void) {
    static const commands_row rows[] = {{"one two\nfoo bar\nbaz one", "wyy:normal! f(<CR>P",
                                            "one two\none two\nfoo bar\nbaz one", 0, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:foo<C-v><CR><CR>", "one two\nfoo bar\nbaz one",
            5, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l/zzz<C-v><CR><CR>", "one two\nfoo bar\nbaz one",
            5, NULL},
        {"one two\nfoo bar\nbaz one", "wc:normal! l/zzz<C-v><CR><CR>z<Esc>",
            "one two\nfoo bar\nbaz one", 5, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:s/q/z/<C-v><CR><CR>",
            "one two\nfoo bar\nbaz one", 5, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l`k<CR>", "one two\nfoo bar\nbaz one", 5, NULL},
        {"one two\nfoo bar\nbaz one", "wc:normal! l`k<CR>z<Esc>", "one two\nfoo bar\nbaz one", 5,
            NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:foo<C-v><CR>l<CR>", "one two\nfoo bar\nbaz one",
            5, NULL},
        {"one two\nfoo bar\nbaz one", "wd:g/o/foo<CR>", "one two\nfoo bar\nbaz one", 0, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:g/zz/d<C-v><CR><CR>",
            "one wo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l@z<CR>", "one wo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l@y<CR>", "one wo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:.,+1normal! l`k<CR>", "one two\nfoo bar\nbaz one", 9,
            NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l`k|foo<CR>", "one two\nfoo bar\nbaz one", 5,
            NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! lf(<CR>u", "one two\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "w:nnoremap f( 2l<CR>d:normal lf(<CR>",
            "one o\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l*9999n<CR>", "one two\nfoo bar\nbaz one", 4,
            NULL},
        {"one two\nfoo bar\nbaz one", "w<C-v>j:normal! lf(<CR>d", "one two\nfoo bar\nbaz one", 9,
            NULL},
        {"one two\nfoo bar\nbaz one", "w>:normal! jf(<CR>", "\tone two\n\tfoo bar\nbaz one", 0,
            NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:noh<C-v><CR><CR>", "one wo\nfoo bar\nbaz one",
            4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! :3<C-v><CR><CR>", "one one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wc:normal! :s/t/xy/<C-v><CR>$<CR>z<Esc>",
            "one zo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:g/foo/s/o/0/<C-v><CR><CR>",
            "one \nf0o bar\nbaz one", 3, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! :normal! l<C-v><CR><CR>",
            "one wo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! :normal! lf(<C-v><CR>l<CR>",
            "one o\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wgU:normal! 2l:let @a=\"x\"<C-v><CR><CR>j0.",
            "one TWo\nFOo bar\nbaz one", 8, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:2<C-v><CR>f(<CR>", "one ar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wy:normal! l:noh<C-v><CR><CR>P",
            "one ttwo\nfoo bar\nbaz one", 4, NULL},
        {"one two\nfoo bar\nbaz one", "wd:normal! l:normal! f(<C-v><CR><CR>",
            "one wo\nfoo bar\nbaz one", 4, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// It is the last pattern from then on, with its flags, but `~` is the text of before.
static void a_refused_pattern_is_remembered(void) {
    static const commands_row rows[] = {
        {"foo bar foo", "/foo<CR>:s/[z-a]/X/<CR>:<Esc>n", "foo bar foo", 8, NULL},
        {"foo bar foo", "/foo<CR>:g/[z-a]/d<CR>:<Esc>n", "foo bar foo", 8, NULL},
        {"foo bar foo", ":s/foo/Z/<CR>:s/[z-a]/X/<CR>:s/bar/~/<CR>", "Z Z foo", 0, NULL},
        {"foo bar foo", ":s/foo/Z/<CR>:s/[z-a]/X/g<CR>:s/o/~/&<CR>", "Z bar fZZ", 0, NULL},
        {"foo bar foo", "/foo<CR>:s/bar/X/x<CR>:<Esc>n", "foo bar foo", 0, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// The line starts with a blank that has a mark over it, and the cursor is on both.
static void a_loose_mark_is_of_the_blank_before(void) {
    static const commands_row rows[] = {{"one\n  \xCC\x81z o", ":d<CR>x", " z o", 1, NULL},
        {"one\n  \xCC\x81z o", "j$z.x", "one\n z o", 5, NULL},
        {"one\n  \xCC\x81z o", "j$:ka<CR>:s/o/-/<CR>x", "one\n z -", 5, NULL},
        {"one\n \xCC\x81", ":d<CR>x", "", 0, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

static void the_blanks_of_enter_are_not_of_the_line_of_undo(void) {
    static const commands_row rows[] = {{"\tone\ntwo", "o<Esc>U", "\tone\n\ntwo", 5, NULL},
        {"\tone\ntwo", "O<Esc>U", "\n\tone\ntwo", 0, NULL},
        {"\tone\ntwo", "o<Esc>jU", "\tone\n\ntwo", 8, NULL},
        {"\tone\ntwo", "oab<Esc>o<Esc>kU", "\tone\n\tab\n\ntwo", 6, NULL},
        {"\tone\ntwo", "ox<Esc>U", "\tone\n\t\ntwo", 5, NULL},
        {"\tone\ntwo", "o<C-t><Esc>U", "\tone\n\t\ntwo", 5, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// The last `:s` had no line to go to, and the ones before it changed something.
static void a_global_that_fails_ends_at_a_letter(void) {
    static const commands_row rows[] = {{"a\n\tb c", ":g/^/.,+1s/b/x/<CR>", "a\n\tx c", 3, NULL},
        {"a\n\tb c\n\td", ":g/^/+1s/b/x/<CR>", "a\n\tx c\n\td", 8, NULL},
        {"a\n\tb\n\tc", ":v/two/+1s/\\n/Z\\r/<CR>", "a\n\tbZ\n\tc", 7, NULL},
        {"a\n\tb c", ":g/^/+1s/z/x/<CR>", "a\n\tb c", 2, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// There is no line to take away, so the registers stay. After an `x` there is one.
static void a_text_without_lines_leaves_the_registers(void) {
    static const commands_row rows[] = {{"", ":let @\"=\"z\"<CR>ddp", "z", 0, NULL},
        {"", ":let @\"=\"z\"<CR>ccx<Esc>p", "xz", 1, NULL},
        {"", ":let @\"=\"z\"<CR><C-v>cx<Esc>p", "xz", 1, NULL},
        {"", ":let @\"=\"z\"<CR>:d<CR>p", "z", 0, NULL},
        {"", ":let @\"=\"z\"<CR>dGp", "z", 0, NULL},
        {"", ":let @a=\"z\"<CR>\"add\"ap", "z", 0, NULL},
        {"a", ":let @\"=\"z\"<CR>ddddp", "\na", 1, NULL},
        // It has none again after an undo or a redo that leaves it so.
        {"abc", "ddix<Esc>uddp", "\nabc", 1, NULL}, {"abc", "ddu<C-r>ddp", "\nabc", 1, NULL},
        {"abc", "ddSab<Esc>u.p", "ab\nabc", 3, NULL}, {"", "ix<Esc>uyyddp", "\n", 1, NULL},
        {"abc", "xxxix<Esc>uddp", "\n", 1, NULL}, {"a", ":let @\"=\"z\"<CR>xddp", "\n", 1, NULL}};
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(undo_of_a_range_leaves_the_cursor),
        TEST_CASE(a_match_over_lines_is_not_found_again_inside),
        TEST_CASE(a_global_over_lines_goes_line_by_line),
        TEST_CASE(only_one_line_break_is_the_end_of_the_text),
        TEST_CASE(an_option_that_moves_letters_measures_the_column),
        TEST_CASE(an_option_has_limits), TEST_CASE(a_large_option_ends_nothing),
        TEST_CASE(ctrl_r_has_a_second_key),
        TEST_CASE(a_pattern_that_takes_too_long_changes_nothing),
        TEST_CASE(sort_takes_out_only_whole_lines), TEST_CASE(a_search_goes_on_with_its_offset),
        TEST_CASE(an_offset_may_be_in_lines), TEST_CASE(an_offset_stays_for_the_next_searches),
        TEST_CASE(marks_go_with_the_lines_of_m), TEST_CASE(marks_come_back_with_the_undo_of_m),
        TEST_CASE(a_part_has_the_matches_of_the_whole),
        TEST_CASE(a_look_at_the_matches_says_nothing), TEST_CASE(a_substitution_is_a_jump),
        TEST_CASE(a_global_is_one_jump), TEST_CASE(a_change_sets_its_marks),
        TEST_CASE(a_change_of_many_lines_sets_its_marks),
        TEST_CASE(a_motion_starts_the_marks_of_a_shift), TEST_CASE(marks_stay_in_the_line),
        TEST_CASE(marks_around_the_cursor), TEST_CASE(the_column_of_j_after_a_line),
        TEST_CASE(small_things_of_a_line), TEST_CASE(what_goes_after_a_range_is_skipped),
        TEST_CASE(a_comment_ends_a_command), TEST_CASE(small_things_of_the_keys),
        TEST_CASE(a_normal_goes_over_the_numbers_of_the_lines),
        TEST_CASE(the_end_of_the_text_stays), TEST_CASE(the_empty_line_at_the_end_may_be_named),
        TEST_CASE(an_empty_line_is_left_by_a_global),
        TEST_CASE(a_mapping_calls_one_with_the_same_first_key),
        TEST_CASE(an_empty_line_has_no_number_to_miss), TEST_CASE(a_bar_ends_a_mapping),
        TEST_CASE(a_bar_ends_every_mapping_command), TEST_CASE(each_alternative_has_its_own_cut),
        TEST_CASE(a_match_after_a_cut_is_seen), TEST_CASE(a_class_with_a_backslash_and_no_number),
        TEST_CASE(quotes_again_after_a_letter_of_two_bytes),
        TEST_CASE(a_cut_that_is_only_looked_at_cuts_nothing),
        TEST_CASE(a_global_goes_with_edits_among_its_lines), TEST_CASE(a_class_is_not_a_capital),
        TEST_CASE(sort_sees_the_sign_of_a_number), TEST_CASE(a_command_says_what_it_does_not_take),
        TEST_CASE(nobody_goes_to_the_number_of_a_change), TEST_CASE(every_option_shows_something),
        TEST_CASE(what_is_added_to_a_pattern_stays_in_the_text),
        TEST_CASE(the_letters_of_one_case_are_not_only_of_ascii),
        TEST_CASE(a_search_says_which_end_it_hit), TEST_CASE(a_sort_reads_only_one_number),
        TEST_CASE(an_option_that_moves_the_columns_is_told),
        TEST_CASE(whichwrap_has_the_arrows_and_the_tilde), TEST_CASE(silent_goes_before_a_command),
        TEST_CASE(a_word_ends_before_every_emoji), TEST_CASE(a_count_of_lines_is_said_as_vim),
        TEST_CASE(a_letter_has_the_simple_case), TEST_CASE(a_mapping_may_leave_the_line_open),
        TEST_CASE(a_global_keeps_the_blanks_of_its_command),
        TEST_CASE(a_mapping_may_end_in_a_blank), TEST_CASE(a_question_ends_where_it_asked),
        TEST_CASE(a_block_gives_its_rows_what_was_typed),
        TEST_CASE(a_short_line_of_a_block_waits_for_text),
        TEST_CASE(a_text_of_nothing_leaves_no_line), TEST_CASE(an_empty_line_is_no_text_of_nothing),
        TEST_CASE(a_place_of_a_pattern_may_be_repeated),
        TEST_CASE(a_mark_of_an_empty_line_stays_in_it),
        TEST_CASE(a_global_goes_to_the_line_that_was_joined),
        TEST_CASE(normal_leaves_an_area_open_for_the_next_line),
        TEST_CASE(delmarks_with_a_bang_takes_no_names),
        TEST_CASE(a_redo_goes_back_to_the_lines_of_its_command),
        TEST_CASE(a_mark_in_its_line_writes_the_small_register),
        TEST_CASE(undo_leaves_its_marks_in_its_lines),
        TEST_CASE(a_sign_inside_of_brackets_ends_no_pattern),
        TEST_CASE(a_dollar_before_the_case_is_the_end),
        TEST_CASE(a_letter_of_several_code_points_is_one),
        TEST_CASE(a_match_is_found_after_the_end_of_a_selected_line),
        TEST_CASE(the_next_command_starts_where_vim_does),
        TEST_CASE(a_value_is_read_whole_or_refused), TEST_CASE(a_value_ends_where_its_command_does),
        TEST_CASE(a_let_sets_the_leader), TEST_CASE(the_blanks_before_a_pattern_mean_nothing),
        TEST_CASE(a_key_of_two_parts_takes_both), TEST_CASE(a_ctrl_backslash_leaves_every_mode),
        TEST_CASE(a_block_starts_again_after_an_arrow),
        TEST_CASE(an_operator_goes_on_after_a_normal_that_fails),
        TEST_CASE(an_operator_waits_for_all_of_a_normal),
        TEST_CASE(a_block_with_an_arrow_gets_only_what_was_typed),
        TEST_CASE(a_tilde_is_the_last_replacement_that_is_a_text),
        TEST_CASE(a_backslash_takes_the_pattern_of_its_sign),
        TEST_CASE(a_tilde_is_the_text_of_each_time), TEST_CASE(a_refused_pattern_is_remembered),
        TEST_CASE(a_loose_mark_is_of_the_blank_before),
        TEST_CASE(the_blanks_of_enter_are_not_of_the_line_of_undo),
        TEST_CASE(a_global_that_fails_ends_at_a_letter), TEST_CASE(an_error_ends_a_global),
        TEST_CASE(a_text_without_lines_leaves_the_registers)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
