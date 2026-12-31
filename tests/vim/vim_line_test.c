// The line of `:` and of a search: what runs it, how its pattern and its keys are read, and what is
// kept of it, row by row, as Neovim 0.13 does it.
#include "test.h"
#include "vim_world.h"

#include <stddef.h>
#include <stdint.h>

/// An `<Esc>` that a mapping, a macro or a `:normal` types in the line of a `:` or of a search runs
/// that line. Only who types it leaves. The answers are of Neovim 0.13.
static void an_escape_that_nobody_types_runs_the_line(void) {
    static const vim_row rows[] = {
        {"one two\nfoo bar", ":nmap Q :d<lt>Esc><CR>Q", "foo bar", 0},
        {"one two\nfoo bar", ":nnoremap Q :d<lt>Esc><CR>Q", "foo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>Esc>x<CR>Q", "oo bar", 0},
        {"one two\nfoo bar", ":cmap Q <lt>Esc><CR>:dQ", "foo bar", 0},
        {"one two\nfoo bar", ":cnoremap Q <lt>Esc><CR>:dQx", "oo bar", 0},
        {"one two\nfoo bar", ":cmap Q d<lt>Esc>x<CR>:Q", "oo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>C-c><CR>Qx", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>C-c>x<CR>Q", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q /foo<lt>Esc><CR>Q", "one two\nfoo bar", 8},
        {"one two\nfoo bar", ":nmap Q /foo<lt>Esc>x<CR>Q", "one two\noo bar", 8},
        {"one two\nfoo bar", ":nmap Q d/foo<lt>Esc>x<CR>Q", "oo bar", 0},
        {"one two\nfoo bar", ":normal :d<C-v><Esc>x<CR>", "oo bar", 0},
        {"one two\nfoo bar", ":normal :d<CR>", "one two\nfoo bar", 0},
        {"one two\nfoo bar", ":imap Q <lt>C-o>:d<lt>Esc>x<CR>iQ<Esc>", "xfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>C-[>x<CR>Q", "oo bar", 0},
        {"one two\nfoo bar", ":nmap Q :<lt>Esc>x<CR>Q", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :foo<lt>Esc>x<CR>Q", "one two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>Esc>x<CR>:normal Q<CR>", "oo bar", 0},
        {"one two\nfoo bar", ":d<Esc>x", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :<CR>Qd<Esc>x", "ne two\nfoo bar", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(an_escape_that_nobody_types_runs_the_line)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
