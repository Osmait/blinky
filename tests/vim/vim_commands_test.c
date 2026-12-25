// What the commands of `:` and the searches do, row by row, as Neovim does it.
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
        {"a\nb\na\nb", ":g/a\\%x0a/s//-/<CR>", "-b\n-b", ANYWHERE, ""},
        {"a\nb\na\nb", ":g/a[\\n]/s//-/<CR>", "-b\n-b", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

/// The last line has an end too, but after it there is no other line.
static void only_one_line_break_is_the_end_of_the_text(void) {
    static const commands_row rows[] = {
        {"a\nb", ":%s/\\n\\n/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\n\\{3,}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"x\ny\n", ":%s/\\n\\n\\n\\+/\\r\\r/g<CR>", "x\ny\n", ANYWHERE, "E486"},
        {"a\n\n\n\nb\nc\n", ":%s/\\n\\{3,}/\\r\\r/g<CR>", "a\n\nb\nc\n", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\{3,}/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\n\\n\\+/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\{3,}/\\r\\r/n<CR>", "a\n\n\n\nb", ANYWHERE,
            "2 matches on 2 lines"},
        {"a\n\nb", ":g/\\n\\n/d<CR>", "\nb", ANYWHERE, ""},
        {"a\n\nb", ":g/\\n\\n/normal Ax<CR>", "ax\n\nb", ANYWHERE, ""},
        {"a\nb", ":%s/\\n/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\n*/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\+/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/b\\n/-/g<CR>", "a\n-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\{2}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\n\nb\n", ":%s/\\n\\{2}/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\n\\{-2,}/-/<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\nb", ":%s/\\(\\n\\)\\{2,}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\n\nb\n", ":%s/\\(\\n\\)\\{2,}/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\(\\n\\)\\{1,}/-/g<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", ":%s/\\%(\\%(\\n\\)\\{2}\\)\\{2}/-/g<CR>", "a\nb", ANYWHERE, "E486"},
        {"a\n\n\nb\n\n\n", ":%s/\\%(\\%(\\n\\)\\{2}\\)\\{2}/-/g<CR>", "a\n\n\nb-", ANYWHERE, ""},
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
        {"a\n", ":%s/\\n\\n/-/<CR>", "a-", ANYWHERE, ""},
        {"\n", ":%s/\\n/-/<CR>", "--", ANYWHERE, ""},
        {"a\nb", ":%s/\\n.*\\&\\n\\n\\=/-/<CR>", "a-b-", ANYWHERE, ""},
        {"a\nb", "/\\n\\n<CR>", "a\nb", 0, "E486"},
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

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_match_over_lines_is_not_found_again_inside),
        TEST_CASE(a_global_over_lines_goes_line_by_line),
        TEST_CASE(only_one_line_break_is_the_end_of_the_text), TEST_CASE(an_option_has_limits),
        TEST_CASE(a_large_option_ends_nothing)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
