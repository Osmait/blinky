// The ends of an area, row by row, as Neovim does them: `go` up to a line break, and `` `< `` and
// `` `> `` after the text around them changes.
#include "test.h"
#include "vim_world.h"

#include <stddef.h>
#include <stdint.h>

#define CHECK_ROWS(rows) vim_world_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))

/// `go` counts the line breaks, and an area may end in one.
static void go_takes_an_area_to_a_line_break(void) {
    static const vim_row rows[] = {
        {"9\nend", "v2goA!<Esc>", "9!\nend", 1},
        {"9\nend", "v3god", "nd", 0},
        {"9\nend", "2go", "9\nend", 0},
        {"99\nend", "v3god", "end", 0},
        {"99\nend", "v3goyP", "99\n99\nend", 0},
        {"99\nend", "jlv3god", "99d", 2},
        {"99\nend", "v3go~", "99\nend", 0},
        {"99\nend", "v2god", "\nend", 0},
        {"99\nend", "l3goix<Esc>", "9x9\nend", 1},
        {"99\nend", "V3god", "end", 2},
        {"99\nend", "<C-v>3god", "\nend", 0},
    };
    CHECK_ROWS(rows);
}

/// They are a line and a column, as any mark.
static void the_last_area_keeps_its_columns(void) {
    static const vim_row rows[] = {
        {"one two\nab cd ef\nx", "wviw<Esc>IXY<Esc>gvd", "XYonwo\nab cd ef\nx", 4},
        {"one two\nab cd ef\nx", "wviw<Esc>0xgvd", "ne tab cd ef\nx", 4},
        {"one two\nab cd ef\nx", "wviw<Esc>0D`<lt>iZ<Esc>", "Z\nab cd ef\nx", 0},
        {"one two\nab cd ef\nx", "jwviw<Esc>ggJ`<lt>iZ<Esc>", "one two ab Zcd ef\nx", 11},
        {"one two\nab cd ef\nx", "jwviw<Esc>kddgvd", "ab  ef\nx", 3},
        {"one two\nab cd ef\nx", "jwviw<Esc>Jgvd", "one two\nab  ef x", 11},
        {"one two\nab cd ef\nx", "jwviw<Esc>Oa<Esc>gvd", "one two\na\nab  ef\nx", 13},
        {"one two\nab cd ef\nx", "jwviw<Esc>:s/ab/abcde/<CR>gvd", "one two\nabc cd ef\nx", 11},
        {"one two\nab cd ef\nx", "jwvjhyIQQ<Esc>gvd", "one two\nQQa", 10},
        {"one two\nab cd ef\nx", "jwviwovd0iX<Esc>`>iZ<Esc>", "one two\nXcd Zef\nx", 12},
        {"one two\nab cd ef\nx", "wviw<Esc>0ia<CR>b<Esc>gvd", "abone two\nab cd ef\nx", 1},
        {"one two\nab cd ef\nx", "wviw<Esc>IXY<Esc>ugvd", "one \nab cd ef\nx", 3},
        {"one two\nab cd ef\nx", "wviw<Esc>IXY<Esc>:'<lt>,'>d<CR>", "ab cd ef\nx", 0},
        {"one two\nab cd ef\nx", "jw<C-v>jl<Esc>0iWW<Esc>gvd", "one two\nad ef\nW", 9},
    };
    CHECK_ROWS(rows);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(go_takes_an_area_to_a_line_break), TEST_CASE(the_last_area_keeps_its_columns)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
