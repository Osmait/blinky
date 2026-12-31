// The cursor keys of an insert, row by row, as Neovim does them: CTRL-G `j` and `k`, which go to
// the column where the insert started, and Home and End with Control, which go to the ends of the
// text.
#include "test.h"
#include "vim_world.h"

#include <stddef.h>
#include <stdint.h>

#define CHECK_ROWS(rows) vim_world_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))

static void a_line_goes_to_the_column_of_the_start(void) {
    static const vim_row rows[] = {
        {"one\ntwo three\n\nsix seven", "wiX<C-g>jY<Esc>", "one\nXtwo three\nY\nsix seven", 15},
        {"one\ntwo three\n\nsix seven", "2liX<C-g>jY<C-g>jZ<Esc>", "onXe\ntwYo three\nZ\nsix seven",
            16},
        {"one\ntwo three\n\nsix seven", "2liX<C-g><Down>Y<C-g><C-j>Z<Esc>",
            "onXe\ntwYo three\nZ\nsix seven", 16},
        {"one\ntwo three\n\nsix seven", "4G4liab<C-g>kY<C-g>kZ<Esc>u.",
            "YZone\nabtwo three\nY\nsix abseven", 1},
        {"one\ntwo three\n\nsix seven", "4G4liab<C-g><Up>Y<C-g><C-k>Z<Esc>",
            "one\nZtwo three\nY\nsix abseven", 4},
        {"one\ntwo three\n\nsix seven", "iab<C-g>kY<Esc>", "abYone\ntwo three\n\nsix seven", 2},
        {"one\ntwo three\n\nsix seven", "4G4liab<C-g>jY<Esc>", "one\ntwo three\n\nsix abYseven",
            21},
        {"one\ntwo three\n\nsix seven", "2G3liab<Left><C-g>jY<Esc>",
            "one\ntwoab three\nY\nsix seven", 16},
        {"one\ntwo three\n\nsix seven", "1l3iab<C-g>jY<Esc>", "oabne\ntYwo three\n\nsix seven", 7},
        {"one\ntwo three\nabcdef\nsix seven", "1liab<C-g>jY<Esc>j.",
            "oabne\ntYwo three\naabbcdef\nsYix seven", 27},
        {"one\ntwo three\n\nsix seven", "2G3liX<C-g>j<Down>Y<Esc>", "one\ntwoX three\n\nsix Yseven",
            20},
        {"one\ntwo three\n\nsix seven", "2G3lRX<C-g>jY<Esc>", "one\ntwoXthree\nY\nsix seven", 14},
        {"one\ntwo three\n\nsix seven", "2G3liX<C-g>j<C-w>Y<Esc>", "one\ntwoX threeY\nsix seven",
            14},
        {"one\n\ttwo three\n\nsix seven", "2G3liXé<C-g>jY<C-g>jZ<Esc>",
            "one\n\ttwXéo three\nY\nZsix seven", 20},
        {"abcd\nabcd\nabcd\nabcd", "2G2l<C-v>jIX<C-g>jY<Esc>", "abcd\nabXcd\nabYcd\nabcd", 13},
        {"abcd\nabcd\nabcd\nabcd", "2G2loX<C-g>jY<Esc>", "abcd\nabcd\nX\nYabcd\nabcd", 12},
        {"abcd\nabcd\nabcd\nabcd", "2G2lAX<C-g>jY<C-g>kZ<Esc>u", "abcd\nabcdX\nabcdY\nabcd", 9},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<Left><Left><Left><C-g>jY<Esc>",
            "abcdeabfgh\nabcdeYfgh\nabcdefgh\nabcdefgh", 16},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<Home><C-g>jY<C-g>jZ<Esc>",
            "abcdeabfgh\nabcdeYfgh\nabcdeZfgh\nabcdefgh", 26},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<C-g>j<C-g>jY<Esc>",
            "abcdeabfgh\nabcdefgh\nabcdeYfgh\nabcdefgh", 25},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<C-g>j<Down>Y<Esc>",
            "abcdeabfgh\nabcdefgh\nabcdefgYh\nabcdefgh", 27},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<Down><C-g>jY<Esc>",
            "abcdeabfgh\nabcdefgh\nabcdeYfgh\nabcdefgh", 25},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<BS><BS><BS>x<C-g>jY<Esc>",
            "abcdxfgh\nabcdeYfgh\nabcdefgh\nabcdefgh", 14},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<C-g>uc<C-g>jY<Esc>",
            "abcdeabcfgh\nabcdefgYh\nabcdefgh\nabcdefgh", 19},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<C-o>h<C-g>jY<Esc>",
            "abcdeabfgh\nabcdefYgh\nabcdefgh\nabcdefgh", 17},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<C-o>h<C-g>jY<Esc>gg0.",
            "Yabcdeabfgh\nabcdefYgh\nabcdefgh\nabcdefgh", 0},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5liab<Left><C-g>jY<Esc>gg0.",
            "ababcdeabfgh\nYabcdeYfgh\nabcdefgh\nabcdefgh", 13},
        {"abcdefgh\nabcdefgh\nabcdefgh\nabcdefgh", "5lia<C-g>jY<Esc>uU",
            "abcdeafgh\nabcdefgh\nabcdefgh\nabcdefgh", 15},
        {"  abcdefgh\n  abcdefgh\nabcdefgh\nabcdefgh", "2lA<CR><C-g>jY<Esc>",
            "  abcdefgh\n\n  abcdefghY\nabcdefgh\nabcdefgh", 22},
        {"  abcdefgh\n  abcdefgh\nabcdefgh\nabcdefgh", "2lA<CR>x<C-g>jY<Esc>",
            "  abcdefgh\n  x\n  abcdefghY\nabcdefgh\nabcdefgh", 25},
        {"abcd\nabcd\nabcd\nabcd", "2G2l<C-v>jcX<C-g>kY<Esc>", "abYcd\nabXd\nabXd\nabcd", 2},
        {"abcd\nabcd\nabcd\nabcd", "2G2l<C-v>jcX<C-g>kY<Esc>j0.", "YabYcd\nXbXd\nXbXd\nabcd", 0},
        {"abcd\nabcd\nabcd\nabcd", "2G2lcwX<C-g>kY<Esc>jj0.", "abYcd\nYabX\nX\nabcd", 6},
        {"abcd\nabcd\nabcd\nabcd", "2G2lqaiX<C-g>kY<Esc>qG@a", "abYcd\nabXcd\nabYcd\nabXcd", 14},
        {"abcd\nabcd\nabcd\nabcd", "2G2liX<C-g>kY<Esc>`[", "abYcd\nabXcd\nabcd\nabcd", 2},
        {"abcd\nabcd\nabcd\nabcd", "2G2liX<C-g>k<Esc>`^", "abcd\nabXcd\nabcd\nabcd", 2},
        {"abcd\nabcd\nabcd\nabcd", "2G2liX<C-g>x<Esc>", "abcd\nabXcd\nabcd\nabcd", 7},
        {"abcd\nabcd\nabcd\nabcd", "2G2liX<Left><C-g>uY<Esc>u", "abcd\nabXcd\nabcd\nabcd", 7},
        {"a日本cd\nabcdefg", "2G2lgg3lix<C-g>jY<Esc>", "a日本cxd\nabcdefYg", 17},
        {"abcd\nabcd\nabcd\nabcd", "2G2lRXYZW<C-g>kQ<BS><BS><Esc>", "abcd\nabXYZW\nabcd\nabcd", 0},
    };
    CHECK_ROWS(rows);
}

/// `.` does not type them again, as they are a jump.
static void with_control_they_go_to_the_ends_of_the_text(void) {
    static const vim_row rows[] = {
        {"one\ntwo three\n\nsix seven", "2G2liX<C-Home>Y<Esc>k", "Yone\ntwXo three\n\nsix seven",
            0},
        {"one\ntwo three\n\nsix seven", "2G2liX<C-End>Y<Esc>u", "one\ntwXo three\n\nsix seven", 24},
        {"one\ntwo three\n\nsix seven", "2G2liX<C-End>Y<Esc>gg0.", "Yone\ntwXo three\n\nsix sevenY",
            0},
        {"one\ntwo three\n\nsix seven", "2G2liX<C-Home>Y<Esc>G.", "Yone\ntwXo three\n\nYsix seven",
            17},
        {"one\ntwo three\n\nsix seven", "i<C-Home>Y<Esc>", "Yone\ntwo three\n\nsix seven", 0},
        {"one\ntwo three\n\nsix seven", "2G3li<C-End><Up>Y<Esc>", "one\ntwo three\nY\nsix seven",
            14},
        {"one\ntwo three\n\nsix seven", "2G3li<C-End><Up><Up>Y<Esc>",
            "one\ntwo threeY\n\nsix seven", 13},
        {"  abcdefgh\n  abcdefgh\nabcdefgh\nabcdefgh", "2lA<CR><C-Home>Y<Esc>",
            "Y  abcdefgh\n\n  abcdefgh\nabcdefgh\nabcdefgh", 0},
        {"  abcdefgh\n  abcdefgh\nabcdefgh\nabcdefgh", "2lA<CR><C-End>Y<Esc>",
            "  abcdefgh\n\n  abcdefgh\nabcdefgh\nabcdefghY", 40},
        {"  abcdefgh\n  abcdefgh\nabcdefgh\n  abcdefgh", "2lGA<CR><C-End>Y<Esc>",
            "  abcdefgh\n  abcdefgh\nabcdefgh\n  abcdefgh\n  Y", 44},
        {"  abcdefgh\n  abcdefgh\nabcdefgh\nabcdefgh", "2liX<S-Home>Y<S-End>Z<Esc>",
            "Y  XabcdefghZ\n  abcdefgh\nabcdefgh\nabcdefgh", 12},
        {"  abcdefgh\n  abcdefgh\nabcdefgh\nabcdefgh", "2liX<S-Home>Y<S-End>Z<Esc>j.",
            "Y  XabcdefghZ\nY  abcdefgXhZ\nabcdefgh\nabcdefgh", 26},
        {"abcd\nabcd\nabcd\nabcd", "2G2l2iX<C-End>Y<Esc>.", "abcd\nabXcd\nabcd\nabcdYY", 20},
        {"abcd\nabcd\nabcd\nabcd", "2G2l<C-v>jIX<C-End>Y<Esc>", "abcd\nabXcd\nabcd\nabcdY", 20},
        {"abcd\nabcd\nabcd\nabcd", "2G2l<C-v>jcX<C-Home>Y<Esc>", "Yabcd\nabXd\nabXd\nabcd", 0},
        {"abcd\nabcd\nabcd\nabcd", "2G2liX<C-End><Esc>k", "abcd\nabXcd\nabcd\nabcd", 14},
    };
    CHECK_ROWS(rows);
}

/// CTRL-G with `j` and `k` goes to the column where the insert started, also if the text before the
/// cursor was taken out since then, or a longer letter was replaced in Replace mode after the
/// insert of a block (#782). Neovim's answers.
static void where_it_started_may_be_no_more(void) {
    static const vim_row rows[] = {
        {"abé", "$<C-v>I<C-u><Insert><C-v>065c<Esc>", "Ac", 1},
        {"abé", "$<C-v>I<C-u><Insert>A<C-g>uB<Esc>", "AB", 1},
        {"abé", "$<C-v>I<C-u><Insert><C-v>065<C-g>jc<Esc>", "Ac", 1},
        {"abéé\nxyzw", "$<C-v>I<C-u><Insert>A<Esc>`[iQ<Esc>", "QA\nxyzw", 0},
        {"abé\nxyzw", "$<C-v>I<C-u><Insert><C-v>065<Esc>`[iQ<Esc>", "QA\nxyzw", 0},
        {"A\nabé\nxyzw", "yljj$<C-v>I<C-u><Insert><C-r>0<C-r>0<C-g>jc<Esc>", "A\nabé\nAAc", 9},
        {"abcdef\nabcdefgh", "1lA<Left><BS><C-g>jX<Esc>", "abcdf\nabcdeXfgh", 11},
        {"abcdef\nabcdefgh", "1lA<Left><BS><BS><C-g>jX<Esc>", "abcf\nabcdXefgh", 9},
        {"abcdef\nabcdefgh", "1l$i<Left><Left><BS><BS><C-g>jX<Esc>", "adef\nabcXdefgh", 8},
        {"abcdefgh\ncdef", "2G1lA<Left><Del><C-g>kX<Esc>", "abcXdefgh\ncde", 3},
        {"abcdefgh\ncdef", "2G1lA<Left><BS><C-g>kX<Esc>", "abcXdefgh\ncdf", 3},
        {"abcdef", "1lA<BS><C-g>jX<Esc>", "abcdeX", 5},
        {"abcdef\nabc", "2G1lA<BS><BS><BS><BS><BS><C-g>jX<Esc>", "abcdeX", 5},
        {"abcdef\nabc\nabcdefgh", "2G1lA<BS><BS><BS><BS><BS><C-g>jX<Esc>", "abcde\nabcdeXfgh", 11},
        {"abcdef\nabcdefgh", "1lAxy<C-u><C-g>jX<Esc>", "abcdef\nabcdefXgh", 13},
        {"abcdef\nabcdefgh", "1lAxy<C-u><C-u><C-g>jX<Esc>", "\nXabcdefgh", 1},
        {"abcdef\nabcdefgh\nabcdefgh", "1lA<BS><BS><CR><C-g>jX<Esc>", "abcd\n\nabcdXefgh\nabcdefgh",
            10},
        {"abcdef\nabcdefgh", "1lA<BS>xyz<BS><BS><BS><BS><C-g>jX<Esc>", "abcd\nabcdXefgh", 9},
    };
    CHECK_ROWS(rows);
}

/// An arrow takes away the indentation that nobody typed, and where the insert started goes with it
/// (#781). Neovim's answers.
static void where_it_started_goes_with_the_indentation(void) {
    static const vim_row rows[] = {
        {"a\n  b", "jcc<Up><C-g>jX<Esc>", "a\nX", 2},
        {"a\n  b\ncccccc", "jcc<Up><C-g>j<C-g>jX<Esc>", "a\n\nXcccccc", 3},
        {"a\n  b\ncccccc", "jo<Up><C-g>jX<Esc>", "a\n  b\nX\ncccccc", 6},
        {"a\n  b\ncccccc", "jo<Down><C-g>kX<Esc>", "a\n  b\nX\ncccccc", 6},
        {"a\n    b\ncccccc", "jA<CR><Down><C-g>kX<Esc>", "a\n    b\nX\ncccccc", 8},
        {"a\n    b\ncccccc", "jS<Down><C-g>k<C-g>kX<Esc>", "Xa\n\ncccccc", 0},
        {"dddddd\n    b\ncccccc", "jcc<Down><C-g>k<C-g>kX<Esc>", "Xdddddd\n\ncccccc", 0},
        {"dddddd\n    b\ncccccc", "jcc<Down>Z<C-g>k<C-g>kX<Esc>", "ddddXdd\n\nccccZcc", 4},
        {"dddddd\n    b\ncccccc", "jcc<Up>Z<C-w><C-g>j<C-g>jX<Esc>", "dddddd\n\nccccXcc", 12},
        {"dddddd\n    b\ncccccc", "jcc<Up><C-u>X<Esc>", "Xdd\n\ncccccc", 0},
        {"dddddd\n    b\ncccccc", "jcc<Up><C-g>j<C-u>X<Esc>", "ddddddX\ncccccc", 6},
        {"dddddd\n    b\ncccccc", "jcc<Up><C-g>jX<C-w><C-w>Y<Esc>", "ddddddY\ncccccc", 6},
        {"dddddd\n    b\ncccccc", "jcc<End><C-g>jX<Esc>", "dddddd\n    \nccccXcc", 16},
        {"dddddd\n    b\ncccccc", "jcc<C-Home><C-g>j<C-g>jX<Esc>", "dddddd\n\nXcccccc", 8},
        {"dddddd\n    b\ncccccc", "jcc<C-End><C-g>k<C-g>kX<Esc>", "Xdddddd\n\ncccccc", 0},
    };
    CHECK_ROWS(rows);
}

/// After an arrow the lines of a block that are shorter stay out, once and also if the text has to
/// wait for room. Neovim's answers.
static void a_short_line_of_a_block_stays_out(void) {
    static const vim_row rows[] = {
        {"aaaaaa\nbb\ncccccc", "<C-v>2jI<End>x<Esc>", "aaaaaax\nbb\nccccccx", 6},
        {"aaaaaa\nbb\ncccccc", "<C-v>2jI<End>xy<BS><Esc>", "aaaaaax\nbb\nccccccx", 6},
        {"aaaa\nb\ncccc\n\ndddd", "<C-v>4jI<Right><Right>xy<Esc>", "aaxyaa\nb\nccxycc\n\nddxydd",
            2},
    };
    CHECK_ROWS(rows);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_line_goes_to_the_column_of_the_start),
        TEST_CASE(with_control_they_go_to_the_ends_of_the_text),
        TEST_CASE(where_it_started_may_be_no_more),
        TEST_CASE(where_it_started_goes_with_the_indentation),
        TEST_CASE(a_short_line_of_a_block_stays_out)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
