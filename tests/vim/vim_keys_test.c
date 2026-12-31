// What Vim does with some keys, that the recorded cases do not have. Each table was compared with
// Neovim 0.13 and Vim 9.2. Where they are not the same, its comment says which one it is.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct typed_case {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
} typed_case;

static void check_typed(const typed_case *cases, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(cases[index].text), 0, (vim_world_size){0});
        world.gives_room = true; // And it answers the commands that are not here.
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, cases[index].cursor);
        vim_world_close(&world);
    }
}

/// The keys of the area are typed again, and a count before `.` is of the first of them: with more
/// lines than there are, it fails. As Neovim 0.13. Vim takes an area as large.
static void a_change_of_an_area_is_done_again(void) {
    static const typed_case cases[] = {
        {"abc abc abc", "viwrxw.", "xxx xxx abc", 4},
        {"- a\n- b\n- c\n- d", "<C-v>jr*jj.", "* a\n* b\n* c\n* d", 8},
        {"1\n1\n1\n1", "Vj<C-a>.", "3\n3\n1\n1", 0},
        {"1\n1\n1\n1", "Vj3<C-a>.", "7\n7\n1\n1", 0},
        {"1\n1\n1\n1", "Vj3<C-a>2.", "4\n4\n1\n1", 6},
        {"1\n1\n1\n1\n1\n1", "Vj2g<C-a>jj.", "3\n5\n3\n5\n1\n1", 4},
        {"1\n1\n1\n1\n1\n1", "Vj2<C-x>jj5.", "-1\n-1\n1\n1\n1\n1", 12},
        {"aaa bbb ccc ddd", "yiwwviwpw.", "aaa aaa bbb ddd", 10},
        {"aaa bbb ccc ddd", "yiwwviwPw.", "aaa aaa aaa ddd", 10},
        {"aaa\nbbb\nccc\nddd\neee", "yyjVpj.", "aaa\naaa\nbbb\nddd\neee", 8},
        {"aaa\nbbb\nccc\nddd\neee", "yyjVjpk.", "bbb\nccc\nddd\neee", 0},
        {"aaa bbb ccc ddd", "yiwwviw2pw.", "aaa aaaaaa bbbbbb ddd", 16},
        {"aaa bbb ccc ddd", "yiwwviwpw3.", "aaa aaa ccc ddd", 14},
        {"aaa bbb ccc ddd", "yiwwviwpwu.", "aaa bbb ccc ddd", 6},
        {"abcd\nabcd\nabcd\nabcd", "yl<C-v>jlpjj.", "acd\nacd\nabcd\nabcd", 8},
        {"abcd\nabcd\nabcd\nabcd", "<C-v>jlrxjj.", "xxcd\nxxcd\nxxcd\nxxcd", 10},
        {"abcd\nabcd\nabcd\nabcd", "Vrxj.", "xxxx\nxxxx\nabcd\nabcd", 5},
        {"a\nb\nc\nd\ne\nf", "Vj>jj3.", "\ta\n\tb\nc\nd\ne\nf", 12},
        {"a\nb\nc\nd\ne\nf", "Vj>jj3..", "\ta\n\tb\nc\nd\ne\nf", 12},
        {"a\nb\nc\nd\ne\nf", "Vjdj2.", "c\nd\ne\nf", 6},
        {"a\nb\nc\nd\ne\nf\ng\nh", "VjJj3.", "a b\nc\nd\ne\nf\ng\nh", 14},
        {"abc abc abc abc", "vl~w3.", "ABc ABC ABC abc", 4},
        {"abc abc abc abc", "vld3.", "bc abc", 0},
        {"aa\nbb\ncc\ndd\nee", "<C-v>jIx<Esc>jj3.", "xaa\nxbb\ncc\ndd\nee", 15},
        {"aa\nbb\ncc\ndd\nee", "<C-v>jAx<Esc>jj3.", "axa\nbxb\ncc\ndd\nee", 15},
        {"one two three", "viwA)<Esc>w.", "one) two) three", 8},
        {"one two three", "viwIab<Esc>w.", "ababone two three", 1},
        {"one two three", "viwI(<Esc>3.", "((one two three", 0},
        {"one two\nabc def", "VAx<Esc>.", "xxone two\nabc def", 0},
        {"one two\nabc def", "VIx<Esc>jw.", "xone two\nxabc def", 9},
        {"one two\nabc def", "wviwA)<Esc>G$.", "one two)\nabc def)", 16},
        {"one two\nabc def", "wv$A)<Esc>j0w.", "one tw)o\nabc de)f", 15},
        {"aa\nbb\ncc\ndd\nee", "<C-v>jcx<Esc>jj3.", "xa\nxb\ncc\ndd\nee", 13},
        {"abc abc abc abc", "vlcx<Esc>w3.", "xc x abc", 3},
        {"aaa bbb ccc ddd", "yiwwviwgpw.", "aaa aaa bbb ddd", 11},
        {"aa 1 1 1\nbb 1 1 1", "wv<C-a>w.", "aa 2 2 1\nbb 1 1 1", 5},
        {"aa 1 1 1\nbb 1 1 1", "wv<C-a>3.", "aa 3 1 1\nbb 1 1 1", 3},
        {"aa 1 1 1\nbb 1 1 1", "w<C-v>j<C-a>w.", "aa 2 2 1\nbb 2 2 1", 5},
        {"aa 1 1 1\nbb 1 1 1", "w<C-v>j4<C-a>w.", "aa 5 5 1\nbb 5 5 1", 5},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// To where `v`, `V` or CTRL-V was typed, as Neovim 0.13. Vim goes to the start of the area.
static void the_undo_of_a_put_goes_where_its_area_was_typed(void) {
    static const typed_case cases[] = {
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwwvjpu", "aaa bbb ccc ddd\nx y z\nhh ii", 4},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwjlVpu", "aaa bbb ccc ddd\nx y z\nhh ii", 17},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwlVjpu", "aaa bbb ccc ddd\nx y z\nhh ii", 1},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwwVjpu", "aaa bbb ccc ddd\nx y z\nhh ii", 4},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwjwVkpu", "aaa bbb ccc ddd\nx y z\nhh ii", 18},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiww<C-v>jlpu", "aaa bbb ccc ddd\nx y z\nhh ii", 4},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwjww<C-v>khpu", "aaa bbb ccc ddd\nx y z\nhh ii", 20},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwwviwopu", "aaa bbb ccc ddd\nx y z\nhh ii", 4},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yyjwviwpu", "aaa bbb ccc ddd\nx y z\nhh ii", 18},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yyjwVpu", "aaa bbb ccc ddd\nx y z\nhh ii", 18},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yyjwVPu", "aaa bbb ccc ddd\nx y z\nhh ii", 18},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "wlVjdu", "aaa bbb ccc ddd\nx y z\nhh ii", 5},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yyww<C-v>jpu", "aaa bbb ccc ddd\nx y z\nhh ii", 8},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yyGwVpu", "aaa bbb ccc ddd\nx y z\nhh ii", 25},
        {"aaa bbb ccc ddd\nx y z\nhh ii", "yiwGwviwpu", "aaa bbb ccc ddd\nx y z\nhh ii", 25},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Undo goes back to where the command was typed: where `v` was, or `:`, or the key of a mapping. A
/// redo does so too if something changed in that line or beside it, and if not it goes to the first
/// line that changed. As Neovim 0.13. In an insert, a step after a cursor key starts at the cursor.
static void an_undo_goes_where_the_command_was_typed(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "ldiwG0u", text, 1},
        {text, "wjdkG0u", text, 18},
        {text, "wjdkG0u<C-r>", "seven eight nine\nten eleven twelve", 4},
        {text, "wvjdG0u", text, 4},
        {text, "wvjdgg0u<C-r>", "one five six\nseven eight nine\nten eleven twelve", 4},
        {text, "jwVkdG0u", text, 19},
        {text, "wviwoU~G0u", "one TWO three\nfour five six\nseven eight nine\nten eleven twelve",
            4},
        {text, "wd<C-v>3$G0u", text, 4},
        {text, "wjdbG0u", text, 18},
        {text, "w3xG0uG0<C-r>", "one  three\nfour five six\nseven eight nine\nten eleven twelve",
            4},
        {text, "jwxj0x0xgg3ugg0<C-r>",
            "one two three\nfour ive six\nseven eight nine\nten eleven twelve", 19},
        {text, "wjoZ<Esc>gg0u", text, 18},
        {text, "wjoZ<Esc>gg0uG0<C-r>",
            "one two three\nfour five six\nZ\nseven eight nine\nten eleven twelve", 18},
        {text, "jwOZ<Esc>G0ugg0<C-r>",
            "one two three\nZ\nfour five six\nseven eight nine\nten eleven twelve", 14},
        {text, "wjddgg0ugg0<C-r>", "one two three\nseven eight nine\nten eleven twelve", 18},
        {text, "jjwddgg0ugg0<C-r>", "one two three\nfour five six\nten eleven twelve", 34},
        {text, "jjwdkgg0ugg0<C-r>", "one two three\nten eleven twelve", 14},
        {text, "wjJgg0uG0<C-r>", "one two three\nfour five six seven eight nine\nten eleven twelve",
            18},
        {text, "jwyyPG0uG0<C-r>",
            "one two three\nfour five six\nfour five six\nseven eight nine\nten eleven twelve", 19},
        {text, "wjyyGpgg0u", text, 49},
        {text, "wjA!<Esc>gg0uG0<C-r>",
            "one two three\nfour five six!\nseven eight nine\nten eleven twelve", 18},
        {text, "wjI!<Esc>G0u", text, 18},
        {text, "wjccZ<Esc>gg0u<C-r>", "one two three\nZ\nseven eight nine\nten eleven twelve", 14},
        {text, "jwcwZ<Esc>G0ujl.gg0u", text, 34},
        {text, "w>jG0uG0<C-r>",
            "\tone two three\n\tfour five six\nseven eight nine\nten eleven twelve", 4},
        {text, "jj:1,2s/o/X/<CR>gg0ugg0<C-r>",
            "Xne two three\nfXur five six\nseven eight nine\nten eleven twelve", 28},
        {text, "G$:1d<CR>gg0ugg0l<C-r>", "four five six\nseven eight nine\nten eleven twelve", 1},
        {text, "jw:g/o/s/e/X/<CR>gg0u", text, 19},
        {text, "jj$:1m$<CR>gg0ugg0<C-r>",
            "four five six\nseven eight nine\nten eleven twelve\none two three", 46},
        {text, "w:3,4m0<CR>G0uG0<C-r>",
            "seven eight nine\nten eleven twelve\none two three\nfour five six", 4},
        {text, "wd/five<CR>G0u", text, 4},
        {text, "wiab<Down>cd<Esc>G0uG0u", text, 4},
        {text, "wiab<Down>cd<Esc>G0uG0uG0<C-r>gg0<C-r>",
            "one abtwo three\nfour fcdive six\nseven eight nine\nten eleven twelve", 22},
        {text, "wiab<C-g>ucd<Esc>G0uG0u", text, 4},
        {text, "jwi<C-o>dbcd<Esc>gg0ugg0u", text, 19},
        {text, "wiab<C-o>gUkcd<Esc>gg0ugg0u", text, 4},
        {text, "jwiab<C-o>dkcd<Esc>gg0ugg0ugg0u", text, 19},
        {text, "jwA<C-o>x<Esc>gg0u", text, 19},
        {text, ":nnoremap Q jwx0x<CR>wQG0u", text, 4},
        {text, ":nnoremap Q wd<CR>jQwG0u", text, 14},
        {text, "qajxxqgg3l@aG0u", "one two three\nur five six\nseven eight nine\nten eleven twelve",
            3},
        {text, "jwxgg0u:s/e/X/<CR>u", text, 19},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A line that is cut changes itself, and one that is opened is after it.
static void a_redo_knows_the_line_that_was_cut(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "G:2s/f/\\r/<CR>u<C-r>",
            "one two three\n\nour five six\nseven eight nine\nten eleven twelve", 28},
        {text, "G:2s/i/\\r/<CR>u<C-r>",
            "one two three\nfour f\nve six\nseven eight nine\nten eleven twelve", 28},
        {text, "G:2s/x/\\r/<CR>u<C-r>",
            "one two three\nfour five si\n\nseven eight nine\nten eleven twelve", 28},
        {text, ":2s/i/\\r/<CR>u<C-r>",
            "one two three\nfour f\nve six\nseven eight nine\nten eleven twelve", 0},
        {text, ":2s/x/\\r/<CR>u<C-r>",
            "one two three\nfour five si\n\nseven eight nine\nten eleven twelve", 0},
        {text, "G:2s/$/\\r/<CR>u<C-r>",
            "one two three\nfour five six\n\nseven eight nine\nten eleven twelve", 29},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void an_undo_of_nothing_ends_what_types_it(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        // In a mapping, a macro and a `:normal`. The keys that a person types go on.
        {text, ":nnoremap Q ujx<CR>jQ", text, 14},
        {text, ":nnoremap Q <lt>C-r>jx<CR>jQ", text, 14},
        {text, "x:nnoremap Q 5ujx<CR>Q", text, 0},
        {text, "xx:nnoremap Q 2ujx<CR>Q",
            "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        {text, "xu:nnoremap Q 5<lt>C-r>jx<CR>Q",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "qqxujxq2@q", "one two three\nour five six\nseven eight nine\nen eleven twelve", 44},
        {text, "xxqqujxq5@q", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            44},
        {text, ":normal ujx<CR>", text, 0},
        {text, ":g/e/normal ux<CR>", text, 45},
        {text, "ujx", "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        {text, "5<C-r>jx", "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        // In a line of commands it is only a message.
        {text, ":undo|2d<CR>", "one two three\nseven eight nine\nten eleven twelve", 14},
        {text, ":redo|2d<CR>", "one two three\nseven eight nine\nten eleven twelve", 14},
        {text, ":nnoremap Q :undo<Bar>2d<lt>CR>x<CR>Q", text, 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Each step of it may wait for room, and it is one command until the last one: a CTRL-O and a jump
/// end with it. If there are fewer steps, what types it ends.
static void an_undo_with_a_count_is_one_command(void) {
    static const char text[] = "one\nend";
    static const typed_case cases[] = {
        {text, "Go-<Esc>Go-<Esc>i<C-o>2uZ<Esc>", "one\nZend", 4},
        {text, "Go-<Esc>Go-<Esc>i<C-o>9uZ<Esc>", "one\nZend", 4},
        {text, "Go-<Esc>Go-<Esc>i<C-o>2g-Z<Esc>", "one\nZend", 4},
        {text, "Go-<Esc>Go-<Esc>i<C-o>:earlier 2<CR>Z<Esc>", "one\nZend", 4},
        {text, "Go-<Esc>Go-<Esc>R<C-o>2uZ<Esc>", "one\nZnd", 4},
        {text, "Go-<Esc>Go-<Esc>uui<C-o>2<C-r>Z<Esc>", "one\nend\nZ-\n-", 8},
        {"\nend", "Go-<Esc>Go-<Esc>k2u''iZ<Esc>", "\nZend", 1},
        {"\nend", "Go-<Esc>Go-<Esc>kuu''iZ<Esc>", "Z\nend", 0},
        {text, "Go-<Esc>Go-<Esc>:normal 9ux<CR>", text, 4},
        {text, "Go-<Esc>Go-<Esc>:normal 9g-x<CR>", "one\nnd", 4},
        {text, "Go-<Esc>Go-<Esc>:nmap Q 9ux<CR>Q", text, 4},
        {text, "Go-<Esc>Go-<Esc>i<C-o>:normal 9ux<CR>Z<Esc>", "one\nZend", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// What a `:normal` changes after an undo is another step, which starts where that change does and
/// not where the line was typed.
static void a_change_after_an_undo_starts_there(void) {
    static const char text[] = "a\nb\nc\nd";
    static const typed_case cases[] = {
        {text, "GA-<Esc>gg:normal uAZ<CR>u", text, 6},
        {text, "GA-<Esc>gg:normal ux<CR>u", text, 6},
        {text, "GA-<Esc>gg:normal uAZ<CR>jyyp2u", text, 6},
        {text, "GA-<Esc>gg:normal uggAZ<CR>u", text, 0},
        {text, "GA-<Esc>gg:normal uggjAZ<CR>u", text, 2},
        {text, "GA-<Esc>gg:g/a/normal uAZ<CR>u", text, 6},
        {text, "GA-<Esc>gg:normal u:s/$/Z/<C-v><CR><CR>u", text, 6},
        {text, "GA-<Esc>gg:normal uk<CR>jx:undo|normal kAZ<CR>u", text, 4},
        {text, "jyyp:normal uAZ<CR>u", text, 2},
        {text, "jyyp:undo|s/$/Z/<CR>u", text, 2},
        {text, ":normal jAZ<CR>u", text, 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The undo is one line, so `g-` and `g+` go back and on as `u` and CTRL-R.
static void a_moment_is_a_number_of_steps(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "xxg-", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxg-g-g-x", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxg-g+x", " two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx5g-jx", "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        {text, "xxuug+5g+jx", "e two three\nour five six\nseven eight nine\nten eleven twelve", 12},
        {text, "xg-g+xg-ix<Esc>",
            "xne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "iab<Esc>xg-g-g+",
            "abone two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xiab<C-o>g-cd<Esc>",
            "cdne two three\nfour five six\nseven eight nine\nten eleven twelve", 1},
        {text, "xwma0xg-`ax", "ne wo three\nfour five six\nseven eight nine\nten eleven twelve", 3},
        {text, "yiwxxg-P", "nne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        // The keys do not end a mapping, as `u` does, and in an area or after an operator they are
        // none.
        {text, ":nnoremap Q 5g-jx<CR>xxQ",
            "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        {text, ":nnoremap Q g+jx<CR>xxQ",
            "e two three\nour five six\nseven eight nine\nten eleven twelve", 12},
        {text, "x:g/e/normal g-<CR>x",
            "one two three\nfour five six\nseven eight nine\nen eleven twelve", 45},
        {text, "xxlvlg-x", "ewo three\nfour five six\nseven eight nine\nten eleven twelve", 1},
        {text, "xddvg-d", "our five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxuvg+d", "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "dg-x", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        // The commands.
        {text, "xx:earlier<CR>jx",
            "ne two three\nour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xx:ea<CR>", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxu:lat<CR>", "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxuu:later 2<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earl1<CR>", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            0},
        {text, "xx:earlier  1  <CR>",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier 0<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxu:later 0<CR>",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier|later<CR>jx",
            "e two three\nour five six\nseven eight nine\nten eleven twelve", 12},
        {text, "xx:earlier 1|2d<CR>", "ne two three\nseven eight nine\nten eleven twelve", 13},
        {text, "xx:earlier 9|2d<CR>", "one two three\nseven eight nine\nten eleven twelve", 14},
        {text, "xx:later 9|2d<CR>", "e two three\nseven eight nine\nten eleven twelve", 12},
        {text, ":nnoremap Q :earlier 9<lt>CR>jx<CR>xxQ",
            "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        {text, ":g/e/earlier<CR>", text, 45},
        {text, "xx:earlier 1d<CR>", text, 0},
        {text, "xxuu:later 1h<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// What is not a number and a unit is refused, and the line ends there.
static void a_moment_that_is_not_one_is_refused(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "xx:earlier x|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier s|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier 1x|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier 1 s|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier 1ss|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier -1|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:earlier!|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xx:2earlier|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        // Neovim counts the times that the file was written. Here nobody knows them.
        {text, "xx:earlier 1f|2d<CR>",
            "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `j` and `k` go to the column of before `g-` and `:undo`, and after `u` to the one where it left
/// the cursor.
static void only_u_measures_the_column_again(void) {
    static const char text[] = "\n\nendend";
    static const typed_case cases[] = {
        {text, "G$xhukj", text, 7},
        {text, "G$xhg-kj", text, 5},
        {text, "G$xh:undo<CR>kj", text, 5},
        {text, "G$xh:earlier<CR>kj", text, 5},
        {text, "G$xhu<C-r>kj", "\n\nenden", 6},
        {text, "G$xhug+kj", "\n\nenden", 6},
        {text, "G$xhu:redo<CR>kj", "\n\nenden", 6},
        {text, "Gx$ggg-kj", text, 7},
        {text, "Gx$g-g-kj", text, 7},
        {text, "Gx$uukj", text, 2},
        {text, "Gx$g+kj", "\n\nndend", 6},
        {text, "Gx$<C-r>kj", "\n\nndend", 6},
        {text, "G$xgg:earlier 1d<CR>G", text, 6},
        // Far from where it was typed, a redo goes to that column too.
        {text, ":g/n/normal! A;<CR>g-g+", "\n\nendend;", 8},
        {text, ":g/n/normal! A;<CR>u<C-r>", "\n\nendend;", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `U` puts the last line that was changed back, and the next one brings the changes again.
static void big_u_puts_the_last_line_back(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "xxU", text, 0},
        {text, "xxUU", "e two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxUUU", text, 0},
        {text, "xwxjU", text, 0},
        {text, "xjxU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjxkkU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjwx0U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 18},
        {text, "xjwxwUx", "ne two three\nfour ive six\nseven eight nine\nten eleven twelve", 18},
        {text, "jwxxgg3Ux", "one two three\nfour ive six\nseven eight nine\nten eleven twelve", 19},
        {text, "xUu", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xUuu", text, 0},
        {text, "xxUuuu", text, 0},
        {text, "xxUu<C-r>", text, 0},
        {text, "U", text, 0},
        {text, "jU", text, 14},
        {text, "xxUj.", "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        {text, "xUp", "oone two three\nfour five six\nseven eight nine\nten eleven twelve", 1},
        {text, "yiwxxUP", "none two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxvU", "E two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxVU", "E TWO THREE\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, ":nnoremap Q Ujx<CR>Q", text, 0},
        {text, "x:nnoremap Q Ujx<CR>Q",
            "one two three\nour five six\nseven eight nine\nten eleven twelve", 14},
        {text, "x:normal Ux<CR>",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xxqaUq@ax", " two three\nfour five six\nseven eight nine\nten eleven twelve", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Where the marks, `u` and CTRL-R go after `U`.
static void big_u_is_a_change_as_the_others(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "xjxU`.x", "ne two three\nour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjwxxG0U`.x", "ne two three\nour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xjwxxG0U`[x", "ne two three\nfour ive six\nseven eight nine\nten eleven twelve",
            18},
        {text, "xjwxxG0U`]x", "ne two three\nfour ive six\nseven eight nine\nten eleven twelve",
            18},
        {text, "xjwxxG0UU`.x", "ne two three\nour ve six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjwmaxxU`ax", "ne two three\nfour ive six\nseven eight nine\nten eleven twelve",
            18},
        {text, "xjwmaD0U`ax", "ne two three\nfour ive six\nseven eight nine\nten eleven twelve",
            18},
        {text, "xjwxxUu`.x", "ne two three\nour ve six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjwxxUG0ux<C-r>", "ne two three\nfour e six\nseven eight nine\nten eleven twelve",
            18},
        {text, "xjwxx0UGku<C-r>",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjwxxUg-", "ne two three\nfour ve six\nseven eight nine\nten eleven twelve", 18},
        {text, "xjwxxU:earlier 2<CR>",
            "ne two three\nfour ive six\nseven eight nine\nten eleven twelve", 18},
        {text, "xjwcbZ<Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xjwlciwZ<Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            18},
        {text, "xjwlviwpU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 18},
        {text, "xjwlXU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 18},
        {text, "xjwlS<Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "x:2><CR>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "x:2d|1normal xU<CR>", "ne two three\nseven eight nine\nten eleven twelve", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A command of one line keeps it, and one of more leaves the one of before.
static void big_u_is_of_a_line_that_changed_alone(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "xjDU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjccab<Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xjcc<Esc>xU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xjrZU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xj~U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xj>>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjV>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjVj>U", "one two three\n\tfour five six\n\tseven eight nine\nten eleven twelve",
            0},
        {text, "xjgUUU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjgUjU", "one two three\nFOUR FIVE SIX\nSEVEN EIGHT NINE\nten eleven twelve", 0},
        {text, "xjVjrZU", "one two three\nZZZZZZZZZZZZZ\nZZZZZZZZZZZZZZZZ\nten eleven twelve", 0},
        {text, "xjvdU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjv$dU", "one two three\nseven eight nine\nten eleven twelve", 0},
        {text, "xjvjdU", "one two three\neven eight nine\nten eleven twelve", 0},
        {text, "xjJU", "one two three\nfour five six seven eight nine\nten eleven twelve", 0},
        {text, "xj:.,.+1j<CR>U", "one two three\nfour five six seven eight nine\nten eleven twelve",
            0},
        {text, "xj$xgJU", "ne two three\nfour five six\nten eleven twelve", 25},
        {text, "xjyypU",
            "one two three\nfour five six\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xjyyPU",
            "one two three\nfour five six\nfour five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xj$ylpU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 25},
        {text, "xjwyiwPU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 18},
        {text, "xj<C-v>jdU", "one two three\nour five six\neven eight nine\nten eleven twelve", 0},
        {text, "xj<C-v>ldU", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xj<C-v>jrZU", "one two three\nZour five six\nZeven eight nine\nten eleven twelve",
            0},
        {text, "xj:sort<CR>U", "one two three\nne two three\nseven eight nine\nten eleven twelve",
            0},
        {text, "xj:normal Ab<CR>U",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 25},
        {text, "x:%normal Ab<CR>U",
            "ne two threeb\nfour five sixb\nseven eight nineb\nten eleven twelve", 63},
        {text, "x:g/e/normal Ab<CR>U",
            "ne two threeb\nfour five sixb\nseven eight nineb\nten eleven twelve", 63},
        {text, "xj.jj.U", "ne two three\nour five six\nseven eight nine\nten eleven twelve", 43},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// It is forgotten when a line goes away or a new one opens.
static void big_u_forgets_the_line(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "xddU", "four five six\nseven eight nine\nten eleven twelve", 0},
        {text, "xjddU", "ne two three\nseven eight nine\nten eleven twelve", 13},
        {text, "xj:d<CR>U", "ne two three\nseven eight nine\nten eleven twelve", 13},
        {text, "xj:g/o/d<CR>U", "seven eight nine\nten eleven twelve", 0},
        {text, "xjVjdU", "ne two three\nten eleven twelve", 13},
        {text, "xj2ccZ<Esc>U", "ne two three\n\nten eleven twelve", 13},
        {text, "xj2S<Esc>U", "ne two three\n\nten eleven twelve", 13},
        {text, "xjcjZ<Esc>U", "ne two three\n\nten eleven twelve", 13},
        {text, "xjoZ<Esc>U", "ne two three\nfour five six\n\nseven eight nine\nten eleven twelve",
            27},
        {text, "xjOZ<Esc>U", "ne two three\n\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xj2oZ<Esc>U",
            "ne two three\nfour five six\nZ\nZ\nseven eight nine\nten eleven twelve", 29},
        {text, "xj2ob<Esc>xU",
            "ne two three\nfour five six\nb\nb\nseven eight nine\nten eleven twelve", 29},
        {text, "xj:t.<CR>U",
            "ne two three\nfour five six\nfour five six\nseven eight nine\nten eleven twelve", 27},
        {text, "xj:g/o/t.<CR>U",
            "ne two three\nne two three\nfour five six\nfour five six\nseven eight nine\nten "
            "eleven twelve",
            40},
        {text, "xj:m0<CR>U", "four five six\nne two three\nseven eight nine\nten eleven twelve", 0},
        {text, "xj:g/o/m0<CR>U", "four five six\nne two three\nseven eight nine\nten eleven twelve",
            0},
        {text, "xji<CR><Esc>U",
            "ne two three\n\nfour five six\nseven eight nine\nten eleven twelve", 14},
        {text, "xji<CR>cd<Esc>U",
            "ne two three\n\ncdfour five six\nseven eight nine\nten eleven twelve", 15},
        {text, "xj2ia<CR><Esc>U",
            "ne two three\na\na\nfour five six\nseven eight nine\nten eleven twelve", 17},
        {text, "xjddpU", "ne two three\nseven eight nine\nfour five six\nten eleven twelve", 30},
        {text, "xjyG:%d<CR>U", "", 0},
        {text, "xjxGddU", "ne two three\nour five six\nseven eight nine", 26},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// What is typed keeps a line once, and again after a cursor key.
static void big_u_of_an_insert(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, "xjiab<Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xjiab<C-u>c<Esc>U",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xji<Del><Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xjA<Del>x<Esc>U", "ne two three\nfour five six\nten eleven twelve", 25},
        {text, "xji<BS><BS>a<Esc>U", "ne two threafour five six\nfour five six\nten eleven twelve",
            26},
        {text, "xj0i<BS>a<Esc>U", "ne two threeafour five six\nfour five six\nten eleven twelve",
            27},
        {text, "xjRab<Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xji<CR>cd<Down>e<Esc>U",
            "ne two three\n\ncdfour five six\nseven eight nine\nten eleven twelve", 32},
        {text, "xjia<Down>e<Esc>U",
            "ne two three\nafour five six\nseven eight nine\nten eleven twelve", 29},
        {text, "xjia<C-o>xb<Esc>U",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xjia<C-o>jb<Esc>U",
            "ne two three\nafour five six\nseven eight nine\nten eleven twelve", 29},
        {text, "xjia<CR>b<C-o>xc<Esc>U",
            "ne two three\na\nbfour five six\nseven eight nine\nten eleven twelve", 16},
        {text, "xjcwab<Esc>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xj<C-v>jIab<Esc>U",
            "ne two three\nabfour five six\nseven eight nine\nten eleven twelve", 29},
        {text, "xj<C-v>jAab<Esc>U",
            "ne two three\nfabour five six\nseven eight nine\nten eleven twelve", 29},
        {text, "xj<C-v>jcab<Esc>U",
            "ne two three\nour five six\nabeven eight nine\nten eleven twelve", 13},
        {text, "xj<C-v>jIa<BS>b<Esc>U",
            "ne two three\nbfour five six\nseven eight nine\nten eleven twelve", 28},
        {text, "xj<C-v>jIa<Left>b<Esc>U",
            "ne two three\nbafour five six\nseven eight nine\nten eleven twelve", 29},
        {text, "xj<C-v>lIab<Esc>U",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A substitution keeps its first line, and each line of a `:g` is a command.
static void big_u_after_a_substitution(void) {
    static const char text[] = "one two three\nfour five six\nseven eight nine\nten eleven twelve";
    static const typed_case cases[] = {
        {text, ":s/e/a\\rb/g<CR>U",
            "ona\none two three\nba\nb\nfour five six\nseven eight nine\nten eleven twelve", 4},
        {text, "jx:1s/e/a\\rb/g<CR>U",
            "ona\nfour five six\nba\nb\nour five six\nseven eight nine\nten eleven twelve", 4},
        {text, ":1,2s/e/a\\rb/g<CR>U",
            "ona\none two three\nba\nb\nfour fiva\nb six\nseven eight nine\nten eleven twelve", 4},
        {text, "xj:s/f/Z/<CR>U", "ne two three\nfour five six\nseven eight nine\nten eleven twelve",
            13},
        {text, "xjxw:s/f/Z/|s/v/Y/<CR>U",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xj:s/zz/Z/e|s/v/Y/<CR>U",
            "ne two three\nfour five six\nseven eight nine\nten eleven twelve", 13},
        {text, "xG:%s/^/a/<CR>U",
            "one two three\nafour five six\naseven eight nine\naten eleven twelve", 0},
        {text, "x:%s/seven/a\\rb/<CR>U",
            "ne two three\nfour five six\na\nseven eight nine\nten eleven twelve", 29},
        {text, "xj:s/\\n//<CR>U", "one two three\nfour five sixseven eight nine\nten eleven twelve",
            0},
        {text, "xj:.,$s/e/Z/c<CR>yyyU",
            "ne two three\nfour five six\nsZven eight nine\ntZn eleven twelve", 13},
        {text, "xj:.,$s/e/Z/c<CR>nyyU",
            "ne two three\nfour five six\nseven eight nine\ntZn eleven twelve", 27},
        {text, "xj:.,$s/e/Z/c<CR>aU",
            "ne two three\nfour five six\nsZven eight nine\ntZn eleven twelve", 13},
        {text, "x3Gx1G:g/e/s//Z/<CR>U",
            "nZ two three\nfour fivZ six\nZven eight nine\nten eleven twelve", 43},
        {text, "x:g/e/s//a\\rb/<CR>U",
            "na\nb two three\nfour fiva\nb six\nsa\nbven eight nine\nta\nten eleven twelve", 53},
        {text, "x:g/ve/s//Z/<CR>U",
            "ne two three\nfour fiZ six\nseZn eight nine\nten eleven twelve", 42},
        {text, "x:g/five/s//a\\rb/<CR>U",
            "ne two three\nfour a\nfour five six\nseven eight nine\nten eleven twelve", 20},
        {text, "x:g/[os]/s/\\n/-/<CR>U", "ne two three-four five six\nseven eight nine", 27},
        {text, "x:g/[os]/s/e/\\r/|s/$/;/<CR>U",
            "n\n two three;\nfour fiv\n six;\ns\nseven eight nine\nten eleven twelve", 31},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// CTRL-G `u` in an insert, CTRL-V after `r`, `gr`, `gR` and `!`. Neovim has other keys of its own
/// for `gr`.
static void a_letter_may_be_made_with_control_v(void) {
    static const typed_case cases[] = {
        {"x", "aab<C-g>ucd<Esc>u", "xab", 2},
        {"x", "aab<C-g>ucd<Esc>.", "xabcdabcd", 8},
        {"x", "aab<C-g>ucd<Esc>uu", "x", 0},
        {"x", "aab<C-g>ucd<BS><BS><BS>e<Esc>", "xae", 2},
        {"x", "3aab<C-g>ucd<Esc>", "xabcdabcdabcd", 12},
        {"x", "3aab<C-g>ucd<Esc>u", "xab", 2},
        {"x", "aab<C-g>Ucd<Esc>.", "xabcdabcd", 8},
        {"abc", ":inoremap , ,<lt>C-g>u<CR>A,b,c<Esc>", "abc,b,c", 6},
        {"abc", ":inoremap , ,<lt>C-g>u<CR>A,b,c<Esc>u", "abc,b,", 5},
        {"abc", "r<C-v><Tab>", "\tbc", 0},
        {"abcd", "vlr<C-v>065", "AAcd", 0},
        {"abc", "r<C-v>u00e9l.", "ééc", 2},
        {"abc", "r<C-v>065l.", "AAc", 1},
        {"abc", "r<C-v>65l.", "AAc", 1},
        {"abc", "r<C-v>x41l.", "AAc", 1},
        {"abc", "r<C-v>xlx", "bc", 0},
        {"abc", "r<C-v>6xlx",
            "\x06"
            "c",
            1},
        {"abc", "r<C-v><Tab>l.", "\t\tc", 1},
        {"abc", "2r<C-v>066", "BBc", 1},
        {"abc", "grx", "xbc", 0},
        {"abc", "grxl.", "xxc", 1},
        {"abcd", "lgR12<Esc>", "a12d", 2},
        {"abcd", "lgR1<Esc>.", "a1cd", 1},
        {"one two", "!!<Esc>x", "ne two", 0},
        {"one two\nthree four", "!j<Esc>x", "ne two\nthree four", 0},
        {"one two\nthree four", "Vj!<Esc>x", "ne two\nthree four", 0},
        {"one two\nthree four", "j!k<Esc>x", "ne two\nthree four", 0},
        {"a\nb", "f<C-v>x", "\nb", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Vim writes a carriage return with `r`, CTRL-V and Enter, and with Enter over an area. No text
/// has one here, so each letter is a line break, as in an insert, and the cursor is on a letter.
static void a_carriage_return_over_a_letter_is_a_line_break(void) {
    static const typed_case cases[] = {
        {"abc", "r<C-v><CR>", "\nbc", 0},
        {"xabc", "lr<C-v><CR>", "x\nbc", 0},
        {"xabc", "lr<C-v><C-m>", "x\nbc", 0},
        {"xabc", "lr<C-v>013", "x\nbc", 0},
        {"xabc", "l2r<C-v><CR>", "x\n\nc", 2},
        {"xabc", "lr<C-v><CR>x", "\nbc", 0},
        {"xabc", "$r<C-v><CR>", "xab\n", 2},
        {"xabc\nxabc", "lr<C-v><CR>jl.", "x\nb\n\nxabc", 2},
        {"xabc", "lvlr<CR>", "x\n\nc", 0},
        {"xabc", "lvlr<C-v><CR>", "x\n\nc", 0},
        {"xabc\nxabc", "l<C-v>jr<CR>", "x\nbc\nx\nbc", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// They ring and write nothing. What `gq` and `!` do to the text is of the app, and it does nothing
/// here.
static void a_command_that_is_not_here_takes_all_of_its_keys(void) {
    static const typed_case cases[] = {
        {"one two\nthree four", "g@jx", "ne two\nthree four", 0},
        {"one two\nthree four", "g@ipx", "ne two\nthree four", 0},
        {"one two\nthree four", "g@g@x", "ne two\nthree four", 0},
        {"one two\nthree four", "g@@x", "ne two\nthree four", 0},
        {"one two\nthree four", "zfipx", "ne two\nthree four", 0},
        {"one two\nthree four", "Vjzfx", "ne two\nthree four", 0},
        {"one two\nthree four", "zyapx", "ne two\nthree four", 0},
        {"one two\nthree four", "!ipsort<CR>x", "ne two\nthree four", 0},
        {"one two\nthree four", "!!sort<CR>x", "ne two\nthree four", 0},
        {"one two\nthree four", "gqipx", "ne two\nthree four", 0},
        {"one two\nthree four", "gqqx", "ne two\nthree four", 0},
        {"one two\nthree four", "jgwgwx", "one two\nhree four", 8},
        {"one two\nthree four", "=gqx", "ne two\nthree four", 0},
        {"one", "A<C-k>e:<Esc>x", "on", 1},
        {"one", "A<C-g>j<C-g>k<Esc>x", "on", 1},
        {"one", "r<C-k>e:x", "ne", 0},
        {"one", "f<C-k>e:x", "ne", 0},
        {"one", "<C-w>gf<C-w>12_<C-w>jx", "ne", 0},
        {"one", "<C-w>ggx", "ne", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The last lines are replaced where they were, and not one line above.
static void an_area_that_ends_with_the_text_is_replaced_in_its_place(void) {
    static const typed_case cases[] = {
        {"one\ntwo\nthree", "yyGVp", "one\ntwo\none", 8},
        {"one\ntwo\nthree", "yiwGVp", "one\ntwo\none", 8},
        {"one\ntwo\nthree", "yyGVP", "one\ntwo\none", 8},
        {"one\n\nthree words", "yiwGVp", "one\n\none", 5},
        {"one\ntwo\nthree", "yyjVp", "one\none\nthree", 4},
        {"one\ntwo\nthree", "yyjVGp", "one\none", 4},
        {"one\ntwo\nthree", "yyVGp", "one", 0},
        {"one\ntwo\nthree", "yiwVGp", "one", 0},
        {"one\ntwo\nthree", "yyGV2p", "one\ntwo\none\none", 8},
        {"one\ntwo\nthree", "yiwGvp", "one\ntwo\nonehree", 10},
        {"one\ntwo\nthree", "yiwG$vp", "one\ntwo\nthreone", 14},
        {"one\ntwo\nthree", "yiwG$vP", "one\ntwo\nthreone", 14},
        {"one\ntwo\nthree", "yiwGvep", "one\ntwo\none", 10},
        {"one\ntwo\nthree", "yyGvep", "one\ntwo\n\none\n", 9},
        {"one\ntwo\nthree", "yyGvp", "one\ntwo\n\none\nhree", 9},
        {"one\ntwo\nthree", "yyGwviwp", "one\ntwo\n\none\n", 9},
        {"one\ntwo", "yiwj<C-v>p", "one\nonewo", 6},
        {"one\ntwo", "yiwj<C-v>$p", "one\none", 6},
        {"one\ntwo", "yiwG<C-v>k$p", "one\none", 2},
        {"one\ntwo", "yyG<C-v>p", "one\nwo\none", 7},
        {"one\ntwo", "yyG<C-v>$p", "one\n\none", 5},
        {"one\ntwo\nthree", "yjGVp", "one\ntwo\none\ntwo", 8},
        {"one\ntwo\nthree", "yiwGVgp", "one\ntwo\none", 8},
        {"one\ntwo\nthree", "yyGVgp", "one\ntwo\none", 8},
        {"one\ntwo\nthree", "yyGVpu", "one\ntwo\nthree", 8},
        {"one\ntwo\nthree", "yyGVpp", "one\ntwo\none\nthree", 12},
        {"one two", "yiwwviwp", "one one", 6},
        {"one two", "yiwwviwP", "one one", 6},
        {"one two", "yiw$vp", "one twone", 8},
        {"one two\nx", "yiw$vp", "one twone\nx", 8},
        {"one two\nx", "yiw$v$p", "one twonex", 8},
        {"one two\nx", "yiwwv$p", "one onex", 6},
        {"one two\nx\ny", "yiwwvjp", "one oney", 6},
        {"one two\nx", "yiwwvjp", "one one", 6},
        {"one two\nx", "yiwwvj$p", "one one", 6},
        {"\n\n", "yyVp", "\n\n", 0},
        {"", "iab<Esc>yyVp", "ab", 0},
        {"ab", "yyVp", "ab", 0},
        {"ab", "yiwVp", "ab", 0},
        {"a é", "yiw$vp", "a a", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The puts that indent take the place of an area as `p` does, and end Visual mode. What was there
/// goes to the register, as with all of them but `P`: the last `p` of some cases puts it.
static void a_put_with_indentation_takes_the_place_of_an_area(void) {
    static const typed_case cases[] = {
        {"one two\nthree four", "ywwviw]p", "one one \nthree four", 7},
        {"one two\nthree four", "ywwviw[p", "one one \nthree four", 7},
        {"one two\nthree four", "ywwviw]P$p", "one one two\nthree four", 10},
        {"one two\nthree four", "ywwviw[P$p", "one one two\nthree four", 10},
        {"one two\nthree four", "ywwviwgP$p", "one one two\nthree four", 10},
        {"one two\nthree four", "ywwviwP$p", "one one one \nthree four", 11},
        {"one two\nthree four", "yyjV]p", "one two\none two", 8},
        {"one two\nthree four", "yyjV]pd", "one two\none two", 8},
        {"one two three", "yl$viwo[pd", "one two o", 8},
        {"é one 中 two", "ylwwviw[px", "é one  two", 7},
        {"é one 中 two", "ylwwviwo]pgvrz", "é one z two", 7},
        {"  one\nx\n    three\nz", "yyjjV]p", "  one\nx\none\nz", 8},
        {"  one\nx\n    three\nz", "yyjjV[p", "  one\nx\none\nz", 8},
        {"  one\nx\n    three\nz\n  end", "yyjjV2]pp", "  one\nx\none\n    three\none\nz\n  end",
            16},
        {"  one\nx\n    three\nz", "yyGV]p", "  one\nx\n    three\n    one", 22},
        {"  one\nx", "yyVG]p", "one", 0},
        {"  one\nx\n    three four\nz", "yyjjwviw]p", "  one\nx\n    \n    one\n four\nz", 17},
        {"  one\nx\n    three four\nz", "yyjjwvj]Pp", "  one\nx\n    \n    othree four\nzne\n", 18},
        {"  one\n    x\n    three\n  y\nz", "yjjjV]p", "  one\n    x\n  one\n    x\n  y\nz", 14},
        {"  one\n  x\n    three four\n    zab\nk", "yjjjw<C-v>jl]p",
            "  one\n  x\n    ree four\n    b\n    one\n    x\nk", 33},
        {"  one\n  x\n    three four\n    zab\nk", "yjjjw<C-v>jl[p",
            "  one\n  x\n    one\n    x\n    ree four\n    b\nk", 14},
        {"  one\n  x\n    three four\n    zab\nk", "yjjjw<C-v>jl]Pp",
            "  one\n  x\n    othne\n    xza\n    ree four\n    b\nk", 15},
        {"  one\n  x\n    three four\n    zab\nk", "yjjjw<C-v>jlgP",
            "  one\n  x\n  one\n  x\n    ree four\n    b\nk", 20},
        {"  one\n  x\n    three four\n    zab\nk", "yjjjw<C-v>jlgp",
            "  one\n  x\n    ree four\n    b\n  one\n  x\nk", 39},
        {"abc\ndef\nghi", "<C-v>jyG<C-v>l]p", "abc\ndef\nai\nd", 8},
        {"  one\nx\n    three\nz\n      q", "yyjjV]pjj.", "  one\nx\none\nz\nthree", 14},
        {"one two", "ywwviw]pu", "one two", 4},
        {"  one\nx\n    three", "\"ayyjjV\"a]pu", "  one\nx\n    three", 8},
        {"one two three", "yiwwviw]p0gv~", "one ONE three", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Whole lines go in before the line of the mark, and not between its first letter and the mark.
static void a_mark_goes_down_with_its_line(void) {
    static const typed_case cases[] = {
        {"a\nb\nc\nd", "jmaOnew<Esc>G'ax", "a\nnew\n\nc\nd", 6},
        {"a\nb\nc\nd", "jmayyPG'ax", "a\nb\n\nc\nd", 4},
        {"a\nb\nc\nd", "jma:4t1<CR>G'ax", "a\nd\n\nc\nd", 4},
        {"a\nb\nc\nd", "jma:4m1<CR>G'ax", "a\nd\n\nc", 4},
        {"a\nb\nc\nd", "Gma:1m3<CR>gg'ax", "b\nc\na\n", 6},
        {"a\nb\nc\nd", "jVyPgvd", "a\nb\nc\nd", 4},
        {"a\nb\nc\nd", "jVyP:'<lt>,'>s/^/-/<CR>", "a\nb\n-b\nc\nd", 4},
        {"a\nb\nc\nd", "maOnew<Esc>G'ax", "new\n\nb\nc\nd", 4},
        {"a\nb\nc\nd", "mayyPG'ax", "a\n\nb\nc\nd", 2},
        {"a\nb\nc\nd", "mayy3PG'ax", "a\na\na\n\nb\nc\nd", 6},
        {"a\nb\nc\nd", "ma:4t0<CR>G'ax", "d\n\nb\nc\nd", 2},
        {"a\nb\nc\nd", "ma:4m0<CR>G'ax", "d\n\nb\nc", 2},
        {"a\nb\nc\nd", "jmaOnew<Esc>uG'ax", "a\n\nc\nd", 2},
        {"a\nb\nc\nd", "jmayyPuG'ax", "a\n\nc\nd", 2},
        {"a\nb\nc\nd", "jma2Onew<Esc>G'ax", "a\nnew\nnew\n\nc\nd", 10},
        {"a\nb\nc\nd", "jma:g/a/t.<CR>G'ax", "a\na\n\nc\nd", 4},
        {"a\nb\nc\nd", "Gma:g/./t.<CR>gg'ax", "a\na\nb\nb\nc\nc\n\nd", 12},
        {"a\nb\nc\nd", ":g/c/t.<CR>x", "a\nb\nc\n\nd", 6},
        {"a\nb\nc\nd", "Gma:g/./normal Ox<CR>gg'ax", "x\na\nx\nb\nx\nc\nx\n", 14},
        {"a\nb\nc\nd", "jmaix<Esc>G`ax", "a\nb\nc\nd", 2},
        {"a\nb\nc\nd", "jmaI<CR><Esc>G`ax", "a\n\nb\nc\nd", 2},
        {"a\nb\nc\nd", "jmakox<Esc>G'ax", "a\nx\n\nc\nd", 4},
        {"a\nb\nc\nd", "jmayykpG'ax", "a\nb\n\nc\nd", 4},
        {"a\nb\nc\nd", "jmaGyykkpG'ax", "a\n\nd\nc\nd", 2},
        {"a\nb\nc\nd", "jmjkGggO<Esc>G'jx", "\na\n\nc\nd", 3},
        {"a\nb\nc\nd", "jGgg:4t0<CR>G<C-o><C-o>x", "d\na\n\nc\nd", 4},
        {"a\nb\nc\nd", "yyjVpgvrz", "a\nz\nc\nd", 2},
        {"a\nb\nc\nd", "jmayyjmb:1,2t1<CR>G'ax'bx", "a\na\nb\n\n\nd", 7},
        {"a\nb\nc\nd", "jmayy]PG'ax", "a\nb\n\nc\nd", 4},
        {"a\nb\nc\nd", "jmaGp'ax", "a\n\nc\nd", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `gv` wants the column of the area, also after `$` and in every mode. Over another area, each one
/// has its own.
static void an_area_again_has_the_column_that_it_wanted(void) {
    static const typed_case cases[] = {
        {"abcdef\nb\ncdefgh\nghijkl", "3lvj<Esc>gvj<Esc>rx", "abcdef\nb\ncdexgh\nghijkl", 12},
        {"abcdef\nb\ncdefgh\nghijkl", "$vj<Esc>gvjd", "abcdeghijkl", 5},
        {"abcdef\nb\ncdefgh\nghijkl", "3lvjygvj<Esc>rx", "abcdef\nb\ncdexgh\nghijkl", 12},
        {"abcdef\nb\ncdefgh\nghijkl", "jj3lvj<Esc>gvkk<Esc>rx", "abcdef\nx\ncdefgh\nghijkl", 7},
        {"abcdef\nb\ncdefgh\nghijkl", "3lVj~gvj<Esc>rx", "ABCDEF\nB\ncdexgh\nghijkl", 12},
        {"abcdef\nb\ncdefgh\nghijkl", "3lVj>gvj<Esc>rx", "\tabcdef\n\tb\ncdexgh\nghijkl", 14},
        {"abcdef\nb\ncdefgh\nghijkl", "3lvj<Esc>jjvlgvj<Esc>rx", "abcdef\nb\ncdexgh\nghijkl", 12},
        {"abcdef\nb\ncdefgh\nghijkl", "3lvj<Esc>jjvlgvgvk<Esc>rx", "abcdef\nb\ncxefgh\nghijkl", 10},
        {"abcdef\nb\ncdefgh\nghijkl", "$vj<Esc>jjvgvgvk<Esc>rx", "abcdef\nb\nxdefgh\nghijkl", 9},
        {"abcdef\nb\ncdefgh\nghijkl", "3lvj<Esc>gv<Esc>jrx", "abcdef\nb\nxdefgh\nghijkl", 9},
        {"abcdef\nb\ncdefgh\nghijkl", "3l<C-v>j<Esc>gvjAX<Esc>", "abcdXef\nb   X\ncdefXgh\nghijkl",
            3},
        {"abcdef\nb\ncdefgh\nghijkl", "$vj<Esc>gv<C-v>jAX<Esc>", "abcdefX\nbX\ncdefghX\nghijkl", 5},
        {"abcdef\nb\ncdefgh\nghijkl", "$<C-v>j<Esc>gvjhAX<Esc>",
            "abcdefX\nb     X\ncdefghX\nghijkl", 5},
        {"abcdef\nb\ncdefgh\nghijkl", "3lvj<Esc>Gddgvj<Esc>rx", "abcdef\nb\ncdexgh", 12},
        {"abcdef\nb\ncdefgh\nghijkl", "3lvj<Esc>ggddgvj<Esc>rx", "b\ncdexgh\nghijkl", 5},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The operator goes to the column of before the line, and not to the one that its keys wanted.
static void an_operator_keeps_its_column_after_a_normal(void) {
    static const typed_case cases[] = {
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee",
            "jjj6l<lt>:normal! kllVj<CR>", "aaaaaaaa\n    b bbbb\nc cccc\ndddddd\n    e eeee", 25},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee", "jjj6ld:normal! k$Vj<CR>",
            "aaaaaaaa\n    b bbbb\n    e eeee", 26},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee", "jjj6ld:normal! k0Vj<CR>",
            "aaaaaaaa\n    b bbbb\n    e eeee", 26},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee",
            "jjj6l>:normal! k$Vj<CR>rx",
            "aaaaaaaa\n    b bbbb\nx    c cccc\n\t\tdddddd\n    e eeee", 20},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee", "jjj6ld:normal! gg0Vj<CR>",
            "    c cccc\n        dddddd\n    e eeee", 6},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee",
            "jjj6l<lt>:normal! kVj<CR>", "aaaaaaaa\n    b bbbb\nc cccc\ndddddd\n    e eeee", 25},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee", "jjj$d:normal! k0V<CR>",
            "aaaaaaaa\n    b bbbb\n        dddddd\n    e eeee", 33},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee",
            "0:onoremap ii :<lt>C-u>normal! k$Vj<lt>CR><CR>4G6ldiirx",
            "aaaaaaaa\n    b bbbb\n    e xeee", 26},
        {"aaaaaaaa\n    b bbbb\n    c cccc\n        dddddd\n    e eeee", "jjj6ld:normal! k0V<CR>j.",
            "aaaaaaaa\n    b bbbb\n    e eeee", 26},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `gv` after `p`, and its marks.
static void an_area_that_was_replaced_is_selected_again(void) {
    static const typed_case cases[] = {
        {"a\nb\nc\nd", "yyjVpgvrz", "a\nz\nc\nd", 2},
        {"a\nb\nc\nd", "yyjVjpgvrz", "a\nz\nd", 2},
        {"a\nb\nc\nd", "yjjVpgvrz", "a\nz\nz\nc\nd", 2},
        {"a\nb\nc\nd", "yyGVpgvrz", "a\nb\nc\nz", 6},
        {"aa bb cc", "yiwwviwpgvrz", "aa zz cc", 3},
        {"aa bb cc", "yiwwviwPgvrz", "aa zz cc", 3},
        {"aa bb cc", "yiwwviw3pgvrz", "aa zzzzzz cc", 3},
        {"aa bb cc\ndd ee", "yywviwpgvrz", "aa \nzzzzzzzz\n cc\ndd ee", 4},
        {"aa bb cc\ndd ee", "yywVpgvrz", "zzzzzzzz\ndd ee", 0},
        {"aa bb cc\ndd ee", "yiwVpgvrz", "zz\ndd ee", 0},
        {"aa bb cc\ndd ee", "yiwV2pgvrz", "zz\nzz\ndd ee", 0},
        {"aa bb cc\ndd ee", "yiw<C-v>jpgvrz", "zza bb cc\naad ee", 0},
        {"aa bb cc\ndd ee", "yiww<C-v>jlpgvrz", "aa zz cc\ndd aa", 3},
        {"aa bb cc\ndd ee", "<C-v>jyww<C-v>jpgvrz", "aa bbzc\ndd eez", 5},
        {"aa bb cc\ndd ee", "<C-v>jyvepgvrz", "zzzzzzz\nzdd ee", 0},
        {"aa bb cc\ndd ee", "yyww<C-v>jpgvrz", "aa bbc\ndd ee\nzzzzzzzz", 13},
        {"aa bb cc\ndd ee", "yiwvjpgvrz", "zzd ee", 0},
        {"aa bb cc\ndd ee", "yiwwviwgpgvrz", "aa zz cc\ndd ee", 3},
        {"aa bb cc\ndd ee", "yiwVpu`<lt>x", "a bb cc\ndd ee", 0},
        {"aa bb cc\ndd ee", "yiwwviwp0`>x", "aa a cc\ndd ee", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `v` between an operator and its motion.
static void a_motion_may_be_made_of_letters(void) {
    static const typed_case cases[] = {
        {"one two\nthree\nfour five six", "wdv+", "one \nthree\nfour five six", 3},
        {"one two\nthree\nfour five six", "wcv+X<Esc>", "one X\nthree\nfour five six", 4},
        {"one two\nthree\nfour five six", "cvjX<Esc>", "X\nthree\nfour five six", 0},
        {"one two\nthree\nfour five six", ">vj", "\tone two\nthree\nfour five six", 0},
        {"one two\nthree\nfour five six", "dvjp", "three\none two\nfour five six", 6},
        {"one two\nthree\nfour five six", "yvjp", "one two\none two\nthree\nfour five six", 8},
        {"one two\nthree\nfour five six", "dvj", "three\nfour five six", 0},
        {"one two\nthree\nfour five six", "wdvj", "one e\nfour five six", 4},
        {"one two\nthree\nfour five six", "wdvjp", "one etwo\nthre\nfour five six", 5},
        {"one two\nthree\nfour five six", "jdvk", "three\nfour five six", 0},
        {"one two\nthree\nfour five six", "jdv-p", "three\none two\nfour five six", 6},
        {"one two\nthree\nfour five six", "jyvkP", "one two\none two\nthree\nfour five six", 0},
        {"one two\nthree\nfour five six", "gUvj", "ONE TWO\nthree\nfour five six", 0},
        {"one two\nthree\nfour five six", "wgUv+", "one TWO\nthree\nfour five six", 4},
        {"one two\nthree\nfour five six", "g~v2j", "ONE TWO\nTHREE\nfour five six", 0},
        {"one two\nthree\nfour five six", "yv2jP", "one two\nthree\none two\nthree\nfour five six",
            0},
        {"one two\nthree\nfour five six", "wyv2+P", "one two\nthreetwo\nthree\nfour five six", 4},
        {"one two\nthree\nfour five six", ">v2j", "\tone two\n\tthree\nfour five six", 0},
        {"one two\nthree\nfour five six", "Jdvk", "one two three\nfour five six", 7},
        {"one two\nthree\nfour five six", "dvGp", "four five six\none two\nthree", 14},
        {"one two\nthree\nfour five six", "dv/three<CR>p", "hone two\ntree\nfour five six", 1},
        {"one two\nthree\nfour five six", "wdv/three<CR>p", "one htwo\ntree\nfour five six", 5},
        {"one two\nthree\nfour five six", "yv/three<CR>P",
            "one two\ntone two\nthree\nfour five six", 0},
        {"one two\nthree\nfour five six", "wwdvwp", "one two\nethre\nfour five six", 12},
        {"one two\nthree\nfour five six", "wwdvep", "one two\nethre\nfour five six", 12},
        {"one two\nthree\nfour five six", "wdvep", "one otw\nthree\nfour five six", 6},
        {"one two\nthree\nfour five six", "wdvwp", "one otw\nthree\nfour five six", 6},
        {"one two\nthree\nfour five six", "wdv$p", "one otw\nthree\nfour five six", 6},
        {"one two\nthree\nfour five six", "wdv0p", "wone to\nthree\nfour five six", 5},
        {"one two\nthree\nfour five six", "jdvbp", "one htwo\ntree\nfour five six", 5},
        {"a\n\nb\n\nc", "dv}p", "a\n\nb\n\nc", 0},
        {"a\n\nb\n\nc", "jdv}p", "a\n\nb\n\nc", 2},
        {"a\n\nb\n\nc", "yv2}P", "a\n\nb\na\n\nb\n\nc", 0},
        {"a\n\nb\n\nc", "dvjp", "\na\nb\n\nc", 1},
        {"a\n\nb\n\nc", "jdvjp", "a\nb\n\n\nc", 4},
        {"a\n\nb\n\nc", "jcvjX<Esc>", "a\nX\nb\n\nc", 2},
        {"a\n\nb\n\nc", "jyvjP", "a\n\n\nb\n\nc", 2},
        {"  ab\n  cd\nef", "dv+p", "c  ab\n  d\nef", 1},
        {"  ab\n  cd\nef", "jdv+p", "  ab\nef\n  cd", 10},
        {"  ab\n  cd\nef", "jdvj", "  ab\nef", 5},
        {"  ab\n  cd\nef", "jldvjp", "  ab\n f cd\ne", 7},
        {"  ab\n  cd\nef", "2>v+", "\t  ab\n\t  cd\nef", 0},
        {"  ab\nab\nef", "llyv+p", "  ab\n  ab\nab\nef", 7},
        {"  ab\nab\nef", "lyv+p", "  ab\n  ab\nab\nef", 7},
        {"one two\nthree\nfour", "dvjj.", "three\nfour", 6},
        {"one two\nthree\nfour", "cvjX<Esc>j.", "X\nX\nfour", 2},
        {"one two\nthree\nfour", "Jvj>", "\tone two three\n\tfour", 0},
        {"one two\nthree\nfour", "!vj<Esc>", "one two\nthree\nfour", 0},
        {"one two\nthree\nfour", "jmagg0yv'aP", "one two\none two\nthree\nfour", 0},
        {"one two\nthree\nfour", "jmagg0yv`aP", "one two\ntone two\nthree\nfour", 0},
        {"one two\nthree\nfour", "jmaggwyv`aP", "one two\nttwo\nthree\nfour", 4},
        {"one two\nthree\nfour", "dV/three<CR>p", "four\none two\nthree", 5},
        {"one two\nthree\nfour", "wd/three<CR>p", "one two\nthree\nfour", 6},
        {"one two\nthree\nfour", "yv)P", "one two\nthree\nfouone two\nthree\nfour", 0},
        {"one two\nthree\nfour", "yvipP", "one two\nthree\none two\nthree\nfour", 0},
        {"one two\nthree\nfour", "wdviwp", "one otw\nthree\nfour", 6},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The end of the text is its last letter, and `v` leaves it.
static void a_motion_of_letters_may_end_with_the_text(void) {
    static const typed_case cases[] = {
        {"one two\nthree four", "jwyvwP", "one two\nthree foufour", 16},
        {"one two\nthree four", "jwdvw", "one two\nthree r", 14},
        {"one two\nthree four", "jwdvW", "one two\nthree r", 14},
        {"one two\nthree four", "jwdve", "one two\nthree r", 14},
        {"one two\nthree four", "jwdv)", "one two\nthree r", 14},
        {"one two\nthree four", "dv)", "r", 0},
        {"one two\nthree four", "jdv}", "one two\nr", 8},
        {"one two\nthree four", "dv}", "r", 0},
        {"one two\n\nthree four", "wdv}", "one \nthree four", 3},
        {"one two\nthree four", "jwdv2w", "one two\nthree r", 14},
        {"one two\nthree four", "wdvw", "one o\nthree four", 4},
        {"one two\nthree four", "jwdvl", "one two\nthree ur", 14},
        {"one two\nthree four", "j$dvl", "one two\nthree four", 17},
        {"one two\nthree four", "j$dvh", "one two\nthree fo", 15},
        {"one two\nthree four", "jdv$", "one two\nr", 8},
        {"one two\nthree four", "jwdvG", "one two\nthree four", 14},
        {"one two\nthree four", "jdv]]", "one two\nr", 8},
        {"one two\nthree four", "jdv10l", "one two\nr", 8},
        {"one two\nthree\n", "wdv2}", "one ", 3},
        {"one two\nthree four", "jwcvwX<Esc>", "one two\nthree Xr", 14},
        {"one two\nthree four", "jwgUvw", "one two\nthree FOUr", 14},
        {"one two\nthree four\n", "jwdvw", "one two\nthree r\n", 14},
        {"one two\nthree four\n", "jwdv}", "one two\nthree ", 13},
        {"one two\nthree four\n", "jwdv)", "one two\nthree ", 13},
        {"one two\nthree four", "jwyv100goP", "one two\nthree fourfour", 17},
        {"one two\nthree four", "jwdvE", "one two\nthree r", 14},
        {"one. two\nthree four", "dv)", "wo\nthree four", 0},
        {"one two\nthree four", "jwdw", "one two\nthree ", 13},
        {"one two\nthree four", "jwd)", "one two\nthree ", 13},
        {"one two\nthree four", "jwd}", "one two\nthree ", 13},
        {"one two\nthree fou ", "jwdvw", "one two\nthree  ", 14},
        {"one two\nthree fou ", "jwdv}", "one two\nthree  ", 14},
        {"one two\nthree four", "jwd)", "one two\nthree ", 13},
        {"one two\nthree four", "d)", "", 0},
        {"one two\nthree four", "jd)", "one two\n", 8},
        {"one two\nthree four", "jc)X<Esc>", "one two\nX", 8},
        {"one two\nthree four", "y)P", "one two\nthree fourone two\nthree four", 0},
        {"one two\nthree four", "jy)p", "one two\ntthree fourhree four", 18},
        {"one two\nthree four", ">)", "\tone two\n\tthree four", 0},
        {"one. two\nthree four", "d2)", "", 0},
        {"one. two\nthree four", "wd)", "onetwo\nthree four", 3},
        {"one. two\nthree four", "v)d", "wo\nthree four", 0},
        {"one. two\nthree four", "jv)d", "one. two\n", 9},
        {"one. two\nthree four", "$)x", "one. two\nthree fou", 17},
        {"  one two\nthree four", "wd)", "", 0},
        {"  one two\nthree four", "d)p", "\n  one two\nthree four", 3},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The count of an insert over an area, and of one where nothing is typed.
static void an_insert_has_its_count_without_a_key_too(void) {
    static const typed_case cases[] = {
        {"ab\ncd", "3o<Esc>", "ab\n\n\n\ncd", 5},
        {"ab\ncd", "3O<Esc>", "\n\n\nab\ncd", 2},
        {"ab\ncd", "3o<Esc>j.", "ab\n\n\n\ncd\n\n\n", 11},
        {"ab\ncd", "3o<Esc>2.", "ab\n\n\n\n\n\ncd", 7},
        {"ab\ncd", "3o<Esc>u", "ab\ncd", 0},
        {"ab\ncd", "2ox<Esc>", "ab\nx\nx\ncd", 5},
        {"ab\ncd", "j3o<Esc>", "ab\ncd\n\n\n", 8},
        {"ab\ncd", "3o<CR><Esc>", "ab\n\n\n\n\n\n\ncd", 8},
        {"abc def ghi", "viwcx<Esc>w1vd", "x  ghi", 2},
        {"abc\nabc\nabc", "<C-v>j3I-<Esc>", "---abc\n---abc\nabc", 0},
        {"abc\nabc\nabc", "<C-v>j$3A-<Esc>", "abc---\nabc---\nabc", 0},
        {"abc\nabc\nabc", "<C-v>j3A-<Esc>", "a---bc\na---bc\nabc", 0},
        {"abc\nabc\nabc", "<C-v>jl3cx<Esc>", "xc\nxc\nabc", 0},
        {"abc\nabc\nabc", "<C-v>jl3sx<Esc>", "xc\nxc\nabc", 0},
        {"abc\nabc\nabc", "<C-v>j3I-<Esc>jj.", "---abc\n---abc\nabc", 14},
        {"abc\nabc\nabc", "<C-v>j2Iab<Esc>u", "abc\nabc\nabc", 0},
        {"abc\nabc\nabc", "V3I-<Esc>", "---abc\nabc\nabc", 2},
        {"abc\nabc\nabc", "V3A-<Esc>", "---abc\nabc\nabc", 2},
        {"abc\nabc\nabc", "Vj2I-<Esc>", "--abc\nabc\nabc", 1},
        {"abc\nabc\nabc", "<C-v>j$2A-<Esc>G.", "abc--\nabc--\nabc", 12},
        {"abc def", "v3I-<Esc>", "---abc def", 2},
        {"abc def", "v3A-<Esc>", "---abc def", 2},
        {"abc def", "ve3A-<Esc>", "abc--- def", 5},
        {"abc def", "v3cx<Esc>", "xbc def", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Without an area before, a count is of letters or of lines.
static void a_count_makes_an_area_as_large(void) {
    static const typed_case cases[] = {
        {"a\nb\nc\nd\ne", "3Vd", "d\ne", 0},
        {"a\nb\nc\nd\ne", "9Vd", "", 0},
        {"a\nb\nc\nd\ne", "j3Vd", "a\ne", 2},
        {"a\nb\nc\nd\ne", "3Vjd", "e", 0},
        {"a\nb\nc\nd\ne", "3Vd.", "", 0},
        {"a\nb\nc\nd\ne", "2V>", "\ta\n\tb\nc\nd\ne", 0},
        {"abcdef", "3vd", "def", 0},
        {"abcdef", "l3vd", "aef", 1},
        {"abcdef", "9vd", "", 0},
        {"abcdef", "$3vd", "abcde", 4},
        {"abcdef", "3v<Esc>x", "abdef", 2},
        {"abcdef", "3vd.", "", 0},
        {"abcdef", "3vlyx", "bcdef", 0},
        {"abcdef", "3v$d", "", 0},
        {"abcdef", "1vd", "bcdef", 0},
        {"abcdef\nabcdef\nabcdef", "3<C-v>jd", "def\ndef\nabcdef", 0},
        {"abcdef\nabcdef\nabcdef", "l3<C-v>jd", "aef\naef\nabcdef", 1},
        {"abcdef\nabcdef\nabcdef", "9<C-v>d", "\nabcdef\nabcdef", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// After an area, the count says how many times its size, in the mode that it had.
static void a_count_makes_the_last_area_again(void) {
    static const typed_case cases[] = {
        {"a\nb\nc\nd\ne", "2Vd1Vd", "e", 0},
        {"a\nb\nc\nd\ne", "2Vd2Vd", "", 0},
        {"a\nb\nc\nd\ne", "Vd3Vd", "e", 0},
        {"a\nb\nc\nd\ne", "Vyjj2Vd", "a\nb\ne", 4},
        {"a\nb\nc\nd\ne", "VjyG1Vd", "a\nb\nc\nd", 6},
        {"a\nb\nc\nd\ne", "Vjy3Vd", "", 0},
        {"abcdef", "3vd2vd", "", 0},
        {"abcdef", "v$ygg01vd", "", 0},
        {"abcdef", "v$ylll1vd", "abc", 2},
        {"abcdef", "3vd1vd", "", 0},
        {"abcdef", "2vy2vrx", "xxxxef", 0},
        {"abcdef", "2vy2v~", "ABCDef", 0},
        {"abc def ghi", "viwyw1vd", "abc  ghi", 4},
        {"abc def ghi", "viwyw2vd", "abc i", 4},
        {"abc def ghi", "viwyww1vd", "abc def ", 7},
        {"abc def ghi", "viwyw1Vd", "abc  ghi", 4},
        {"abc def ghi", "viwyw1<C-v>d", "abc  ghi", 4},
        {"abc def ghi", "viw<Esc>w3vd", "abc  ghi", 4},
        {"abc def ghi", "viw~w1vd", "ABC  ghi", 4},
        {"abc def ghi", "3vyw1v<Esc>x", "abc de ghi", 6},
        {"abcdef\nabcdef\nabcdef", "<C-v>jlyll1<C-v>d", "abef\nabef\nabcdef", 2},
        {"abcdef\nabcdef\nabcdef", "<C-v>jlyll2<C-v>d", "ab\nab\nab", 1},
        {"abcdef\nabcdef\nabcdef", "<C-v>lly1<C-v>d", "def\nabcdef\nabcdef", 0},
        {"abcdef\nabcdef\nabcdef", "<C-v>j$yl1vd", "a\na\nabcdef", 0},
        {"abcdef\nabcdef\nabcdef", "<C-v>jlylj1vd", "abcdef\nadef\nadef", 8},
        {"abcdef\nabcdef\nabcdef", "vjlyl1vd", "acdef\nabcdef", 1},
        {"abcdef\nabcdef\nabcdef", "vjlyj1vd", "abcdef\ncdef", 7},
        {"abcdef\nabcdef\nabcdef", "vjly1vd", "cdef\nabcdef", 0},
        {"abcdef\nabcdef\nabcdef", "vjy2vd", "bcdef", 0},
        {"abcdef\nabcdef\nabcdef", "vjlyl2vd", "acdef", 1},
        {"abcdef\nabcdef\nabcdef", "<C-v>jly2<C-v>d", "ef\nef\nef", 0},
        {"abcdef\nabcdef\nabcdef", "Vy1<C-v>d", "abcdef\nabcdef", 0},
        {"abcdef\nabcdef\nabcdef", "<C-v>lyj1Vd", "abcdef\ncdef\nabcdef", 7},
        {"abcdef\nabcdef\nabcdef", "<C-v>jllylj3vd", "abcdef\na\na", 7},
        {"a\nb\nc\nd\ne\nf\ng", "Vjyjj2Vd", "a\nb\ng", 4},
        {"a\nb\nc\nd\ne\nf\ng", "Vjyjj1Vd", "a\nb\ne\nf\ng", 4},
        {"a\nb\nc\nd\ne\nf\ng", "Vjyjj3Vd", "a\nb", 2},
        {"a\nb\nc\nd\ne\nf\ng", "Vjy5j2Vd", "a\nb\nc\nd\ne", 8},
        {"a\nb\nc\nd\ne\nf\ng", "Vjy2V<Esc>x", "a\nb\nc\n\ne\nf\ng", 6},
        {"a\nb\nc\nd\ne\nf\ng", "Vjd2Vd", "g", 0},
        {"a\nb\nc\nd\ne\nf\ng", "Vj>jj1V>", "\ta\n\tb\n\tc\n\td\ne\nf\ng", 6},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// For `1v` a tab counts as wide as it is, and `$` goes to the end of each line. `.` types the
/// keys.
static void the_size_of_an_area_is_in_columns(void) {
    static const typed_case cases[] = {
        {"éé abcd\nab éécd", "vld", " abcd\nab éécd", 0},
        {"éé abcd\nab éécd", "vldj.", " abcd\n éécd", 6},
        {"éé abcd\nab éécd", "vlrxj0.", "xx abcd\nxx éécd", 8},
        {"éé abcd\nab éécd", "vlrxjw.", "xx abcd\nab xxcd", 11},
        {"éé abcd\nab éécd", "jvlrxgg0.", "xx abcd\nxx éécd", 0},
        {"éé abcd\nab éécd", "jvlrxggw.", "éé xxcd\nxx éécd", 5},
        {"éé abcd\nab éécd", "v$dj.", "", 0},
        {"éé abcd\nab éécd", "v$rxj.", "xxxxxxx\nxxxxxxx", 8},
        {"éé abcd\nab éécd", "vj0lrxj.", "xxxxxxx\nxx éécd", 8},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "vlrxj0.", "xxb\tc\nxxcdefghijklmnopqrstuvwxyz", 6},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "v2lrxj0.", "xxx\tc\nxxxdefghijklmnopqrstuvwxyz",
            6},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "jv8lrxk0.", "xxxxx\nxxxxxxxxxjklmnopqrstuvwxyz",
            0},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "vly1vrx", "xxb\tc\nabcdefghijklmnopqrstuvwxyz", 0},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "vlyj01vrx", "a\tb\tc\nxxxxxxxxijklmnopqrstuvwxyz",
            6},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "v2ly1vrx", "xxx\tc\nabcdefghijklmnopqrstuvwxyz",
            0},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "jv8lygg01vrx",
            "xxx\tc\nabcdefghijklmnopqrstuvwxyz", 0},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "<C-v>lrxj0.",
            "xxxxxxxxb\tc\nxxcdefghijklmnopqrstuvwxyz", 12},
        {"a\tb\tc\nabcdefghijklmnopqrstuvwxyz", "l<C-v>lrxj0.",
            "axxxxxxxx\tc\nxxcdefghijklmnopqrstuvwxyz", 12},
        {"one two\nthree four\nfive", "v$yj01vd", "one two\nfive", 8},
        {"one two\nthree four\nfive", "v$yjw1vd", "one two\nthree five", 14},
        {"one two\nthree four\nfive", "vj$yj01vd", "one two\n", 8},
        {"one two\nthree four\nfive", "V$yj1Vd", "one two\nfive", 11},
        {"one two\nthree four\nfive", "V$yj1V<Esc>x", "one two\nthree fou\nfive", 16},
        {"one two\nthree four\nfive", "v$dj0.", "three four\n", 11},
        {"one two\nthree four\nfive", "vj$d.", "five", 0},
        {"one two\nthree four\nfive", "v$~jw.", "ONE TWO\nthree FOUR\nfive", 14},
        {"one two\nthree four\nfive", "<C-v>j$rxjw.", "xxxxxxx\nxxxxxxxxxx\nfive", 19},
        {"one two\nthree four\nfive", "<C-v>$yj1<C-v>jd", "one two\n\n", 8},
        {"one two\nthree four\nfive", "v$y2vd", "three four\nfive", 0},
        {"a\tb\nabcdefghijk\nabcdefghijk", "2lvhjd", "a\tcdefghijk\nabcdefghijk", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Enter over a block cuts each line once, and the cursor of Normal mode is on a letter. Both Vims
/// write a `^M` over letters, and they put the cursor back on a letter when they draw the screen.
static void an_enter_cuts_each_line_of_a_block_once(void) {
    static const typed_case cases[] = {
        {"one two\n  three\nx", "<C-v>jlr<CR>", "\ne two\n\nthree\nx", 0},
        {"one two\n  three\nx", "l<C-v>jllr<CR>", "o\ntwo\n \nree\nx", 0},
        {"one two\n  three\nx", "6l<C-v>jr<CR>", "one tw\n\n  thre\n\nx", 5},
        {"one two\n  three\nx", "l<C-v>2jlr<CR>", "o\ne two\n \nthree\nx", 0},
        {"one two\n  three\nx", "l<C-v>j$r<CR>", "o\n\n \n\nx", 0},
        {"one two\n  three\nx", "2l<C-v>jlr<CR>G.", "on\ntwo\n  \nree\nx", 14},
        {"one two\n  three\nx", "2l<C-v>jlr<CR>u", "one two\n  three\nx", 2},
        {"a\tbc\nabcdefghijklmnop", "<C-v>jllr<CR>", "\nbc\n\ndefghijklmnop", 0},
        {"a\tbc\nabcdefghijklmnop", "j3l<C-v>8lkr<CR>", "a  \n\nabc\nlmnop", 1},
        {"one two\n  three\nx", "wvjr<CR>", "one \n\n\n\n\n\n\n\n\nee\nx", 3},
        {"one two\n  three\nx", "wvr<CR>", "one \nwo\n  three\nx", 3},
        {"one two\n  three\nx", "Vr<CR>", "\n\n\n\n\n\n\n\n  three\nx", 0},
        {"one two", "/$<CR>gnJ", "one two", 6},
        {"one two", "/$<CR>gngJ", "one two", 6},
        {"ab\ncd", "jv$r<CR>", "ab\n\n\n", 3},
        {"ab\ncd", "j/$<CR>gnJ", "ab\ncd", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// And the second `it` over the same text takes the tags too.
static void a_count_of_tags_larger_than_there_are_is_a_mistake(void) {
    static const typed_case cases[] = {
        {"<p>one <b>abc</b></p>", "11lvatatd", "", 0},
        {"<p>one <b>abc</b></p>", "11lvatitd", "<p></p>", 3},
        {"<p>one <b>abc</b></p>", "11lvitatd", "<p>one </p>", 7},
        {"<p>one <b>abc</b></p>", "11lvitd", "<p>one <b></b></p>", 10},
        {"<p>one <b>abc</b></p>", "11lvititd", "<p>one </p>", 7},
        {"<p>one <b>abc</b></p>", "11lvitititd", "<p></p>", 3},
        {"<p>one <b>abc</b></p>", "11lvititititd", "", 0},
        {"<p>one <b>abc</b></p>", "11lvitod", "<p>one <b></b></p>", 10},
        {"<p>one <b>abc</b></p>", "9lvitd", "<p>one <b></b></p>", 10},
        {"<p>one <b>abc</b></p>", "fbvitd", "<p>one <b></b></p>", 10},
        {"<p>one <b>a</b></p>", "d2at", "<p>one <b>a</b></p>", 0},
        {"<p>one <b>a</b></p>", "fac3itX<Esc>", "<p>one <ba</b></p>", 9},
        {"<p>one <b>a</b></p>", "fad2at", "", 0},
        {"<p>one <b>a</b></p>", "fad2it", "<p></p>", 3},
        {"<p>one <b>a</b></p>", "fad3at", "<p>one <b>a</b></p>", 10},
        {"<p>one <b>a</b></p>", "fad3it", "<p>one <b>a</b></p>", 10},
        {"<p>one <b>a</b></p>", "fad9it", "<p>one <b>a</b></p>", 10},
        {"<p>one <b>a</b></p>", "fav2itd", "<p></p>", 3},
        {"<p>one <b>a</b></p>", "fav3atd", "<p>one <b></b></p>", 10},
        {"<p>one <b>a</b></p>", "fav3itd", "<p>one <b></b></p>", 10},
        {"<p>one <b>a</b></p>", "fav3itx", "<p>one <b></b></p>", 10},
        {"<p>one <b>a</b></p>", "favat2itd", "<p>one </p>", 7},
        {"<p>one <b>a</b></p>", "favat3itd", "<p>one </p>", 7},
        {"<p>one <b>a</b></p>", "favatatatd", "", 0},
        {"<p>one <b>a</b></p>", "favit3itd", "<p>one </p>", 7},
        {"<p>one <b>a</b></p>", "favit4itd", "<p>one </p>", 7},
        {"<p>one <b>a</b></p>", "favitatd", "", 0},
        {"<p>one <b>a</b></p>", "favitit9itd", "<p></p>", 3},
        {"<p>one <b>a</b></p>", "favititd", "<p></p>", 3},
        {"<p>one <b>a</b></p>", "favitititd", "", 0},
        {"<p>one <b>a</b></p>", "favititititd", "", 0},
        {"<p>one <b>a</b></p>", "favl2itd", "<p></p>", 3},
        {"<p>one <b>a</b></p>", "favl3itd", "<p>one <b>/b></p>", 10},
        {"<p>one <b>a</b></p>", "fpd2it", "<p>one <b>a</b></p>", 1},
        {"<p></p>", "d2it", "<p></p>", 0},
        {"<p></p>", "v2itd", "p></p>", 0},
        {"<p></p>", "vit2itd", "<p>/p>", 3},
        {"<p></p>", "vitititd", "", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// At an end of the text one more is right, and two are a mistake.
static const typed_case sentence_counts[] = {
    {"One. Two. Three.", "9d)", "One. Two. Three.", 0},
    {"One. Two. Three.", "9gU)", "One. Two. Three.", 0},
    {"One. Two. Three.", "9)x", "ne. Two. Three.", 0},
    {"One. Two. Three.", "9)ix<Esc>", "xOne. Two. Three.", 0},
    {"One. Two. Three.", "3)x", "One. Two. Three", 14},
    {"One. Two. Three.", "4)x", "One. Two. Three", 14},
    {"One. Two. Three.", "3d)", "", 0},
    {"One. Two. Three.", "4d)", "", 0},
    {"One. Two. Three.", "2d)", "Three.", 0},
    {"One. Two. Three", "3d)", "", 0},
    {"One. Two. Three", "4d)", "One. Two. Three", 0},
    {"One. Two. Three", "3)x", "One. Two. Thre", 13},
    {"One. Two. Three", "4)x", "ne. Two. Three", 0},
    {"One. Two. Three", "99999999)x", "ne. Two. Three", 0},
    {"One. Two. Three", "$)x", "One. Two. Thre", 13},
    {"One. Two. Three", "$2)x", "One. Two. Thre", 13},
    {"One. Two. Three.", "$)x", "One. Two. Three", 14},
    {"One. Two. Three.", "$2)x", "One. Two. Three", 14},
    {"One. Two. Three.", "$h)x", "One. Two. Three", 14},
    {"One. Two. Three.", "$h2)x", "One. Two. Three", 14},
    {"One. Two. Three.", "$hd)", "One. Two. Thre", 13},
    {"One. Two. Three.", "$h2d)", "One. Two. Thre", 13},
    {"One. Two. Three.", "$d)", "One. Two. Three", 14},
    {"One. Two. Three.", "$2d)", "One. Two. Three", 14},
    {"One. Two. Three.", "$(x", "One. Two. hree.", 10},
    {"One. Two. Three.", "$3(x", "ne. Two. Three.", 0},
    {"One. Two. Three.", "$4(x", "One. Two. Three", 14},
    {"One. Two. Three.", "$9(x", "One. Two. Three", 14},
    {"One. Two. Three.", "$9d(", "One. Two. Three.", 15},
    {"One. Two. Three.", "$3d(", ".", 0},
    {"One. Two. Three.", "$4d(", "One. Two. Three.", 15},
    {"One. Two. Three.", "(x", "ne. Two. Three.", 0},
    {"One. Two. Three.", "d(", "One. Two. Three.", 0},
    {"One. Two. Three.", "v9)d", "ne. Two. Three.", 0},
    {"One. Two. Three.", "v3)d", "", 0},
    {"One. Two. Three.", "v2)d", "hree.", 0},
    {"One. Two. Three.\n", "9)x", "ne. Two. Three.\n", 0},
    {"One. Two. Three.\n", "3d)", "", 0},
    {"One. Two. Three.\n", "4d)", "", 0},
    {"One. Two. Three.\n", "9d)", "One. Two. Three.\n", 0},
    {"One. Two. Three.\n\n", "9d)", "One. Two. Three.\n\n", 0},
    {"One.\nTwo.\n\nThree.", "4d)", "", 0},
    {"One.\nTwo.\n\nThree.", "5d)", "", 0},
    {"One.\nTwo.\n\nThree.", "9d)", "One.\nTwo.\n\nThree.", 0},
    {"One.\nTwo.\n\nThree.", "9)x", "ne.\nTwo.\n\nThree.", 0},
    {"One.\n\n\n", "3)x", "One.\n\n\n", 7},
    {"One.\n\n\n", "2d)", "", 0},
    {"One.\n\n\n", "9d)", "One.\n\n\n", 0},
    {"\n\nOne.", "G$9d(", "\n\nOne.", 5},
    {"\n\nOne.", "G$9(x", "\n\nOne", 4},
    {"\n\nOne.", "G$2(x", "\n\nOne.", 1},
    {".One.", "$9d(", ".One.", 4},
    {"One. Two. Three.  ", "3)x", "One. Two. Three. ", 16},
    {"One. Two. Three.  ", "4)x", "One. Two. Three. ", 16},
    {"One. Two. Three.  ", "4d)", "", 0},
    {"One. Two. Three.  ", "9d)", "One. Two. Three.  ", 0},
    {"One. Two. Three.)", "9d)", "One. Two. Three.)", 0},
    {"One. Two. Three", "9d)", "One. Two. Three", 0},
    {"One. Two. Three", "9c)X<Esc>", "One. Two. Three", 0},
    {"One. Two. Three.", "9c)X<Esc>", "One. Two. Three.", 0},
    {"One. Two. Three.", "9gU)x", "ne. Two. Three.", 0},
    {"One. Two. Three.", "9dis", "", 0},
    {"One. Two. Three.", "9das", "", 0},
    {"One. Two. Three.", "3dis", " Three.", 0},
    {"One. Two. Three.", "4dis", "Three.", 0},
    {"One. Two. Three.", "5dis", "", 0},
    {"One. Two. Three.", "6dis", "", 0},
    {"\n\n\n", "4d)", "\n\n\n", 0},
    {"One.\n\n\n", "4d)", "One.\n\n\n", 0},
    {"\n\n\n", "3d)", "\n\n\n", 0},
    {"\n\n\n", "3)x", "\n\n\n", 0},
    {"\n\n\n", "G$3(x", "\n\n\n", 3},
    {"\n\n\n", "G$3d(", "\n\n\n", 3},
};

static void a_count_of_sentences_larger_than_there_are_is_a_mistake(void) {
    check_typed(sentence_counts, sizeof(sentence_counts) / sizeof(sentence_counts[0]));
}

/// The empty lines of a block, `"Add`, `4zz` and the number of a letter in a line of `:`.
static void small_differences_with_vim_are_gone(void) {
    static const typed_case cases[] = {
        {"1\n2\n3\n4\n5", "4z<CR>``x", "\n2\n3\n4\n5", 0},
        {"1\n2\n3\n4\n5", "4zt``x", "\n2\n3\n4\n5", 0},
        {"1\n2\n3\n4\n5", "4zz<C-o>x", "\n2\n3\n4\n5", 0},
        {"1\n2\n3\n4\n5", "4zz``x", "\n2\n3\n4\n5", 0},
        {"1\n2\n3\n4\n5", "Gjj3zz2zz``x", "1\n2\n\n4\n5", 4},
        {"1\n2\n3\n4\n5", "j2zz``x", "\n2\n3\n4\n5", 0},
        {"1\n2\n3\n4\n5", "jzz``x", "\n2\n3\n4\n5", 0},
        {"abc\ndef\nghi", "ll3ztx", "abc\ndef\ngh", 9},
        {"abc\ndef\nghi", "ll3zzx", "abc\ndef\ngh", 9},
        {"abc\nd\ndef", "l<C-v>jjcX<Esc>", "aXc\ndX\ndXf", 1},
        {"abc\nd\nghi", "ll2zzx", "abc\n\nghi", 4},
        {"abc\n\ndef", "2l<C-v>jjcX<Esc>", "abX\n\ndeX", 2},
        {"abc\n\ndef", "<C-v>jj$cX<Esc>", "X\nX\nX", 0},
        {"abc\n\ndef", "<C-v>jjcX<Esc>", "Xbc\nX\nXef", 0},
        {"abc\n\ndef", "<C-v>jjCX<Esc>", "X\nX\nX", 0},
        {"abc\n\ndef", "<C-v>jjsX<Esc>", "Xbc\nX\nXef", 0},
        {"a b", "/<C-v>98<CR>x", "a ", 1},
        {"a b", "/<C-v>u62<CR>x", "a ", 1},
        {"a b", ":s/a/<C-v>065x/<CR>", "Ax b", 0},
        {"a b", ":s/a/<C-v>233/<CR>", "é b", 0},
        {"a b", ":s/a/<C-v>65/<CR>", "A b", 0},
        {"a b", ":s/a/<C-v>9/<CR>", "\t b", 2},
        {"a b", ":s/a/<C-v>o101/<CR>", "A b", 0},
        {"a b", ":s/a/<C-v>U0001f600/<CR>", "😀 b", 0},
        {"a b", ":s/a/<C-v>u00e9/<CR>", "é b", 0},
        {"a b", ":s/a/<C-v>u41z/<CR>", "Az b", 0},
        {"a b", ":s/a/<C-v>x41<C-v>x42/<CR>", "AB b", 0},
        {"a b", ":s/a/<C-v>xe9/<CR>", "é b", 0},
        {"a\n\nb", "j<C-v>cX<Esc>", "a\nX\nb", 2},
        {"\na\n", "<C-v>jcX<Esc>", "X\nX\n", 0},
        {"\n\n", "<C-v>jcX<Esc>", "X\nX\n", 0},
        {"one\ntwo\nthree", "\"ayyj\"addGp", "one\nthree\ntwo", 10},
        {"one\ntwo\nthree", "\"ayyj\"AddG\"-p", "one\nthree", 4},
        {"one\ntwo\nthree", "\"ayyj\"AddGp", "one\nthree\none\ntwo", 10},
        {"one\ntwo\nthree", "\"ayyj\"AyyGp", "one\ntwo\nthree\none\ntwo", 14},
        {"one two three", "\"aywW\"AcwX<Esc>P", "one one twoX three", 10},
        {"one two three", "\"aywW\"AdwP", "one one two three", 11},
        {"one two three", "\"aywW\"AdwP\"-p", "one one two three", 11},
        {"one two three", "\"aywWv\"AdP", "one one two three", 8},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// What comes after a `;` is one more search, from where the first one goes.
static void a_search_may_go_on_from_another(void) {
    static const typed_case cases[] = {
        {"one two\nfoo\nT\no", "2/o/;/T<CR>x", "one two\nfoo\n\no", 12},
        {"one two\nfoo\nT\no", "c/two/;/T<CR>X<Esc>", "X\nT\no", 0},
        {"one two\nfoo\nT\no", "c/two/;/T<CR>X<Esc>gg.", "X\nT\no", 0},
        {"one two\nfoo\nT\no", "d/two/+1;/T/<CR>", "T\no", 0},
        {"one two\nfoo\nT\no", "d/two/;/T/+1<CR>", "", 0},
        {"one two\nfoo\nT\no", "d/two/;/T<CR>", "T\no", 0},
        {"one two\nfoo\nT\no", "d/two/;/T/e<CR>", "o", 0},
        {"one two\nfoo\nT\no", "/foo;/T<CR>x", "ne two\nfoo\nT\no", 0},
        {"one two\nfoo\nT\no", "G?two?;/f<CR>x", "one two\noo\nT\no", 8},
        {"one two\nfoo\nT\no", "G?two?;?n<CR>x", "oe two\nfoo\nT\no", 1},
        {"one two\nfoo\nT\no", "/two/+1;/o<CR>x", "one two\nfo\nT\no", 9},
        {"one two\nfoo\nT\no", "/two/+1;/T<CR>x", "one two\nfoo\n\no", 12},
        {"one two\nfoo\nT\no", "/two<CR>gg//;/o<CR>x", "one tw\nfoo\nT\no", 5},
        {"one two\nfoo\nT\no", "/two/;//<CR>x", "one wo\nfoo\nT\no", 4},
        {"one two\nfoo\nT\no", "/two/;<CR>x", "ne two\nfoo\nT\no", 0},
        {"one two\nfoo\nT\no", "/two/e;/o<CR>x", "one two\nfo\nT\no", 9},
        {"one two\nfoo\nT\no", "/two/e;?o<CR>x", "ne two\nfoo\nT\no", 0},
        {"one two\nfoo\nT\no", "/two/;/o<CR>2nx", "one two\nfo\nT\no", 9},
        {"one two\nfoo\nT\no", "/two/;/o<CR><C-o>x", "one tw\nfoo\nT\no", 5},
        {"one two\nfoo\nT\no", "/two/;/o<CR>nx", "one two\nfo\nT\no", 9},
        {"one two\nfoo\nT\no", "/two/;?o<CR>nx", "one tw\nfoo\nT\no", 5},
        {"one two\nfoo\nT\no", "?two?;/o<CR>nx", "ne two\nfoo\nT\no", 0},
        {"one two\nfoo\nT\no", "/two/;/o<CR>Nx", "ne two\nfoo\nT\no", 0},
        {"one two\nfoo\nT\no", "/two/;?o<CR>Nx", "one two\nfoo\nT\n", 14},
        {"one two\nfoo\nT\no", "/two/;/o/;/T<CR>x", "one two\nfoo\n\no", 12},
        {"one two\nfoo\nT\no", "/two/s+1;/o<CR>x", "one tw\nfoo\nT\no", 5},
        {"one two\nfoo\nT\no", "/two/;/T/+1<CR>x", "one two\nfoo\nT\n", 14},
        {"one two\nfoo\nT\no", "/two/ ;/T<CR>x", "one wo\nfoo\nT\no", 4},
        {"one two\nfoo\nT\no", "/two/;/zz<CR>x", "ne two\nfoo\nT\no", 0},
        {"one two\nfoo\nT\no", "/zz/;/o<CR>x", "ne two\nfoo\nT\no", 0},
        {"one two\nfoo\nT", "/two/;/T<CR>x", "one two\nfoo\n", 12},
        {"one two\nfoo\nT", "/two/;/T/e<CR>x", "one two\nfoo\n", 12},
        {"one two two two two", "2/w/;/t<CR>x", "one two two two wo", 16},
        {"one two two two two", "3/w/;?o<CR>x", "ne two two two two", 0},
        {"one two two two two", "/two;/e<CR>x", "ne two two two two", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A line of `:` is the motion of an operator, and it may change the text. The operators that are
/// not here leave the cursor where their text starts.
static void an_operator_after_a_line_finds_the_text_as_it_is(void) {
    static const typed_case cases[] = {
        {"bbb\na\ncc", "jg@:sort<CR>", "a\nbbb\ncc", 0},
        {"bbbbb\na\ncc", "4lg@:s/b/x/<CR>", "xbbbb\na\ncc", 0},
        {"bbéb\nééé\ncc", "3lg@:sort<CR>", "bbéb\ncc\nééé", 0},
        {"bbéb\nééé\ncc", "3ld:sort<CR>", "b\ncc\nééé", 0},
        {"one two", "wg@bx", "ne two", 0},
        {"one two\nthree", "jg@kx", "ne two\nthree", 0},
        {"one two\nthree", "wlg@iwx", "one wo\nthree", 4},
        {"one two\nthree", "wlvg@x", "one to\nthree", 5},
        {"one two\nthree", "wlg@g@x", "ne two\nthree", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void a_section_that_is_not_there_goes_to_a_first_letter(void) {
    static const typed_case cases[] = {
        {"one two\nthree\n  foo bar", "]]", "one two\nthree\n  foo bar", 16},
        {"one two\nthree\n  foo bar", "v]]d", "oo bar", 0},
        {"one two\nthree\n  foo bar", "d]]", "", 0},
        {"one two\nthree\n  foo bar", "][", "one two\nthree\n  foo bar", 16},
        {"one two\nthree\n  foo bar", "v][d", "oo bar", 0},
        {"one two\nthree\n  foo bar", "d][", "  foo bar", 2},
        {"  one two\nthree\n  foo bar", "G[[", "  one two\nthree\n  foo bar", 2},
        {"  one two\nthree\n  foo bar", "G$v[[d", "  ", 1},
        {"  one two\nthree\n  foo bar", "G$d[[", "r", 0},
        {"  one two\nthree\n  foo bar", "G[]", "  one two\nthree\n  foo bar", 2},
        {"  one two\nthree\n  foo bar", "G$v[]d", "  ", 1},
        {"  one two\nthree\n  foo bar", "G$d[]", "r", 0},
        {"\tone", "$]]", "\tone", 1},
        {"a\n   ", "]]", "a\n   ", 4},
        {"   \na", "G[[", "   \na", 2},
        {"a\n{\n b\n}\n{\n c\n}\n d e", "2]]", "a\n{\n b\n}\n{\n c\n}\n d e", 9},
        {"a\n{\n b\n}\n{\n c\n}\n d e", "3]]", "a\n{\n b\n}\n{\n c\n}\n d e", 17},
        {"one\n  two three\n four", "]]k", "one\n  two three\n four", 5},
        {"one\n two three", "<C-v>]]d", "e\nwo three", 0},
        // A paragraph goes on to the last letter.
        {"one two\n three four", "}", "one two\n three four", 18},
        {"one two\n three four", "v}d", "", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// CTRL-V after an operator takes the same columns as before it.
static void a_motion_may_be_made_a_block(void) {
    static const typed_case cases[] = {
        {"(b) \"one\"\n\tif x\n\t\ty 9\n1", "j0lld<C-v>j", "(b) \"one\"\n\t\n\ty 9\n1", 10},
        {"(b) \"one\"\n\tif x\n\t\ty 9\n1", "j0ll<C-v>jd", "(b) \"one\"\n\t\n\ty 9\n1", 10},
        {"\ta\nbcd", "jlld<C-v>k", "a\n", 0},
        {"\ta\nbcd", "d<C-v>j", "a\n", 0},
        {"\ta\nbcdefghijk", "d<C-v>j", "a\njk", 0},
        {"\ta\nbcdefghijk", "gU<C-v>j", "\ta\nBCDEFGHIjk", 0},
        {"\ta\nbcdefghijk", "y<C-v>jP", "\t\ta\nbcdefghibcdefghijk", 0},
        {"\xE6\x97\xA5\xE6\x97\xA5\nabcd", "d<C-v>j", "\xE6\x97\xA5\ncd", 0},
        {"abcd\n\xE6\x97\xA5\xE6\x97\xA5", "ld<C-v>j", "cd\n\xE6\x97\xA5", 0},
        {"one two\nx\nfour five six", "2d<C-v>$", "\n\nfour five six", 0},
        {"one two\nx\nfour five six", "<C-v>2$d", "\n\nfour five six", 0},
        {"one two\nx\nfour five six", "wd<C-v>3$", "one \nx\nfour", 3},
        {"one two\nx\nfour five six", "wd<C-v>$", "one \nx\nfour five six", 3},
        {"one two\nx\nfour five six", "wc<C-v>3$X<Esc>", "one X\nx\nfourX", 4},
        {"one two\nx\nfour five six", "wd<C-v>3$u", "one two\nx\nfour five six", 4},
        {"one two\none two\none two\none two", "wd<C-v>2$jj.", "one \none \none\none", 12},
        // The end of the line is asked for from the `$` before.
        {"one two\nfour five six", "$d<C-v>j", "one tw\nfour f", 5},
        {"one two\nfour five six", "j$d<C-v>b", "one two\nfour five ", 17},
        {"one two\nfour five six", "lma$bd<C-v>`a", "owo\nfour five six", 1},
        {"one two\nfour five six", "wd<C-v>0", "wo\nfour five six", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A count of tags or of sentences that are not there is a mistake, and nothing moves. The last
/// step of `)` may stay at the end of the text.
static void a_count_that_is_too_large_does_nothing(void) {
    static const typed_case cases[] = {
        {"<p>one <b>a</b></p>", "ld2it", "<p>one <b>a</b></p>", 1},
        {"<p>one <b>a</b></p>", "ld2at", "<p>one <b>a</b></p>", 1},
        {"<p>one <b>a</b></p>", "9ld2it", "<p></p>", 3},
        {"<p>one <b>a</b></p>", "9ld2at", "", 0},
        {"<p>one <b>a</b></p>", "9ld3it", "<p>one <b>a</b></p>", 9},
        {"<p>one <b>a</b></p>", "9ld3at", "<p>one <b>a</b></p>", 9},
        {"<p>one <b>a</b></p>", "9lv3itd", "<p>one <ba</b></p>", 9},
        {"<p>one <b>a</b></p>", "9lvit3itd", "<p>one <b></b></p>", 10},
        {"<p>one <b>a</b></p>", "9lc3itX<Esc>", "<p>one <>a</b></p>", 8},
        {"One. Two. Three.", "3)", "One. Two. Three.", 15},
        {"One. Two. Three.", "4)", "One. Two. Three.", 15},
        {"One. Two. Three.", "5)", "One. Two. Three.", 0},
        {"One. Two. Three.", "9)", "One. Two. Three.", 0},
        {"One. Two. Three.", "3d)", "", 0},
        {"One. Two. Three.", "4d)", "", 0},
        {"One. Two. Three.", "5d)", "One. Two. Three.", 0},
        {"One. Two. Three.", "9d)", "One. Two. Three.", 0},
        {"One. Two. Three.", "9gU)", "One. Two. Three.", 0},
        {"One. Two. Three.", "v9)d", "ne. Two. Three.", 0},
        {"One. Two. Three.", "$9(", "One. Two. Three.", 15},
        {"one\n\n", "3)", "one\n\n", 5},
        {"one\n\n", "4)", "one\n\n", 0},
        // The words that there are stay selected.
        {"one two\nthree", "wv9iwd", "one ", 3},
        {"one two\nthree", "wd9iw", "one two\nthree", 12},
        {"", "c)X<Esc>", "X", 0},
        {"", "c2)X<Esc>", "", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void a_tag_is_counted_from_the_ones_that_are_open(void) {
    static const typed_case cases[] = {
        // Over the blanks before a tag, it is that one.
        {"<div>\n  <p>one</p>\n</div>", "jdit", "<div>\n  <p></p>\n</div>", 11},
        {"<div>\n  <p>one</p>\n</div>", "jd2it", "<div></div>", 5},
        {"<div>\n  <p>one</p>\n</div>", "jd3it", "<div>\n  <p>one</p>\n</div>", 6},
        // One that nobody closes counts too.
        {"<p>a<br>b</p>", "8ldit", "<p></p>", 3},
        {"<p>a<br>b</p>", "8ld2it", "<p></p>", 3},
        {"<p>a<br>b</p>", "8ld3it", "<p>a<br>b</p>", 8},
        {"<div><p>a<br>b</p></div>", "13ld2it", "<div><p></p></div>", 8},
        {"<div><p>a<br/>b</p></div>", "14ld2it", "<div></div>", 5},
        // What is selected goes with its tags, and then it is the one around.
        {"<p>x <b>ab</b></p>", "8lvititd", "<p>x </p>", 5},
        {"<p>x <b>ab</b></p>", "8lvitititd", "<p></p>", 3},
        {"<p>x <b>ab</b></p>", "8lvatitd", "<p></p>", 3},
        {"<p>x <b>ab</b></p>", "8lvat2atd", "<p>x </p>", 5},
        {"<q><p>x <b>ab</b></p></q>", "11lvat2itd", "<q></q>", 3},
        {"<p>x <b>a\xC3\xA9</b></p>", "8lvititd", "<p>x </p>", 5},
        {"<p>x <b>a</b></p>", "8lvitd", "<p>x </p>", 5},
        {"<a>\n<b>\nx\n</b>\n</a>", "2jvititd", "<a>\n\n</a>", 4},
        {"<b></b>", "vititd", "", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Only a tab counts from its last column.
static void a_wide_letter_counts_from_its_first_column(void) {
    static const typed_case cases[] = {
        {"a日本語 b\n日 z", "lj", "a日本語 b\n日 z", 13},
        {"a日本語 b\nabcdefgh", "llj", "a日本語 b\nabcdefgh", 16},
        {"abcdefgh\na日本語 b", "jllk", "abcdefgh\na日本語 b", 3},
        {"abcdefgh\na日本語 b", "jlgg", "abcdefgh\na日本語 b", 1},
        {"日本語日\nabcdefgh", "llG", "日本語日\nabcdefgh", 17},
        {"日本語日\nabcdefgh", "ll:2<CR>", "日本語日\nabcdefgh", 17},
        {"日本語日本語\nabcdefghijkl", "lldd", "abcdefghijkl", 4},
        {"日本語日\nabcdefgh", "llvj<Esc>", "日本語日\nabcdefgh", 17},
        {"abcdefghijkl\n日本語日本語", "jlvk<Esc>", "abcdefghijkl\n日本語日本語", 2},
        {"日本語日\nabcdefgh", "jl<C-v>kyllp", "日本語日日\nabcdefabgh", 9},
        {"abcd\nabcdefgh", "a<C-v><C-a><Esc>j",
            "a\x01"
            "bcd\nabcdefgh",
            7},
        {"日本語日本語", "vly1vd", "語日本語", 0},
        {"日本語日本語", "vyl1vd", "日語日本語", 3},
        {"日本語日本語", "vyl2vd", "日日本語", 3},
        {"ab日本語日\n日本語日", "<C-v>jlyll1vd", "ab語日\n日日", 2},
        {"ab日本語日本語", "vlrxll.", "xxxx語日本語", 2},
        {"\ta\nabcdefghijkl", "j", "\ta\nabcdefghijkl", 10},
        {"\ta\nabcdefghijkl", "vj<Esc>", "\ta\nabcdefghijkl", 10},
        {"a\ta\nabcdefghijkl", "lvhlj<Esc>", "a\ta\nabcdefghijkl", 5},
        {"a\ta\nabcdefghijkl", "lvoj<Esc>", "a\ta\nabcdefghijkl", 11},
        {"none\n\tdeep\nabcdefghijkl", "Vd.", "abcdefghijkl", 7},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The width of a block with `$`, the cursor after `>`, the corners of `O`, and a block that `.`
/// types again beside a tab.
static void a_block_is_as_wide_as_in_vim(void) {
    static const typed_case cases[] = {
        {"one two\nx", "ll<C-v>jcX<Esc>", "oX two\nxX", 1},
        {"one two\nxy", "ll<C-v>jcX<Esc>", "onX two\nxyX", 2},
        {"abc\nabcdef\n\nab", "l<C-v>jjj$yP", "abc   bc\nabcdefbcdef\n       \nab    b", 1},
        {"abc\nabcdef\n\nab", "l<C-v>jjj$yGp", "abc\nabcdef\n\nabbc\n  bcdef\n        \n  b", 14},
        {"abc\nabcdef\na\nab", "ll<C-v>jjj$dP", "ac   b\nacdefb\na     \na    b", 1},
        {"a\tb\nabcdef\n\nab", "l<C-v>jjj$yP", "a\tb\tb\nabcdef   bcdef\n          \nab       b",
            1},
        {"abc\nabcdef\nab", "l<C-v>jj$y2P", "abc   bc   bc\nabcdefbcdefbcdef\nab    b    b", 1},
        {"a", "<C-v>$r日", "", 0},
        {"one  two\nabcdef\nab", "4l<C-v>j>", "one\t     two\nabcd\t    ef\nab", 4},
        {"one    two\nabc    def", "5l<C-v>j3>", "one\t\t\t       two\nabc\t\t\t       def", 5},
        {"o\n\ta", "w<C-v>k>", "o\t \n\t\ta", 1},
        {"abcdef\nabcd", "l<C-v>jlOx", "adef\nad", 1},
        {"abcdef\nab", "3l<C-v>jOx", "abef\nab", 2},
        {"abcdef\nab", "3l<C-v>j$Ohx", "aef\na", 1},
        {"\tx\nab", "<C-v>j$ocXY<Esc>", "XYx\nXY", 1},
        {"a\tbcd\na\tbcd", "<C-v>jrxl.", "xxxxxxxxbcd\nxxxxxxxxbcd", 1},
        {"abcd\nabcd\na\tbcd\na\tbcd", "l<C-v>jldjj.", "ad\nad\nacd\nacd", 7},
        {"abcd\nabcd\na\tbcd\na\tbcd", "l<C-v>jl~jj.", "aBCd\naBCd\na\tBcd\na\tBcd", 11},
        {"abcd\nabcd\na\tbcd\na\tbcd", "l<C-v>jlcx<Esc>jj.", "axd\naxd\naxcd\naxcd", 9},
        {"bcd\nbcd\n日本b\n日本b", "<C-v>jcx<Esc>jj0.", "xcd\nxcd\nx本b\nx本b", 8},
        {"abc\nabcdef\nabcd\nabcdefgh", "<C-v>jrxjj$.", "xbc\nxbcdef\nabcx\nabcxxxxx", 14},
        {"o\n", "<C-v>j>3l.", "\t\to\n", 0},
        {"abcd\n日本\nabcd", "l<C-v>jjIX<Esc>", "aXbcd\n X日本\naXbcd", 1},
        {"abcd\n日本\nabcd", "<C-v>jjAX<Esc>", "aXbcd\n X日本\naXbcd", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void the_marks_after_a_change_are_the_ones_of_vim(void) {
    static const typed_case cases[] = {
        {"one two", "lvlrzgvd", "o two", 1},
        {"one two", "lvlrzgvU", "oZZ two", 1},
        {"one two", "llvhrzgvd", "o two", 1},
        {"one two", "lvlrégvd", "oé two", 1},
        {"one two\nabcdef", "Vrzgvd", "abcdef", 0},
        {"one two\nabcdef", "ll<C-v>jhrzgvd", "o two\nadef", 1},
        {"one two", "lvlrz`]x", "oz two", 2},
        {"one two", "lvlrz`[x", "oz two", 1},
        {"one two", "lvlré`]x", "oé two", 3},
        {"one two", "Vrz`]x", "zzzzzz", 5},
        {"one two\nabcdef", "lvjrz`]x", "ozzzzzz\nzcdef", 9},
        {"one two\nabcdef", "ll<C-v>jhrz`]x", "ozz two\nazdef", 10},
        {"one two\nabcdef", "ll<C-v>jhrz`[x", "oz two\nazzdef", 1},
        {"one two\nabcdef", "llma0<C-v>jrz`ax", "zn two\nzbcdef", 2},
        {"one two\nabcdef", "ll<C-v>jhy`[x", "oe two\nabcdef", 1},
        {"one two\nabcdef", "ll<C-v>jhy`]x", "one two\nabdef", 10},
        {"one two\nabcdef", "ll<C-v>jhU`]x", "oNE two\naBdef", 10},
        {"one two\nabcdef", "ll<C-v>jhU`[x", "oE two\naBCdef", 1},
        {"one\ntwo\nthree", "J`[x", "onetwo\nthree", 3},
        {"one\ntwo\nthree", "J`]x", "one tw\nthree", 5},
        {"one\ntwo\nthree", "3J`[x", "onetwo three", 3},
        {"one\ntwo\nthree", "3J`]x", "one two thre", 11},
        {"one\ntwo\nthree", "3gJ`]x", "onetwothre", 9},
        {"one\n\nthree", "J`[iab<Esc>", "onabe\nthree", 3},
        {"one\ntwo\nthree", ":1,3j<CR>`]x", "one two thre", 11},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// What Vim 9.1 and Neovim 0.13 answer about an undo of nothing, the sentences that start in an
/// empty line, and the line break of the last line.
static void the_ends_of_the_text_are_as_in_vim(void) {
    static const typed_case cases[] = {
        {"one two\n\n\nfour five", "wjujjx", "one two\n\n\nour five", 10},
        {"one two\n\n\nfour five", "wj<C-r>jjx", "one two\n\n\nour five", 10},
        {"one two\n\n\nfour five", "wxjujujjx", "one two\n\n\nour five", 10},
        {"one two\nthree four\n\nfive six\n\n\nseven", "4jlv2isd",
            "one two\nthree four\n\nfive six\nseven", 29},
        {"one two\nthree four\n\nfive six\n\n\nseven", "4jv2isd",
            "one two\nthree four\n\nfive six\nseven", 29},
        {"a\n\n\nb\nc", "jv2isd", "a\nb\nc", 2},
        {"a\n\n\nb. c\n\n\nd", "jv2isd", "a\nb. c\n\n\nd", 2},
        {"\n\nb", "v2isd", "b", 0},
        {"one\ntwo\n", ":1,$s/\\n\\+/\\r/g<CR>", "one\ntwo\n", 8},
        {"one\n\ntwo\n\n", ":1,$s/\\n\\+/-/<CR>", "one-two-", 0},
        {"one\n\ntwo\n\n", ":1,$s/\\v\\n+/-/g<CR>", "one-two-", 0},
        {"one\n\ntwo\n\n", ":1,$s/\\%(\\s*\\n\\)\\+/-/g<CR>", "one-two-", 0},
        {"one\n\ntwo\n\n", ":1,$s/\\_s*\\n/-/g<CR>", "one-two-", 0},
        {"one\n\ntwo\n\n", ":1,$s/\\n*$/-/g<CR>", "one-\ntwo-", 5},
        {"one\n\ntwo\n\n", ":1,$s/\\n\\{-1,}/-/g<CR>", "one--two---", 0},
        {"one\n\ntwo\n\n", ":1,$s/\\n/-/g<CR>", "one--two---", 0},
        {"one\ntwo\n", ":1,$s/\\n\\+/-/gc<CR>yyyyy", "one-two-", 0},
        {"a\nb\nc", ":2ka<CR>x'ax", "\n\nc", 1},
        // More words than there are before an empty first line: it goes there, and an operator too.
        {"\nab cd", "j2bix<Esc>", "x\nab cd", 0},
        {"\nab cd", "j$9Bix<Esc>", "x\nab cd", 0},
        {"\nab cd", "jd2bix<Esc>", "x\nab cd", 0},
        {"\nab cd", "jv2bd", "b cd", 0},
        {"\n\nab cd", "2jgU3bix<Esc>", "x\n\nab cd", 0},
        {"\nab cd", ":let @a=\"2bx\"<CR>j@a", "\nab cd", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `gM`: the middle of the line, or as many of each hundred letters as its count.
static void the_middle_of_a_line_is_the_one_of_vim(void) {
    static const typed_case cases[] = {
        {"abcdef", "gMix<Esc>", "abcxdef", 3},
        {"abcde", "gMix<Esc>", "abxcde", 2},
        {"ab", "gMix<Esc>", "axb", 1},
        {"abcdef", "50gMix<Esc>", "abcxdef", 3},
        {"abcdef", "30gMix<Esc>", "axbcdef", 1},
        {"abcdef", "100gMix<Esc>", "abcdexf", 5},
        {"abc def", "llgMix<Esc>", "abcx def", 3},
        {"\tabc", "$dgM", "c", 0},
        {"abcdef\nabcdef", "gMjix<Esc>", "abcdef\nabcxdef", 10},
        {"abcdef\nabcdef", "101gMix<Esc>", "abcxdef\nabcdef", 3},
        {"日本語", "gMix<Esc>", "日x本語", 3},
        {"abcdef", "vgMd", "ef", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// CTRL-A and CTRL-X, over an area too.
static void a_number_that_grows_leaves_its_marks(void) {
    static const typed_case cases[] = {
        {"o1 2", "V<C-a>`[ix<Esc>", "ox2 2", 1},
        {"o1 2", "V<C-a>`]ix<Esc>", "ox2 2", 1},
        {"o9 2", "V<C-a>`]ix<Esc>", "o1x0 2", 2},
        {"o9 2", "vl<C-a>`]ix<Esc>", "o1x0 2", 2},
        {"o9 2", "vl<C-a>`[ix<Esc>", "ox10 2", 1},
        {"o9\no9", "Vj<C-a>`[ix<Esc>", "ox10\no10", 1},
        {"o9\no9", "Vj<C-a>`]ix<Esc>", "o10\no1x0", 6},
        {"o9\no9", "Vjg<C-a>`]ix<Esc>", "o10\no1x1", 6},
        {"o9\no9", "l<C-v>j<C-a>`]ix<Esc>", "o10\no1x0", 6},
        {"o9\nab", "Vj<C-a>`]ix<Esc>", "o1x0\nab", 2},
        {"o9\nab", "Vj<C-a>`[ix<Esc>", "ox10\nab", 1},
        {"9 a", "<C-a>`]ix<Esc>", "1x0 a", 1},
        {"a 9 a", "5<C-a>`]ix<Esc>", "a 1x4 a", 3},
        {"wo", "lVg<C-a>`<lt>ix<Esc>", "xwo", 0},
        {"w1o", "llV<C-a>`<lt>ix<Esc>", "xw2o", 0},
        {"x b y", ":set nf+=alpha<CR>ll<C-a>`]iX<Esc>", "x Xc y", 2},
        {"x b y", ":set nf+=alpha<CR>V<C-a>`]iX<Esc>", "Xy b y", 0},
        {"x b y", ":set nf+=alpha<CR>V<C-a>`[iX<Esc>", "Xy b y", 0},
        {"b y", ":set nf+=alpha<CR><C-a>`]iX<Esc>", "Xc y", 0},
        {"a -9 y", "<C-a>`]iX<Esc>", "a -X8 y", 3},
        {"a -19 y", "V<C-a>`[iX<Esc>", "a -X18 y", 3},
        {"a -19 y", "V<C-a>`]iX<Esc>", "a -1X8 y", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `'<`, `gv` and `Vap`.
static void an_area_of_lines_has_the_marks_of_vim(void) {
    static const typed_case cases[] = {
        {"\n?\n", "VapJ", "?", 0},
        {"a\n\nb\n\n", "jVapd", "a", 0},
        {"a\n\nb\n", "jVapd", "a", 0},
        {"wo", "lV<Esc>`<lt>ix<Esc>", "xwo", 0},
        {"w1o", "llV~`<lt>ix<Esc>", "xW1O", 0},
        {"w1o", "llV<Esc>~`<lt>ix<Esc>", "xw1O", 0},
        {"\no0", "vD`>ix<Esc>", "xo0", 0},
        {"abc\ndef", "llVjU`<lt>iX<Esc>", "XABC\nDEF", 0},
        {"abc\ndef\nghi", "lvlYgvd", "a\ndef\nghi", 0},
        {"abc\ndef\nghi", "lVjy`<lt>iX<Esc>", "Xabc\ndef\nghi", 0},
        {"abc\ndef\nghi", "lVj<Esc>gv<Esc>`<lt>iX<Esc>", "Xabc\ndef\nghi", 0},
        {"abc\ndef\nghi", "lVj<Esc>d`<lt>", "ef\nghi", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `:0;`, `:/a//b/`, `:3,1` and `:2,2j`.
static void an_address_goes_on_from_another_one(void) {
    static const typed_case cases[] = {
        {"a\nb\na", "jj:0;/a/s/$/x/<CR>", "ax\nb\na", 0},
        {"a\nb\na", "jj:0;+1s/$/x/<CR>", "ax\nb\na", 0},
        {"a\nb\na", ":-1;.+1s/$/x/<CR>", "ax\nb\na", 0},
        {"a\nb\na", "jj:0/a/s/$/x/<CR>", "ax\nb\na", 0},
        {"a\nb", ":%j 3<CR>ix<Esc>", "a\nxb", 2},
        {"a\n b", "$:2,2j!<CR>ix<Esc>", "a\nx b", 2},
        {"a\n b\nc", "$:2,2j!<CR>ix<Esc>", "a\nx b\nc", 2},
        {"a\n b\nc", "$:2j 1<CR>ix<Esc>", "a\nx b\nc", 2},
        {"a\nb\na\nb\nc", "jj:0/a//b/s/$/x/<CR>", "a\nbx\na\nb\nc", 2},
        {"a\nb\na\nb\nc", ":/a//b/s/$/x/<CR>", "a\nb\na\nbx\nc", 6},
        {"a\nb\na\nb\nc", ":2/a/s/$/x/<CR>", "a\nb\nax\nb\nc", 4},
        {"a\nb\na\nb\nc", ":$?a?s/$/x/<CR>", "a\nb\nax\nb\nc", 4},
        {"a\nb\na\nb\nc", ":$?a??b?s/$/x/<CR>", "a\nbx\na\nb\nc", 2},
        {"a\nb\na\nb\nc", ":/a/+1/c/s/$/x/<CR>", "a\nb\na\nb\ncx", 8},
        {"a\nb\na\nb\nc", ":$/a/s/$/x/<CR>", "ax\nb\na\nb\nc", 0},
        {"a\nb\na\nb\nc", "jj:3;0;+2d<CR>", "a\nb\nc", 0},
        {"a\nb\na\nb\nc", "jj:m0/a/<CR>", "a\na\nb\nb\nc", 2},
        {"a\nb\na\nb\nc", "jma:'a/a/s/$/x/<CR>", "a\nb\nax\nb\nc", 4},
        {"a\nb", "G:2;-1<CR>ix<Esc>", "xa\nb", 0},
        {"a\nb", "gg:?b?;-1<CR>ix<Esc>", "xa\nb", 0},
        {"a\nb", "gg:?b?;1<CR>ix<Esc>", "xa\nb", 0},
        {"\no", "gg:?o?;-1<CR>ix<Esc>", "x\no", 0},
        {"\no", "gg:/o/;-1<CR>ix<Esc>", "x\no", 0},
        {"\no", "gg:2;-1<CR>ix<Esc>", "x\no", 0},
        {"\no", "gg:2,1<CR>ix<Esc>", "x\no", 0},
        {"ab\ncd\nef", ":3,1<CR>ix<Esc>", "xab\ncd\nef", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `\_s`, `[a\n]` and `[^a\n]`.
static void a_class_takes_the_end_of_the_text(void) {
    static const typed_case cases[] = {
        {"a", ":%s/\\_s\\+/-/g<CR>", "a-", 0},
        {"a\nb", ":%s/\\_s\\+/-/g<CR>", "a-b-", 0},
        {"a\nb", ":%s/\\_s/-/g<CR>", "a-b-", 0},
        {"a \nb \n", ":1,$s/\\_s/-/g<CR>", "a--b---", 0},
        {"a \nb \n", ":%s/\\_s/-/g<CR>", "a--b--\n", 0},
        {"a\nb", ":%s/b\\_s/-/g<CR>", "a\n-", 2},
        {"a\nb", ":%s/\\_./-/g<CR>", "----", 0},
        {"a\nb", ":%s/b\\_./-/g<CR>", "a\n-", 2},
        {"a\nb", ":%s/\\_[b]/-/g<CR>", "a--", 0},
        {"a\nb", ":%s/\\_a/-/g<CR>", "----", 0},
        {"", ":%s/\\_.\\+/-/g<CR>", "-", 0},
        {"", ":%s/\\_s/-/g<CR>", "-", 0},
        {"a\nb", "/b\\_s<CR>x", "a\n", 2},
        {"a\nb", ":g/\\_s/s/$/x/<CR>", "ax\nbx", 3},
        {"a\nb", ":g/b\\_s/s/$/x/<CR>", "a\nbx", 2},
        {"a\nb", ":%s/[^b\\n]\\+/-/g<CR>", "-\nb", 0},
        {"a\nb\nc", ":%s/[^b\\n]/-/g<CR>", "-\nb\n-", 4},
        {"a\nb\nc", ":%s/\\_[^b]/-/g<CR>", "-\nb--", 2},
        {"a\nb\nc", ":%s/\\_[^b\\n]/-/g<CR>", "-\nb--", 2},
        {"a b\n c", ":%s/\\_s/-/g<CR>", "a-b--c-", 0},
        {"ab\ncd", ":%s/[a\\n]/-/<CR>", "-b\ncd-", 3},
        {"ab\ncda", ":%s/[a\\n]/-/g<CR>", "-b-cd-", 0},
        {"a\nb", ":%s/b\\|\\n/-/g<CR>", "a---", 0},
        {"a\nb", ":%s/[b\\n]/-/g<CR>", "a--", 0},
        {"a\nb", ":%s/[^b\\n]/-/g<CR>", "-\nb", 0},
        {"a\nb", ":%s/\\_a\\|x/-/g<CR>", "----", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// And the marks of `:t`, the cursor of `:s///n`, and the pattern of `:&` after a `:g`.
static void a_jump_that_does_not_move_is_no_jump(void) {
    static const typed_case cases[] = {
        {"a\nb\na\nb\nc", ":t2/b/<CR>", "a\nb\na\nb\na\nc", 8},
        {"wo\nab", "/o<CR>gg0``ix<Esc>", "xwo\nab", 0},
        {"a\nb", ":t2<CR>gg`[x", "a\nb\n", 4},
        {"a\nb", ":1t2<CR>gg`]x", "a\nb\n", 4},
        {"a\nb", ":t.<CR>gg`]x", "a\n\nb", 2},
        {"a\nb", ":%t$<CR>gg`[x", "a\nb\n\nb", 4},
        {"a\nb", ":%t0<CR>gg`]x", "a\n\na\nb", 2},
        {"a\nb", ":%t1<CR>gg`]x", "a\na\n\nb", 4},
        {"\n", ":t2<CR>gg`[ix<Esc>", "\n\nx", 2},
        {"a\n", ":t2<CR>gg`[ix<Esc>", "a\n\nxa", 3},
        {"a\n b b", "j$:s/b/c/n<CR>ix<Esc>", "a\n xb b", 3},
        {" a b\n b b", "$:%s/b/c/n<CR>ix<Esc>", " xa b\n b b", 1},
        {"b", ":s/zq/zz/e<CR>:g/b/>><CR>&", "\t\tzz", 2},
        {"b\nb", ":s/zq/zz/e<CR>:g/b/&&<CR>", "zz\nzz", 3},
        {"b\nb", ":s/zq/zz/e<CR>:g/b/><CR>&", "\tb\n\tzz", 4},
        {"b\nb", ":s/zq/zz/e<CR>:g/b/><CR>:&&<CR>", "\tb\n\tzz", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `2"a3x` is six letters.
static void a_register_goes_between_two_counts(void) {
    static const typed_case cases[] = {
        {"a b c d e f g h", "2\"a3x", "d e f g h", 0},
        {"a b c d e f g h", "2\"a3dw", "g h", 0},
        {"a b c d e f g h", "2\"a3d2l", "g h", 0},
        {"ab", "yl2\"03p", "aaaaaaab", 6},
        {"ab", "\"zylp<C-x>.", "aab", 1},
        {"a b c d e f g h", "2\"a3\"b2x", "g h", 0},
        {"a b c d e f g h", "2\"a\"b2x", "c d e f g h", 0},
        {"a b c d e f g h", "v2\"a3ld", " e f g h", 0},
        {"a b c d e f g h", "v2\"a3l<Esc>x", "a b c  e f g h", 6},
        {"a 1", "2\"a3<C-a>", "a 7", 2},
        {"a 1", "2\"a3<C-a>.", "a 13", 3},
        {"a b c d e f g h", "2\"a3x.", "g h", 0},
        {"a b c d e f g h", "2\"a3x4.", "f g h", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `"_P` over lines, the last empty line, and "`.".
static void a_put_leaves_the_lines_and_the_marks_of_vim(void) {
    static const typed_case cases[] = {
        {"\n", "V\"_P", "\n", 0},
        {"a\nb", "V\"_P", "\nb", 0},
        {"a\nb", "V\"_p", "\nb", 0},
        {"\nab\nc", "V\"_P", "\nab\nc", 0},
        {"ab\ncd\nef", "jVj\"_p", "ab\n", 3},
        {"ab\ncd\nef", "jV\"_2p", "ab\n\n\nef", 3},
        {"x\n", "ylVp", "x\n", 0},
        {"x\n", "ylVP", "x\n", 0},
        {"x\n", "yyVp", "x\n", 0},
        {"x\n", "yyvjp", "\nx\n", 1},
        {"x\n", "<C-v>jyVp", "x\n\n", 0},
        {"\n", "yyVp", "\n", 0},
        {"\n", "yyvp", "\n\n", 1},
        {"\n", "yyvjp", "\n\n", 1},
        {"\n\n", "yyvjp", "\n\n", 1},
        {"\n", "<C-v>jyvjp", "\n", 0},
        {"  ", "ylgp`.ix<Esc>", " x  ", 1},
        {"  ", "yl2p`.ix<Esc>", " x   ", 1},
        {"abc", "yl2p`.ix<Esc>", "axaabc", 1},
        {"abc", "yl2P`.ix<Esc>", "xaaabc", 0},
        {"abc", "yw2P`.ix<Esc>", "xabcabcabc", 0},
        {"abc d", "ywP`.ix<Esc>", "xabc abc d", 0},
        {"abc d", "ywp`.ix<Esc>", "axabc bc d", 1},
        {"abc d", "ywgP`.ix<Esc>", "xabc abc d", 0},
        {"abc d", "ywgp`.ix<Esc>", "axabc bc d", 1},
        {"abc d", "yw3gp`.ix<Esc>", "axabc abc abc bc d", 1},
        {"abc d", "yw3p`.ix<Esc>", "axabc abc abc bc d", 1},
        {"abc d\nef", "<C-v>jyp`.ix<Esc>", "xaabc d\neef", 0},
        {"abc d\nef", "<C-v>jy2p`.ix<Esc>", "xaaabc d\neeef", 0},
        {"abc d\nef", "ylv3p`.ix<Esc>", "xaaabc d\nef", 0},
        {"abc d\nef", "yw~~`.ix<Esc>", "AxBc d\nef", 1},
        {"abc d\nef", "2~`.ix<Esc>", "xABc d\nef", 0},
        {"abc d\nef", "yygp`.ix<Esc>", "abc d\nxabc d\nef", 6},
        {"abc d\nef", "yygP`.ix<Esc>", "xabc d\nabc d\nef", 0},
        {"abc d\nef", "yl<C-v>jp`.ix<Esc>", "abc d\nxaf", 6},
        {"abc d\nef", "yll<C-v>jp`.ix<Esc>", "aac d\nexa", 7},
        {"abc d\nef", "<C-v>jyl<C-v>jp`.ix<Esc>", "xaac d\nee", 0},
        {"abc d\nef", "<C-v>jylp`.ix<Esc>", "xabac d\nefe", 0},
        {"abc d\nef", "ywjvp`.ix<Esc>", "abc d\nxabc f", 6},
        {"abc d\nef", "ywjvlp`.ix<Esc>", "abc d\nxabc ", 6},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// And the one after a CTRL-A that found no number.
static void the_dot_after_a_normal_ends_its_insert(void) {
    static const typed_case cases[] = {
        {"ab", "x<C-a>.", "b", 0},
        {"a", ":normal! Ax<CR>..", "axxx", 3},
        {"a", ":normal! Ax<CR>.lih<Esc>", "axhx", 2},
        {"a", ":normal! Ax<CR>.x", "ax", 1},
        {"a", ":normal! ix<CR>.x", "xa", 0},
        {"a", ":normal! cwx<CR>.x", "", 0},
        {"a b", ":normal! cwx<CR>w.ihh<Esc>", "x hhx", 3},
        {"a", ":normal! 2Ax<CR>.x", "axxx", 3},
        {"a", ":normal! Rx<CR>.x", "", 0},
        {"a\nb", ":%normal! Ax<CR>.x", "ax\nbx", 4},
        {"a\nb", ":g/./normal! Ax<CR>.x", "ax\nbx", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `C` and `cc`. `"_y` fills nothing, and leaves the marks. A new text without letters has no line,
/// and after `ix<Esc>x` it has one.
static void an_empty_line_fills_its_register(void) {
    static const typed_case cases[] = {
        {"abc d", "yww\"_yl`]ix<Esc>", "abcx d", 3},
        {"abc d", "ywlv\"_y`]ix<Esc>", "abcx d", 3},
        {"abc d", "ywl\"_yy`]ix<Esc>", "abcx d", 3},
        {"abc d", "ylw\"_yb`]ix<Esc>", "xabc d", 0},
        {"", "ix<Esc>xccX<Esc>[p", "\nX", 0},
        {"", "ix<Esc>xccX<Esc>P", "\nX", 0},
        {"", "ix<Esc>xccX<Esc>p", "X\n", 2},
        {"a\n\nb", "xjC<Esc>P", "\n\nb", 1},
        {"a\n\nb", "xjc$<Esc>P", "\n\nb", 1},
        {"a\n\nb", "xjcg_<Esc>P", "\n\nb", 1},
        {"a\n\nb", "\"qxj\"qC<Esc>\"qP", "\n\nb", 1},
        {"a\n\nb", "xjC<Esc>\"-P", "\n\nb", 1},
        {"a\n\nb", "xjcvl<Esc>P", "\n\nb", 1},
        {"", "ix<Esc>xSq<Esc>P", "\nq", 0},
        {"", "ix<Esc>xc_q<Esc>P", "\nq", 0},
        {"", "ix<Esc>x\"qccq<Esc>\"qP", "\nq", 0},
        {"", "ix<Esc>x\"qccq<Esc>\"1P", "\nq", 0},
        {"", "ix<Esc>xVcq<Esc>P", "\nq", 0},
        {"ab\n", "yljC<Esc>P", "ab\n", 3},
        {"ab\n", "yljcEX<Esc>P", "ab\nX", 3},
        // `""` is the register of yanks for a delete too.
        {"abc", "\"\"x\"0p", "bac", 1},
        {"abc\nd", "yl\"\"dd\"0p", "d\nabc", 2},
        {"abc\nd", "yldd\"0p", "da", 1},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `#` over something that is not a word.
static void a_hash_finds_a_question_mark(void) {
    static const typed_case cases[] = {
        {"\t?", "d#", "?", 0},
        {"\t?", "0d#", "?", 0},
        {"\t?", "0#ix<Esc>", "\tx?", 1},
        {"\t? ?", "0#ix<Esc>", "\t? x?", 3},
        {"a ?", "l#ix<Esc>", "a x?", 2},
        {"a ? ?", "l#ix<Esc>", "a ? x?", 4},
        {"a?b ?? ??", "$#ix<Esc>", "a?b x?? ??", 4},
        {"a?b ?? ??", "$#nix<Esc>", "a?b ?? x??", 7},
        {"a?b ?? ??", "$g#ix<Esc>", "a?b x?? ??", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

#define MACRO_LINES 1000U

static void lines_repeat(char *text, uint32_t text_max, const char *line) {
    text[0] = 0;
    for (uint32_t row = 0; row < MACRO_LINES; row += 1) {
        if (row > 0) test_text_add(text, text_max, "\n");
        test_text_add(text, text_max, line);
    }
}

/// Nobody counts the lines first: a count that is too large ends when a command fails. Its keys
/// never fitted at once in the ones that wait.
static void a_macro_goes_on_until_it_fails(void) {
    static const struct {
        const char *keys;
        const char *line;
    } cases[] = {
        {"qaA;<Esc>jq9999@a", "a = b;"},
        {"qaA;<Esc>jq99999@a", "a = b;"},
        {"qa0f=lce 1<Esc>jq999@a", "a = 1"},
        {"qa0f=lce 1<Esc>jq99999999@a", "a = 1"},
        {"qa0f=lce 1<Esc>jq@a99999@@", "a = 1"},
        {":s/b/c/|+1<CR>99999@:", "a = c"},
    };
    static char before[MACRO_LINES * 8U];
    static char after[MACRO_LINES * 8U];
    lines_repeat(before, sizeof(before), "a = b");
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(before), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        lines_repeat(after, sizeof(after), cases[index].line);
        vim_world_check(&world, after, vim_world_state(&world).cursor);
        // All of them are one step, after the ones that were typed first.
        TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
        static char now[MACRO_LINES * 8U];
        (void)vim_world_text(&world, now, sizeof(now));
        TEST_CHECK(strstr(now, "a = b\na = b\na = b") != NULL);
        TEST_CHECK(strstr(now, "a = b\na = b\n") - now <= 24);
        vim_world_close(&world);
    }
}

/// The keys of a turn come just after the ones of the turn before it, whoever takes them.
static void the_turns_of_a_macro_are_together(void) {
    static const typed_case cases[] = {
        {"abcdefgh\nij", "qaxq5@a", "gh\nij", 0},
        {"abcdefgh\nij", "qaxq3@aj@a", "efgh\nj", 5},
        {"abcdefghijklm", ":let @a=\"x\"<CR>@a3@@", "efghijklm", 0},
        // One macro inside of another.
        {"a b c d e f g h i j k l m n o p", ":let @a=\"dw\"|let @b=\"3@ax\"<CR>3@b", " k l m n o p",
            0},
        // A mapping over two turns, or over more.
        {"abcdefghijklmnop", ":nnoremap llll x<CR>:let @a=\"l\"<CR>5@ax", "bdefghijklmnop", 1},
        {"abcdefghijklmnop", ":nnoremap lxl $x<CR>:let @a=\"xl\"<CR>4@a", "bcdefghijklm", 11},
        // The rest goes away with the command that fails.
        {"abc\nabc\nabc\nxyz\nabc", ":let @a=\"fbxj0\"<CR>9@ax", "ac\nac\nac\nyz\nabc", 9},
        // Inside of `:normal`, of `:g` and of an insert.
        {"abc def\nghi jkl\nmno", ":let @a=\"x\"<CR>:g/a/norm 3@a<CR>", " def\nghi jkl\nmno", 0},
        {"abc def\nghi jkl\nmno", ":let @a=\"x\"<CR>:%norm 3@aAz<CR>", " defz\n jklz\nz", 12},
        {"abc def\nghi jkl\nmno", ":let @a=\"x\"<CR>i<C-o>4@aZ<Esc>", "Zdef\nghi jkl\nmno", 0},
        // Answers of a question that are in the next turn.
        {"aaa\naaa\naaa\naaa", "qa:s/a/b/gc<CR>ynyjq2@aix<Esc>", "bab\nbab\nbab\nxaaa", 12},
        {"a a a\na a a\na a a", "qa:g/a/s/a/n/c<CR>yq3@a", "n a a\na a a\nn a a", 12},
        {"aab\naab\naab", "qa:g/b/s/a/n/gc<CR>yq3@a", "nab\nnnb\naab", 8},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `:>` and `:<`.
static void a_match_without_letters_is_selected(void) {
    static const typed_case cases[] = {
        {"\nend", "j/^<CR>dgn", "end", 0},
        {"\nend\nabc", "/^<CR>kdgn", "end\nabc", 0},
        {"\nend", "/^$<CR>dgn", "end", 0},
        {"\n\nend", "/^<CR>ggdgn", "\nend", 0},
        {"\nend", "/\\s*$<CR>ggdgn", "end", 0},
        {"abc\ndef\nghi", "/^<CR>vgnd", "abc\nghi",
            4}, // Up to the end of its line, with the break.
        {"abc\n\ndef", "/^$<CR>kvgnd", "\ndef", 0},
        {"xx\nabc\ndef", "/abc\\n<CR>dgn", "xx\ndef", 3},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `gn` takes the line break where a match ends, for any command and from any side.
static void a_match_that_ends_in_a_line_break_is_selected_whole(void) {
    static const typed_case cases[] = {
        {"one a,\ntwo,\nthree", "/,\\n<CR>cgn; <Esc>.", "one a; two; three", 11},
        {"one a\ntwo a\nthree a", "/a\\n<CR>dgn", "one two a\nthree a", 4},
        {"one a\ntwo a\nthree a", "/^two.*\\n<CR>dgn", "one a\nthree a", 6},
        {"one a\ntwo a\nthree a", "/a\\n<CR>dgN", "one two a\nthree a", 4},
        {"one a\ntwo a\nthree a", "G/a\\n<CR>ggdgN", "one two a\nthree a", 4},
        {"one a\ntwo a\nthree a", "/a\\n<CR>vgnd", "one three a", 4},
        {"one a\ntwo a\nthree a", "/a\\n<CR>vgNd", "one ", 3},
        {"one\n\n\ntwo", "/\\n\\n\\+<CR>dgn", "onetwo", 3},
        {"one\ntwo\nthree", "/\\n<CR>dgn", "onetwo\nthree", 3},
        {"one\ntwo\nthree", "/\\n<CR>dgN", "onetwo\nthree", 3},
        {"one a\ntwo a\nthree a", "/a\\n<CR>dgn.", "one two three a", 8},
        {"one a\ntwo a\nthree a", "/a\\n<CR>gnyGp", "one a\ntwo a\nthreea\n a", 17},
        {"one a\ntwo a\nthree a", "/a\\n<CR>gnd", "one two a\nthree a", 4},
        {"one a\ntwo a\nthree a", "/a\\n<CR>gNd", "one two a\nthree a", 4},
        {"one a\ntwo a\nthree a", "/a\\n<CR>gg$vgnd", "one three a", 4},
        {"one a\ntwo a\nthree a", "Gv/a\\n<CR>gNd", "one a\ntwo hree a", 10},
        {"one a\ntwo a\nthree a", "/a\\n<CR>Gdgn", "one a\ntwo a\nthree ", 17},
        {"one a\ntwo a\nthree a", "/a\\n<CR>ggcgNx<Esc>j.", "one xtwo xthree a", 9},
        {"one a\ntwo a\nthree a\nfour", "/a\\n<CR>c2gnX<Esc>", "one a\ntwo Xthree a\nfour", 10},
        {"one a\ntwo a\nthree a\nfour", "/a\\ntwo<CR>dgn", "one  a\nthree a\nfour", 4},
        {"one a\n\ntwo a\n\nx", "/^\\n<CR>dgn.", "one a\ntwo a\nx", 12},
        {"one a\n\ntwo a\n\nx", "/^\\n<CR>dgN.", "one a\ntwo a\nx", 12},
        {"one a\n\ntwo a\n\nx", "/a\\n\\n<CR>dgn.", "one two x", 8},
        {"one\ntwo\nthree", "/\\n<CR>gUgn", "one\ntwo\nthree", 2},
        {"one\ntwo\nthree", "/e\\n<CR>gUgn", "onE\ntwo\nthree", 2},
        {"one\ntwo\nthree", "/e\\n<CR>>gn", "\tone\ntwo\nthree", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void a_substitution_again_takes_as_many_lines_as_its_count(void) {
    static const typed_case cases[] = {
        {"a1\na2\na3\na4\na5", ":s/a/b/<CR>j&", "b1\nb2\na3\na4\na5", 3},
        {"a1\na2\na3\na4\na5", ":s/a/b/<CR>j3&", "b1\nb2\nb3\nb4\na5", 9},
        {"a1\na2\na3", ":s/a/b/<CR>j9&", "b1\na2\na3", 3}, // Too many are none.
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void a_shift_by_name_keeps_the_column(void) {
    static const typed_case cases[] = {
        {"wo\nab", "2l:%<lt><CR>ix<Esc>", "wo\naxb", 4},
        {"wo\nab", "l:<lt><CR>ix<Esc>", "wxo\nab", 1},
        {"wo\nab", "l:2<lt><CR>ix<Esc>", "wo\naxb", 4},
        {"o\n\n\n\ne\t", ":><CR>4dd", "e\t", 0},
        {"o\n\ne\t", ":><CR>2dd", "e\t", 0},
        {"o\ne\t", ":><CR>dd", "e\t", 0},
        {"o\nab c", ":><CR>dd", "ab c", 0},
        {"o\nab c", ":><CR>j", "\to\nab c", 3},
        {"o\nab c", "l:><CR>j", "\to\nab c", 3},
        {"ooo\nab c", "ll:><CR>j", "\tooo\nab c", 7},
        // The cursor of Neovim goes over all the lines, and an empty one has no column.
        {"abc\n\nend", "ll:.,$<lt><CR>ix<Esc>", "abc\n\nxend", 5},
        {"abc\nabc\nend", "ll:.,$<lt><CR>ix<Esc>", "abc\nabc\nenxd", 10},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `n` after `&` looks for what it did before, and the flag `r` takes that pattern.
static void a_substitution_again_leaves_the_last_search(void) {
    static const typed_case cases[] = {
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:&&<CR>nix<Esc>", "x o b\nxo a b", 6},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>&nix<Esc>", "x o b\nxo a b", 6},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>&:s//z/<CR>", "x z b\no a b", 0},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:&&<CR>:s//z/<CR>", "x z b\no a b", 0},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:%&&<CR>g&", "x x b\nx x b", 6},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:s<CR>nix<Esc>", "x o b\nxo a b", 6},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:&r<CR>nix<Esc>", "x x b\nxo a b", 6},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:g/b/&&<CR>nix<Esc>", "x o x\nxo a x", 6},
        {"a o b\no a b", ":s/a/x/<CR>?b<CR>&nix<Esc>", "x o xb\no x b", 4},
        {"o a o", ":s/a/x/<CR>/o<CR>u&i<C-r>/<Esc>", "oo x o", 0},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:&r<CR>:&&<CR>", "x x b\no a b", 0},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:s r<CR>", "x x b\no a b", 0},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:&&r<CR>", "x x b\no a b", 0},
        {"a o b\no a b", ":s/a/x/<CR>/o<CR>:g/b/&r<CR>nix<Esc>", "x o x\nxo a x", 6},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `e`, `b`, a search and a mark, and then `j` or `k`. The others leave the column that `j` had.
static void a_motion_that_fails_measures_the_column_again(void) {
    static const typed_case cases[] = {
        {"\tg\n", "wGekx", "g\n", 0},
        {"\tg\n", "wGEkx", "g\n", 0},
        {"\tg\n", "wGwkx", "g\n", 0},
        {"\tg\n", "wGWkx", "g\n", 0},
        {"\n\tg", "jllggbjx", "\ng", 1},
        {"\n\tg", "jllggBjx", "\ng", 1},
        {"\n\tg", "jllgggejx", "\ng", 1},
        {"\n\tg", "jllgggEjx", "\ng", 1},
        {"\tg\n", "wGnkx", "g\n", 0},
        {"\n\tg", "jllggnjx", "\ng", 1},
        {"\tg\n\n\tg\n", "wjnkx", "g\n\n\tg\n", 0},
        {"\tg\n", "wG'zkx", "g\n", 0},
        {"\n\tg", "jllgg'zjx", "\ng", 1},
        {"\tg\n\n\tg\n", "wj'zkx", "g\n\n\tg\n", 0},
        {"\tg\n", "wG`zkx", "g\n", 0},
        {"\n\tg", "jllgg`zjx", "\ng", 1},
        {"\tg\n\n\tg\n", "wj`zkx", "g\n\n\tg\n", 0},
        {"\tg\n", "wG5ekx", "g\n", 0},
        {"\tg\n", "wG5wkx", "g\n", 0},
        {"\n\tg", "jllgg5bjx", "\ng", 1},
        {"\n\tg", "jllggdbjx", "\ng", 1},
        {"\tg\n", "wG/zz<CR>kx", "g\n", 0},
        {"\tg\n", "wG?zz<CR>kx", "g\n", 0},
        {"\n\tg", "jllgg?zz<CR>jx", "\ng", 1},
        {"\tg\n", "wGvek<Esc>x", "g\n", 0},
        {"\tg\n", "wGvwk<Esc>x", "g\n", 0},
        {"\tg\n", "wGd'zkx", "g\n", 0},
        {"\tg\n", "wGd/zz<CR>kx", "g\n", 0},
        {"\tg\n", "wG<C-v>ekx", "g\n", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The blanks of the line are counted once, and not again for each one. With the sanitizers
/// that took minutes.
static void a_block_is_found_after_many_blanks(void) {
    static char text[80100];
    (void)snprintf(text, sizeof(text), "one {\n%80000stwo }\n", "");
    static const char *const keys[] = {"2G0ya{", "2G0vi{<Esc>", "2G$yi{"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).message_level != BLK_VIM_FAILS);
        vim_world_close(&world);
    }
}

/// A zero before a number is not octal until `'nrformats'` says so. As Neovim 0.13 with its usual
/// options.
static void a_number_with_a_zero_before_is_decimal(void) {
    static const typed_case cases[] = {
        {"07", "<C-a>", "08", 1},
        {"v1.09.07", "$<C-a>", "v1.09.08", 7},
        {"2026.12.07", "$<C-a>", "2026.12.08", 9},
        {"010", "<C-x>", "009", 2},
        {"-07", "<C-a>", "-06", 2},
        {"08", "<C-x>", "07", 1},
        {"000", "<C-x>", "-001", 3},
        {"0x0f", "<C-a>", "0x10", 3},
        {"0b11", "<C-a>", "0b100", 4},
        {"07", ":set nf+=octal<CR><C-a>", "010", 2},
        {"07", ":set nf=octal<CR><C-a>", "010", 2},
        {"img07.png\nimg07.png\nimg07.png", "VGg<C-a>", "img08.png\nimg09.png\nimg10.png", 0},
        {"099", "<C-a>", "100", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// For an operator, `%` from an `#if` to its `#endif` goes by lines. As Neovim 0.13 and Vim 9.
static void a_condition_goes_by_lines(void) {
    static const typed_case cases[] = {
        {"#if x\n#endif\nend", "d%", "end", 0},
        {"#if x\na\n#else\nb\n#endif\nend", "d%", "b\n#endif\nend", 0},
        {"#if x\na\n#else\nb\n#endif\nend", "y%P",
            "#if x\na\n#else\n#if x\na\n#else\nb\n#endif\nend", 0},
        {"#if x\na\n#else\nb\n#endif\nend", "c%z<Esc>", "z\nb\n#endif\nend", 0},
        {"#if x\na\n#else\nb\n#endif\nend", "jjd%", "#if x\na\nend", 8},
        {"#if x\na\n#endif\nend", "jjd%", "end", 0},
        {"#if x\na\n#endif\nend", "v%d", "endif\nend", 0},
        {"  #if x\na\n  #endif\nend", "d%", "end", 0},
        {"#if x\na\n#endif\nend", "lld%", "end", 2},
        {"#if x\na\n#endif\nend", ":set sw=4<CR>>%", "    #if x\n    a\n    #endif\nend", 0},
        {"#if x\na\n#endif\nend", "dv%", "#endif\nend", 0},
        {"#if x\na\n#endif\nend", "d<C-v>%", "if x\n\nendif\nend", 0},
        {"#if x\na\n#endif\nend", "g~%", "#IF X\nA\n#ENDIF\nend", 0},
        {"/* a\nb */\nend", "d%", "end", 0},
        {"#if x\na\n#endif", "d%", "", 0},
        {"end\n#if x\na\n#endif", "jd%", "end", 0},
        {"#if x\na\n#endif\nend", "d%p", "end\n#if x\na\n#endif", 4},
        {"#if x\na\n#endif\nend", "jjy%x", "if x\na\n#endif\nend", 0},
        {"#if x\na\n#endif\nend", "jj$y%x", "if x\na\n#endif\nend", 0},
        {"#if x\na\n#endif\nend", "d%.u", "#if x\na\n#endif\nend", 0},
        {"#if x\na\n#endif\nend", ":set nosol<CR>lld%x", "en", 1},
        {"#if x\na\n#endif\nend", "ll%x", "#if x\na\nendif\nend", 8},
        {"#if (x)\na\n#endif\nend", "ll%x", "#if (x\na\n#endif\nend", 5},
        {"#if (x)\na\n#endif\nend", "$%x", "#if x)\na\n#endif\nend", 4},
        {"#if (x) y\na\n#endif\nend", "$%x", "#if (x) y\na\nendif\nend", 12},
        {"#define x\na\n#endif\nend", "ll%x", "#dfine x\na\n#endif\nend", 2},
        {"#if x\na\n#endif\nend", "llv%d", "#iendif\nend", 2},
        {"#if x\na\n#else\n#endif\nend", "3%x", "if x\na\n#else\n#endif\nend", 0},
        {"  #if x\na\n  #endif\nend", "$y%P", "  #if x\na\n  #endif\n  #if x\na\n  #endif\nend", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Where two backquotes go after a line of `:` that was typed in the fifth line, with a jump from
/// the first one before. As Neovim 0.13.
static void a_line_of_commands_keeps_the_place_where_it_was_typed(void) {
    static const struct {
        const char *line;
        uint64_t cursor;
    } cases[] = {
        {":2", 0},
        {":+1", 0},
        {":5", 0},
        {":/2/", 0},
        {":$", 0},
        {":-2", 0},
        {":6;+1", 0},
        {":2|3", 8},
        {":2|", 8},
        {":1,2d", 4},
        {":7d", 8},
        {":d", 0},
        {":4,6d", 0},
        {":1,2d|1d", 2},
        {":>", 8},
        {":1>", 9},
        {":7<lt>", 8},
        {":6>>", 8},
        {":2p", 8},
        {":p", 0},
        {":2nu", 8},
        {":2=", 0},
        {":1,2j", 0},
        {":1,2y", 0},
        {":1,2m4", 4},
        {":1t3", 0},
        {":1,2s/$/z/", 10},
        {":%s/2//n", 0},
        {":s/zz//e", 0},
        {":g/2/d", 6},
        {":g/2/s/2/x/n", 8},
        {":g/[12]/>", 10},
        {":2normal x", 0},
        {":2k a", 0},
        {":sort", 0},
        {":g/3/2", 8},
    };
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        char keys[64];
        vim_world_open(&world, vim_piece("1\n2\n3\n4\n5\n6\n7"), 0, (vim_world_size){0});
        (void)snprintf(keys, sizeof(keys), "3Gjj%s<CR>``", cases[index].line);
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        const uint64_t cursor = vim_world_state(&world).cursor;
        if (cursor != cases[index].cursor) {
            (void)fprintf(stderr, "%s goes to %u\n", keys, (uint32_t)cursor);
            wrong += 1;
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

#define AREA_TEXT                                                                                  \
    "\tone 1 two\n\t2 four five\n\tsix 3 seven\n\tab cd 4 ef\n\tgh 5 ij\n\tkl 6 mn op\n\tqr 7 st " \
    "uv\n"

/// `.` does what the same keys do there. So it is for each command that changes an area, whatever
/// its kind. As in Neovim 0.13, the ones that take whole lines are done as `d` and `c`.
static void the_dot_is_as_the_command_over_an_area(void) {
    static const char *const areas[] = {"v", "vll", "vj", "vjl", "v$", "V", "Vj", "<C-v>",
        "<C-v>jl", "<C-v>j", "<C-v>ll", "<C-v>j$"};
    static const char *const commands[] = {"d", "x", "X", "D", "cZ<Esc>", "sZ<Esc>", "CZ<Esc>",
        "SZ<Esc>", "RZ<Esc>", "rz", "~", "U", "u", "g~", "g?", ">", "2>", "<lt>", "J", "gJ", "P",
        "2P", "IZ<Esc>", "AZ<Esc>", "3IZ<Esc>", "3AZ<Esc>", "Iab<Esc>", "Aab<Esc>", "<C-a>",
        "g<C-a>"};
    for (uint32_t area = 0; area < sizeof(areas) / sizeof(areas[0]); area += 1) {
        for (uint32_t one = 0; one < sizeof(commands) / sizeof(commands[0]); one += 1) {
            const char first = commands[one][0];
            const bool are_lines = first == 'C' || first == 'S' || first == 'R';
            const char *plain = commands[one];
            if (are_lines) plain = "cZ<Esc>";
            if (first == 'D' || first == 'X') plain = "d";
            if (first == '3') plain += 1; // The count of `I` and `A` is of the first time.
            char again[64] = "4G02l";
            char typed[256];
            test_text_add(again, sizeof(again), areas[area]);
            test_text_add(again, sizeof(again), plain);
            vim_world world;
            vim_world_open(&world, vim_piece(AREA_TEXT), 0, (vim_world_size){0});
            TEST_CHECK(vim_world_keys(&world, "wylgg02l") == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, areas[area]) == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, commands[one]) == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, "4G02l.") == BLK_OK);
            (void)vim_world_text(&world, typed, sizeof(typed));
            TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, again) == BLK_OK);
            vim_world_check(&world, typed, vim_world_state(&world).cursor);
            vim_world_close(&world);
        }
    }
}

/// The letters of a register, or its lines, take the place of an area of letters. What is before it
/// and after it stays, wherever it ends. Only a block goes in more rows.
static void a_put_over_letters_changes_nothing_around_them(void) {
    static const char text[] = "ab cd\nefgh ij\n\nklm nopq\nr\nstuv wx";
    static const char *const registers[] = {"X", "Xy z", "X\nyz", "X\nyz\n"};
    static const char *const puts[] = {"p", "P", "gp", "2p"};
    const uint32_t size = sizeof(text) - 1U;
    for (uint32_t area = 0; area < size * size; area += 1) {
        const uint32_t start = area / size;
        const uint32_t end = area % size;
        if (end < start || text[start] == '\n' || text[end] == '\n') continue;
        const char *put = puts[area % 4U];
        const char *letters = registers[area / 4U % 4U];
        const bool are_lines = letters[strlen(letters) - 1U] == '\n';
        char after[256];
        char keys[64];
        (void)snprintf(after, sizeof(after), "%.*s%s%s%s%s", (int)start, text,
            are_lines ? "\n" : "", letters, put[0] == '2' ? letters : "", text + end + 1U);
        (void)snprintf(
            keys, sizeof(keys), "%ugov%ugo\"a%s", (uint32_t)start + 1U, (uint32_t)end + 1U, put);
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(blk_vim_register_set(world.vim, 'a', vim_piece(letters),
                       are_lines ? BLK_VIM_LINES : BLK_VIM_CHARS) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        vim_world_check(&world, after, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// Letters of one line go in each row of a block, and only once over letters and lines.
static void a_put_over_an_area_goes_where_the_area_was(void) {
    static const typed_case cases[] = {
        {"aaa bbb\nccc ddd\neee fff", "yiwwvjp", "aaa aaadd\neee fff", 6},
        {"aaa bbb\nccc ddd\neee fff", "y$wvjP", "aaa aaa bbbdd\neee fff", 10},
        {"One two\nSix seven.\nEight.", "ylvjp", "Oix seven.\nEight.", 0},
        {"aaa bbb\nccc ddd\neee fff\nggg hhh", "yiwwvjjp", "aaa aaaff\nggg hhh", 6},
        {"aaa bbb\nccc ddd\neee fff\nggg hhh", "yiwjwvkp", "aaa aaadd\neee fff\nggg hhh", 6},
        {"aaa bbb\nccc ddd\neee fff\nggg hhh", "yiww<C-v>jp",
            "aaa aaabb\nccc aaadd\neee fff\nggg hhh", 6},
        {"aaa bbb\nccc ddd\neee fff\nggg hhh", "yiwwVjp", "aaa\neee fff\nggg hhh", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The keys of a macro do the same in each mode by hand, with `@`, and while `q` records them.
static void a_macro_does_what_its_keys_do_in_each_mode(void) {
    static const char *const modes[] = {"", "v", "V", "<C-v>", "jlvk"};
    static const char *const macros[] = {"l", "j", "w", "3l", "fx", "jl", "$", "/a<CR>", "ma", "0"};
    static const char *const ends[] = {"d", "y", "~", "<Esc>x", "rx"};
    for (uint32_t index = 0; index < 5U * 10U * 5U; index += 1) {
        const char *mode = modes[index % 5U];
        const char *macro = macros[index / 5U % 10U];
        const char *end = ends[index / 50U];
        char keys[3][64];
        (void)snprintf(keys[0], sizeof(keys[0]), "%s%s%s", mode, macro, end);
        (void)snprintf(keys[1], sizeof(keys[1]), "qz%sqgg0%s@z%s", macro, mode, end);
        (void)snprintf(keys[2], sizeof(keys[2]), "%sqz%sq%s", mode, macro, end);
        char texts[3][256];
        uint64_t cursors[3];
        for (uint32_t way = 0; way < 3U; way += 1) {
            vim_world world;
            vim_world_open(&world, vim_piece("one two\nxab x cd\nfour a"), 0, (vim_world_size){0});
            TEST_CHECK(vim_world_keys(&world, keys[way]) == BLK_OK);
            (void)vim_world_text(&world, texts[way], sizeof(texts[way]));
            cursors[way] = vim_world_state(&world).cursor;
            vim_world_close(&world);
        }
        if (strcmp(texts[0], texts[1]) != 0) (void)fprintf(stderr, "%s\n", keys[1]);
        if (strcmp(texts[0], texts[2]) != 0) (void)fprintf(stderr, "%s\n", keys[2]);
        TEST_CHECK(strcmp(texts[0], texts[1]) == 0 && cursors[0] == cursors[1]);
        TEST_CHECK(strcmp(texts[0], texts[2]) == 0 && cursors[0] == cursors[2]);
    }
}

/// `@`, `q`, `@:` and CTRL-W are keys of Visual mode too, and the area stays for what comes next.
static void a_macro_runs_and_ends_with_something_selected(void) {
    static const typed_case cases[] = {
        {"foo bar baz qux", ":let @z='ll'<CR>v@zd", " bar baz qux", 0},
        {"foo bar\nab cd\nx yz", ":let @z='j'<CR>V@zd", "x yz", 0},
        {"foo bar baz qux", "qzvllq<Esc>0@zd", " bar baz qux", 0},
        {"foo bar baz qux", ":let @z='l'<CR>v3@zd", "bar baz qux", 0},
        {"foo bar baz qux", ":let @z='l'<CR>v@z@@d", " bar baz qux", 0},
        {"foo bar baz qux", ":let @z='l'<CR>v@z2@@d", "bar baz qux", 0},
        {"foo bar baz qux", ":let @z='ld'<CR>v@z@z", "o bar baz qux", 1},
        {"foo bar baz qux", ":let @z='ld'<CR>v2@z", "o bar baz qux", 1},
        {"foo bar baz qux", ":let @z='fxl'<CR>v@zd", "", 0},
        {"foo bar\nab cd\nx yz", ":let @z='j'<CR><C-v>l@zd", "o bar\n cd\nx yz", 0},
        {"foo bar\nab cd\nx yz", "qavjqd", "b cd\nx yz", 0},
        {"foo bar\nab cd\nx yz", "qavj\"ayqx", "oo bar\nab cd\nx yz", 0},
        {"foo bar\nab cd\nx yz", "qavlqlqAlqd:let @b=@a<CR>", "bar\nab cd\nx yz", 0},
        {"foo bar\nab cd\nx yz\nq", ":s/b/X/<CR>jVj@:", "foo Xar\naX cd\nx yz\nq", 8},
        {"foo bar\nab cd\nx yb\nq", "Vj:s/a/X/<CR>jV@:", "foo bXr\nXb cd\nx yb\nq", 14},
        {"foo bar\nab cd\nx yb\nq\nw\nr\nt", "V:d<CR>Vj@:", "q\nw\nr\nt", 0},
        {"foo bar\nab cd\nx yb\nq\nw\nr\nt", "V:d<CR>Vj2@:", "w\nr\nt", 0},
        {"foo bar baz", ":let @z='l'<CR>i<C-o>v@zdZ<Esc>", "Zo bar baz", 0},
        {"foo bar baz", ":let @z='ld'<CR>i<C-o>v@zZ<Esc>", "Zo bar baz", 0},
        {"foo bar baz", ":let @z='ldx'<CR>wi<C-o>v@zZ<Esc>", "foo Z baz", 4},
        {"foo bar baz", ":let @z='lo'<CR>wi<C-o>v@zdZ<Esc>", "foo Zr baz", 4},
        {"foo bar baz", "v@!d", "oo bar baz", 0},
        {"foo bar baz", "vq!d", "oo bar baz", 0},
        {"foo bar baz", "v@<Esc>d", "oo bar baz", 0},
        {"foo bar baz", "vl\"a@zd", "o bar baz", 0},
        {"foo bar baz", ":let @z='l'<CR>v\"a@zd:let @b=@a<CR>", "o bar baz", 0},
        {"foo bar\nab cd\nx yz", "V<C-w>xd", "ab cd\nx yz", 0},
        {"foo bar\nab cd\nx yz", "vl<C-w>kd", "o bar\nab cd\nx yz", 0},
        {"foo bar baz", "v<C-v>@@ld", "o bar baz", 0},
        {"foo bar baz", "v@yd", "oo bar baz", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The quotes do not hide the brackets that are around the string.
static void brackets_are_found_from_inside_of_a_string(void) {
    static const typed_case cases[] = {
        {"foo(\"a b\");\nbar(1);", "fbci(NEW<Esc>", "foo(NEW);\nbar(1);", 6},
        {"{ \"a\": 1, \"b\": \"c d\" }\n{ x }", "fcdi{", "{}\n{ x }", 1},
        {"foo(\"a b\");\nbar(1);", "fbda(", "foo;\nbar(1);", 3},
        {"a[\"b\"]", "3lva[d", "a", 0},
        {"f(\"a)b\")", "3ldi(", "f()", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
    static const char *const styles[] = {"atomis", "vim"};
    for (uint32_t index = 0; index < 2; index += 1) {
        vim_world world;
        char style[64];
        (void)snprintf(style, sizeof(style), "set surroundstyle=%s", styles[index]);
        vim_world_open(&world, vim_piece("a(\nfoo(\"b c\"))"), 9, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "nmap ds <Plug>(surround-delete)") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, style) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "ds)") == BLK_OK);
        vim_world_check(&world, "a(\nfoo\"b c\")", 6);
        vim_world_close(&world);
    }
}

/// What is typed after the `/` is of an earlier key than the letter of the pair.
static void a_surround_up_to_a_match_is_done_again(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("a b c b\nd e f b"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_command(&world, "nmap ys <Plug>(surround-add)") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "ys/c<CR>") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "\"a note that is long enough") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, ")") == BLK_OK);
    vim_world_check(&world, "(a b )c b\nd e f b", 0);
    TEST_CHECK(vim_world_keys(&world, "w.") == BLK_OK);
    vim_world_check(&world, "((a b ))c b\nd e f b", 1);
    vim_world_close(&world);
}

/// The one inside is for the line that the other one is in. Only one for all of the text may say
/// it.
static void a_global_may_have_another_inside(void) {
    static const char *const text = "foo a\nfoo bar\nbar\nfoo c";
    static const typed_case cases[] = {
        {text, ":g/foo/v/bar/d<CR>", "foo bar\nbar", 8},
        {text, ":g/foo/g!/bar/s/o/0/<CR>", "f0o a\nfoo bar\nbar\nf0o c", 18},
        {text, ":v/foo/g/bar/d<CR>", "foo a\nfoo bar\nfoo c", 14},
        {text, ":g/foo/g/bar/g/foo/d<CR>", "foo a\nbar\nfoo c", 10},
        {text, ":g/bar/g//s//X/<CR>", "foo a\nfoo X\nX\nfoo c", 12},
        {text, ":g/foo/g/foo/s/o/0/|s/o/1/<CR>", "f01 a\nf01 bar\nbar\nf01 c", 18},
        {text, ":g/foo/g/foo/norm Ax<CR>", "foo ax\nfoo barx\nbar\nfoo cx", 25},
        {text, ":g/foo/%g/bar/d<CR>", "foo a\nbar\nfoo c", 10},
        {text, ":g/foo/1,2g/bar/d<CR>", "foo a\nfoo bar\nbar\nfoo c", 0},
        {text, ":g/foo/.g/bar/d<CR>", "foo a\nfoo bar\nbar\nfoo c", 0},
        // All of it is one step of undo, which goes to where the cursor was.
        {text, ":g/foo/g/bar/d<CR>u", "foo a\nfoo bar\nbar\nfoo c", 0},
        {text, ":g/bar/s/a/b/|s/b/c/<CR>u", "foo a\nfoo bar\nbar\nfoo c", 0},
        // An error ends both.
        {"z\nb\nz\nb\nz", ":g/b/g/b/m$|+1d<CR>", "z\nz\nb\nz\nb", 8},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The ones that go away while it goes on are not done, and the ones that move are.
static void a_global_follows_its_lines(void) {
    static const typed_case cases[] = {
        {"a\nb\nc\nd", ":g/^/m$<CR>", "a\nb\nc\nd", 6},
        {"a\nb\nc\nd", ":g/^/co$<CR>", "a\nb\nc\nd\na\nb\nc\nd", 14},
        {"a\nb\nc\nd", ":g/^/$d<CR>", "a\nb", 2},
        {"a\nb\nc\nd\ne", ":g/^/+1d<CR>", "a\nc\ne", 4},
        {"a\nb\nc\nd\ne", ":g/[a-c]/+1,+2d<CR>", "a\nd\ne", 2},
        {"a\nb\nc", ":g/^/$m0<CR>", "b\nc\na", 0},
        {"a\n\nb\nc", ":g/^$/$d<CR>", "a\n\nb", 3},
        {"a\n\nz\nz", ":v/[az]/$m0<CR>", "z\na\n\nz", 0},
        {"c\n\nz", ":v/z/$m0<CR>", "\nz\nc", 0},
        {"c\n\nz", ":v/z/$d<CR>", "c", 0},
        {"z\n\nz", ":v/z/$m0|$m0<CR>", "\nz\nz", 0},
        {"a\nb\nc", ":g/^/d A<CR>\"ap", "\na\nb\nc", 1},
        {"a\nb\nc", ":g/^/norm \"Add<CR>\"ap", "\na\nb\nc", 1},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void enter_in_place_of_a_letter_is_a_change(void) {
    static const typed_case cases[] = {
        {"aa bb cc", "4lr<CR>gg`[", "aa b\ncc", 3},
        {"aa bb cc", "4lr<CR>gg`]", "aa b\ncc", 5},
        {"aa bb cc", "3l3r<CR>gg`]", "aa \ncc", 4},
        {"  aa bb cc", "7l:set ai<CR>r<CR>gg`]", "  aa bb\n  cc", 10},
        {"  aa bb cc", "7l:set noai<CR>r<CR>gg`]", "  aa bb\ncc", 8},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// As with `j` in `'formatoptions'`, which Neovim has from the start.
static void two_lines_of_a_comment_are_one(void) {
#define SLASHES ":set commentstring=//\\ %s<CR>"
#define HASH ":set commentstring=#\\ %s<CR>"
    static const typed_case cases[] = {
        {"// aa\n// bb", SLASHES "J", "// aa bb", 5},
        {"// aa\n// bb", SLASHES "vjJ", "// aa bb", 5},
        {"// aa\n  // bb", SLASHES "gJ", "// aa bb", 5},
        {"// aa\n// bb", SLASHES ":1,2j<CR>", "// aa bb", 0},
        {"// aa\n//\n// bb", SLASHES "3J", "// aa bb", 5},
        {"x = 1; // aa\n/// bb", SLASHES "J", "x = 1; // aa bb", 12},
        {"/*\n * aa\n * bb\n */", SLASHES "4J", "/* aa bb */", 8},
        {"x = 1;\n// bb", SLASHES "J", "x = 1; // bb", 6},
        {"/* aa */\n// bb", SLASHES "J", "/* aa */ // bb", 8},
        {"/* aa */\n* bb", SLASHES "J", "/* aa */ * bb", 8},
        {"x\n* bb", SLASHES "J", "x * bb", 1},
        {"/* aa\n *b", SLASHES "J", "/* aa *b", 5},
        {"// aa\n// bb", HASH "J", "// aa // bb", 5},
        {"# aa\n# bb", HASH "J", "# aa bb", 4},
        {"# aa\n#bb", HASH "J", "# aa #bb", 4},
        {"<!-- a -->\n<!-- b -->", ":set commentstring=<lt>!--\\ %s\\ --><CR>J",
            "<!-- a --> <!-- b -->", 10},
        {"// aa\n// bb", ":set commentstring=<CR>J", "// aa // bb", 5},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Where `%` goes, with the comments of C.
typedef struct match_case {
    const char *text;
    const char *keys;
    uint64_t cursor;
} match_case;

/// The answers of Neovim 0.13: a bracket in a comment is not for one that is out of it, and from
/// inside of a comment they are as any other.
static const match_case match_cases[] = {
    {"int f(void) {\n  // }\n  return 1;\n}\nint g;", SLASHES "12l%", 33},
    {"int f(void) {\n  // }\n  return 1;\n}\nint g;", SLASHES "4G0%", 12},
    {"int f(void) {\n  /* } */\n  return 1;\n}\nint g;", SLASHES "12l%", 36},
    {"int f(void) {\n  /* } */\n  return 1;\n}\nint g;", SLASHES "4G0%", 12},
    {"int f(void) {\n  /* }\n   } */\n  return 1;\n}\nint g;", SLASHES "12l%", 41},
    {"int f(void) {\n  /* }\n   { } */\n  return 1;\n}\nint g;", SLASHES "5G0%", 12},
    {"f(a, // )\nb)", SLASHES "1l%", 11},
    {"f(a, // )\nb)", SLASHES "2G01l%", 1},
    {"x // ( a\n b )", SLASHES "2G03l%", 12},
    {"(http://a.b/c)", SLASHES "%", 0},
    {"a(\"/*\", b)", SLASHES "1l%", 9},
    {"a(\"/*\", b) */", SLASHES "9l%", 1},
    {"{ '/*' }", SLASHES "%", 0},
    {"{ '//' }", SLASHES "7l%", 0},
    {"{ a */ }", SLASHES "7l%", 7},
    {"( a // b ( \n )", SLASHES "2G01l%", 0},
    {"( a // b ) c\n )", SLASHES "2G01l%", 0},
    {"{ /* a // } */ }", SLASHES "%", 0},
    {"{ /* } \n }", SLASHES "%", 0},
    {"// {\n}", SLASHES "2G0%", 5},
    {"/* {\n*/ }", SLASHES "2G03l%", 8},
    {"{ /* http://x\n } */\n }", SLASHES "%", 21},
    {"{ /* http://x\n } */\n }", SLASHES "3G01l%", 0},
    {"{ // /* } \n } /* a */ }", SLASHES "2G012l%", 22},
    {"/* ( */ /* ) */ )", SLASHES "3l%", 16},
    {"{ /*/ } */ }", SLASHES "%", 6},
    {"{ \"\\\"//\" }", SLASHES "%", 0},
    {"{ \"a // }\n}", SLASHES "%", 8},
    {"{ /* \"*/ }", SLASHES "%", 9},
    {"{ /* \" } \" */ }", SLASHES "%", 14},
    {"// a { b\n// c } d\n}", SLASHES "5l%", 14},
    {"{\n * }\n */\n}", SLASHES "4G0%", 11},
    {"{ '\"' // }\n}", SLASHES "%", 11},
    {"{ // }", SLASHES "%", 0},
    {"/* a\n// { b\n } */ }", SLASHES "2G03l%", 13},
    {"/* a\n// { b\n } */ }", SLASHES "3G01l%", 13},
    {"// {\n /* } */\n}", SLASHES "3l%", 9},
    {"{ /* a *//* } */ }\n}", SLASHES "%", 17},
    {"{ /* a *// } b\n}", SLASHES "%", 15},
    {"{ \"*/\" /* } */ }", SLASHES "15l%", 0},
    {"{ // /* a\n b */ c }", SLASHES "2G08l%", 0},
    {"{ \"/*\" a\n b */ c }", SLASHES "2G08l%", 17},
    {"{ /* } \"*/\" c\n }", SLASHES "%", 0},
    {"{ /* } \"*/ c\n }", SLASHES "2G01l%", 0},
    {"( a //* )\n)", SLASHES "%", 10},
    {"( a **/ ) /** ( **/ )", SLASHES "20l%", 20},
    // Which bracket it takes, and the start and the end of a comment.
    {"x // (a)", SLASHES "%", 0},
    {"/* a\n /* b */", SLASHES "2G$%", 0},
    {"/*/ a\n/* a */", SLASHES "2G$%", 6},
    {"{\na *///}(*/", SLASHES "2G0%", 0},
    {"{ a // } b", SLASHES "2l%", 0},
    {"x // (a", SLASHES "%", 0},
    {"{ a */* } */ }", SLASHES "%", 13},
    {"(/*/*\"{)", SLASHES "%", 7},
    {"/* /* */", SLASHES "7l%", 0},
    {"/* a */* b */", SLASHES "12l%", 12},
    {"/**/*/", SLASHES "4l%", 4},
    {"/* a */", SLASHES "l%", 6},
    {"/*/* a */", SLASHES "8l%", 0},
    {"x /* (a) */ (b)", SLASHES "%", 7},
    {"x //* b */", SLASHES "8l%", 8},
};

static void a_match_leaves_the_comments_out(void) {
    for (uint32_t index = 0; index < sizeof(match_cases) / sizeof(match_cases[0]); index += 1) {
        const match_case *place = &match_cases[index];
        const typed_case own = {place->text, place->keys, place->text, place->cursor};
        check_typed(&own, 1);
    }
    static const typed_case cases[] = {
        {"int f(void) {\n  // }\n  return 1;\n}\nint g;", SLASHES "f{d%", "int f(void) \nint g;",
            11},
        {"int f(void) {\n  // }\n  return 1;\n}\nint g;", SLASHES "4Gv%d", "int f(void) \nint g;",
            11},
        {"a {\n  /* } */\n}", ":set commentstring=/*\\ %s\\ */<CR>f{d%", "a ", 1},
        // `[/` goes over the end of one, and `%` does not.
        {"a /* x\nb */ c", SLASHES "j7l[/d$", "a \nb */ c", 1},
        {"/* a */ /* b */ c", SLASHES "$[/D", "/* a */ ", 7},
        // A `/` between two stars starts it, if nothing did before.
        {"x /*/*/ b", SLASHES "$[/rX", "x /*X*/ b", 4},
        {"x */*/ b", SLASHES "$[/rX", "x *X*/ b", 3},
        {"x **/*/ b", SLASHES "$[/rX", "x **X*/ b", 4},
        {"*/*/(}////", SLASHES "$[/rX", "*X*/(}////", 1},
        {"/* a */ /* b */ c", SLASHES "$2[/D", "", 0},
        {"/* a /* b */ c", SLASHES "$[/D", "", 0},
        // Without the comments of C, it is text.
        {"a {\n  // }\n}", HASH "f{d%", "a \n}", 1},
        {"a {\n  // }\n}", "f{d%", "a \n}", 1},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Neovim takes a quote that nobody closes, as the last one, up to the end of the text.
static void an_attribute_may_have_the_letters_of_a_tag(void) {
    static const typed_case cases[] = {
        {"<b @click=\"() => go()\">Save</b>", "fScitOk<Esc>", "<b @click=\"() => go()\">Ok</b>",
            24},
        {"<p><b title=\"a<c\">text</b></p>", "20ldit", "<p><b title=\"a<c\"></b></p>", 18},
        {"<a href='x>y'>text</a>", "16ldit", "<a href='x>y'></a>", 14},
        {"<a v-if = \"a > 1\" b>text</a>", "22ldit", "<a v-if = \"a > 1\" b></a>", 20},
        {"<a x=\"b>c\">text</a>", "7lvitd", "<a x=\"b>c\"></a>", 11},
        {"<i><b x=\">\">t</b></i>", "13lvititd", "<i></i>", 3},
        {"<P>text</p>", "4ldit", "<P></p>", 3},
        {"<Foo><foo>text</FOO></foo>", "12ld2it", "<Foo></foo>", 5},
        {"<a x=\"y>text</a>\n<b x=\"z\">w</b>", "10ldit", "<a x=\"y></a>\n<b x=\"z\">w</b>", 8},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Vim says that it is an error, and the area stays as it was.
static void an_empty_pair_is_not_selected(void) {
    static const typed_case cases[] = {
        {"main() {", "vibcint a<Esc>", "int aain() {", 4},
        {"main() {", "vi(d", "ain() {", 0},
        {"if (x) {}", "viBd", "f (x) {}", 0},
        {"int a[] = f(b[0]);", "vi[d", "nt a[] = f(b[0]);", 0},
        {"f() {", "2lvi(d", "f( {", 2},
        {"a <>", "vi>d", " <>", 0},
        {"f(()) {", "3lvi(d", "f(() {", 3},
        {"f(()) {", "3lva(d", "f() {", 2},
        {"main() {", "ci(a<Esc>", "main(a) {", 5},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// After `$`, a block takes each line up to its end, until a motion goes to a column of its own,
/// whatever its keys are. The rows are what Neovim does with `r#` after each motion.
static void a_motion_after_the_end_gives_a_block_its_column_back(void) {
    static const struct {
        const char *motion;
        const char *after;
    } cases[] = {
        {"h", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"2h", "foo ba ####a a\nx ba (y####a\nfo. Ab"},
        {"0", "########b) a a\n######## z a\nfo. Ab"},
        {"^", "########b) a a\n######## z a\nfo. Ab"},
        {"b", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"B", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"ge", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"gE", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"(", "########b) a a\nx ba (y) z a\nfo. Ab"},
        {"{", "########b) a a\nx ba (y) z a\nfo. Ab"},
        {"g0", "########b) a a\n######## z a\nfo. Ab"},
        {"g^", "########b) a a\n######## z a\nfo. Ab"},
        {"gM", "foo ba##b) a a\nx ba (## z a\nfo. Ab"},
        {"F(", "foo b###b) a a\nx ba ### z a\nfo. Ab"},
        {"Tb", "foo#####b) a a\nx b##### z a\nfo. Ab"},
        {"`m", "foo ####b) a a\nx ba (y) z a\nfo. Ab"},
        {"'m", "########b) a a\nx ba (y) z a\nfo. Ab"},
        {"?a<CR>", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"/a<CR>", "foo b###b) a a\nx ba (y) z a\nfo. Ab"},
        {"N", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"#", "foo ba #######\nx ba (y#####\nfo. Ab"},
        {"*", "foo ba #######\nx ba (y#####\nfo. Ab"},
        {"go", "########b) a a\nx ba (y) z a\nfo. Ab"},
        {"4go", "foo#####b) a a\nx ba (y) z a\nfo. Ab"},
        {"4|", "foo#####b) a a\nx b##### z a\nfo. Ab"},
        {"-", "########b) a a\nx ba (y) z a\nfo. Ab"},
        {"+", "########b) a a\n######## z a\n######"},
        {"<BS>", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"<CR>", "########b) a a\n######## z a\n######"},
        {"<Home>", "########b) a a\n######## z a\nfo. Ab"},
        {"<Left>", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"is", "fo######b) a a\nx ###### z a\nfo####"},
        {"as", "foo#####b) a a\nx b##### z a\nfo.###"},
        {"ib", "foo ba ######a\nx ba (y#####\nfo. Ab"},
        {"ip", "########b) a a\n######## z a\n######"},
        {"Fb;", "fo######b) a a\nx ###### z a\nfo. Ab"},
        {"Fb,", "fo######b) a a\nx ###### z a\nfo. Ab"},
        {"g_", "foo ba ##### a\nx ba (y#####\nfo. Ab"},
        {"o", "foo ba ######a\nx ba (y#####\nfo. Ab"},
        {"O", "foo ba ######a\nx ba (y#####\nfo. Ab"},
        {"gg", "foo ba #######\nx ba (y) z a\nfo. Ab"},
        {"$", "foo ba #######\nx ba (y#####\nfo. Ab"},
        {"j", "foo ba########\nx ba (######\nfo. Ab"},
        {"k", "foo ba #######\nx ba (y) z a\nfo. Ab"},
        {"<Down>", "foo ba########\nx ba (######\nfo. Ab"},
        {"<Up>", "foo ba #######\nx ba (y) z a\nfo. Ab"},
        {"<End>", "foo ba #######\nx ba (y#####\nfo. Ab"},
        {"ma", "foo ba #######\nx ba (y#####\nfo. Ab"},
        {"jk", "foo ba #######\nx ba (y#####\nfo. Ab"},
        {"G", "foo ba########\nx ba (######\nfo. Ab"},
        {"gk", "foo ba #######\nx ba (y) z a\nfo. Ab"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        char keys[64];
        vim_world world;
        (void)snprintf(keys, sizeof(keys), "/a<CR>gg04lmmw<C-v>j$%sr#", cases[index].motion);
        vim_world_open(&world, vim_piece("foo ba (b) a a\nx ba (y) z a\nfo. Ab"), 0,
            (vim_world_size){.columns = 16, .rows = 22});
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// The same, with what else is done with a block and with `gv`.
static void a_block_knows_whether_it_goes_to_the_end(void) {
    static const typed_case cases[] = {
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$Fbd", "fooar baz ab\nxx r yyyyyy zzz", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$?a<CR>d", "foo ar baz ab\nxx br yyyyyy zzz",
            4},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$g0d", "ar baz ab\nr yyyyyy zzz", 0},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$h<Esc>0gvd", "foo \nxx b", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$<Esc>0gvd", "foo \nxx b", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$g_<Esc>0gvd", "foo \nxx b", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>$asd", "foo \nxx b", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w$<C-v>jd", "foo bar baz a\nxx bar yyyyyy", 12},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$gvd", "foo \nxx b", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$FbA#<Esc>",
            "foo b#ar baz ab\nxx ba#r yyyyyy zzz", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$Tay$p",
            "foo bar baz abba\nxx bar yyyyyy arzzz", 14},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$ma0`ad", "foo \nxx b", 3},
        {"foo bar baz ab\nxx bar yyyyyy zzz", "w<C-v>j$bjd", "foo \nxx bzz", 3},
        {"(foo) (x)\n(a b)\nc", "v3god", "o) (x)\n(a b)\nc", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// CTRL-O at the end of a line puts the cursor on the last letter for one command, and the insert
/// goes on in the column of after it. The rows are what Neovim does with each command.
static void a_command_of_an_insert_keeps_the_column_of_the_end(void) {
    static const struct {
        const char *command;
        const char *after;
    } cases[] = {
        {"j", "aa (x)\nbb bbb bb\n\tkZ"},
        {"k", "aa (x)Z\nbb bbb bb\n\tk"},
        {"jj", "aa (x)\nbb bbb bb\n\tkjZ"},
        {"G", "aa (x)\nbb bbb bb\n\tkZ"},
        {"gg", "aa (x)Z\nbb bbb bb\n\tk"},
        {"dd", "aa (x)\n\tkZ"},
        {">>", "aa (x)\n\tbZb bbb bb\n\tk"},
        {"<lt><lt>", "aa (x)\nbb bbb bbZ\n\tk"},
        {"dj", "aa (x)Z"},
        {"yk", "aa (x)Z\nbb bbb bb\n\tk"},
        {"yj", "aa (x)\nbb bbb bbZ\n\tk"},
        {"gUk", "AA (X)Z\nBB BBB BB\n\tk"},
        {"gUj", "aa (x)\nBB BBB BBZ\n\tK"},
        {"gUU", "aa (x)\nZBB BBB BB\n\tk"},
        {"yy", "aa (x)\nbb bbb bbZ\n\tk"},
        {"cc", "aa (x)\nZ\n\tk"},
        {"O", "aa (x)\nZ\nbb bbb bb\n\tk"},
        {"o", "aa (x)\nbb bbb bb\nZ\n\tk"},
        {"x", "aa (x)\nbb bbb bZ\n\tk"},
        {"D", "aa (x)\nbb bbb bZ\n\tk"},
        {"dw", "aa (x)\nbb bbb bZ\n\tk"},
        {"db", "aa (x)\nbb bbb bZ\n\tk"},
        {"diw", "aa (x)\nbb bbb Z\n\tk"},
        {"~", "aa (x)\nbb bbb bBZ\n\tk"},
        {"r#", "aa (x)\nbb bbb b#Z\n\tk"},
        {"w", "aa (x)\nbb bbb bb\n\tZk"},
        {"b", "aa (x)\nbb bbb Zbb\n\tk"},
        {"0", "aa (x)\nZbb bbb bb\n\tk"},
        {"$", "aa (x)\nbb bbb bbZ\n\tk"},
        {"^", "aa (x)\nZbb bbb bb\n\tk"},
        {"h", "aa (x)\nbb bbb Zbb\n\tk"},
        {"l", "aa (x)\nbb bbb bbZ\n\tk"},
        {":m0<CR>", "bb bbb bbZ\naa (x)\n\tk"},
        {":t.<CR>", "aa (x)\nbb bbb bb\nbb bbb bbZ\n\tk"},
        {":d<CR>", "aa (x)\n\tkZ"},
        {":1d<CR>", "Zbb bbb bb\n\tk"},
        {":2<CR>", "aa (x)\nbb bbb bbZ\n\tk"},
        {":s/b/B/<CR>", "aa (x)\nZBb bbb bb\n\tk"},
        {"Vd", "aa (x)\n\tkZ"},
        {"Vy", "aa (x)\nZbb bbb bb\n\tk"},
        {"vy", "aa (x)\nbb bbb bbZ\n\tk"},
        {"v0d", "aa (x)\nZ\n\tk"},
        {"yyp", "aa (x)\nbb bbb bbpZ\n\tk"},
        {"p", "aa (x)\nbb bbb bbaZ\n\tk"},
        {"zz", "aa (x)\nbb bbb bbZ\n\tk"},
        {"<Esc>", "aa (x)\nbb bbb bbZ\n\tk"},
        {"j<C-o>k", "aa (x)\nbb bbb bbZ\n\tk"},
        {"yk<C-o>j", "aa (x)\nbb bbbZ bb\n\tk"},
        {"gUU<C-o>j", "aa (x)\nBB BBB BB\nZ\tk"},
        {"$<C-o>j", "aa (x)\nbb bbb bb\n\tkZ"},
        {"diw<C-o>j", "aa (x)\nbb bbb \nZ\tk"},
        {">><C-o>j", "aa (x)\n\tbb bbb bb\n\tkZ"},
        {"dd<Up>", "aa (x)Z\n\tk"},
        {"dk<Up>", "\tkZ"},
        {"x<Down>", "aa (x)\nbb bbb b\n\tZk"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        char keys[64];
        vim_world world;
        (void)snprintf(keys, sizeof(keys), "yljA<C-o>%sZ<Esc>", cases[index].command);
        vim_world_open(&world, vim_piece("aa (x)\nbb bbb bb\n\tk"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// The same from other places of the line and with an arrow or a second CTRL-O after it.
static void the_column_goes_on_after_a_command_of_an_insert(void) {
    static const typed_case cases[] = {
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jA<C-o>ykZ<Esc>",
            "aa bb cc (x)Z\nzz zz ddddddddd\n\tk foo", 12},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "A<C-o>djZ<Esc>", "\tk fooZ", 6},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jA<C-o>gUkZ<Esc>",
            "AA BB CC (X)Z\nZZ ZZ DDDDDDDDD\n\tk foo", 12},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jjA<C-o>ykZ<Esc>",
            "aa bb cc (x)\nzz zz dddddddZdd\n\tk foo", 26},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jjA<C-o>gUkZ<Esc>",
            "aa bb cc (x)\nZZ ZZ DDDDDDDZDD\n\tK FOO", 26},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "A<C-o>>jZ<Esc>",
            "\taa bZb cc (x)\n\tzz zz ddddddddd\n\tk foo", 5},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "$i<C-o>ddZ<Esc>", "zz zz dddddZdddd\n\tk foo",
            11},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "$i<C-o>ddjxZ<Esc>",
            "zz zz dddddjxZdddd\n\tk foo", 13},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jAq<C-o>cc<Up>Z<Esc>",
            "Zaa bb cc (x)\n\n\tk foo", 0},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jAq<C-o>cc<Esc>kx", "a bb cc (x)\n\n\tk foo",
            0},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jS<C-o>:$<CR>Z<Esc>",
            "aa bb cc (x)\n\nZ\tk foo", 14},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "jA<C-o>:$<CR>Z<Esc>",
            "aa bb cc (x)\nzz zz ddddddddd\n\tk fooZ", 35},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "3lo<C-o>vjdZ<Esc>",
            "aa bb cc (x)\nZz zz ddddddddd\n\tk foo", 13},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "eR<C-o>ddZZ<Esc>", "zZZzz ddddddddd\n\tk foo",
            2},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "ei<C-o>ddZZ<Esc>", "zZZz zz ddddddddd\n\tk foo",
            2},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "A<C-o>VdZ<Esc>", "zz zz ddddddZddd\n\tk foo",
            12},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "A<C-o>VjdZ<Esc>", "\tk fooZ", 6},
        {"aa bb cc (x)\nzz zz ddddddddd\n\tk foo", "A<C-o>vjyZ<Esc>",
            "aa bb cc (x)Z\nzz zz ddddddddd\n\tk foo", 12},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "$Aq<C-o>dj<Down>Z<Esc>",
            "zz; a a -- q\n-- (x) a -- Zzz;\nhéllo", 25},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "$Aq<C-o>djZ<Esc>",
            "zz; a a -- qZ\n-- (x) a -- zz;\nhéllo", 12},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "$Aq<C-o>dd<Down>Z<Esc>",
            "zz;\nzz;Z a a -- q\n-- (x) a -- zz;\nhéllo", 7},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "$Aq<C-o>dj<C-o>jZ<Esc>",
            "zz; a a -- q\n-- (x) a -- Zzz;\nhéllo", 25},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "jA<C-o>dd<Down>Z<Esc>",
            "xyzzy \tk --\nzz; a a -- q\n-- Z(x) a -- zz;\nhéllo", 28},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "jA<C-o>dd<C-o>jZ<Esc>",
            "xyzzy \tk --\nzz; a a -- q\n-- Z(x) a -- zz;\nhéllo", 28},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "$i<C-o>dd<Down>Z<Esc>",
            "zz;\nzz;Z a a -- q\n-- (x) a -- zz;\nhéllo", 7},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "$i<C-o>djZ<Esc>",
            "zz; a a -- Zq\n-- (x) a -- zz;\nhéllo", 11},
        {"xyzzy \tk --\nzz;\nzz; a a -- q\n-- (x) a -- zz;\nhéllo", "$i<C-o>dj<Down>Z<Esc>",
            "zz; a a -- q\n-- (x) a --Z zz;\nhéllo", 24},
        {"\tk héllo a foo zz;\na\n--", "$i<C-o><lt><lt><Up>Z<Esc>", "k héllo a foo zz;Z\na\n--",
            18},
        {"\tk héllo a foo zz;\na\n--", "$i<C-o><lt><lt>Z<Esc>", "k héllo a foo zz;Z\na\n--", 18},
        {"\tk héllo a foo zz;\na\n--", "$i<C-o><lt>jZ<Esc>", "k héllo a foo zz;Z\na\n--", 18},
        {"\tk héllo a foo zz;\na\n--", "$i<C-o>>>Z<Esc>", "\t\tk héllo Za foo zz;\na\n--", 11},
        {"\tk héllo a foo zz;\na\n--", "$i<C-o>V<lt>Z<Esc>", "k héllo a foo zz;Z\na\n--", 18},
        {"\tk héllo a foo zz;\na\n--", "$i<C-o><lt><lt><C-o>jZ<Esc>", "k héllo a foo zz;\naZ\n--",
            20},
        {"\tk héllo a foo zz;\na\n--", "$i<C-o>:<lt><CR>Z<Esc>", "Zk héllo a foo zz;\na\n--", 0},
        {"aa bb cc (x)\nzz", "A<C-o>:t.<CR>Z<Esc>", "aa bb cc (x)\naa bb cc (x)Z\nzz", 25},
        {"\tk a\nbb bb bb bb", "A<C-o>vy<C-o>jZ<Esc>", "\tk a\nbb bb bb bZb", 15},
        {"\naa aa", "i<C-o>$<C-o>jZ<Esc>", "\naa aaZ", 6},
        {"aa bb\n\taa aa", "$R<C-o>`[<Down>Z<Esc>", "aa bb\nZaa aa", 6},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

#define MODIFIED_TEXT "foo.bar baz\nab (cd) ef gh\nx yz.one\n\nfin"

/// A key with modifiers: where it goes, alone and with a count, and what it deletes, as Neovim
/// does.
typedef struct modified_key {
    const char *key;
    uint64_t once;
    uint64_t twice;
    const char *deleted;
    const char *selected;
} modified_key;

static void check_modified(
    const char *before, const char *key, const char *after, uint64_t cursor, const char *text) {
    char keys[64];
    vim_world world;
    vim_world_open(
        &world, vim_piece(MODIFIED_TEXT), 0, (vim_world_size){.columns = 80, .rows = 22});
    (void)snprintf(keys, sizeof(keys), "jw%s%s%s", before, key, after);
    (void)vim_world_keys(&world, keys);
    vim_world_check(&world, text, cursor == UINT64_MAX ? vim_world_state(&world).cursor : cursor);
    vim_world_close(&world);
}

static void a_key_with_modifiers_moves_as_in_vim(void) {
    static const modified_key all[] = {
        {"<S-Left>", 12, 8, "foo.bar baz\n(cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\ncd) ef gh\nx yz.one\n\nfin"},
        {"<C-Left>", 12, 8, "foo.bar baz\n(cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\ncd) ef gh\nx yz.one\n\nfin"},
        {"<C-S-Left>", 12, 8, "foo.bar baz\n(cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\ncd) ef gh\nx yz.one\n\nfin"},
        {"<S-Right>", 16, 18, "foo.bar baz\nab cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\nab d) ef gh\nx yz.one\n\nfin"},
        {"<C-Right>", 20, 23, "foo.bar baz\nab ef gh\nx yz.one\n\nfin",
            "foo.bar baz\nab f gh\nx yz.one\n\nfin"},
        {"<C-S-Right>", 16, 18, "foo.bar baz\nab cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\nab d) ef gh\nx yz.one\n\nfin"},
        {"<C-Up>", 3, 3, "x yz.one\n\nfin", "foocd) ef gh\nx yz.one\n\nfin"},
        {"<C-Down>", 29, 35, "foo.bar baz\n\nfin", "foo.bar baz\nab .one\n\nfin"},
        {"<S-Home>", 12, 12, "foo.bar baz\n(cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\ncd) ef gh\nx yz.one\n\nfin"},
        {"<S-End>", 24, 33, "foo.bar baz\nab \nx yz.one\n\nfin", "foo.bar baz\nab x yz.one\n\nfin"},
        {"<C-Home>", 3, 15, "x yz.one\n\nfin", "foocd) ef gh\nx yz.one\n\nfin"},
        {"<C-End>", 38, 24, "foo.bar baz\nab ", "foo.bar baz\nab "},
        {"<C-S-Home>", 3, 15, "x yz.one\n\nfin", "foocd) ef gh\nx yz.one\n\nfin"},
        {"<C-S-End>", 38, 24, "foo.bar baz\nab ", "foo.bar baz\nab "},
        {"<S-BS>", 12, 8, "foo.bar baz\n(cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\ncd) ef gh\nx yz.one\n\nfin"},
        {"<C-BS>", 12, 8, "foo.bar baz\n(cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\ncd) ef gh\nx yz.one\n\nfin"},
        {"<C-S-BS>", 12, 8, "foo.bar baz\n(cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\ncd) ef gh\nx yz.one\n\nfin"},
        {"<C-CR>", 26, 35, "foo.bar baz\n\nfin", "foo.bar baz\nab  yz.one\n\nfin"},
        {"<S-PageUp>", 15, 15, "foo.bar baz\nab (cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\nab cd) ef gh\nx yz.one\n\nfin"},
        {"<S-PageDown>", 38, 38, "foo.bar baz\nab (cd) ef gh\nx yz.one\n\nfin", "foo.bar baz\nab "},
        {"<C-S-Up>", 15, 15, "foo.bar baz\nab (cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\nab cd) ef gh\nx yz.one\n\nfin"},
        {"<C-S-Down>", 15, 15, "foo.bar baz\nab (cd) ef gh\nx yz.one\n\nfin",
            "foo.bar baz\nab cd) ef gh\nx yz.one\n\nfin"},
    };
    for (size_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        const modified_key *one = &all[index];
        check_modified("", one->key, "", one->once, MODIFIED_TEXT);
        check_modified("2", one->key, "", one->twice, MODIFIED_TEXT);
        check_modified("d", one->key, "", UINT64_MAX, one->deleted);
        check_modified("v", one->key, "d", UINT64_MAX, one->selected);
    }
}

/// `".`, `":` and `"/` are only read. A delete or a yank to them does nothing, and a change types
/// before the text. A put takes them as any other one.
static void a_register_that_is_only_read_takes_nothing(void) {
    static const typed_case cases[] = {
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".ddP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".dwP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".xP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".XP", "xfoo bar\n  ab cd\nxy z", 10},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".DP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".sZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".CZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".ccZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".SZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".cwZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".cbZ<Esc>", "xfoo Zbar\n  ab cd\nxy z", 5},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".cjZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".ciwZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".yyP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".ywP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".YP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jwv\".dP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jwvj\".cZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jwV\".y", "xfoo bar\n  ab cd\nxy z", 9},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw<C-v>j\".d", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw<C-v>j\".cZ<Esc>", "xfoo bar\n  Zab cd\nxyZ z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jwh<C-v>j$\".CZ<Esc>", "xfoo bar\n Z ab cd\nxZy z", 10},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".<Del>P", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".p", "xfoo bar\n  axb cd\nxy z", 12},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".P", "xfoo bar\n  xab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".>>", "xfoo bar\n\t  ab cd\nxy z", 9},
        // A key that writes nothing after an arrow leaves what there was before the arrow.
        {"a", "ax<Left><C-r>z<Esc>\".p", "axx", 1},
        {"a", "ax<Left>y<Esc>\".p", "ayyx", 2},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\".J", "xfoo bar\n  ab cd xy z", 16},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\":dd", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\"/dw", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw\":cwZ<Esc>", "xfoo bar\n  Zab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw:d .<CR>P", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw:d :<CR>P", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw:d /<CR>P", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw:y .<CR>P", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw:1,2d . 2<CR>P", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw:d \"<CR>P", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jw:d a<CR>\"aP", "xfoo bar\n  ab cd\nxy z", 11},
        {"foo bar\n  ab cd\nxy z", "ix<Esc>jwqa\".ddxqj@a", "xfoo bar\n  b cd\nxy z", 18},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `1:` writes `.`, and not a range of one line, which `:j` takes in another way.
static void a_count_of_one_is_the_line_of_the_cursor(void) {
    static const typed_case cases[] = {
        {"a\nb\nc\nd\ne", "1:j<CR>", "a b\nc\nd\ne", 0},
        {"a\nb\nc\nd\ne", "2:j<CR>", "a b\nc\nd\ne", 0},
        {"a\nb\nc\nd\ne", "j1:j<CR>", "a\nb c\nd\ne", 2},
        {"a\nb\nc\nd\ne", "j1:j!<CR>", "a\nbc\nd\ne", 2},
        {"a\nb\nc\nd\ne", "1:j<CR>@:", "a b c\nd\ne", 0},
        {"a\nb\nc\nd\ne", "j1:d<CR>", "a\nc\nd\ne", 2},
        {"a\nb\nc\nd\ne", "1:j 3<CR>", "a b c\nd\ne", 0},
        {"a\nb\nc\nd\ne", "j1:m0<CR>", "b\na\nc\nd\ne", 0},
        {"a\nb\nc\nd\ne", "1:t.<CR>", "a\na\nb\nc\nd\ne", 2},
        {"a\nb\nc\nd\ne", "j1:<C-u>j<CR>", "a\nb c\nd\ne", 2},
        {"a\nb\nc\nd\ne", "01:j<CR>", "a b\nc\nd\ne", 0},
        {"a\nb\nc\nd\ne", "v1:j<CR>", "a\nb\nc\nd\ne", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A change without a register takes the one that is typed before `.`, and another one keeps its
/// own.
static void a_register_before_the_dot_is_for_the_change(void) {
    static const typed_case cases[] = {
        {"mid line\nab cd", "ywj\"ayiwuP\"a.", "mid line\naabbab cd", 11},
        {"mid line\nab cd", "dw\"a.u\"ap", "llineine\nab cd", 4},
        {"mid line\nab cd", "x\"a..\"ap", " dline\nab cd", 1},
        {"mid line\nab cd", "x3\"a.0\"aP", "id line\nab cd", 2},
        {"mid line\nab cd", "x\"a3.0\"aP", "id line\nab cd", 2},
        {"mid line\nab cd", "xj\"_.p", "id line\nbm cd", 9},
        {"mid line\nab cd", "\"_xj\"a.P", "id line\nb cd", 8},
        {"mid line\nab cd", "\"adwj\"b.\"aP", "line\nab cd", 7},
        {"mid line\nab cd", "dd\"1p\"2.", "ab cd\nmid line", 6},
        {"mid line\nab cd", "ylp\"1.", "mmid line\nab cd", 1},
        {"mid line\nab cd", "x\"/.", "id line\nab cd", 0},
        {"mid line\nab cd", "x\"..", "id line\nab cd", 0},
        {"mid line\nab cd", "dwj\"A.0\"aP", "line\nab cd", 7},
        {"mid line\nab cd", "x\"a.j.P\"aP", "d line\naab cd", 7},
        {"mid line\nab cd", "x:normal \"a.<CR>\"ap", "di line\nab cd", 1},
        {"mid line\nab cd", "ciwfoo<Esc>j\"a.0\"aP", "foo line\n abfoocd", 9},
        {"mid line\nab cd", "iq<Esc>\"a.", "qqmid line\nab cd", 0},
        {"mid line\nab cd", ">>j\"a.", "\tmid line\n\tab cd", 10},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `<Del>` after a count takes a digit away, so `.` does `x`, which is the same command.
static void a_count_before_the_dot_is_not_for_delete(void) {
    static const typed_case cases[] = {
        {"foo bar baz qux\nab cd ef gh", "<Del>3.", "bar baz qux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "<Del>.", "o bar baz qux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "<Del>2.3.", "r baz qux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "<Del>12.", "ux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "\"a<Del>3.0\"aP", "oo bar baz qux\nab cd ef gh", 2},
        {"foo bar baz qux\nab cd ef gh", "12<Del>x.", "o bar baz qux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "12<Del>x3.", "bar baz qux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "<Del>j3.", "oo bar baz qux\ncd ef gh", 15},
        {"foo bar baz qux\nab cd ef gh", "2d3<Del>w.", "\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "<Del>:normal 3.<CR>", "bar baz qux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "v<Del>.", "o bar baz qux\nab cd ef gh", 0},
        {"foo bar baz qux\nab cd ef gh", "x3.", "bar baz qux\nab cd ef gh", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `qA` goes on with the last line that the register has, and `"Ay` of letters is one line more.
static void keys_are_added_to_the_last_line_of_a_macro(void) {
    static const typed_case cases[] = {
        {"b1 c\nb2 d", "\"ayyqAxqu\"ap", "b1 c\nb1 cx\nb2 d", 5},
        {"b1 c\nb2 d", "\"a2yyqAxqu\"ap", "b1 c\nb1 c\nb2 dx\nb2 d", 5},
        {"b1 c\nb2 d", "\"ayyqAqu\"ap", "b1 c\nb1 c\nb2 d", 5},
        {"b1 c\nb2 d", "\"ayyqAxqqAlxquu\"ap", "b1 c\nb1 cxlx\nb2 d", 5},
        {"b1 c\nb2 d", "qaxqqAxquu\"ap", "bxx1 c\nb2 d", 2},
        {"b1 c\nb2 d", "\"ayyqAxqj@a", "1 c\nb2 d", 4},
        {"b1 c\nb2 d", "\"ayw\"AyyqAxqu\"ap", "b1 c\nb1 \nb1 cx\nb2 d", 5},
        {"b1 c\nb2 d", "\"ayy\"Ayw\"ap", "b1 c\nb1 c\nb1 \nb2 d", 5},
        {"b1 c\nb2 d", "j\"ayyqAxqu\"ap", "b1 c\nb2 d\nb2 dx", 10},
        {"b1 c\nb2 d", "<C-v>j\"ayqAxqu\"ap", "bb1 c\nbbx2 d", 1},
        {"b1 c\nb2 d", "v\"ayqAxqu\"ap", "bbx1 c\nb2 d", 2},
        {"b1 c\nb2 d", "qAxqu\"ap", "bx1 c\nb2 d", 1},
        {"b1 c\nb2 d", ":let @a=\"\"<CR>qAxqu\"ap", "bx1 c\nb2 d", 1},
        {"b1 c\nb2 d", "\"zyyqZxq\"zp", "1 c\nb1 cx\nb2 d", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `:s` and `:g` give their pattern to `n`, and the way is still the one of the last `/` or `?`.
static void a_substitute_leaves_the_way_of_the_search(void) {
    static const typed_case cases[] = {
        {"a a a\na a\na", "j$?a<CR>:s/a/a/<CR>n", "a a a\na a\na", 4},
        {"a a a\na a\na", "j$?a<CR>:s/a/b/c<CR>yn", "a a a\nb a\na", 4},
        {"a a a\na a\na", "j$?a<CR>:g/a/p<CR>n", "a a a\na a\na", 8},
        {"a a a\na a\na", "j$?a<CR>:g/a/s/a/b/<CR>n", "b a a\nb a\nb", 8},
        {"a a a\na a\na", "j$#:s/a/a/<CR>n", "a a a\na a\na", 4},
        {"a a a\na a\na", "?a<CR>gg:s/a/ab/<CR>N", "ab a a\na a\na", 3},
        {"a a a\na a\na", "/a<CR>:s/a/a/<CR>n", "a a a\na a\na", 2},
        {"a a a\na a\na", ":s/a/a/<CR>n", "a a a\na a\na", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// An object that finds fewer words than its count ends where the text does.
static void a_word_that_is_not_there_leaves_the_cursor_at_the_end(void) {
    static const typed_case cases[] = {
        {"end.\n  \n  ", "$3g~aW", "end.\n  \n  ", 9},
        {"end.\n  \n  ", "Gdaw", "end.\n  \n  ", 9},
        {"end.\none", "jv9iwd", "end.\n", 5},
        {"end.\none", "jv9awd", "end.\n", 5},
        {"ab one\n\n  \nx", "3lv3awd", "ab ", 2},
        {"ab one\n\n  \nx", "3l9dawx", "ab one\n\n  \n", 11},
        {"ab one two  ", "4l9yawx", "ab one two ", 10},
        {"ab one\n\n  \nx", "Gvk9awd", "", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The column that `j` wants is the one of the cursor again, also if the object was not there.
/// Neovim has the column of the last drawing, so there it is as here if the keys come one by one.
static void an_object_that_is_not_there_forgets_the_column(void) {
    static const typed_case cases[] = {
        {"\tone\n\ttwo\nthree four five", ":2><CR>yaByyx", "\tone\n\t\two\nthree four five", 7},
        {"abcdefghijklm\n\tone two\nabcdefghijkl", "jvaBj<Esc>x",
            "abcdefghijklm\n\tone two\nabcdefgijkl", 30},
        {"abcdefghijklm\n\tone two\nabcdefghijkl", "jvitj<Esc>x",
            "abcdefghijklm\n\tone two\nabcdefgijkl", 30},
        {"abcdefghijklm\n\tone two\nabcdefghijkl", "jvlhaBj<Esc>x",
            "abcdefghijklm\n\tone two\nbcdefghijkl", 23},
        {"abcdefghijklm\nab\nabcdefghijkl", "$jvaBj<Esc>x", "abcdefghijklm\nab\nacdefghijkl", 18},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Vim joins lines only for `:s/\n//` as it was typed. Any other one starts at the line.
static void only_a_typed_join_leaves_the_cursor_where_it_joins(void) {
    static const typed_case cases[] = {
        {"ab cd\nef\ngh", "3l:s/\\n//<CR>", "ab cdef\ngh", 5},
        {"ab cd\nef\ngh", "3l:%s/\\n//g<CR>", "ab cdefgh", 7},
        {"ab cd\nef\ngh", "3l:s/\\n/~/<CR>", "ab cdef\ngh", 0},
        {"ab cd\nef\ngh", "3l:%s/\\n/~~/<CR>", "ab cdefgh", 0},
        {"ab cd\nef\ngh", "3l:s/\\n//<CR>&", "ab cdefgh", 0},
        {"ab cd\nef\ngh", "3l:s/\\n//<CR>:s<CR>", "ab cdefgh", 0},
        {"ab cd\nef\ngh", "3l:s/\\n//<CR>:&&<CR>", "ab cdefgh", 0},
        {"ab cd\nef\ngh", "3l:s/\\n//<CR>g&", "ab cdefgh", 0},
        {"ab cd\nef\ngh", "3l:s/\\n//<CR>:%s/\\n//&<CR>", "ab cdefgh", 0},
        {"ab cd\nef\ngh", "3l/\\n<CR>:s///<CR>", "ab cdef\ngh", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `ip` in the line of the cursor leaves the other end of the area in its column.
static void a_paragraph_keeps_the_column_of_its_first_line(void) {
    static const typed_case cases[] = {
        {"ab cd", "2lvipOA;<Esc>", "ab ;cd", 3},
        {"ab cd\nefg", "4lvipoI;<Esc>", "ab c;d\nefg", 4},
        {"ab cd\nefg\n\nx yz", "3lvipo<Esc>", "ab cd\nefg\n\nx yz", 3},
        {"ab cd\nefg\n\nx yz", "3lvipvd", "ab fg\n\nx yz", 3},
        {"ab cd\nefg\n\nx yz", "3lvip<C-v>d", "d\n\n\nx yz", 0},
        {"ab cd\nefg\n\nx yz", "G2lvapvd", "ab cd\nefg\n yz", 10},
        {"ab cd\nefg\n\nx yz", "j2lvipo<Esc>", "ab cd\nefg\n\nx yz", 0},
        {"ab cd\nefg\n\nx yz", "3lv2ipo<Esc>", "ab cd\nefg\n\nx yz", 3},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `p` over lines with nothing in the register deletes them, and goes to the start of the line.
static void nothing_over_lines_leaves_the_cursor_at_the_start(void) {
    static const typed_case cases[] = {
        {"ab cd e\none two", "5lV\"zp", "one two", 0},
        {"ab cd e\none two", "5lV\"zP", "one two", 0},
        {"ab cd e\n  one two", "5lV\"zp", "  one two", 0},
        {"ab cd e\none two\nthree four", "5lVj\"zp", "three four", 0},
        {"ab cd e\none two", "5lVd", "one two", 5},
        {"ab cd e\none two", "3lvl\"zp", "ab  e\none two", 3},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// What closes something at the start of a line is where the search of a sentence would stop, so
/// `)` looks again from the next letter.
static void a_sentence_goes_over_a_sign_that_closes(void) {
    static const typed_case cases[] = {
        {"7 end.\n\"a\ne", "j)", "7 end.\n\"a\ne", 10},
        {"7 end.\n\"a\ne", "2)", "7 end.\n\"a\ne", 10},
        {"7 end.\n\"a\ne", "jd)", "7 end.", 0},
        {"one. )two. three", "5l)", "one. )two. three", 11},
        {"one.\n\n\n)a. b", "3)", "one.\n\n\n)a. b", 11},
        {"a.\n\"\n\"", "j)", "a.\n\"\n\"", 3},
        {"one", "$)", "one", 2},
        {"one", "$d)", "on", 1},
        {"one", "$d2)", "one", 2},
        {"one", "(", "one", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Backspace at the start of a block goes to the line before, and the insert ends there as a plain
/// one: a letter back, and not at the corner of the block.
static void a_block_that_is_joined_ends_as_a_plain_insert(void) {
    static const typed_case cases[] = {
        {"two\nxab\nabc", "j<C-v>I<BS><Esc>", "twoxab\nabc", 2},
        {"two\nxab\nabc", "j<C-v>jI<BS><Esc>", "twoxab\nabc", 2},
        {"two\nxab\nabc", "j<C-v>IZ<BS><BS><Esc>", "twoxab\nabc", 2},
        {"two\nxab\nabc", "j<C-v>I<BS>ZZZZ<Esc>", "twoZZZZxab\nabc", 6},
        {"two\nxab\nabc", "j<C-v>I<C-w><Esc>", "twoxab\nabc", 2},
        {"two\nxab\nabc", "j<C-v>I<C-u><Esc>", "twoxab\nabc", 2},
        {"two\nxab\nabc", "j<C-v>I<CR><BS><Esc>", "two\nxab\nabc", 4},
        {"two\nxab\nabc", "jl<C-v>jI<BS><Esc>", "two\nab\nabc", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The register `".` has CTRL-V before a sign that CTRL-Y or CTRL-E copied, but only if it is one
/// of the first 256.
static void a_letter_that_is_copied_is_typed_with_control_v(void) {
    static const typed_case cases[] = {
        {"a\nx", "ji<C-y><Esc>:let @a=@.<CR>\"ap", "a\naax", 3},
        {",\nx", "ji<C-y><Esc>:let @a=@.<CR>\"ap", ",\n,\x16,x", 4},
        {"é\nx", "ji<C-y><Esc>:let @a=@.<CR>\"ap", "é\né\x16éx", 6},
        {"日\nx", "ji<C-y><Esc>:let @a=@.<CR>\"ap", "日\n日日x", 7},
        {"x\n🙂", "i<C-e><Esc>:let @a=@.<CR>\"ap", "🙂🙂x\n🙂", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `$` that fails keeps the end of the line for `j` and `k`, and `g_` too.
static void the_last_letter_that_is_not_there_wants_the_end(void) {
    static const typed_case cases[] = {
        {"ab cd\n\nend", "jj2g_kkx", "ab c\n\nend", 3},
        {"ab cd\n\nend", "jjl2g_kkx", "ab c\n\nend", 3},
        {"ab cd\n\nend", "jjd2g_kkx", "ab c\n\nend", 3},
        {"ab cd\n\nend", "jjl9g_x", "ab cd\n\ned", 8},
        {"ab cd\n\nend", "jjlv9g_kk<Esc>x", "ab c\n\nend", 3},
        {"ab cd\n\nend", "jjlg_kkx", "abcd\n\nend", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// It goes to the start of the area as any other one, and `k` goes up from there.
static void a_join_that_fails_measures_the_column_again(void) {
    static const typed_case cases[] = {
        {"ab cd\nend x", "jllVJx", "ab cd\nnd x", 6},
        {"ab cd\nend x", "jllVJkx", "b cd\nend x", 0},
        {"ab cd\nend x", "jllVgJkx", "b cd\nend x", 0},
        {"ab cd\nend x", "j$VJkx", "b cd\nend x", 0},
        {"ab cd\n  nd x", "j$VJkx", "b cd\n  nd x", 0},
        {"ab cd\nend x", "jllvlJkx", "abcd\nend x", 2},
        {"ab cd\nend x", "j$vhhJkx", "abcd\nend x", 2},
        {"ab cd\nend x", "jllvgJkx", "abcd\nend x", 2},
        {"ab cd\nend x", "jllJkx", "abcd\nend x", 2},
        {"ab cd\nend x", "j$<C-v>hhJkx", "abcd\nend x", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// Vim forgets where the last insert was when its line goes, by an undo too. Then `gi` is an `i`.
static void an_undo_takes_the_place_of_the_last_insert_away(void) {
    static const typed_case cases[] = {
        {"ab\ncd\nef\ngh", "loZ<Esc>ugiX<Esc>", "aXb\ncd\nef\ngh", 1},
        {"ab\ncd\nef\ngh", "loZ<Esc>ujgiX<Esc>", "ab\ncXd\nef\ngh", 4},
        {"ab\ncd\nef\ngh", "lo<Esc>ujgiX<Esc>", "ab\ncXd\nef\ngh", 4},
        {"ab\ncd\nef\ngh", "lOZ<Esc>ujgiX<Esc>", "ab\ncXd\nef\ngh", 4},
        {"ab\ncd\nef\ngh", "GoZ<Esc>ukgiX<Esc>", "ab\ncd\nXef\ngh", 6},
        {"ab\ncd\nef\ngh", "loZ<Esc>u<C-r>giX<Esc>", "aXb\nZ\ncd\nef\ngh", 1},
        {"ab\ncd\nef\ngh", "oZ<CR>Y<Esc>uj0giX<Esc>", "ab\nXcd\nef\ngh", 3},
        {"ab\ncd\nef\ngh", "a<CR>Y<Esc>uj0giX<Esc>", "ab\nXcd\nef\ngh", 3},
        {"ab\ncd\nef\ngh", "aZ<CR>Y<Esc>uj0giX<Esc>", "ab\nXcd\nef\ngh", 3},
        {"ab\ncd\nef\ngh", "j3SZ<CR>Y<Esc>ugg0giX<Esc>", "Xab\ncd\nef\ngh", 0},
        {"ab\ncd\nef\ngh", "yypaZ<Esc>uugiX<Esc>", "Xab\ncd\nef\ngh", 0},
        {"ab\ncd\nef\ngh", "jaZ<Esc>ddu<C-r>gg0giX<Esc>", "Xab\nef\ngh", 0},
        {"ab\ncd\nef\ngh", "jaZ<Esc>uggOY<Esc>u0giX<Esc>", "Xab\ncd\nef\ngh", 0},
        {"ab\ncd\nef\ngh", "jaZ<Esc>ugggiX<Esc>", "ab\ncdX\nef\ngh", 5},
        {"ab\ncd\nef\ngh", "j3SZ<Esc>ugggiX<Esc>", "ab\ncXd\nef\ngh", 4},
        {"ab\ncd\nef\ngh", "jaZ<Esc>ggddugiX<Esc>", "ab\ncZXd\nef\ngh", 5},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static const test_case cases[] = {TEST_CASE(an_undo_takes_the_place_of_the_last_insert_away),
    TEST_CASE(the_last_letter_that_is_not_there_wants_the_end),
    TEST_CASE(a_join_that_fails_measures_the_column_again),
    TEST_CASE(a_block_that_is_joined_ends_as_a_plain_insert),
    TEST_CASE(a_letter_that_is_copied_is_typed_with_control_v),
    TEST_CASE(a_substitute_leaves_the_way_of_the_search),
    TEST_CASE(a_word_that_is_not_there_leaves_the_cursor_at_the_end),
    TEST_CASE(an_object_that_is_not_there_forgets_the_column),
    TEST_CASE(only_a_typed_join_leaves_the_cursor_where_it_joins),
    TEST_CASE(a_paragraph_keeps_the_column_of_its_first_line),
    TEST_CASE(nothing_over_lines_leaves_the_cursor_at_the_start),
    TEST_CASE(a_sentence_goes_over_a_sign_that_closes),
    TEST_CASE(a_block_is_found_after_many_blanks), TEST_CASE(a_change_of_an_area_is_done_again),
    TEST_CASE(the_undo_of_a_put_goes_where_its_area_was_typed),
    TEST_CASE(an_undo_goes_where_the_command_was_typed),
    TEST_CASE(an_undo_of_nothing_ends_what_types_it), TEST_CASE(a_moment_is_a_number_of_steps),
    TEST_CASE(an_undo_with_a_count_is_one_command), TEST_CASE(a_change_after_an_undo_starts_there),
    TEST_CASE(a_moment_that_is_not_one_is_refused), TEST_CASE(a_redo_knows_the_line_that_was_cut),
    TEST_CASE(only_u_measures_the_column_again), TEST_CASE(big_u_puts_the_last_line_back),
    TEST_CASE(big_u_is_a_change_as_the_others), TEST_CASE(big_u_is_of_a_line_that_changed_alone),
    TEST_CASE(big_u_forgets_the_line), TEST_CASE(big_u_of_an_insert),
    TEST_CASE(big_u_after_a_substitution), TEST_CASE(a_letter_may_be_made_with_control_v),
    TEST_CASE(a_carriage_return_over_a_letter_is_a_line_break),
    TEST_CASE(a_command_that_is_not_here_takes_all_of_its_keys),
    TEST_CASE(a_put_with_indentation_takes_the_place_of_an_area),
    TEST_CASE(an_area_that_ends_with_the_text_is_replaced_in_its_place),
    TEST_CASE(a_mark_goes_down_with_its_line),
    TEST_CASE(an_area_that_was_replaced_is_selected_again),
    TEST_CASE(an_area_again_has_the_column_that_it_wanted),
    TEST_CASE(an_operator_keeps_its_column_after_a_normal),
    TEST_CASE(a_motion_may_be_made_of_letters),
    TEST_CASE(a_motion_of_letters_may_end_with_the_text),
    TEST_CASE(an_insert_has_its_count_without_a_key_too), TEST_CASE(a_count_makes_an_area_as_large),
    TEST_CASE(a_count_makes_the_last_area_again), TEST_CASE(the_size_of_an_area_is_in_columns),
    TEST_CASE(an_enter_cuts_each_line_of_a_block_once),
    TEST_CASE(a_count_of_tags_larger_than_there_are_is_a_mistake),
    TEST_CASE(a_count_of_sentences_larger_than_there_are_is_a_mistake),
    TEST_CASE(small_differences_with_vim_are_gone), TEST_CASE(a_search_may_go_on_from_another),
    TEST_CASE(an_operator_after_a_line_finds_the_text_as_it_is),
    TEST_CASE(a_section_that_is_not_there_goes_to_a_first_letter),
    TEST_CASE(a_motion_may_be_made_a_block), TEST_CASE(a_count_that_is_too_large_does_nothing),
    TEST_CASE(a_tag_is_counted_from_the_ones_that_are_open),
    TEST_CASE(a_wide_letter_counts_from_its_first_column), TEST_CASE(a_block_is_as_wide_as_in_vim),
    TEST_CASE(the_marks_after_a_change_are_the_ones_of_vim),
    TEST_CASE(the_ends_of_the_text_are_as_in_vim),
    TEST_CASE(the_middle_of_a_line_is_the_one_of_vim),
    TEST_CASE(a_number_that_grows_leaves_its_marks),
    TEST_CASE(an_area_of_lines_has_the_marks_of_vim),
    TEST_CASE(an_address_goes_on_from_another_one), TEST_CASE(a_class_takes_the_end_of_the_text),
    TEST_CASE(a_jump_that_does_not_move_is_no_jump), TEST_CASE(a_register_goes_between_two_counts),
    TEST_CASE(a_put_leaves_the_lines_and_the_marks_of_vim),
    TEST_CASE(the_dot_after_a_normal_ends_its_insert), TEST_CASE(an_empty_line_fills_its_register),
    TEST_CASE(a_hash_finds_a_question_mark), TEST_CASE(a_shift_by_name_keeps_the_column),
    TEST_CASE(a_match_without_letters_is_selected),
    TEST_CASE(a_match_that_ends_in_a_line_break_is_selected_whole),
    TEST_CASE(a_macro_goes_on_until_it_fails), TEST_CASE(the_turns_of_a_macro_are_together),
    TEST_CASE(a_substitution_again_takes_as_many_lines_as_its_count),
    TEST_CASE(a_substitution_again_leaves_the_last_search),
    TEST_CASE(a_motion_that_fails_measures_the_column_again),
    TEST_CASE(a_number_with_a_zero_before_is_decimal), TEST_CASE(a_condition_goes_by_lines),
    TEST_CASE(a_line_of_commands_keeps_the_place_where_it_was_typed),
    TEST_CASE(the_dot_is_as_the_command_over_an_area),
    TEST_CASE(a_put_over_letters_changes_nothing_around_them),
    TEST_CASE(a_put_over_an_area_goes_where_the_area_was),
    TEST_CASE(a_macro_does_what_its_keys_do_in_each_mode),
    TEST_CASE(a_macro_runs_and_ends_with_something_selected),
    TEST_CASE(brackets_are_found_from_inside_of_a_string),
    TEST_CASE(a_surround_up_to_a_match_is_done_again), TEST_CASE(an_empty_pair_is_not_selected),
    TEST_CASE(a_motion_after_the_end_gives_a_block_its_column_back),
    TEST_CASE(a_block_knows_whether_it_goes_to_the_end),
    TEST_CASE(an_attribute_may_have_the_letters_of_a_tag),
    TEST_CASE(a_command_of_an_insert_keeps_the_column_of_the_end),
    TEST_CASE(the_column_goes_on_after_a_command_of_an_insert),
    TEST_CASE(a_global_follows_its_lines), TEST_CASE(a_global_may_have_another_inside),
    TEST_CASE(enter_in_place_of_a_letter_is_a_change), TEST_CASE(two_lines_of_a_comment_are_one),
    TEST_CASE(a_match_leaves_the_comments_out), TEST_CASE(a_key_with_modifiers_moves_as_in_vim),
    TEST_CASE(a_register_that_is_only_read_takes_nothing),
    TEST_CASE(a_count_of_one_is_the_line_of_the_cursor),
    TEST_CASE(a_register_before_the_dot_is_for_the_change),
    TEST_CASE(a_count_before_the_dot_is_not_for_delete),
    TEST_CASE(keys_are_added_to_the_last_line_of_a_macro)};

int main(void) {
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
