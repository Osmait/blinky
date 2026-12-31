// Insert and Replace mode, where the recorded cases have nothing.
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

/// Some keys over a text, and how it ends.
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
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, cases[index].cursor);
        vim_world_close(&world);
    }
}

static const typed_case after_rows[] = {
    {"ab cd", "wix<C-o>$<C-w><Esc>", "ab ", 2},
    {"ab cd", "wix<C-o>$<C-u><Esc>", "", 0},
    {"ab cd", "$ix<C-o>~<C-w><Esc>", "ab ", 2},
    {"ab cd", "$ix<C-o>~<C-u><Esc>", "", 0},
    {"ab cd", "$ix<C-o>5~<C-u><Esc>", "", 0},
    {"ab cd", "$ix<C-o>x<C-w><Esc>", "ab ", 2},
    {"ab cd", "$ix<C-o>x<C-u><Esc>", "", 0},
    {"ab cd", "$ix<C-o>D<C-u><Esc>", "", 0},
    {"ab cd", "$ix<C-o>D<C-w><Esc>", "ab ", 2},
    {"ab cd", "wix<C-o>D<C-w><Esc>", "ab ", 2},
    {"ab cd", "wix<C-o>dw<C-w><Esc>", "ab ", 2},
    {"ab cd", "wix<C-o>p<C-w><Esc>", "ab cd", 2},
    {"ab cd", "ylwix<C-o>p<C-w><Esc>", "ab d", 2},
    {"ab cd", "yl$ix<C-o>p<C-w><Esc>", "ab ", 2},
    {"ab cd", "yl$ix<C-o>gp<C-w><Esc>", "ab ", 2},
    {"ab cd", "Ax<C-o>h<C-w><Esc>", "ab dx", 2},
    {"ab cd", "Ax<C-o>~<C-w><Esc>", "ab ", 2},
    {"ab cd", "Ax<C-o>~<C-u><Esc>", "", 0},
    {"ab cd", "Ax<C-o>rZ<C-u><Esc>", "ab cd", 4},
    {"ab cd", "Ax<C-o>$<C-u><Esc>", "", 0},
    {"ab cd", "Ax<C-o>x<C-u><Esc>", "", 0},
    {"ab cd", "Ax<C-o>:<CR><C-u><Esc>", "ab cd", 4},
    {"ab cd", "Ax<C-o>zz<C-u><Esc>", "ab cd", 4},
    {"ab cd", "Ax<C-o>yl<C-u><Esc>", "ab cd", 4},
    {"ab cd", "$ix<C-o>rZ<C-w><Esc>", "ab Z", 2},
    {"ab cd", "$ix<C-o>g~l<C-w><Esc>", "ab D", 2},
    {"ab cd\nef", "Ax<C-o>j<C-u><Esc>", "ab cdx\n", 7},
    {"ab cd\nef", "Ax<C-o>j<C-w><Esc>", "ab cdx\n", 7},
    {"ab cd\nef", "jAx<C-o>k<C-w><Esc>", "cd\nefx", 0},
    {"ab cd\nef", "jAx<C-o>k<C-u><Esc>", "cd\nefx", 0},
    {"ab\nef gh", "Ax<C-o>j<C-u><Esc>", "abx\ngh", 4},
    {"ab\nef", "Ax<C-o>j<C-u><Esc>", "abx\n", 4},
    {"ab\ne f", "Ax<C-o>j<C-u><Esc>", "abx\n", 4},
    {"ab\ne f", "Ax<C-o>j<C-w><Esc>", "abx\ne ", 5},
    {"ab\ne f", "Ax<C-o>G<C-w><Esc>", "abx\ne ", 5},
    {"ab\ne f", "wix<C-o>k<C-w><Esc>", "b\nxe f", 0},
    {"ab\ne f", "jAx<C-o>dd<C-w><Esc>", "", 0},
    {"ab\ne f", "jAx<C-o>u<C-w><Esc>", "abe f", 1},
    {"ab\ne f", "jAx<C-o>u<C-u><Esc>", "abe f", 1},
    {"ab cd", "Ax<C-o>i<Esc><C-u><Esc>", "ab cdx", 4},
    {"ab cd", "Ax<C-o>db<C-u><Esc>", "ab ", 2},
    {"ab cd", "Ax<C-o>T <C-u><Esc>", "cdx", 0},
    {"ab cd", "Ax<C-o>e<C-u><Esc>", "ab cd", 4},
    {"ab cd", "Ax<C-o>w<C-u><Esc>", "ab cd", 4},
    {"ab cd", "Ax<C-o>l<C-u><Esc>", "ab cd", 4},
    {"ab cd", "wix<C-o>e<C-u><Esc>", "d", 0},
    {"ab cd", "wix<C-o>w<C-u><Esc>", "d", 0},
    {"ab cd", "wix<C-o>w<C-w><Esc>", "ab d", 2},
    {"ab cd", "wix<C-o>9l<C-w><Esc>", "ab d", 2},
    {"ab cd", "wix<C-o>99\\|<C-w><Esc>", "ab xcd", 3},
    {"ab cd", "wix<C-o>g_<C-w><Esc>", "ab d", 2},
    {"ab cd", "wix<C-o>fd<C-w><Esc>", "ab d", 2},
    {"ab cd\n1", "wix<C-o>}<C-w><Esc>", "ab xcd1", 5},
    {"ab cd", "wix<C-o>}<C-w><Esc>", "ab d", 2},
    {"ab cd", "Ax<C-o>}<C-w><Esc>", "ab cd", 4},
    {"ab cd", "Ax<C-o><C-a><C-w><Esc>", "ab cd", 4},
    {"ab 12", "Ax<C-o><C-a><C-w><Esc>", "ab 12", 4},
    {"ab cd", "Rxy<C-o>$<C-w><Esc>", "xy cd", 2},
    {"ab cd", "Rxy<C-o>$z<BS><BS><Esc>", "xy cd", 3},
    {"ab cd", "Rxy<C-o>D<BS><BS><Esc>", "xy", 0},
    {"ab cd", "$Rx<C-o>x<BS><BS><Esc>", "ab c", 1},
    {"ab cd", "yl$ix<C-o>gpZ<Esc>", "ab cxdaZ", 7},
    {"ab cd", "yl$ix<C-o>pZ<Esc>", "ab cxdaZ", 7},
    {"ab cd", "yl$ix<C-o>PZ<Esc>", "ab cxaZd", 6},
    {"ab cd", "yl$ix<C-o>gPZ<Esc>", "ab cxaZd", 6},
    {"ab cd", "ylwix<C-o>gpZ<Esc>", "ab xcaZd", 6},
    {"ab cd", "ylwix<C-o>gPZ<Esc>", "ab xaZcd", 5},
    {"ab cd", "ylAx<C-o>gpZ<Esc>", "ab cdxaZ", 7},
    {"ab cd", "ylAx<C-o>pZ<Esc>", "ab cdxaZ", 7},
    {"ab cd", "ylAx<C-o>gPZ<Esc>", "ab cdaxZ", 7},
    {"ab cd", "yl$ix<C-o>2gpZ<Esc>", "ab cxdaaZ", 8},
    {"ab cd", "ywix<C-o>gpZ<Esc>", "xaab Zb cd", 5},
    {"\nab", "jylkix<C-o>gpZ<Esc>", "xaZ\nab", 2},
    {"\nab", "yyjix<C-o>gpZ<Esc>", "\nxab\nZ", 5},
    {"ab\nc", "yyjix<C-o>gpZ<Esc>", "ab\nxc\nZab", 6},
    {"ab\nc", "y/$<CR>jix<C-o>gpZ<Esc>", "ab\nxcaZ", 6},
    {"ab\nc\nd", "vjyGix<C-o>gpZ<Esc>", "ab\nc\nxdab\ncZ", 11},
    {"ab\nc\nd", "vjyGix<C-o>:normal gp<CR>Z<Esc>", "ab\nc\nxdab\nZc", 10},
    {"ab\ncd\nd", "<C-v>jyGix<C-o>gpZ<Esc>", "ab\ncd\nxda\n  cZ", 13},
    {"ab\ncd\nd", "<C-v>jyix<C-o>gpZ<Esc>", "xaab\ncdcZ\nd", 8},
    {"ab\ncd\nd", "<C-v>jyAx<C-o>gpZ<Esc>", "abxa\ncd cZ\nd", 9},
    {"ab\ncd\nd", "<C-v>jyAx<C-o>pZ<Esc>", "abxaZ\ncd c\nd", 4},
    {"ab cd", "$max02li<C-o>`aZ<Esc>", "ab cZ", 4},
    {"ab cd", "$max02li<C-o>`a<C-w><Esc>", "ab ", 2},
    {"ab cd", "$max02li<C-o>g`aZ<Esc>", "ab cZ", 4},
    {"ab cd", "02li<C-o>`)Z<Esc>", "ab cdZ", 5},
    {"ab cd", "02li<C-o>)Z<Esc>", "ab cZd", 4},
    {"ab cd", "02li<C-o>}Z<Esc>", "ab cZd", 4},
    {"ab cd", "Ax<Esc>0ix<C-o>`^Z<Esc>", "xZab cdx", 1},
    {"ab cd", "Ax<Esc>0ix<C-o>`]Z<Esc>", "xZab cdx", 1},
    {"ab cd", "Ax<Esc>0ix<C-o>gi<Esc>", "xab cdx", 0},
    {"ab cd", "$x0ix<C-o>`.Z<Esc>", "Zxab c", 0},
    {"ab cd", "$x0ix<C-o>g;Z<Esc>", "Zxab c", 0},
    {"ab cd\nx", "$xjix<C-o>``Z<Esc>", "Zab c\nxx", 0},
    {"ab cd\nx", "$xjix<C-o><C-o>Z<Esc>", "ab c\nxZx", 6},
    {"ab cd\nx", "$xGix<C-o>``Z<Esc>", "ab Zc\nxx", 3},
    {"ab cd\nx", "$GAx<C-o>``Z<Esc>", "ab cZd\nxx", 4},
    {"ab cd\nx", "$xGix<C-o><C-o>Z<Esc>", "ab Zc\nxx", 3},
    {"ab cd\nx", "A<C-o>GZ<C-o>``Y<Esc>", "ab cYd\nxZ", 4},
    {"ab cd\nx", "A<C-o>GZ<C-o><C-o>Y<Esc>", "ab cYd\nxZ", 4},
    {"ab cd\nx", "Go<C-o>:0<CR>Z<C-o>``Y<Esc>", "YZab cd\nx\n", 0},
    {"ab cd\nx", "A<C-o>maZ<C-o>0<C-o>`aY<Esc>", "ab cYdZ\nx", 4},
    {"ab cd\nx", "A<C-o>ma<C-o>0<C-o>`aY<Esc>", "ab cYd\nx", 4},
    {"ab cd\nx", "A<C-o>ma<C-o>0<C-o>d`aY<Esc>", "Yd\nx", 0},
    {"ab cd\nx", "A<C-o>ma<Esc>0i<C-o>`aY<Esc>", "ab cYd\nx", 4},
    {"ab cd\nx", "A<C-o>ma<Esc>0d`a", "d\nx", 0},
    {"ab cd", "$max02li<C-o>v`ayZ<Esc>", "abZ c", 2},
    {"ab cd", "$max02li<C-o>`a<C-o>~Z<Esc>", "ab CZ", 4},
    {"ab cd", "$max02li<C-o>`a<C-o>hZ<Esc>", "abZ c", 2},
    {"ab cd", "$max02li<C-o>:normal `a<CR>Z<Esc>", "ab Zc", 3},
    {"ab cd\n\nx", "jma0i<C-o>`aZ<Esc>", "ab cd\nZ\nx", 6},
    {"ab cd\n\nx", "jmaki<C-o>'aZ<Esc>", "ab cd\nZ\nx", 6},
    {"ab cd\n\nx", "A<C-o>ma<C-o>j<C-o>'aZ<Esc>", "Zab cd\n\nx", 0},
    {"a\nb", "Oab<C-o>x<C-y><Esc>\".p", "aab\na\nb", 2},
    {"a\nb", "Oab<C-o>~<C-y><Esc>\".p", "aBab\na\nb", 3},
    {"a\nb", "Oab<C-o>l<C-e><Esc>\".p", "abab\na\nb", 3},
    {"a\nb", "Oab<C-o>l<Esc>\".p", "abab\na\nb", 3},
    {"a\nb", "Oab<C-o>lc<Esc>\".p", "abcc\na\nb", 3},
    {"a\nb", "Oab<C-o>lc<BS><Esc>\".p", "ab\na\nb", 1},
    {"a\nb a\nb", "ib<C-o>~<C-r>z<Esc>\".p", "bAb\nb a\nb", 2},
    {"a\nb a\nb", "jib<C-o>~<C-e><C-o>~<C-e><Esc>\".p", "a\nbB ba\nb", 5},
};

/// After CTRL-O a command may leave the cursor after the last letter, as `$`, `gp` or a jump to a
/// mark there, and the insert starts there: CTRL-W and CTRL-U take what is before. An insert that
/// writes nothing then leaves the last one as it was. The answers are of Neovim 0.13.
static void a_command_of_an_insert_may_end_after_the_line(void) {
    check_typed(after_rows, (uint32_t)(sizeof(after_rows) / sizeof(after_rows[0])));
}

/// What Neovim 0.13 does with each one, but for the key Insert: there the old letter of another
/// place does not come back.
static void replace_mode_gives_back_only_what_it_took(void) {
    static const char text[] = "h\xC3\xA9llo world\nsecond line";
    static const typed_case cases[] = {
        {text, "Rx<Right><BS>", "x\xC3\xA9llo world\nsecond line", 1},
        {text, "Rx<Insert>\xC3\xA9<Insert><BS>", "x\xC3\xA9\xC3\xA9llo world\nsecond line", 1},
        {text, "Rxy<Insert><BS><BS>\xC3\xA9<Insert><BS>", "\xC3\xA9llo world\nsecond line", 0},
        {text, "wRabc<Down><BS><BS><BS>", "h\xC3\xA9llo abcld\nsecond line", 19},
        {text, "wRabc<Left><Left><BS>", "h\xC3\xA9llo abcld\nsecond line", 7},
        {text, "wRabc<C-w>", "h\xC3\xA9llo world\nsecond line", 7},
        {text, "wRabc<C-u>", "h\xC3\xA9llo world\nsecond line", 7},
        {text, "wRabc<C-w><BS>", "h\xC3\xA9llo world\nsecond line", 6},
        {text, "wRab cd<C-w>", "h\xC3\xA9llo ab ld\nsecond line", 10},
        {text, "wRabcdefgh<C-u>", "h\xC3\xA9llo world\nsecond line", 7},
        {text, "wR<C-w>x", "x\xC3\xA9llo world\nsecond line", 1},
        {text, "wRab<C-t><BS><BS>", "\th\xC3\xA9llo world\nsecond line", 8},
        {text, "wRab<Del><BS><BS>", "h\xC3\xA9llo wold\nsecond line", 7},
        {text, "Rab<CR>cd<BS><BS><BS><BS><BS>", "h\xC3\xA9llo world\nsecond line", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// As Vim 9.2 too.
static void replace_mode_goes_over_the_line_breaks(void) {
    static const typed_case cases[] = {
        {"one b a", ":set ai<CR>3lR<CR>x", "one\nx a", 5},
        {"one b a", ":set ai<CR>3lR<CR>x<BS><BS>z", "onezb a", 4},
        {"one b a", ":set ai<CR>3lR<CR>x<C-u><C-u>", "one b a", 3},
        {"one b a", ":set ai<CR>3lR<CR><BS><BS>", "one b a", 2},
        {"one b a", ":set noai<CR>3lR<CR>x", "one\nxb a", 5},
        {"abc\ndef", "jR<BS>X", "abcX\ndef", 4},
        {"abc\ndef", "jR<BS><BS>X<BS><BS>", "abc\ndef", 1},
        {"abc\ndef", "jRxy<C-w><C-w>X", "abcX\ndef", 4},
        {"abc\ndef", "jRxy<C-u><C-u>X", "abcX\ndef", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The indentation of Enter takes the place of nothing, so Backspace goes over it blank by blank,
/// and then gives the line break back. As Neovim 0.13 and Vim 9.1.
static void replace_mode_goes_back_blank_by_blank(void) {
    static const char text[] = "  one b a";
    static const typed_case cases[] = {
        {text, ":set ai<CR>3lR<CR>x<BS>z", "  o\n  ze b a", 7},
        {text, ":set ai<CR>3lR<CR><BS>z", "  o\n ze b a", 6},
        {text, ":set ai<CR>3lR<CR>x<BS><BS>z", "  o\n ze b a", 6},
        {text, ":set ai<CR>3lR<CR><BS><BS>z", "  o\nze b a", 5},
        {text, ":set ai<CR>3lR<CR><BS><BS><BS>z", "  oze b a", 4},
        {text, ":set ai<CR>3lR<CR>x<BS><BS><BS><BS>z", "  oze b a", 4},
        {text, ":set ai<CR>3lRx<CR>y<BS><BS><BS><BS><BS>", text, 3},
        {text, ":set ai<CR>3lR<CR>x<C-u>z", "  o\n  ze b a", 7},
        {text, ":set ai<CR>3lR<CR>x<C-u><C-u>z", "  o\nze b a", 5},
        {text, ":set ai<CR>3lR<CR>x<C-w><C-w>z", "  o\nze b a", 5},
        {text, ":set ai<CR>3lR<CR>x<C-w><C-w><C-w>z", "  oze b a", 4},
        // The blanks that were after the cursor come back with the line break.
        {" one  b", ":set ai<CR>4lR<CR>x<BS><BS><BS>", " one  b", 4},
        {"\tone", ":set ai<CR>2lR<CR>x<BS><BS>z", "\to\nze", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The Tab of `r` and the tabs of any register are keys, so they go by the options as the ones that
/// a person types. After CTRL-V, and over an area, `r` writes the letter. As Neovim 0.13 and Vim 9.
static void a_tab_that_nobody_types_goes_by_the_options(void) {
    static const typed_case cases[] = {
        {"one two", ":set et ts=4 sw=4<CR>r<Tab>", "    ne two", 3},
        {"one two", ":set et ts=4 sw=4<CR>3r<Tab>w.", "                        ", 23},
        {"one two", ":set et ts=4 sw=4<CR>9r<Tab>x", "ne two", 0},
        {"one two", ":set et ts=4 sw=4<CR>lr<Tab>w.", "o        two", 7},
        {"one two", ":set et ts=4 sw=4<CR>wr<Tab>u", "one two", 4},
        {"one two", ":set et ts=4 sw=4<CR>r<C-v><Tab>", "\tne two", 0},
        {"one two", ":set et ts=4 sw=4<CR>2r<C-v><Tab>w.", "\t\t\t\ttwo", 3},
        {"one two", ":set et ts=4 sw=4<CR>viwr<Tab>", "\t\t\t two", 0},
        {"one two", ":set et ts=4 sw=4<CR>r<Tab>w3.", "                two", 15},
        {"one two", ":set et ts=4 sw=4<CR>r<Tab>A<C-a><Esc>", "    ne two  ", 11},
        {"one two", ":set et ts=4 sw=4<CR>A<C-o>r<Tab>x<Esc>", "one tw  x", 8},
        {"one two", ":set et ts=4 sw=4<CR>i<C-o>r<Tab>x<Esc>", "   x ne two", 3},
        {" one\n two", ":set et ts=4 sw=4<CR>qqr<Tab>qj0@q", "    one\n    two", 11},
        {"a\tb", ":set et ts=4 sw=4<CR>\"ayyo<C-r>a", "a\tb\na   b\n", 10},
        {"a\tb", ":set et ts=4 sw=4<CR>\"ayyo<C-r><C-r>a<Esc>.", "a\tb\na   b\n\na   b\n", 17},
        {"a\tb\nlong line here", ":set et ts=4 sw=4<CR>\"ayw\"byljR<C-r>a<BS><Esc>",
            "a\tb\na  ng line here", 6},
        {"a\tb", ":set et ts=4 sw=4<CR>\"ayyoxy<C-r>a<Esc>", "a\tb\nxya b\n", 10},
        {"a\tb", ":set et ts=4 sw=4<CR>l\"aylo<C-r>a<C-r>a<Esc>", "a\tb\n        ", 11},
        {"a\tb", ":set et ts=4 sw=4<CR>yyo<C-r>0", "a\tb\na   b\n", 10},
        {"one two\none two", ":set et ts=4 sw=4<CR>:%normal r<Tab><CR>", "    ne two\n    ne two",
            14},
        {"one", ":set et ts=4 sw=4<CR>r<Tab>gg.", "    ne", 3},
        {"one two", ":set sts=4<CR>r<Tab>", "\tne two", 0},
        {"one two", ":set sts=4<CR>3r<Tab>w.", "\t\t\t \t\t\t", 6},
        {"one two", ":set sts=4<CR>lr<Tab>w.", "o\t\t two", 2},
        {"one two", ":set sts=4<CR>wr<Tab>u", "one two", 4},
        {"one two", ":set sts=4<CR>r<C-v><Tab>", "\tne two", 0},
        {"one two", ":set sts=4<CR>2r<C-v><Tab>w.", "\t\t\t\ttwo", 3},
        {"one two", ":set sts=4<CR>viwr<Tab>", "\t\t\t two", 0},
        {"one two", ":set sts=4<CR>r<Tab>w3.", "\t\t\t\ttwo", 3},
        {"one two", ":set sts=4<CR>r<Tab>A<C-a><Esc>", "\tne two\t", 7},
        {"one two", ":set sts=4<CR>A<C-o>r<Tab>x<Esc>", "one tw\tx", 7},
        {"one two", ":set sts=4<CR>i<C-o>r<Tab>x<Esc>", "x\tne two", 0},
        {" one\n two", ":set sts=4<CR>qqr<Tab>qj0@q", "\tone\n\ttwo", 5},
        {"a\tb", ":set sts=4<CR>\"ayyo<C-r>a", "a\tb\na   b\n", 10},
        {"a\tb", ":set sts=4<CR>\"ayyo<C-r><C-r>a<Esc>.", "a\tb\na   b\n\na   b\n", 17},
        {"a\tb\nlong line here", ":set sts=4<CR>\"ayw\"byljR<C-r>a<BS><Esc>",
            "a\tb\naong line here", 4},
        {"a\tb", ":set sts=4<CR>\"ayyoxy<C-r>a<Esc>", "a\tb\nxya b\n", 10},
        {"a\tb", ":set sts=4<CR>l\"aylo<C-r>a<C-r>a<Esc>", "a\tb\n\t", 4},
        {"a\tb", ":set sts=4<CR>yyo<C-r>0", "a\tb\na   b\n", 10},
        {"one two\none two", ":set sts=4<CR>:%normal r<Tab><CR>", "\tne two\n\tne two", 8},
        {"one", ":set sts=4<CR>r<Tab>gg.", "\tne", 0},
        {"one two", ":set sw=4 sta<CR>r<Tab>", "    ne two", 3},
        {"one two", ":set sw=4 sta<CR>3r<Tab>w.", "\t     \t\t", 7},
        {"one two", ":set sw=4 sta<CR>9r<Tab>x", "ne two", 0},
        {"one two", ":set sw=4 sta<CR>lr<Tab>w.", "o\t\t two", 2},
        {"one two", ":set sw=4 sta<CR>wr<Tab>u", "one two", 4},
        {"one two", ":set sw=4 sta<CR>r<C-v><Tab>", "\tne two", 0},
        {"one two", ":set sw=4 sta<CR>2r<C-v><Tab>w.", "\t\t\t\ttwo", 3},
        {"one two", ":set sw=4 sta<CR>viwr<Tab>", "\t\t\t two", 0},
        {"one two", ":set sw=4 sta<CR>r<Tab>w3.", "    \t\ttwo", 5},
        {"one two", ":set sw=4 sta<CR>r<Tab>A<C-a><Esc>", "    ne two\t", 10},
        {"one two", ":set sw=4 sta<CR>A<C-o>r<Tab>x<Esc>", "one tw\tx", 7},
        {"one two", ":set sw=4 sta<CR>i<C-o>r<Tab>x<Esc>", "   x ne two", 3},
        {" one\n two", ":set sw=4 sta<CR>qqr<Tab>qj0@q", "    one\n    two", 11},
        {"a\tb", ":set sw=4 sta<CR>\"ayyo<C-r>a", "a\tb\na\tb\n", 8},
        {"a\tb", ":set sw=4 sta<CR>\"ayyo<C-r><C-r>a<Esc>.", "a\tb\na\tb\n\na\tb\n", 13},
        {"a\tb\nlong line here", ":set sw=4 sta<CR>\"ayw\"byljR<C-r>a<BS><Esc>",
            "a\tb\naong line here", 4},
        {"a\tb", ":set sw=4 sta<CR>\"ayyoxy<C-r>a<Esc>", "a\tb\nxya\tb\n", 10},
        {"a\tb", ":set sw=4 sta<CR>l\"aylo<C-r>a<C-r>a<Esc>", "a\tb\n\t", 4},
        {"a\tb", ":set sw=4 sta<CR>yyo<C-r>0", "a\tb\na\tb\n", 8},
        {"one two\none two", ":set sw=4 sta<CR>:%normal r<Tab><CR>", "    ne two\n    ne two", 14},
        {"one", ":set sw=4 sta<CR>r<Tab>gg.", "    ne", 3},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A Tab that writes spaces takes the place of one letter, and not of one for each space. As Neovim
/// 0.13 and Vim 9.1.
static void a_tab_in_replace_mode_takes_one_letter(void) {
    static const char text[] = "abcdefghijklmnop";
    static const typed_case cases[] = {
        {text, ":set et sw=4<CR>R<Tab>x<Esc>", "        xcdefghijklmnop", 8},
        {text, ":set et sw=4<CR>lR<Tab>x<BS><BS><Esc>", "a      cdefghijklmnop", 6},
        {text, ":set et sw=4<CR>lR<Tab>x<BS><BS><BS><BS><BS><BS><BS><BS><Esc>", text, 0},
        {text, ":set noet sts=4<CR>R<Tab>x<Esc>", "    xcdefghijklmnop", 4},
        {text, ":set et sts=4<CR>lR<Tab>x<C-u>z<Esc>", "azcdefghijklmnop", 1},
        {text, ":set et sts=4<CR>$R<Tab>x<Esc>", "abcdefghijklmno x", 16},
        {text, ":set noet<CR>lR<Tab>x<Esc>", "a\txdefghijklmnop", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The app writes over what was typed, and Backspace only goes back.
static void replace_mode_forgets_what_the_app_changed(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("hello you"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "Rxyz") == BLK_OK);
    const blk_edit edit = {
        .start = 1, .end = 3, .text = (const uint8_t *)"\xC3\xA9", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "<BS>") == BLK_OK);
    vim_world_check(&world, "x\xC3\xA9lo you", 1);
    // One that is before goes on.
    TEST_CHECK(vim_world_keys(&world, "ab") == BLK_OK);
    const blk_edit before = {.text = (const uint8_t *)"> ", .text_bytes = 2};
    const blk_command adds = {.size = sizeof(adds), .edits = &before, .count = 1};
    TEST_CHECK(blk_document_edit(world.document, &adds, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "<BS><BS>") == BLK_OK);
    vim_world_check(&world, "> x\xC3\xA9lo you", 3);
    vim_world_close(&world);
}

#define MODEL_LETTERS 200U
#define MODEL_BYTES 1024U
#define MODEL_RUNS 300U
#define MODEL_KEYS 60U

/// A line of letters, and the ones that Replace mode took, the last one at the end.
typedef struct replace_model {
    const char *letters[MODEL_LETTERS];
    uint32_t count;
    const char *taken[MODEL_LETTERS]; // NULL if it was after the end of the line.
    uint32_t taken_count;
    uint32_t cursor;
    uint32_t first;     // CTRL-U stops in the byte where the insert started, which nobody moves.
    bool is_first_kept; // The cursor went after it, and then it only goes back.
    bool has_moved;     // With a cursor key, and nothing typed since.
    bool has_changed;
} replace_model;

static uint32_t model_bytes(const replace_model *model, uint32_t letters) {
    uint32_t bytes = 0;
    TEST_CHECK(letters <= model->count);
    for (uint32_t at = 0; at < letters; at += 1) bytes += (uint32_t)strlen(model->letters[at]);
    return bytes;
}

static void model_put(replace_model *model, uint32_t at, uint32_t gone, const char *letter) {
    const uint32_t added = letter == NULL ? 0U : 1U;
    TEST_CHECK(at + gone <= model->count);
    TEST_CHECK(model->count + added <= MODEL_LETTERS);
    (void)memmove(model->letters + at + added, model->letters + at + gone,
        (size_t)(model->count - at - gone) * sizeof(char *));
    if (letter != NULL) model->letters[at] = letter;
    model->count = model->count - gone + added;
}

static void model_back(replace_model *model) {
    if (model->cursor == 0) return;
    model->cursor -= 1;
    if (model->taken_count == 0) return;
    model->taken_count -= 1;
    model_put(model, model->cursor, 1, model->taken[model->taken_count]);
}

static void model_move(replace_model *model, uint32_t to) {
    if (to == model->cursor) return;
    model->cursor = to;
    model->taken_count = 0;
    model->has_moved = true;
}

/// Not if a letter of more than one byte goes over the place.
static void model_line_back(replace_model *model) {
    uint32_t to = model->cursor;
    while (to > 0 && (to == model->cursor || model_bytes(model, to) != model->first)) to -= 1;
    while (model->cursor > to) model_back(model);
}

/// After a key that was typed in the byte `place`.
static void model_typed(replace_model *model, uint32_t place) {
    const uint32_t now = model_bytes(model, model->cursor);
    if (model->is_first_kept && now < model->first) model->first = now;
    if (model->has_moved && model->has_changed && place > model->first) {
        model->is_first_kept = true;
    } else if (model->has_moved) {
        model->first = place;
    }
    model->has_moved = false;
    model->has_changed = true;
}

/// Does one key at random in both.
static void model_step(replace_model *model, vim_world *world, test_random *random) {
    static const char *const letters[] = {"a", "\xC3\xA9", "\xF0\x9F\x98\x80", "b", " "};
    const char *letter = letters[test_random_next(random) % (sizeof(letters) / sizeof(letters[0]))];
    const char *keys = letter;
    const uint32_t place = model_bytes(model, model->cursor);
    const uint64_t choice = test_random_next(random) % 16U;
    if (choice < 7U) {
        const bool is_over = model->cursor < model->count;
        model->taken[model->taken_count] = is_over ? model->letters[model->cursor] : NULL;
        model->taken_count += 1;
        model_put(model, model->cursor, is_over ? 1U : 0U, letter);
        model->cursor += 1;
        model_typed(model, place);
    } else if (choice < 12U) {
        keys = "<BS>";
        model_back(model);
        if (place > 0) model_typed(model, place);
    } else if (choice == 12U) {
        keys = "<Left>";
        if (model->cursor > 0) model_move(model, model->cursor - 1U);
    } else if (choice == 13U) {
        keys = "<Right>";
        if (model->cursor < model->count) model_move(model, model->cursor + 1U);
    } else if (choice == 14U) {
        keys = "<C-u>";
        model_line_back(model);
        if (place > 0) model_typed(model, place);
    } else {
        // It is in Insert mode for one letter.
        TEST_CHECK(vim_world_keys(world, "<Insert>") == BLK_OK);
        TEST_CHECK(vim_world_keys(world, letter) == BLK_OK);
        keys = "<Insert>";
        model_put(model, model->cursor, 0, letter);
        model->cursor += 1;
        model->taken_count = 0;
        model_typed(model, place);
    }
    TEST_CHECK(vim_world_keys(world, keys) == BLK_OK);
}

/// Writes the letters one after another, and answers where the cursor is.
static uint64_t model_text(const replace_model *model, char *text) {
    size_t size = 0;
    uint64_t cursor = 0;
    for (uint32_t at = 0; at < model->count; at += 1) {
        const size_t bytes = strlen(model->letters[at]);
        if (at == model->cursor) cursor = size;
        TEST_CHECK(size + bytes < MODEL_BYTES);
        (void)memcpy(text + size, model->letters[at], bytes);
        size += bytes;
    }
    text[size] = 0;
    return model->cursor == model->count ? size : cursor;
}

static void replace_mode_is_as_a_list_of_letters(void) {
    static const char *const first[] = {"o", "\xC3\xB1", "n", " ", "\xE6\x97\xA5"};
    test_random random = {.state = 196};
    for (uint32_t run = 0; run < MODEL_RUNS; run += 1) {
        replace_model model = {.count = (uint32_t)(test_random_next(&random) % 12U)};
        char text[MODEL_BYTES];
        for (uint32_t at = 0; at < model.count; at += 1) {
            model.letters[at] = first[test_random_next(&random) % 5U];
        }
        (void)model_text(&model, text);
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "set noautoindent") == BLK_OK); // For CTRL-U.
        TEST_CHECK(vim_world_keys(&world, "R") == BLK_OK);
        for (uint32_t key = 0; key < MODEL_KEYS; key += 1) {
            model_step(&model, &world, &random);
            const uint64_t cursor = model_text(&model, text);
            vim_world_check(&world, text, cursor);
        }
        vim_world_close(&world);
    }
}

/// What Neovim 0.13 does: the insert goes on after the last letter if all that was after it went
/// away, or if the command ended there.
static void after_one_command_the_insert_goes_on_where_it_ended(void) {
    static const char text[] = "foo bar baz";
    static const typed_case cases[] = {
        {"foo(a, b)", "fa<Right>i<C-o>D)<Esc>", "foo(a)", 5},
        {text, "wi<C-o>Dx<Esc>", "foo x", 4},
        {text, "wwix<C-o>Dy<Esc>", "foo bar xy", 9},
        {text, "wwi<C-o>dwx<Esc>", "foo bar x", 8},
        {text, "wwi<C-o>diwx<Esc>", "foo bar x", 8},
        {text, "$i<C-o>x!<Esc>", "foo bar ba!", 10},
        {"foo bar", "wi<C-o>vedx<Esc>", "foo x", 4},
        {"foo bar", "wi<C-o>v$dxy<Esc>", "foo xy", 5},
        {"foo bar", "wi<C-o>D<Left>x<Esc>", "foox ", 3},
        {"foo bar\nbaz", "wi<C-o>vjdx<Esc>", "foo x", 4},
        {"foo bar\nxy bar", "wi<C-o><C-v>jlldx<Esc>", "foo x\nxy b", 4},
        {"\xC3\xA9 b\xC3\xA1r", "wi<C-o>Dx<Esc>", "\xC3\xA9 x", 3},
        {text, "wR<C-o>Dxy<Esc>", "foo xy", 5},
        {text, "wRxy<C-o>D<BS><BS>z<Esc>", "foo zy", 4},
        {text, "wi<C-o>dwx<Esc>", "foo xbaz", 4},
        {"foo bar", "wi<C-o>~x<Esc>", "foo Bxar", 5},
        {"foo bar", "wi<C-o>9~x<Esc>", "foo BARx", 7},
        {"foo bar", "yiwi<C-o>Px<Esc>", "fooxfoo bar", 3},
        {"foo bar", "yiwi<C-o>2px<Esc>", "ffoofooxoo bar", 7},
        {"foo bar", "yiwA<C-o>Px<Esc>", "foo bafoorx", 10},
        {"foo bar", "yiwwi<C-o>viwpx<Esc>", "foo foox", 7},
        {"foo bar", "yiwwR<C-o>Px<Esc>", "foo fooxar", 7},
        {"foo\nbar", "yyjli<C-o>px<Esc>", "foo\nbar\nxfoo", 8},
        {"ab  cdefgh\n\t", "lli<C-o>jx<Esc>", "ab  cdefgh\n\tx", 12},
        {"ab  cdefgh\n\t", "i<C-o>jx<Esc>", "ab  cdefgh\nx\t", 11},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// `.` typed its keys in the text. It does the change of before the insert.
static void after_ctrl_o_a_dot_is_a_command(void) {
    static const char text[] = "foo bar baz";
    static const typed_case cases[] = {
        {text, "xi<C-o>.y<Esc>", "yo bar baz", 0},
        {text, "xi<C-o>2.y<Esc>", "y bar baz", 0},
        {text, "dwiq<C-o>.y<Esc>", "qybaz", 1},
        {text, "iab<Esc>wi<C-o>.y<Esc>", "abfoo aybbar baz", 7},
        {text, "2iab<Esc>wi<C-o>.y<Esc>", "ababfoo abaybbar baz", 11},
        {text, "iab<Esc>wi<C-o>.y<C-o>.z<Esc>", "abfoo ayazbbbar baz", 9},
        {text, "xiab<C-o>.cd<Esc>", "abcdo bar baz", 3},
        {text, "xiab<C-o>0<Esc>w.", "aboo abbar baz", 6},
        {text, "xiab<C-o>.<Esc>w.", "abo ar baz", 4},
        // Its Escape is of the insert that `.` does, also after a command that is no change.
        {text, "wiab<C-o>zz<Esc>w.x", "foo abbar abaz", 11},
        {text, "wRab<C-o>0<Esc>ww.x", "foo abr az", 9},
        {text, "3iab<C-o>0<Esc>w.", "abfoo abababbar baz", 11},
        // Another CTRL-O, with nothing typed since the last one, is no insert to do again.
        {text, "iab<C-o>zz<C-o>zz<Esc>w.", "abfoo abbar baz", 7},
        {text, "iab<C-o>x<C-o>zz<Esc>w.", "aboo ar baz", 5},
        {text, "iab<Left><C-o>zz<Esc>w.", "abfoo abbar baz", 6},
        // `@:` types the line again, and that is a command too.
        {"foo bar bbaz", "wi<C-o>:s/b/X/<CR>Z<C-o>@:Y<Esc>", "YZfoo Xar Xbaz", 0},
        {"foo bar bbaz", ":s/b/X/<CR>u$i<C-o>2@:Y<Esc>", "Yfoo Xar Xbaz", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// What Neovim 0.13 does with a macro after CTRL-O: all of its keys are commands, and then the
/// insert goes on. One that fails leaves Normal mode, as in Vim too. The first line is the macro.
static void after_ctrl_o_all_of_a_macro_is_commands(void) {
    static const struct {
        const char *macro;
        const char *keys;
        const char *after;
        uint64_t cursor;
    } cases[] = {
        {"xx", "wi<C-o>@aZ<Esc>", "foo Zr baz qux", 4},
        {"xx", "wi<C-o>2@aZ<Esc>", "foo Zbaz qux", 4},
        {"xx", "wi<C-o>@aZ<Esc>w.", "foo Zr Zbaz qux", 7},
        {"xx", "wi<C-o>@a<Esc>w.", "foo  baz qux", 4},
        {"xx", "wi<C-o>@aZ<Esc>u", "foo r baz qux", 4},
        {"xx", "wiab<C-o>@aZ<Esc>w.", "foo abZr Zbaz qux", 9},
        {"xx", "wR<C-o>@aZY<Esc>", "foo ZYbaz qux", 5},
        {"xwx", "wi<C-o>@aZ<Esc>", "foo ar Zaz qux", 7},
        {"dw", "wi<C-o>@aZ<Esc>", "foo Zbaz qux", 4},
        {"$x", "wi<C-o>@aZ<Esc>", "foo bar baz qZu", 13},
        {"~~", "wi<C-o>@aZ<Esc>", "foo BAZr baz qux", 6},
        {"$", "wi<C-o>@aZ<Esc>", "foo bar baz quZx", 14},
        // It goes after the last letter if it was there and nobody left the line.
        {"zz", "A<C-o>@aZ<Esc>", "foo bar baz quxZ", 15},
        {"xx", "A<C-o>@aZ<Esc>", "foo bar baz qZ", 13},
        // Without a change, the insert is still what `.` does.
        {"zz", "wiab<C-o>@a<Esc>w.", "foo abbar abbaz qux", 11},
        // One that inserts, with a CTRL-O of its own.
        {"wihe", "wi<C-o>@aZ<Esc>", "foo bar heZbaz qux", 10},
        {"wihe\x1B", "wi<C-o>@aZ<Esc>", "foo bar hZebaz qux", 9},
        {"wix\x0Fxy", "i<C-o>@aZ<Esc>", "foo xyZar baz qux", 6},
        {"wix\x0Fxy\x1Bx", "i<C-o>@aZ<Esc>", "foo xZar baz qux", 5},
        {"xw.", "wi<C-o>@aZ<Esc>", "foo ar Zaz qux", 7},
        // One that ends in a CTRL-O, whose insert goes on at once.
        {"i\x0F", "wi<C-o>@aZY<Esc>", "foo ZYbar baz qux", 5},
        {"i\x0F", "wR<C-o>@aZY<Esc>", "foo ZYbar baz qux", 5},
        {"R\x0F", "wi<C-o>@aZY<Esc>", "foo ZYr baz qux", 5},
        {"i\x0F", "A<C-o>@aZY<Esc>", "foo bar baz quZYx", 15},
        {"xi\x0F", "wi<C-o>@aZY<Esc>", "foo ZYar baz qux", 5},
        // One that leaves an area, which its operator ends.
        {"viw", "wi<C-o>@adZ<Esc>", "foo Z baz qux", 4},
        // One that fails ends there, and the rest are commands.
        {"fZx", "wi<C-o>@a", "foo bar baz qux", 4},
        // One of a command of `:` is all inside of it.
        {"xx", "wi<C-o>:normal @a<CR>Z<Esc>", "foo Zr baz qux", 4},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        char text[128];
        const int size = snprintf(text, sizeof(text), "%s\nfoo bar baz qux", cases[index].macro);
        TEST_CHECK(size > 0 && size < (int)sizeof(text));
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, "\"ay$dd") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        vim_world_check(&world, cases[index].after, cases[index].cursor);
        vim_world_close(&world);
    }
}

/// What Neovim 0.13 does: the insert goes on after a `:normal`, whatever its keys did, and what
/// they left open is only of them.
static void after_ctrl_o_a_normal_that_inserts_is_one_command(void) {
    static const char text[] = "abc def ghi\nabc def ghi\nl";
    static const typed_case cases[] = {
        {text, "j4li<C-o>:normal ix<CR>Z<Esc>", "abc def ghi\nabc Zxdef ghi\nl", 16},
        {text, "jA<C-o>:normal ix<CR>Z<Esc>", "abc def ghi\nabc def ghZxi\nl", 22},
        {text, "j4li<C-o>:normal Ax<CR>Z<Esc>", "abc def ghi\nabc def ghiZx\nl", 23},
        {text, "j4li<C-o>:normal cwx<CR>Z<Esc>", "abc def ghi\nabc Zx ghi\nl", 16},
        {text, "j4li<C-o>:normal ox<CR>Z<Esc>", "abc def ghi\nabc def ghi\nZx\nl", 24},
        {text, "j4lR<C-o>:normal ix<CR>ZY<Esc>", "abc def ghi\nabc ZYef ghi\nl", 17},
        {text, "j4li<C-o>:g/l/normal ix<CR>Z<Esc>", "abc def ghi\nabc def ghi\nZxl", 24},
        {text, "4li<C-o>:1,2normal ix<CR>Z<Esc>", "xabc def ghi\nZxabc def ghi\nl", 13},
        // The insert of its keys was of another kind, or had a count.
        {text, "4li<C-o>:normal Rxy<CR>ZY<Esc>", "abc xZYyf ghi\nabc def ghi\nl", 6},
        {text, "4lR<C-o>:normal 3ix<CR>Z<Esc>", "abc xxZdef ghi\nabc def ghi\nl", 6},
        // A CTRL-O of its keys, also one that nothing comes after, or that fails.
        {text, "4li<C-o>:normal ix<C-v><C-o>wy<CR>Z<Esc>", "abc xdef Zyghi\nabc def ghi\nl", 9},
        {text, "4li<C-o>:normal ix<C-v><C-o><CR>Z<Esc>", "abc xZdef ghi\nabc def ghi\nl", 5},
        {text, "4li<C-o>:normal ix<C-v><C-o>fQy<CR>Z<Esc>", "abc Zxdef ghi\nabc def ghi\nl", 4},
        {text, "4lR<C-o>:normal ix<C-v><C-o>ly<CR>ZY<Esc>", "abc xdZYf ghi\nabc def ghi\nl", 7},
        // It fails in the middle.
        {text, "4li<C-o>:normal fQix<CR>Z<Esc>", "abc Zdef ghi\nabc def ghi\nl", 4},
        {text, "4li<C-o>:normal ix<C-v><Esc>fQx<CR>Z<Esc>", "abc Zxdef ghi\nabc def ghi\nl", 4},
        // One inside of another, and one between other commands.
        {text, "4li<C-o>:normal :normal ix<C-v><CR><CR>Z<Esc>", "abc Zxdef ghi\nabc def ghi\nl", 4},
        {text, "4li<C-o>:s/a/b/|normal ix<CR>Z<Esc>", "Zxbbc def ghi\nabc def ghi\nl", 0},
        // Where the end of the line is, for the insert that goes on.
        {text, "A<C-o>:normal zz<CR>Z<Esc>", "abc def ghiZ\nabc def ghi\nl", 11},
        {text, "A<C-o>:normal jAx<CR>Z<Esc>", "abc def ghi\nabc def ghixZ\nl", 24},
        {text, "4li<C-o>:normal D<CR>Z<Esc>", "abcZ \nabc def ghi\nl", 3},
        {text, "4li<C-o>:normal $<CR>Z<Esc>", "abc def ghiZ\nabc def ghi\nl", 11},
        {"a\t", "i<C-o>:normal l<CR>Z<Esc>", "a\tZ", 2},
        // From Normal mode it leaves no insert, and its CTRL-O does the first key of the next line.
        {text, "4l:normal ix<C-v><C-o><CR>rZ", "abc xZef ghi\nabc def ghi\nl", 5},
        {text, ":1,2normal xAx<C-v><C-o><CR>rZ", "bc def ghix\nAxZc def ghi\nl", 14},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

#define NORMAL_KEYS_MAX 128U

/// The world where `:normal` is typed after `before`, over a text with some lines.
static void normal_open(vim_world *world, const char *before, const char *keys) {
    static const char text[] = "one two(a, b)\n\n\tthree  \xC3\xA9 four\nfive";
    char typed[NORMAL_KEYS_MAX];
    const int size = snprintf(typed, sizeof(typed), "%s:normal %s<CR>", before, keys);
    TEST_CHECK(size > 0 && size < (int)sizeof(typed));
    vim_world_open(world, vim_piece(text), 4, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(world, typed) == BLK_OK);
}

/// Whatever the keys of a `:normal` are, after CTRL-O it does what it does in Normal mode, and then
/// the insert goes on.
static void after_ctrl_o_a_normal_is_as_any_other(void) {
    static const char *const moves[] = {"", "", "j", "2j", "w", "$", "x", "dw", "yyp", "J", "fQ"};
    static const char *const inserts[] = {
        "", "i", "a", "A", "I", "o", "O", "cw", "C", "R", "3i", "cc", "<C-v><C-v>jI"};
    static const char *const typed[] = {"", "x", "xy ", "<C-v><CR>"};
    static const char *const ends[] = {"", "", "<C-v><Esc>", "<C-v><Esc>x", "<C-v><Esc>fQx",
        "<C-v><C-o>", "<C-v><C-o>w", "<C-v><C-o>xy", "<C-v><C-o>iy", "<C-v><C-o>:normal iz"};
    test_random random = {.state = 682};
    for (uint32_t run = 0; run < 150; run += 1) {
        const char *insert = inserts[test_random_next(&random) % 13U];
        char keys[NORMAL_KEYS_MAX];
        const int size = snprintf(keys, sizeof(keys), "zz%s%s%s%s",
            moves[test_random_next(&random) % 11U], insert,
            insert[0] == 0 ? "" : typed[test_random_next(&random) % 4U],
            insert[0] == 0 ? "" : ends[test_random_next(&random) % 10U]);
        TEST_CHECK(size > 0 && size < (int)sizeof(keys));
        const bool replaces = run % 2U == 0;
        vim_world world;
        vim_world wanted;
        normal_open(&world, replaces ? "R<C-o>" : "i<C-o>", keys);
        normal_open(&wanted, "", keys);
        char text[NORMAL_KEYS_MAX];
        TEST_CHECK(vim_world_text(&wanted, text, sizeof(text)) > 0);
        const uint64_t cursor = vim_world_state(&wanted).cursor;
        const blk_vim_state state = vim_world_state(&world);
        const uint32_t mode = replaces ? BLK_VIM_REPLACE : BLK_VIM_INSERT;
        if (state.mode != mode) (void)fprintf(stderr, "after CTRL-O and :normal %s\n", keys);
        TEST_CHECK(state.mode == mode);
        TEST_CHECK(vim_world_state(&wanted).mode == BLK_VIM_NORMAL);
        // It may go on after the last letter of the line, where no cursor of Normal mode is.
        vim_world_check(&world, text, state.cursor);
        TEST_CHECK(state.cursor == cursor || text[state.cursor] == '\n' || text[state.cursor] == 0);
        vim_world_close(&wanted);
        vim_world_close(&world);
    }
}

/// `:help i_0_CTRL-D`, as Neovim 0.13.
static void ctrl_d_after_a_zero_takes_all_the_indentation(void) {
    static const char text[] = "ab\n\t\tcd";
    static const typed_case cases[] = {
        {text, "jo0<C-d>x<Esc>", "ab\n\t\tcd\nx", 8},
        {text, "jo^<C-d>x<CR>y<Esc>", "ab\n\t\tcd\nx\n\t\ty", 12},
        {text, "jo^<C-d>x<CR>y<CR>z<Esc>", "ab\n\t\tcd\nx\n\t\ty\n\t\tz", 16},
        {text, "jo^<C-d>x<Up><Down><CR>y<Esc>", "ab\n\t\tcd\nx\n\t\ty", 12},
        {text, "jo^<C-d>x<Esc>oy<Esc>", "ab\n\t\tcd\nx\ny", 10},
        {text, "jo^<C-d><CR>y<Esc>", "ab\n\t\tcd\n\n\t\ty", 11},
        {text, "jo0<C-d><C-d>x<Esc>", "ab\n\t\tcd\nx", 8},
        {text, "jo0<C-d>x<Esc>.", "ab\n\t\tcd\nx\nx", 10},
        {text, "jo0<C-d>x<Esc>u", text, 3},
        {text, "2o^<C-d>x<Esc>", "ab\nx\nx\n\t\tcd", 5},
        {text, "jo0<C-d><C-t><Esc>", "ab\n\t\tcd\n\t", 8},
        {text, "jA0<C-d>x<Esc>", "ab\ncdx", 5},
        {text, "jA^<C-d>x<CR>y<Esc>", "ab\ncdx\n\t\ty", 9},
        {text, ":set noai<CR>jA^<C-d>x<CR>y<Esc>", "ab\ncdx\ny", 7},
        {text, "jA^<C-d>x<C-o>0<End><CR>y<Esc>", "ab\ncdx\ny", 7},
        {text, "jA10<C-d>x<Esc>", "ab\ncd1x", 6},
        {text, "jA0<BS>0<C-d>x<Esc>", "ab\ncdx", 5},
        {text, "jI0<C-d>x<Esc>", "ab\nxcd", 3},
        {text, "jR0<C-d>x<Esc>", "ab\nxd", 3},
        // It is not the last key.
        {text, "jAx<BS><C-d>x<Esc>", "ab\n\tcdx", 6},
        {text, "jo0<Left><Right><C-d>x<Esc>", "ab\n\t\tcd\n\t0x", 10},
        {text, "jA\xC3\xB0<C-d>x<Esc>", "ab\n\tcd\xC3\xB0x", 8},
        // The key that ends a number of CTRL-V.
        {text, "jo<C-v>65<C-d>x<Esc>", "ab\n\t\tcd\n\tAx", 10},
        {text, "jo<C-v>48<C-d>x<Esc>", "ab\n\t\tcd\n\t0x", 10},
        {"abc", "A<C-v>65<C-w>x<Esc>", "abcx", 3},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The indentation of a new line where nothing was typed goes away with the cursor.
static void an_indentation_that_nobody_typed_does_not_stay(void) {
    static const char text[] = "ab\n    cd";
    static const char more[] = "ab\n    cd\nef";
    static const typed_case cases[] = {
        {text, "jo<Up><Esc>", "ab\n    cd\n", 6},
        {text, "jo<Down><Esc>", "ab\n    cd\n", 10},
        {more, "jo<Down><Esc>", "ab\n    cd\n\nef", 12},
        {more, "jo<PageUp><Esc>", "ab\n    cd\n\nef", 1},
        {more, "jo<PageDown><Esc>", "ab\n    cd\n\nef", 12},
        {text, "jO<Up><Esc>", "ab\n\n    cd", 1},
        {text, "jcc<Up><Esc>", "ab\n", 1},
        {text, "jo<C-t><Esc>", "ab\n    cd\n", 10},
        {more, "jo<C-t><Up><Esc>", "ab\n    cd\n\nef", 8},
        {text, "jo<C-t><CR>x<Esc>", "ab\n    cd\n\n\tx", 12},
        {"ab\n\t\tcd", "jo<C-d><Esc>", "ab\n\t\tcd\n", 8},
        // Another Enter takes it away also with letters after the cursor.
        {"  one b a", "3li<CR><CR>z<Esc>", "  o\n\n  zne b a", 7},
        {"  one b a", "3li<CR><CR><CR>z<Esc>", "  o\n\n\n  zne b a", 8},
        {"  one b a", "3li<CR><CR><Esc>u", "  one b a", 3},
        // CTRL-T gives one to a line that starts without it, and nobody typed that one either.
        {"ab", "o<C-t><Esc>", "ab\n", 3},
        {"ab", "o<C-t><Up><Esc>", "ab\n", 1},
        {"ab", "O<C-t><Down><Esc>", "\nab", 2},
        {"ab", "A<CR><C-t><Esc>", "ab\n", 3},
        {"ab", "o<C-t><CR>x<Esc>", "ab\n\n\tx", 5},
        {"ab", "cc<C-t><Esc>", "", 0},
        {"ab", ":set noai<CR>o<C-t><Esc>", "ab\n\t", 3},
        {"ab", "o<Tab><Esc>", "ab\n\t", 3},
        {"ab", "o <Esc>", "ab\n ", 3},
        {"ab", "o<C-v><Tab><Esc>", "ab\n\t", 3},
        {"ab", "o<C-t> <Esc>", "ab\n\t ", 4},
        {" ab", "yl2jo<C-r>0<Esc>", " ab\n  ", 5},
        // These leave it.
        {"  one b a", "3li<CR><Up><Esc>", "  o\n  ne b a", 1},
        {"  one b a", "3li<CR><Left><Right><CR>z<Esc>", "  o\n  \n  zne b a", 9},
        {"  one b a", "3li<CR> <CR>z<Esc>", "  o\n   \n   zne b a", 11},
        {text, "jo<Left><Esc>", "ab\n    cd\n    ", 12},
        {text, "jo<Left><Up><Esc>", "ab\n    cd\n    ", 5},
        {text, "jox<BS><Up><Esc>", "ab\n    cd\n    ", 6},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// A click in another line takes it away too, as in Vim, but with the next key: the app that says a
/// click expects no edit there. It is of the step of undo that wrote it.
static void an_indentation_goes_away_with_the_key_after_a_click(void) {
    static const char text[] = "ab\n    cd\nef";
    static const char open[] = "ab\n    cd\n    \nef";
    static const struct {
        uint64_t places[2]; // Of the clicks. The second one may be the same.
        const char *keys;
        const char *text;
        uint64_t cursor;
    } cases[] = {
        {{1, 1}, "x", "axb\n    cd\n\nef", 2},
        {{16, 16}, "x", "ab\n    cd\n\nexf", 13},
        {{16, 16}, "<CR>", "ab\n    cd\n\ne\nf", 13},
        {{16, 16}, "<Left>x", "ab\n    cd\n\nxef", 12},
        {{16, 16}, "<Esc>", "ab\n    cd\n\nef", 11},
        {{16, 16}, "<C-o>x", "ab\n    cd\n\ne", 12},
        {{16, 16}, "x<Esc>u", "ab\n    cd\n\nef", 12},
        {{16, 16}, "x<Esc>uu", text, 3},
        {{16, 16}, "<Esc>u", text, 3},
        {{16, 16}, "x<Esc>gg.", "axb\n    cd\n\nexf", 1},
        {{1, 16}, "x", "ab\n    cd\n\nexf", 13},
        // It stays with the cursor in it.
        {{12, 12}, "x", "ab\n    cd\n  x  \nef", 13},
        {{1, 12}, "x", "ab\n    cd\n  x  \nef", 13},
    };
    for (uint32_t index = 0; index < 2U * (sizeof(cases) / sizeof(cases[0])); index += 1) {
        const bool is_told = index % 2U == 0;
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, "jo") == BLK_OK);
        for (uint32_t click = 0; click < 2; click += 1) {
            const uint64_t place = cases[index / 2U].places[click];
            vim_world_select(&world, place, place);
            // The next key sees it by itself, if the app does not say it.
            if (is_told) TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
            if (is_told) vim_world_check(&world, open, place);
        }
        TEST_CHECK(vim_world_keys(&world, cases[index / 2U].keys) == BLK_OK);
        vim_world_check(&world, cases[index / 2U].text, cases[index / 2U].cursor);
        vim_world_close(&world);
    }
}

/// The same with what is not a key. Only an edit of somebody else, or a selection, leaves it.
static void after_a_click_the_indentation_waits_for_who_types(void) {
    static char large[3000];
    static char expected[sizeof(large) + 64U];
    for (uint32_t index = 0; index < 5; index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("ab\n    cd\nef"), 0,
            (vim_world_size){.document_bytes = index == 4 ? 2048U : 0U});
        world.gives_room = true;
        TEST_CHECK(vim_world_keys(&world, "jo") == BLK_OK);
        vim_world_click(&world, 16);
        if (index == 0) {
            TEST_CHECK(blk_vim_escape(world.vim, world.window, 0) == BLK_OK);
            vim_world_check(&world, "ab\n    cd\n\nef", 11);
        } else if (index == 1) {
            vim_world_select(&world, 16, 15);
            TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
            vim_world_check(&world, "ab\n    cd\n    \nef", 15);
            TEST_CHECK(vim_world_keys(&world, "d") == BLK_OK);
            vim_world_check(&world, "ab\n    cd\n    \nf", 15);
        } else if (index == 2) {
            vim_world_edit(&world, 0, 0, "\n");
            TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
            vim_world_check(&world, "\nab\n    cd\n    \nexf", 18);
        } else {
            const uint32_t size = index == 3 ? 1U : (uint32_t)sizeof(large) - 1U;
            (void)memset(large, 'x', size);
            large[size] = '\0';
            const blk_result done = blk_vim_text(world.vim, world.window, vim_piece(large), 0);
            TEST_CHECK(vim_world_give_room(&world, done) == BLK_OK);
            (void)snprintf(expected, sizeof(expected), "ab\n    cd\n\ne%sf", large);
            vim_world_check(&world, expected, 12U + size);
            TEST_CHECK(index == 3 || world.rooms_given > 0);
        }
        vim_world_close(&world);
    }
}

/// `'smarttab'`, as in Neovim, which has it on from the start.
static void in_the_indentation_a_tab_is_a_shiftwidth(void) {
    static const char eight[] = "        ab";
    static const typed_case cases[] = {
        {eight, ":set sta sw=4 et<CR>8li<BS><Esc>", "    ab", 3},
        {eight, ":set sta sw=4 et<CR>7li<BS><Esc>", "     ab", 3},
        {eight, ":set sta sw=4 et<CR>8li<C-h><Esc>", "    ab", 3},
        {eight, ":set sta sw=4 sts=2 et<CR>8li<BS><Esc>", "    ab", 3},
        {eight, ":set sta sw=4 sts=2 et<CR>8li<Tab><Esc>", "            ab", 11},
        {eight, ":set sta sw=0 ts=4 et<CR>8li<BS><Esc>", "    ab", 3},
        {eight, ":set nosta sw=4 et<CR>8li<BS><Esc>", "       ab", 6},
        {eight, ":set sw=4 et<CR>8li<BS><Esc>", "       ab", 6},
        {"ab", ":set sta sw=4 et<CR>i<Tab><Esc>", "    ab", 3},
        {"ab", ":set nosmarttab sw=4 et<CR>i<Tab><Esc>", "        ab", 7},
        {"ab", ":set nosta sta sw=4 et<CR>i<Tab><Esc>", "    ab", 3},
        {"ab", ":set sta sw=4 noet<CR>i<Tab><Esc>", "    ab", 3},
        {"ab", ":set sta sw=4 noet<CR>i<Tab><Tab><Esc>", "\tab", 0},
        {"ab", ":set sta sw=4 noet<CR>i<Tab><Tab><Tab><Esc>", "\t    ab", 4},
        {"   ab", ":set sta noet<CR>3li<Tab>x<Esc>", "   \txab", 4},
        {"   ab", ":set sta sw=4 noet<CR>3li<Tab>x<Esc>", "    xab", 4},
        {"\t\tab", ":set sta sw=4 noet<CR>2li<BS>x<Esc>", "\t    xab", 5},
        // After a letter it is `'softtabstop'`, or `'tabstop'`.
        {"ab", ":set sta sw=4 et<CR>A<Tab>x<Esc>", "ab      x", 8},
        {"x       ab", ":set sta sw=4 sts=2 et<CR>8li<BS><Esc>", "x     ab", 5},
        {"x       ab", ":set sta sw=4 et<CR>8li<BS><Esc>", "x      ab", 6},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The app changes the text while the command of CTRL-O is typed, and the insert still goes on
/// after the last letter if it was there.
static void after_ctrl_o_the_line_goes_with_the_text(void) {
    static const struct {
        const char *keys;
        uint64_t start; // The edit of the app.
        uint64_t end;
        const char *text;
        const char *then;
        const char *after;
    } cases[] = {
        {"A<C-o>", 0, 0, "", "zzx", "onex\ntwo"},
        {"A<C-o>", 0, 0, "\n", "zzx", "\nonex\ntwo"},
        {"A<C-o>", 0, 0, "new\n", "zzx", "new\nonex\ntwo"},
        {"A<C-o>z", 0, 0, "new\n", "zx", "new\nonex\ntwo"},
        {"jA<C-o>", 0, 4, "", "zzx", "twox"},
        {"jA<C-o>", 0, 0, "new\n", "zzx", "new\none\ntwox"},
        {"A<C-o>", 0, 0, "> ", "zzx", "> onex\ntwo"},
        // In another line it goes to the column that the insert had, as in Neovim.
        {"jA<C-o>", 0, 0, "new\n", "kx", "new\nonex\ntwo"},
        {"A<C-o>", 0, 0, "new\n", "kx", "newx\none\ntwo"},
        {"A<C-o>", 0, 0, "> ", "0x", "x> one\ntwo"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_edit(&world, cases[index].start, cases[index].end, cases[index].text);
        TEST_CHECK(vim_world_keys(&world, cases[index].then) == BLK_OK);
        vim_world_check(&world, cases[index].after, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
    // Several edits before the next key: only the cursor is known, and it is still in that line.
    vim_world world;
    vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "Az<C-o>") == BLK_OK);
    vim_world_edit(&world, 0, 0, "b\n");
    vim_world_edit(&world, 0, 0, "a\n");
    TEST_CHECK(vim_world_keys(&world, "zzx") == BLK_OK);
    vim_world_check(&world, "a\nb\nonezx\ntwo", 9);
    vim_world_close(&world);
}

/// What Vim 9.1 writes in the lines of a count, in an indentation that nobody typed after, and
/// where the cursor goes from there.
static void an_insert_ends_as_in_vim(void) {
    static const typed_case cases[] = {
        {"\tone", "2o<Esc>", "\tone\n\n", 6},
        {"\tone", "3O<Esc>", "\n\n\n\tone", 2},
        {"\tone", "2o<CR><Esc>", "\tone\n\n\n\n", 8},
        {"    one", "2o<BS><Esc>", "    one\n\n", 9},
        {"\nabc", "2o<Del>x<Esc>", "\nx\nxbc", 3},
        {"  one two", "3lR<CR><CR><Esc>", "  o\n\n  ne two", 6},
        {"  one two", "3lR<CR><CR>x<Esc>", "  o\n\n  xe two", 7},
        {"  one two", "3lR<CR><CR><BS><BS><BS>x<Esc>", "  o\nxe two", 4},
        {"  one two three", "3lRxy<CR><CR><BS><BS><BS><BS><Esc>", "  oxy two three", 4},
        {"    one", "o<C-u>x<Esc>", "    one\nx", 8},
        {"    one", "oab<C-u><C-u><C-u>x<Esc>", "    onex", 7},
        {"    one", "S<C-u>x<Esc>", "x", 0},
        {"    one", "S<CR><C-w>x<Esc>", "\nx", 1},
        {"    one", "o<C-u>x<CR>y<Esc>", "    one\nx\ny", 10},
        {"one two", "A<C-w>three four<C-w><C-w>y<Esc>", "one thry", 7},
        {"", "2i<C-u>a<Esc>", "aa", 1},
        {"", "2i<C-w>a<Esc>", "aa", 1},
        {"    one two", "o<Esc>kx", "    ne two\n", 4},
        {"    one two\nabcdefg", "S<Esc>jx", "\nabcdfg", 5},
        {" x", "o<Del><Esc>", " x\n ", 3},
        {"abc\nxyzabc", "i<End><Down>q<Esc>", "abc\nxyzabcq", 10},
        {"abc\nxyzabc", "2A<Down>q<Esc>", "abc\nqxyzabc", 4},
        {"abc\nxyzabc", "A<Down>q<Esc>", "abc\nxyzqabc", 7},
        {"", "ix<C-o>0y<Esc>", "yx", 0},
        {"", "ix<C-o>^y<Esc>", "yx", 0},
        {"\t", "A<C-o>0y<Esc>", "y\t", 0},
        {"\tone", "o^<C-d> a<CR>x<Esc>", "\tone\n a\n x", 9},
        {"abc def", "aX<Esc>wgiY<Esc>0.", "YaXYbc def", 0},
        {"abc def", "aX<Esc>w2giY<Esc>03.", "YYYaXYYbc def", 2},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// CTRL-W and CTRL-U stop again where the insert started after they went over it.
/// `` `. `` is the last letter that was typed, also if a cursor key came after it, or where Enter
/// split the line. As Neovim 0.13.0, with the keys one by one.
static void a_cursor_key_leaves_the_change_at_the_last_letter(void) {
    static const struct {
        const char *keys;
        const char *after;
        uint64_t cursor;
    } rows[] = {{"ia<CR><Esc>`.", "a\none\ntwo", 0}, {"ox<CR><CR><Esc>`.", "one\nx\n\n\ntwo", 6},
        {"3ia<CR><Esc>`.", "a\na\na\none\ntwo", 4}, {"ia<CR>b<Esc>`.", "a\nbone\ntwo", 2},
        {"iab<Down><Esc>`.", "abone\ntwo", 1}, {"Aab<Home><Esc>0`.", "oneab\ntwo", 4},
        {"i\xC3\xA9<Down><Esc>`.", "\xC3\xA9one\ntwo", 0}, {"ia<CR><Up><Esc>`.", "a\none\ntwo", 0}};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        vim_world_check(&world, rows[index].after, rows[index].cursor);
        vim_world_close(&world);
    }
}

static void an_insert_stops_where_it_started(void) {
    static const typed_case cases[] = {
        {"one two", "A<C-w>three four<C-w><C-w>y<Esc>", "one thry", 7},
        {"abcdefghijkl", "4lR<C-u>uvwxyz<C-u>Q<Esc>", "uvwxQfghijkl", 4},
        {"abcdefghijkl", "4lR<C-u>uv<Right><Right><Right>ab<C-u>Q<Esc>", "uvcdQfghijkl", 4},
        {"abcdefghijkl", "4lRZ<C-u><C-u><Right>uvwx<C-u><C-u>Q<Esc>", "Qbcdefghijkl", 0},
        {"ab", "$a<C-o>l<C-u><Esc>", "a", 0},
        {"on", "A<BS>é<C-w><Esc>", "", 0},
        {"t", "R<Insert><End>y<C-u><Esc>", "t", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void a_soft_tab_is_written_as_in_vim(void) {
    static const typed_case cases[] = {
        {"abcdefghijkl", ":set noet sts=4<CR>R<Tab><Tab><BS>X<Esc>", "    Xbcdefghijkl", 4},
        {"abcdefghijkl", ":set noet sts=4<CR>R<Tab><Tab><BS><BS>X<Esc>", "Xbcdefghijkl", 0},
        {"abcdefghijkl", ":set noet sts=4<CR>R<Tab><Tab><Esc>", "\tcdefghijkl", 0},
        {"abcdefghijkl", ":set noet sts=4<CR>2R<Tab><Tab><Esc>", "\t\tefghijkl", 1},
        {"abcdefghijkl", ":set noet sts=4<CR>lR<Tab><Tab><BS>X<Esc>", "a   Xcdefghijkl", 4},
        {"abcdefghijkl", ":set noet sts=4<CR>Rab<Tab><Tab><C-u>y<Esc>", "ybcdefghijkl", 0},
        {"    abc", ":set noet sts=4<CR>wR<Tab>x<Esc>", "    \txc", 5},
        {"    abc", ":set noet sts=4<CR>wR<Tab><BS>x<Esc>", "    xbc", 4},
        {"日本語", ":set noet sts=4<CR>R<Tab><Tab><BS><BS>x<Esc>", "x本語", 0},
        {"abcdefghijkl", ":set sts=4 et<CR>R<Tab><Tab><BS>X<Esc>", "    Xcdefghijkl", 4},
        {"abcdefghijkl", ":set noet sts=12<CR>R<Tab><BS>x<Esc>", "xbcdefghijkl", 0},
        {"abcdefghijkl", ":set noet sts=3<CR>i<Tab><Tab><Tab>x<Esc>", "\t xabcdefghijkl", 2},
        {"abcdefghijkl", ":set noet sts=3<CR>i<Tab><Tab><Tab><BS>x<Esc>", "      xabcdefghijkl", 6},
        {"abcdefghijkl", ":set noet sts=12<CR>i<Tab><Tab><BS>x<Esc>", "\t    xabcdefghijkl", 5},
        {"abcdefghijkl", ":set noet sw=6 sta<CR>i<Tab><Tab>x<Esc>", "\t    xabcdefghijkl", 5},
        {"abcdefghijkl", ":set sts=4 et<CR>i    <BS>x<Esc>", "   xabcdefghijkl", 3},
        {"abcdefghijkl", ":set sts=4 et<CR>i<Tab>   <BS><BS>x<Esc>", "     xabcdefghijkl", 5},
        {"abcdefghijkl", ":set sts=4 et<CR>i<Tab>  <C-t><BS>z<Esc>", "    zabcdefghijkl", 4},
        {"abcdefghijkl\nabcdef", ":set noet sts=4<CR><C-v>jI<Tab><Tab>x<Esc>",
            "\txabcdefghijkl\n\txabcdef", 0},
        {"abcdefghijkl\nabcdef", ":set noet sts=4<CR><C-v>jI<Tab><Tab><BS>x<Esc>",
            "    xabcdefghijkl\n    xabcdef", 0},
        {"abcdefghijkl\nabcdef", ":set noet sts=4<CR><C-v>jlc<Tab><Tab>x<Esc>",
            "\txcdefghijkl\n\txcdef", 1},
        {"  abc", ":set sw=4 et<CR>li<C-t>x<Esc>", "   x abc", 3},
        {"  abc", ":set noet sw=8<CR>li<C-t>x<Esc>", "       x\tabc", 7},
        {"      abc", ":set sw=4 et<CR>llli<C-d>x<Esc>", " x   abc", 1},
        {"  abc", ":set sw=4 et<CR>wlix<C-t><C-w>y<Esc>", "    aybc", 5},
        {"abc", ":set sw=4 et<CR>R  <C-t><BS><BS><BS><Esc>", " bc", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

#define PASTES 1300U

/// A text that the app gives is typed again by a count, by `".`, by CTRL-A, by a macro and by `.`.
/// All of them write the same letters, whatever they would be as keys.
static void a_paste_is_the_same_each_time(void) {
    static const char *const letters[] = {"a", "3", " ", "  ", "\t", "\n", "\n  ", "\x1b", "\x15",
        "\x16", "\x17", "\x08", "\x7f", "\x01", "\x12", "\x0f", "\x04", "\x1f", "{", ")",
        "\xC3\xA9", "u3042"};
    static const char *const ways[][3] = {{"2i", "<Esc>", ""}, {"i", "<Esc>", "gg0\".P"},
        {"i", "<Esc>", "gg0i<C-a><Esc>"}, {"i", "<Esc>", "gg0i<C-r>.<Esc>"},
        {"qai", "<Esc>q", "gg0@a"}, {"i", "<Esc>", "gg0."}, {"3i", "<Esc>u", "gg02i<C-a><Esc>"},
        {"2i", "<Esc>u", "."}, {"i", "<Esc>u", "2."}, {"i", "<Esc>u", ".gg0i<C-a><Esc>"},
        {"2R", "<Esc>", ""}, {"2R", "<Esc>u", "."}, {"qa2i", "<Esc>q", "u@a"}};
    test_random random = {.state = 437};
    for (uint32_t run = 0; run < PASTES; run += 1) {
        const char *const *way = ways[run % (sizeof(ways) / sizeof(ways[0]))];
        char paste[64] = "";
        char twice[128] = "";
        for (uint32_t part = 0; part < 5U; part += 1) {
            const uint32_t which = test_random_next(&random) >> 8U;
            test_text_add(
                paste, sizeof(paste), letters[which % (sizeof(letters) / sizeof(letters[0]))]);
        }
        test_text_add(
            paste, sizeof(paste), "."); // The indentation of a line that ends is not lost.
        test_text_add(twice, sizeof(twice), paste);
        test_text_add(twice, sizeof(twice), paste);
        vim_world world;
        vim_world_open(&world, vim_piece(""), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "set et ts=4 sw=4 sta") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, way[0]) == BLK_OK);
        TEST_CHECK(blk_vim_text(world.vim, world.window, vim_piece(paste), world.time) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, way[1]) == BLK_OK);
        (void)vim_world_keys(&world, way[2]);
        vim_world_check(&world, twice, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

typedef struct block_case {
    const char *keys;
    const char *after;
    uint64_t cursor;
} block_case;

static void check_block(const block_case *cases, size_t count) {
    for (size_t index = 0; index < count; index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("foo bar\nbaz qux\nfie"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, cases[index].cursor);
        vim_world_close(&world);
    }
}

/// What is typed in a block is in all its rows at once. After a key that only one cursor can do,
/// the others wait, and when the insert ends they have what Neovim writes in them.
static void the_rows_of_an_insert_wait_for_its_end(void) {
    static const block_case cases[] = {
        {"yy<C-v>jIab<CR>c<Esc>", "ab\ncfoo bar\nbaz qux\nfie", 3},
        {"yy<C-v>jIab<Del>c<Esc>", "abcoo bar\nabbaz qux\nfie", 0},
        {"yy<C-v>jIab<Left>c<Esc>", "acbfoo bar\nacbbaz qux\nfie", 0},
        {"yy<C-v>jIab<Right>c<Esc>", "abfcoo bar\nabfbaz qux\nfie", 0},
        {"yy<C-v>jIab<Up>c<Esc>", "abcfoo bar\nabcbaz qux\nfie", 0},
        {"yy<C-v>jIab<Down>c<Esc>", "abfoo bar\nbacz qux\nfie", 12},
        {"yy<C-v>jIab<Home>c<Esc>", "cabfoo bar\ncabbaz qux\nfie", 0},
        {"yy<C-v>jIab<End>c<Esc>", "abfoo barc\nabfbaz qux\nfie", 0},
        {"yy<C-v>jIab<BS>c<Esc>", "acfoo bar\nacbaz qux\nfie", 0},
        {"yy<C-v>jIab<BS><BS><BS>c<Esc>", "cfoo bar\ncbaz qux\nfie", 0},
        {"yy<C-v>jIab<C-w>c<Esc>", "cfoo bar\ncbaz qux\nfie", 0},
        {"yy<C-v>jIab<C-u>c<Esc>", "cfoo bar\ncbaz qux\nfie", 0},
        {"yy<C-v>jIab<C-o>lc<Esc>", "acbfoo bar\nabbaz qux\nfie", 1},
        {"yy<C-v>jIab<C-o>xc<Esc>", "cbfoo bar\nabbaz qux\nfie", 0},
        {"yy<C-v>jIab<C-r>\"c<Esc>", "abfoo bar\ncfoo bar\nbaz qux\nfie", 10},
        {"yy<C-v>jIab<C-t>c<Esc>", "\tabcfoo bar\n\tabcbaz qux\nfie", 0},
        {"yy<C-v>jIab<C-d>c<Esc>", "abcfoo bar\nabcbaz qux\nfie", 0},
        {"yy<C-v>jIab<C-e>c<Esc>", "abzcfoo bar\nabzcbaz qux\nfie", 0},
        {"yy<C-v>jIab<C-y>c<Esc>", "abcfoo bar\nabcbaz qux\nfie", 0},
        {"yy<C-v>jIab<Tab>c<Esc>", "ab\tcfoo bar\nab\tcbaz qux\nfie", 0},
        {"yy<C-v>jIab<Insert>c<Esc>", "abcoo bar\nabbaz qux\nfie", 0},
        {"yy<C-v>jIab<PageDown>c<Esc>", "abfoo bar\nbaz qux\nfice", 20},
        {"yy<C-v>jIab<C-Left>c<Esc>", "cabfoo bar\ncabbaz qux\nfie", 0},
        {"yy<C-v>jIab<Left><Right>c<Esc>", "abcfoo bar\nabcbaz qux\nfie", 0},
        {"yyl<C-v>jjIab<CR>c<Esc>", "fab\ncoo bar\nbaz qux\nfie", 4},
        {"yyl<C-v>jjIab<Del>c<Esc>", "fabco bar\nbabaz qux\nfabie", 1},
        {"yyl<C-v>jjIab<Left>c<Esc>", "facboo bar\nbacbaz qux\nfacbie", 1},
        {"yyl<C-v>jjIab<C-Left>c<Esc>", "cfaboo bar\nbfabaz qux\nffabie", 0},
        {"yy<C-v>jI<Left>c<Esc>", "cfoo bar\ncbaz qux\nfie", 0},
        {"yy<C-v>jI<CR><Esc>", "\nfoo bar\nbaz qux\nfie", 1},
        {"yy<C-v>jIab<Left><Esc>", "abfoo bar\nabbaz qux\nfie", 0},
        {"yy<C-v>jIab<Left>c<Esc>u", "abfoo bar\nbaz qux\nfie", 1},
        {"yy<C-v>jIab<CR>c<Esc>u", "foo bar\nbaz qux\nfie", 0},
        {"yy3<C-v>jIab<CR>c<Esc>", "ab\ncfoo bar\nbaz qux\nfie", 3},
        {"yy<C-v>jIab<CR><BS>c<Esc>", "abcfoo bar\nabcbaz qux\nfie", 0},
        {"yy<C-v>jIab<CR><BS><BS><Esc>", "afoo bar\nabaz qux\nfie", 0},
        {"yy<C-v>jIab<Left>é<Esc>", "aébfoo bar\naébbaz qux\nfie", 0},
        {"yy<C-v>jIab<Left><Tab><Esc>", "a\tbfoo bar\na\tbbaz qux\nfie", 0},
        {"yy<C-v>jIab<Left><BS><BS><Esc>", "bfoo bar\nbbaz qux\nfie", 0},
        {"yy<C-v>jIab<Left><Del><Del><Esc>", "aoo bar\nbaz qux\nfie", 0},
    };
    check_block(cases, sizeof(cases) / sizeof(cases[0]));
}

static void the_rows_of_a_change_wait_for_its_end(void) {
    static const block_case cases[] = {
        {"yy<C-v>jcab<CR>c<Esc>", "ab\ncoo bar\naz qux\nfie", 3},
        {"yy<C-v>jcab<Del>c<Esc>", "abco bar\nabaz qux\nfie", 2},
        {"yy<C-v>jcab<Left>c<Esc>", "acboo bar\nacbaz qux\nfie", 1},
        {"yy<C-v>jcab<Right>c<Esc>", "aboco bar\naboaz qux\nfie", 3},
        {"yy<C-v>jcab<Home>c<Esc>", "caboo bar\ncabaz qux\nfie", 0},
        {"yy<C-v>jcab<End>c<Esc>", "aboo barc\naboaz qux\nfie", 8},
        {"yy<C-v>jcab<BS>c<Esc>", "acoo bar\nacaz qux\nfie", 1},
        {"yy<C-v>jcab<BS><BS><BS>c<Esc>", "coo bar\ncaz qux\nfie", 0},
        {"yy<C-v>jcab<C-w>c<Esc>", "coo bar\ncaz qux\nfie", 0},
        {"yy<C-v>jcab<C-r>\"c<Esc>", "abf\nbcoo bar\naz qux\nfie", 5},
        {"yy<C-v>jcab<C-t>c<Esc>", "\tabcoo bar\n\tabcaz qux\nfie", 3},
        {"yy<C-v>jcab<C-e>c<Esc>", "ab coo bar\nab caz qux\nfie", 3},
        {"yy<C-v>jcab<PageDown>c<Esc>", "aboo bar\nabaz qux\nfice", 20},
        {"yy<C-v>jcab<C-Left>c<Esc>", "caboo bar\ncabaz qux\nfie", 0},
        {"yy<C-v>jcab<Left><Right>c<Esc>", "abcoo bar\nabcaz qux\nfie", 2},
        {"yy<C-v>jAab<CR>c<Esc>", "fab\ncoo bar\nbaz qux\nfie", 4},
        {"yy<C-v>jAab<Del>c<Esc>", "fabco bar\nbabaz qux\nfie", 0},
        {"yy<C-v>jAab<Left>c<Esc>", "facboo bar\nbacbaz qux\nfie", 0},
        {"yy<C-v>jAab<Right>c<Esc>", "faboco bar\nbaboaz qux\nfie", 0},
        {"yy<C-v>jAab<Down>c<Esc>", "faboo bar\nbazc qux\nfie", 13},
        {"yy<C-v>jAab<End>c<Esc>", "faboo barc\nbaboaz qux\nfie", 0},
        {"yy<C-v>jAab<BS>c<Esc>", "facoo bar\nbacaz qux\nfie", 0},
        {"yy<C-v>jAab<BS><BS><BS>c<Esc>", "coo bar\nbaz qux\nfie", 0},
        {"yy<C-v>jAab<C-w>c<Esc>", "fcoo bar\nbcaz qux\nfie", 0},
        {"yy<C-v>jAab<C-r>\"c<Esc>", "fabfoo bar\ncoo bar\nbaz qux\nfie", 11},
        {"yy<C-v>jAab<C-e>c<Esc>", "fab coo bar\nbab caz qux\nfie", 0},
        {"yy<C-v>jAab<PageDown>c<Esc>", "faboo bar\nbaz qux\nfiec", 21},
        {"yy<C-v>jAab<Left><Right>c<Esc>", "fabcoo bar\nbabcaz qux\nfie", 0},
        {"yy<C-v>j$Aab<CR>c<Esc>", "foo barab\nc\nbaz qux\nfie", 10},
        {"yy<C-v>j$Aab<Left>c<Esc>", "foo baracb\nbaz quxacb\nfie", 0},
        {"yy<C-v>j$Aab<Right>c<Esc>", "foo barabc\nbaz quxabc\nfie", 0},
        {"yy<C-v>j$Aab<Down>c<Esc>", "foo barab\nbaz quxc\nfie", 17},
        {"yy<C-v>j$Aab<End>c<Esc>", "foo barabc\nbaz quxabc\nfie", 0},
        {"yy<C-v>j$Aab<BS>c<Esc>", "foo barac\nbaz quxac\nfie", 0},
        {"yy<C-v>j$Aab<BS><BS><BS>c<Esc>", "foo bac\nbaz qux\nfie", 6},
        {"yy<C-v>j$Aab<C-w>c<Esc>", "foo barc\nbaz quxc\nfie", 0},
        {"yy<C-v>j$Aab<C-r>\"c<Esc>", "foo barabfoo bar\nc\nbaz qux\nfie", 17},
        {"yy<C-v>j$Aab<C-e>c<Esc>", "foo barabc\nbaz quxabc\nfie", 0},
        {"yy<C-v>j$Aab<PageDown>c<Esc>", "foo barab\nbaz qux\nfiec", 21},
        {"yy<C-v>j$Aab<Left><Right>c<Esc>", "foo barabc\nbaz quxabc\nfie", 0},
    };
    check_block(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The same with `.`, a count, an undo and the marks, and with the cursor in any corner.
static void the_rows_that_wait_go_with_other_commands(void) {
    static const typed_case cases[] = {
        {"foo bar\nbaz qux\nfie\nzz zz", "3<C-v>jIab<CR>c<Esc>",
            "ab\ncfoo bar\nbaz qux\nfie\nzz zz", 3},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jIab<CR>c<Esc>2j.",
            "ab\ncfoo bar\nbaz qux\nab\ncfie\nzz zz", 23},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jcab<CR>c<Esc>2j.",
            "ab\ncoo bar\naz qux\nab\ncie\nz zz", 21},
        {"foo bar\nbaz qux\nfie\nzz zz", "j<C-v>kIab<Left>c<Esc>",
            "acbfoo bar\nacbbaz qux\nfie\nzz zz", 0},
        {"foo bar\nbaz qux\nfie\nzz zz", "jj<C-v>kkIab<Down>c<Esc>",
            "abfoo bar\nbacz qux\nfie\nzz zz", 12},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jIab<Left>c<C-o>x<Esc>",
            "cbfoo bar\nacbbaz qux\nfie\nzz zz", 0},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jIab<Left><Esc>`]iZ<Esc>",
            "abfoo bar\nabZbaz qux\nfie\nzz zz", 12},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jIab<Left>c<Esc>`]iZ<Esc>",
            "acbfoo bar\nacbZbaz qux\nfie\nzz zz", 14},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jCab<Left>c<Esc>", "acb\nacb\nfie\nzz zz", 1},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jsab<Left>c<Esc>",
            "acboo bar\nacbaz qux\nfie\nzz zz", 1},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jIab<Down><Up>d<Esc>",
            "abdfoo bar\nabdbaz qux\nfie\nzz zz", 0},
        {"foo bar\nbaz qux\nfie\nzz zz", "<C-v>jIab<Left>c<Right>d<Esc>u",
            "acbfoo bar\nbaz qux\nfie\nzz zz", 3},
        {"foo bar\nbaz qux\nfie\nzz zz", "l<C-v>jIa<BS><Esc>", "foo bar\nbaz qux\nfie\nzz zz", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// After CTRL-V, `x`, `o` and `u` add a base to the ones that there are. The base never goes in the
/// text, and with `x` a code of two digits or more ends.
static void a_base_of_a_code_may_come_after_its_digits(void) {
    static const typed_case cases[] = {
        {"foo", "i<C-v>u3b1xz<Esc>", "αzfoo", 2},
        {"foo", "i<C-v>u3b1Xz<Esc>", "αzfoo", 2},
        {"foo", "i<C-v>u3b1oz<Esc>", "αzfoo", 2},
        {"foo", "i<C-v>u3b1u4z<Esc>", "㬔zfoo", 3},
        {"foo", "i<C-v>u3b1Uz<Esc>", "αzfoo", 2},
        {"foo", "i<C-v>u3b1gz<Esc>", "αgzfoo", 3},
        {"foo", "i<C-v>u3b1gaz<Esc>", "αgazfoo", 4},
        {"foo", "i<C-v>u100xz<Esc>", "Āzfoo", 2},
        {"foo", "i<C-v>u65exz<Esc>", "ٞzfoo", 2},
        {"foo", "i<C-v>u65eaz<Esc>", "旪zfoo", 3},
        {"foo", "i<C-v>x4xz<Esc>", "\x04zfoo", 1},
        {"foo", "i<C-v>x4o1z<Esc>", "Azfoo", 1},
        {"foo", "i<C-v>x4u1z<Esc>", "Azfoo", 1},
        {"foo", "i<C-v>o1xz<Esc>", "\x01zfoo", 1},
        {"foo", "i<C-v>o1o7z<Esc>", "\x0fzfoo", 1},
        {"foo", "i<C-v>o10xz<Esc>", "\x08zfoo", 1},
        {"foo", "i<C-v>6x5z<Esc>", "ezfoo", 1},
        {"foo", "i<C-v>6o5z<Esc>", "5zfoo", 1},
        {"foo", "i<C-v>6u5z<Esc>", "ezfoo", 1},
        {"foo", "i<C-v>06xz<Esc>", "\x06zfoo", 1},
        {"foo", "i<C-v>U3b1xz<Esc>", "αzfoo", 2},
        {"foo", "i<C-v>U1f60oz<Esc>", "ὠzfoo", 3},
        {"foo", "i<C-v>U1f600xz<Esc>", "😀zfoo", 4},
        {"foo", "i<C-v>xu3b1z<Esc>", ";1zfoo", 2},
        {"foo", "i<C-v>ux41z<Esc>", "Azfoo", 1},
        {"foo", "i<C-v>uo17xz<Esc>", "\x17zfoo", 1},
        {"foo", "i<C-v>uo17a1z<Esc>", "ឡzfoo", 3},
        {"foo", "i<C-v>xo41z<Esc>", "Azfoo", 1},
        {"foo", "i<C-v>ox41z<Esc>", "Azfoo", 1},
        {"foo", "i<C-v>300z<Esc>", "ÿzfoo", 2},
        {"foo", "i<C-v>256z<Esc>", "ÿzfoo", 2},
        {"foo", "i<C-v>xffxz<Esc>", "ÿxzfoo", 3},
        {"foo", "i<C-v>o400z<Esc>", "ÿzfoo", 2},
        {"foo", "i<C-v>uU1f600xz<Esc>", "😀zfoo", 4},
        {"foo", "r<C-v>u3b1x", "αoo", 0},
        {"foo", "r<C-v>u100x", "Āoo", 0},
        {"foo", "R<C-v>u3b1xz<Esc>.", "ααz", 4},
        {"foo", "a<C-v>u100oz<Esc>.", "fĀzĀzoo", 6},
        {"foo", "r<C-v>x4x1", "Aoo", 0},
        {"foo", ":s/f/<C-v>u3b1x/<CR>", "αoo", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

#define SNIPPET_CURSORS 64U
#define SNIPPET_ROOM 9U // Bytes of a document that has little more than its text, or 40 times more.
#define SNIPPET_UNDOES 4U

typedef struct snippet_key {
    const char *key;
    blk_editor_command command;
} snippet_key;

/// The keys of an insert, and what the editor alone does for each one.
static const snippet_key snippet_keys[] = {
    {"a", {.kind = BLK_DO_TYPE, .text = (const uint8_t *)"a", .text_bytes = 1}},
    {"b", {.kind = BLK_DO_TYPE, .text = (const uint8_t *)"b", .text_bytes = 1}},
    {"(", {.kind = BLK_DO_TYPE, .text = (const uint8_t *)"(", .text_bytes = 1}},
    {"<Space>", {.kind = BLK_DO_TYPE, .text = (const uint8_t *)" ", .text_bytes = 1}},
    {"\xC3\xA9", {.kind = BLK_DO_TYPE, .text = (const uint8_t *)"\xC3\xA9", .text_bytes = 2}},
    {"<CR>", {.kind = BLK_DO_TYPE,
                 .flags = BLK_HOW_KEYBOARD,
                 .text = (const uint8_t *)"\n",
                 .text_bytes = 1}},
    {"<C-r>a", {.kind = BLK_DO_TYPE, .text = (const uint8_t *)"x (y", .text_bytes = 4}},
    {"<BS>", {.kind = BLK_DO_DELETE_LEFT}}, {"<C-h>", {.kind = BLK_DO_DELETE_LEFT}},
    {"<Del>", {.kind = BLK_DO_DELETE_RIGHT}},
    {"<C-w>", {.kind = BLK_DO_WORD_DELETE_LEFT, .way = BLK_WORD_START}},
    {"<Tab>", {.kind = BLK_DO_SNIPPET_NEXT}}, {"<S-Tab>", {.kind = BLK_DO_SNIPPET_PREVIOUS}}};

static blk_snippet_state snippet_state(const vim_world *world) {
    blk_snippet_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_editor_snippet_state(world->editor, &state) == BLK_OK);
    return state;
}

static void snippet_same(vim_world *vim, vim_world *alone) {
    static char texts[2][WORLD_DOCUMENT_BYTES + 1U];
    blk_selection places[2][SNIPPET_CURSORS] = {{{.anchor = 0}}};
    (void)vim_world_text(vim, texts[0], sizeof(texts[0]));
    (void)vim_world_text(alone, texts[1], sizeof(texts[1]));
    if (strcmp(texts[0], texts[1]) != 0) {
        (void)fprintf(stderr, "with Vim [%s]\nwithout  [%s]\n", texts[0], texts[1]);
    }
    TEST_CHECK(strcmp(texts[0], texts[1]) == 0);
    if (snippet_state(alone).is_open == 0) return; // Vim has one cursor then.
    const uint32_t count = blk_editor_selections(vim->editor, places[0], SNIPPET_CURSORS);
    TEST_CHECK(blk_editor_selections(alone->editor, places[1], SNIPPET_CURSORS) == count);
    TEST_CHECK(count <= SNIPPET_CURSORS);
    TEST_CHECK(memcmp(places[0], places[1], sizeof(places[0])) == 0);
}

/// One to three keys in one call, and the same commands.
static void snippet_step(vim_world *vim, vim_world *alone, test_random *random) {
    char keys[64] = {0};
    const uint32_t count = 1U + (uint32_t)(test_random_next(random) % 3U);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t which = (uint32_t)(test_random_next(random) %
                                          (sizeof(snippet_keys) / sizeof(snippet_keys[0])));
        const blk_snippet_state state = snippet_state(alone);
        blk_editor_command command = snippet_keys[which].command;
        command.size = sizeof(command);
        const bool is_next = command.kind == BLK_DO_SNIPPET_NEXT;
        const bool is_previous = command.kind == BLK_DO_SNIPPET_PREVIOUS;
        if (state.is_open == 0) break;
        if ((is_next && state.has_next == 0) || (is_previous && state.has_previous == 0)) continue;
        test_text_add(keys, sizeof(keys), snippet_keys[which].key);
        const blk_result done = blk_editor_do(alone->editor, &command, NULL);
        TEST_CHECK(done == BLK_OK || done == BLK_NOTHING_TO_DO);
    }
    TEST_CHECK(vim_world_keys(vim, keys) == BLK_OK);
}

/// Undo takes all of it back, and redo writes it again.
static void snippet_undo(vim_world *vim, const char *before) {
    static char after[WORLD_DOCUMENT_BYTES + 1U];
    static char now[WORLD_DOCUMENT_BYTES + 1U];
    (void)vim_world_text(vim, after, sizeof(after));
    TEST_CHECK(vim_world_keys(vim, "99u") == BLK_OK);
    (void)vim_world_text(vim, now, sizeof(now));
    TEST_CHECK(strcmp(now, before) == 0);
    TEST_CHECK(vim_world_keys(vim, "99<C-r>") == BLK_OK);
    (void)vim_world_text(vim, now, sizeof(now));
    TEST_CHECK(strcmp(now, after) == 0);
}

/// The app gives what its own command needs.
static void snippet_write(vim_world *vim, const blk_snippet *snippet) {
    blk_editor_answer answer = {.size = sizeof(answer)};
    blk_result done = blk_editor_snippet(vim->editor, snippet, &answer);
    if (done == BLK_LIMIT_REACHED) {
        TEST_CHECK(blk_document_reserve(vim->document, answer.missing_bytes) == BLK_OK);
        done = blk_editor_snippet(vim->editor, snippet, &answer);
    }
    TEST_CHECK(done == BLK_OK);
    TEST_CHECK(answer.undo_forgotten == 0);
}

/// Somebody types two letters, and the app accepts a snippet in the place of some of them, which
/// may be inside of another one.
static void snippet_accept(vim_world *vim, vim_world *alone, test_random *random) {
    static const char *const texts[] = {"len(${1:some}) ", "len($1) ", "${1:list_of_all}[$2]", "l"};
    const blk_editor_command typed = {
        .size = sizeof(typed), .kind = BLK_DO_TYPE, .text = (const uint8_t *)"ab", .text_bytes = 2};
    const blk_snippet snippet = {.size = sizeof(snippet),
        .text = vim_piece(texts[test_random_next(random) % 4U]),
        .units_before = (uint32_t)(test_random_next(random) % 3U)};
    TEST_CHECK(vim_world_keys(vim, "ab") == BLK_OK);
    TEST_CHECK(blk_editor_do(alone->editor, &typed, NULL) == BLK_OK);
    snippet_write(vim, &snippet);
    TEST_CHECK(blk_editor_snippet(alone->editor, &snippet, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(vim->vim, vim->window, 0) == BLK_OK);
}

/// Another person writes a letter in both texts, or takes some away, and the app says it to Vim.
static void snippet_others(vim_world *vim, vim_world *alone, test_random *random) {
    static char text[WORLD_DOCUMENT_BYTES + 1U];
    const uint32_t size = vim_world_text(vim, text, sizeof(text));
    uint32_t start = (uint32_t)(test_random_next(random) % (size + 1U));
    uint32_t end = start + (uint32_t)(test_random_next(random) % 7U);
    if (end > size) end = size;
    while (start > 0 && ((uint8_t)text[start] & 0xC0U) == 0x80U) start -= 1;
    while (end < size && ((uint8_t)text[end] & 0xC0U) == 0x80U) end += 1;
    const char *writes = start == end ? "o" : "";
    vim_world_edit(vim, start, end, writes);
    vim_world_edit(alone, start, end, writes);
    TEST_CHECK(blk_vim_window_follow(vim->vim, vim->window, 0) == BLK_OK);
}

/// `.` in another line writes what was typed, and takes away nothing that was there (#721).
static void snippet_again(vim_world *vim) {
    static char before[WORLD_DOCUMENT_BYTES + 1U];
    static char after[WORLD_DOCUMENT_BYTES + 1U];
    (void)vim_world_text(vim, before, sizeof(before));
    if (strncmp(before, "  z", 3) != 0) return; // It went back over what was there.
    TEST_CHECK(vim_world_keys(vim, "G$") == BLK_OK);
    const uint64_t place = vim_world_state(vim).cursor;
    const uint32_t size = vim_world_text(vim, before, sizeof(before));
    TEST_CHECK(vim_world_keys(vim, ".") == BLK_OK);
    const uint32_t now = vim_world_text(vim, after, sizeof(after));
    const bool is_kept = now >= size && memcmp(before, after, (size_t)place) == 0 &&
                         strcmp(&before[place], &after[place + now - size]) == 0;
    if (!is_kept) (void)fprintf(stderr, "before `.` [%s]\nafter it   [%s]\n", before, after);
    TEST_CHECK(is_kept);
}

/// While a snippet is open, what is typed goes to all of its places, as in the editor without Vim
/// (#714). An app has nothing to do for it, but to give the room that it is asked for (#722).
static void snippets_as_without_vim(uint32_t first) {
    static const char *const texts[] = {"for (${1:i}; $1 < ${2:n}; $1++) $0;",
        "f(${1:one two}, $1, ${2:n}) {\n\t${3:x}$1\n}$0", "${1:a}${2:b} $1 $0"};
    static const char *const before = "  zone\nb"; // Nobody types a `z`.
    test_random random = {.state = 714U + first};
    uint32_t rooms = 0;
    for (uint32_t run = first; run < first + 300U; run += 1) {
        vim_world vim;
        vim_world alone;
        const char *text = texts[run % (sizeof(texts) / sizeof(texts[0]))];
        const blk_snippet snippet = {.size = sizeof(snippet), .text = vim_piece(text)};
        const bool has_others = run % 3U == 1;
        const vim_world_size room = {
            .document_bytes = run % 3U == 2 ? SNIPPET_ROOM * (1U + (run / 3U % 40U)) : 0U};
        vim_world_open(&vim, vim_piece(before), 3, room);
        vim_world_open(&alone, vim_piece(before), 3, (vim_world_size){0});
        vim.gives_room = true;
        TEST_CHECK(vim_world_command(&vim, "let @a = 'x (y'") == BLK_OK);
        TEST_CHECK(vim_world_keys(&vim, "i") == BLK_OK);
        snippet_write(&vim, &snippet);
        TEST_CHECK(blk_editor_snippet(alone.editor, &snippet, NULL) == BLK_OK);
        for (uint32_t step = 0; step < 12 && snippet_state(&alone).is_open != 0; step += 1) {
            if (test_random_next(&random) % 4U == 0) {
                TEST_CHECK(blk_vim_window_follow(vim.vim, vim.window, 0) == BLK_OK);
            }
            if (has_others && test_random_next(&random) % 3U == 0) {
                snippet_others(&vim, &alone, &random);
                TEST_CHECK(vim_world_state(&vim).mode == BLK_VIM_INSERT);
                if (snippet_state(&alone).is_open == 0) break;
            }
            if (step < 4 && test_random_next(&random) % 4U == 0) {
                snippet_accept(&vim, &alone, &random);
            } else {
                snippet_step(&vim, &alone, &random);
            }
            snippet_same(&vim, &alone);
            TEST_CHECK(snippet_state(&vim).is_open == snippet_state(&alone).is_open);
            TEST_CHECK(vim_world_state(&vim).mode == BLK_VIM_INSERT);
        }
        TEST_CHECK(vim_world_keys(&vim, "<Esc>") == BLK_OK);
        TEST_CHECK(vim_world_state(&vim).mode == BLK_VIM_NORMAL);
        TEST_CHECK(snippet_state(&vim).is_open == 0);
        if (!has_others) snippet_undo(&vim, before);
        if (!has_others) snippet_again(&vim);
        rooms += vim.rooms_given;
        vim_world_close(&alone);
        vim_world_close(&vim);
    }
    TEST_CHECK(rooms > 0);
}

// Four cases, so that they go in four parts of the test.
static void a_snippet_is_written_as_without_vim(void) {
    snippets_as_without_vim(0);
}
static void also_with_another_300_snippets(void) {
    snippets_as_without_vim(300);
}
static void also_with_300_more(void) {
    snippets_as_without_vim(600);
}
static void also_with_the_last_300(void) {
    snippets_as_without_vim(900);
}

/// One key, or a click between the letters of the place, in the text with a snippet and in the one
/// without it.
static void places_step(vim_world *const worlds[2], test_random *random) {
    static const char *const keys[] = {"a", "bc", "d", "<Left>", "<Right>", "<C-g>u"};
    static char text[WORLD_DOCUMENT_BYTES + 1U];
    const uint32_t which = (uint32_t)(test_random_next(random) % 9U);
    (void)vim_world_text(worlds[1], text, sizeof(text));
    const char *end = strchr(text, ',');
    TEST_CHECK(end != NULL && end - text >= 4);
    const uint64_t place = 4U + test_random_next(random) % ((uint64_t)(end - text) - 3U);
    const bool is_told = test_random_next(random) % 2U == 0;
    for (uint32_t index = 0; index < 2U; index += 1) {
        vim_world *world = worlds[index];
        if (which < sizeof(keys) / sizeof(keys[0])) {
            TEST_CHECK(vim_world_keys(world, keys[which]) == BLK_OK);
            continue;
        }
        const blk_selection there = {.anchor = place, .cursor = place};
        TEST_CHECK(blk_editor_select(world->editor, &there, 1, NULL) == BLK_OK);
        if (!is_told) continue;
        TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
    }
}

/// With a snippet open, what is typed after an arrow, a click or CTRL-G `u` is another step of
/// undo, as in the same text without one (#774).
static void undo_in_a_place_is_as_in_any_text(void) {
    static const char *const start = "foo(, b)one two";
    static char texts[2][WORLD_DOCUMENT_BYTES + 1U];
    test_random random = {.state = 774U};
    uint32_t steps = 0;
    for (uint32_t run = 0; run < 400; run += 1) {
        vim_world snippet;
        vim_world plain;
        const blk_snippet written = {
            .size = sizeof(written), .text = vim_piece("foo($1, ${2:b})$0")};
        vim_world_open(&snippet, vim_piece("one two"), 0, (vim_world_size){0});
        vim_world_open(&plain, vim_piece(start), 4, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&snippet, "i") == BLK_OK);
        snippet_write(&snippet, &written);
        TEST_CHECK(blk_vim_window_follow(snippet.vim, snippet.window, 0) == BLK_OK);
        TEST_CHECK(vim_world_keys(&plain, "i") == BLK_OK);
        for (uint32_t step = 0; step < 8; step += 1) {
            places_step((vim_world *const[2]){&snippet, &plain}, &random);
        }
        TEST_CHECK(vim_world_keys(&snippet, "<Esc>") == BLK_OK);
        TEST_CHECK(vim_world_keys(&plain, "<Esc>") == BLK_OK);
        for (uint32_t step = 0; step <= 8; step += 1) {
            (void)vim_world_text(&snippet, texts[0], sizeof(texts[0]));
            (void)vim_world_text(&plain, texts[1], sizeof(texts[1]));
            const bool is_same = strcmp(texts[0], texts[1]) == 0;
            if (!is_same) {
                (void)fprintf(stderr, "run %u, after %u `u`: with a snippet [%s], without [%s]\n",
                    run, step, texts[0], texts[1]);
            }
            TEST_CHECK(is_same);
            if (strcmp(texts[1], start) == 0) break;
            TEST_CHECK(vim_world_keys(&snippet, "u") == BLK_OK);
            TEST_CHECK(vim_world_keys(&plain, "u") == BLK_OK);
            steps += 1;
        }
        TEST_CHECK(strcmp(texts[1], start) == 0);
        vim_world_close(&plain);
        vim_world_close(&snippet);
    }
    TEST_CHECK(steps > 600);
}

/// What `u` takes back after a command of CTRL-O with the place of a snippet open, with any room of
/// the document, and with all the keys in one call or one by one. A command that goes out of the
/// place ends the snippet, and it is one step with what is typed after it, as in Vim. In the place
/// the letters are of the editor, so what the command took away is a step of its own: with only one
/// for both, `<C-o>u` would end the snippet, and Tab would not go to the next place.
static void a_command_in_a_place_undoes_the_same_with_any_room(void) {
    static const struct {
        const char *keys;
        uint32_t steps;
    } cases[] = {{"<C-o>:1normal cwx<CR><Esc>", 1}, {"<C-o>:g/o/normal cwx<CR><Esc>", 1},
        {"<C-o>:1,2normal cwx<CR><Esc>", 1}, {"<C-o>:1normal cwx<C-v><C-o>u<CR><Esc>", 0},
        {"<C-o>:g/o/normal cwx<C-v><C-o>u<CR><Esc>", 0}, {"<C-o>0<C-o>cwx<Esc>", 1},
        {"<C-o>cwx<Esc>", 2}, {"<C-o>:normal cwx<CR><Esc>", 2}, {"<C-o>xy<Esc>", 2}};
    static const uint32_t rooms[] = {24, 200, 1000, 1030, 1040, 1042, 1044, 1046, 1047, 1048, 1049,
        1050, 1051, 1052, 1054, 1060, 1100, 4096};
    const char *before = "on\n a b\non b a\nb a onao";
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        for (uint32_t at = 0; at < 2U * sizeof(rooms) / sizeof(rooms[0]); at += 1) {
            vim_world world;
            const vim_world_size size = {.document_bytes = rooms[at / 2U]};
            vim_world_open(&world, vim_piece("o a b\non b a\nb a onao"), 0, size);
            world.gives_room = true;
            world.has_one_key = at % 2U != 0;
            TEST_CHECK(vim_world_keys(&world, "a") == BLK_OK);
            const blk_snippet snippet = {.size = sizeof(snippet), .text = vim_piece("${1:n}\n$0")};
            snippet_write(&world, &snippet);
            TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
            char text[256];
            uint32_t steps = 0;
            (void)vim_world_text(&world, text, sizeof(text));
            while (strcmp(text, before) != 0 && steps < 9) {
                TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
                (void)vim_world_text(&world, text, sizeof(text));
                steps += 1;
            }
            if (steps != cases[index].steps) {
                (void)fprintf(stderr, "%s with room for %u: %u steps\n", cases[index].keys,
                    rooms[at / 2U], steps);
            }
            TEST_CHECK(steps == cases[index].steps);
            vim_world_close(&world);
        }
    }
}

/// Each `u` leaves the same text in both.
static void snippet_undone_same(vim_world *at_once, vim_world *apart, const char *keys) {
    static char after[2][WORLD_DOCUMENT_BYTES + 1U];
    (void)vim_world_keys(at_once, "<Esc><Esc>");
    (void)vim_world_keys(apart, "<Esc><Esc>");
    for (uint32_t step = 0; step < SNIPPET_UNDOES; step += 1) {
        (void)vim_world_keys(at_once, "u");
        (void)vim_world_keys(apart, "u");
        (void)vim_world_text(at_once, after[0], sizeof(after[0]));
        (void)vim_world_text(apart, after[1], sizeof(after[1]));
        const bool is_same = strcmp(after[0], after[1]) == 0;
        if (!is_same) {
            (void)fprintf(stderr, "%s and %u undone: in one call [%s], and one by one [%s]\n", keys,
                step + 1U, after[0], after[1]);
        }
        TEST_CHECK(is_same);
    }
}

/// Some keys of an insert with a snippet open, in one call and one by one. The first ones may also
/// have to wait for room in the middle. A key that is not of the places leaves one cursor, and the
/// next one of the same call has to know. The command of a CTRL-O may go out of a place and come
/// back, and that closes the snippet with any room. So `u` takes back the same too.
static void keys_of_a_snippet_are_the_same_in_one_call(void) {
    static const char *const keys[] = {"a", "b", "(", "<CR>", "<BS>", "<Del>", "<C-w>", "<Tab>",
        "<S-Tab>", "<C-k>", "<C-v>", "<Left>", "<Right>", "<C-g>", "<C-t>", "<C-r>", "x", "<C-o>",
        "<C-o>0", "<C-o>w", "<C-o>cw", "<C-o>x", "<C-o>u", "<C-o>:1normal cwq<CR>",
        "<C-o>:g/o/normal wcwq<CR>", "<Esc>", "<Esc>a", "<Esc>0i"};
    static const char *const texts[] = {
        "f(${1:i}, $1, ${2:n}) $0;", "${1:a}${2:b} $1 $0", "${1:n}\n$0", "f(${1:i}, ${2:n})$0"};
    static char after[2][WORLD_DOCUMENT_BYTES + 1U];
    test_random random = {.state = 765U};
    uint32_t rooms = 0;
    for (uint32_t run = 0; run < 600; run += 1) {
        const blk_snippet snippet = {.size = sizeof(snippet), .text = vim_piece(texts[run % 4U])};
        const vim_world_size room = {
            .document_bytes = run % 3U == 2 ? SNIPPET_ROOM * (1U + (run / 3U % 40U)) : 0U};
        vim_world at_once;
        vim_world apart;
        vim_world_open(&at_once, vim_piece("  zone\nb"), 3, room);
        vim_world_open(&apart, vim_piece("  zone\nb"), 3, (vim_world_size){0});
        at_once.gives_room = true;
        TEST_CHECK(vim_world_keys(&at_once, "i") == BLK_OK);
        TEST_CHECK(vim_world_keys(&apart, "i") == BLK_OK);
        snippet_write(&at_once, &snippet);
        snippet_write(&apart, &snippet);
        char all[128] = {0};
        for (uint32_t index = 0; index < 8; index += 1) {
            const size_t which = test_random_next(&random) % (sizeof(keys) / sizeof(keys[0]));
            test_text_add(all, sizeof(all), keys[which]);
            (void)vim_world_keys(&apart, keys[which]);
        }
        (void)vim_world_keys(&at_once, all);
        (void)vim_world_text(&at_once, after[0], sizeof(after[0]));
        (void)vim_world_text(&apart, after[1], sizeof(after[1]));
        const bool is_same = strcmp(after[0], after[1]) == 0 &&
                             vim_world_state(&at_once).cursor == vim_world_state(&apart).cursor;
        if (!is_same) {
            (void)fprintf(
                stderr, "%s in one call [%s], and one by one [%s]\n", all, after[0], after[1]);
        }
        TEST_CHECK(is_same);
        snippet_undone_same(&at_once, &apart, all);
        rooms += at_once.rooms_given;
        vim_world_close(&apart);
        vim_world_close(&at_once);
    }
    TEST_CHECK(rooms > 0);
}

/// `.` after writing over a text that the snippet has: it was never typed (#721).
static void a_dot_after_a_snippet_deletes_nothing(void) {
    static const char *const snippets[] = {
        "$1-$1 ", "${1:x}-$1 ", "${1:some_name}-$1 ", "${1:\xC3\xA9\xC3\xA9}-$1 "};
    for (uint32_t index = 0; index < sizeof(snippets) / sizeof(snippets[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("one\ntwo"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, "ihey") == BLK_OK);
        const blk_snippet snippet = {.size = sizeof(snippet), .text = vim_piece(snippets[index])};
        TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "qr<BS>r<Esc>") == BLK_OK);
        vim_world_check(&world, "heyqr-qr one\ntwo", 4);
        TEST_CHECK(vim_world_keys(&world, "j0l.") == BLK_OK);
        vim_world_check(&world, "heyqr-qr one\ntheyqrwo", 18);
        vim_world_close(&world);
    }
}

typedef struct dot_case {
    const char *typed;
    uint32_t units_before;
    const char *snippet;
    const char *inside; // Written over its first place.
    const char *after;  // The second line, after `.` in it.
} dot_case;

/// Nearly always a snippet takes the place of what was typed (#730).
static void a_dot_after_a_snippet_for_a_word_deletes_nothing(void) {
    static const dot_case cases[] = {
        {"le", 2, "len(${1:some})", "x", "abcdxefgh"},
        {"le", 1, "len(${1:some})", "x", "abcdlxefgh"},
        {"le", 2, "len($1)", "x", "abcdxefgh"},
        {"le", 2, "len", "x", "abcdlenxefgh"},
        {"fo", 2, "for ${1:item} in ${2:list}:", "row<Tab>rows", "abcdrowefgh"},
        {"a", 0, "len(${1:some})", "x<BS><BS>y", "abcdayefgh"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const dot_case *one = &cases[index];
        vim_world world;
        vim_world_open(&world, vim_piece("one two\nabcdefgh"), 4, (vim_world_size){0});
        const blk_snippet snippet = {.size = sizeof(snippet),
            .text = vim_piece(one->snippet),
            .units_before = one->units_before};
        TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, one->typed) == BLK_OK);
        TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, one->inside) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "<Esc>j04l.") == BLK_OK);
        static char text[WORLD_DOCUMENT_BYTES + 1U];
        (void)vim_world_text(&world, text, sizeof(text));
        const char *line = strchr(text, '\n');
        const bool is_right = line != NULL && strcmp(line + 1, one->after) == 0;
        if (!is_right) (void)fprintf(stderr, "%s, %s: [%s]\n", one->snippet, one->inside, text);
        TEST_CHECK(is_right);
        vim_world_close(&world);
    }
}

/// Another person joins two places of a snippet. It closes, and who types goes on typing (#724).
static void places_that_are_joined_go_on_with_the_insert(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("one two"), 0, (vim_world_size){0});
    const blk_snippet snippet = {.size = sizeof(snippet), .text = vim_piece("f($1, $1, $1);$0 ")};
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "ab") == BLK_OK);
    vim_world_edit(&world, 3, 8, "");
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT);
    TEST_CHECK(vim_world_keys(&world, "date<Esc>") == BLK_OK);
    vim_world_check(&world, "f(adate, ab); one two", 6);
    vim_world_close(&world);
}

/// The places of a snippet are written with the editor, and the insert goes on. An app that says
/// what it did each time, as the guide asks, loses none of it (#704).
static void a_snippet_goes_on_with_the_insert(void) {
    for (uint32_t is_told = 0; is_told < 2; is_told += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("a\nb"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, "ofor") == BLK_OK);
        const blk_snippet snippet = {.size = sizeof(snippet),
            .text = vim_piece("for (${1:i}; $1 < ${2:n}; $1++) $0;"),
            .units_before = 3};
        TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
        static const struct {
            const char *text; // Or the next place.
            uint32_t selections;
        } steps[] = {{NULL, 3}, {"k", 3}, {"2", 3}, {"", 1}, {"m", 1}, {"", 1}};
        for (uint32_t step = 0; step < sizeof(steps) / sizeof(steps[0]); step += 1) {
            const char *text = steps[step].text;
            const bool is_next = text != NULL && text[0] == '\0';
            const blk_editor_command command = {.size = sizeof(command),
                .kind = is_next ? BLK_DO_SNIPPET_NEXT : BLK_DO_TYPE,
                .text = (const uint8_t *)text,
                .text_bytes = is_next || text == NULL ? 0 : 1};
            if (text != NULL) TEST_CHECK(blk_editor_do(world.editor, &command, NULL) == BLK_OK);
            if (is_told != 0) {
                TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
            }
            TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT);
            blk_selection main = {.anchor = 0};
            TEST_CHECK(blk_editor_selections(world.editor, &main, 1) == steps[step].selections);
        }
        TEST_CHECK(vim_world_keys(&world, "x<Esc>") == BLK_OK);
        vim_world_check(&world, "a\nfor (k2; k2 < m; k2++) x;\nb", 25);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        vim_world_close(&world);
    }
}

/// What somebody accepts in an insert is of the insert, and `U` takes it away too.
static void u_takes_what_was_accepted(void) {
    static const dot_case cases[] = {{"le", 2, "len", "", "one two"},
        {"le", 2, "len(${1:some})", "x", "one two"}, {"a", 0, "len($1)", "", "one two"},
        {"le", 1, "len($1, $1) ", "ab", "one two"}};
    for (uint32_t index = 0; index < 2U * sizeof(cases) / sizeof(cases[0]); index += 1) {
        const dot_case *one = &cases[index / 2U];
        vim_world world;
        vim_world_open(&world, vim_piece("one two\nend"), 4, (vim_world_size){0});
        // Another window of the same text may be the first one that is told.
        vim_world_split(&world);
        const blk_snippet snippet = {.size = sizeof(snippet),
            .text = vim_piece(one->snippet),
            .units_before = one->units_before};
        TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, one->typed) == BLK_OK);
        TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
        if (index % 2U == 0) {
            TEST_CHECK(blk_vim_window_follow(world.vim, world.other_window, 0) == BLK_OK);
        }
        TEST_CHECK(vim_world_keys(&world, one->inside) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "<Esc>U") == BLK_OK);
        vim_world_check(&world, "one two\nend", 4);
        vim_world_close(&world);
    }
}

/// `U` puts a line back only if all that changed in it since then is of the keys. These are of any
/// window of the text, and what the app wrote is not (#822).
static void u_is_only_for_what_the_keys_did(void) {
    static const struct {
        const char *keys;
        uint32_t at; // Where the app writes a `!`. Zero is nowhere.
        bool is_told;
        bool is_late; // The other window opens after that.
        const char *text;
    } cases[] = {{"x", 6, true, false, "ne two!\nend"}, {"x", 6, false, false, "ne two!\nend"},
        {"x", 6, false, true, "ne two!\nend"}, {"x", 7, false, true, "one two\n!end"},
        {"x", 7, true, false, "one two\n!end"}, {"xx", 0, false, false, "one two\nend"},
        {"xxx", 0, false, true, "one two\nend"}, {"ihi <Esc>", 0, false, false, "one two\nend"}};
    for (uint32_t index = 0; index < 2U * sizeof(cases) / sizeof(cases[0]); index += 1) {
        const bool goes = index % 2U != 0;
        const uint32_t which = index / 2U;
        vim_world world;
        vim_world_open(&world, vim_piece("one two\nend"), 0, (vim_world_size){0});
        if (!cases[which].is_late) vim_world_split(&world);
        for (const char *key = cases[which].keys; key[0] == 'x'; key += 1) {
            TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK); // Each one in a call.
        }
        if (cases[which].keys[0] != 'x') {
            TEST_CHECK(vim_world_keys(&world, cases[which].keys) == BLK_OK);
        }
        const uint32_t at = cases[which].at;
        if (at > 0) vim_world_edit(&world, at, at, "!");
        if (cases[which].is_told) {
            TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        }
        if (cases[which].is_late) vim_world_split(&world);
        if (goes) vim_world_go(&world);
        (void)vim_world_keys(&world, "U"); // It may ring the bell.
        static char text[WORLD_DOCUMENT_BYTES + 1U];
        (void)vim_world_text(&world, text, sizeof(text));
        const bool is_right = strcmp(text, cases[which].text) == 0;
        if (!is_right) (void)fprintf(stderr, "the case %u: [%s]\n", index, text);
        TEST_CHECK(is_right);
        vim_world_close(&world);
    }
}

/// CTRL-W takes the word before some blanks, and a blank with a mark over it is one of them.
static void a_blank_with_a_mark_is_no_word(void) {
    static const typed_case cases[] = {{"09 \xCC\x81x", "$i<C-w><Esc>", "x", 0},
        {"ab \xCC\x81", "A<C-w><Esc>", "", 0}, {"ab \xCC\x81 ", "A<C-w><Esc>", "", 0},
        {"a \xCC\x81\xCC\x81x", "$i<C-w><Esc>", "x", 0}, {"\t\xCC\x81x", "$i<C-w><Esc>", "\tx", 0},
        {"x\xCC\x81y ab", "$i<C-w><Esc>", "x\xCC\x81y b", 4}};
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The app puts a snippet in while the line of `<C-o>:` is open. The command does the same as with
/// one that has no places, and the insert goes on (#783).
#define STARTS 4U
#define LINES_TYPED 9U
#define SNIPPETS 3U
static void a_snippet_while_a_line_is_open(void) {
    static const char *const starts[STARTS] = {
        "S<C-o>:no", "ix<C-o>:no", "A<C-o>:no", "3ix<C-o>:no"};
    static const char *const keys[LINES_TYPED] = {"rm ccq<CR>", "rm ddOq<CR>", "rm x<CR>",
        "rm! Aq<CR>", "rm kJ<CR>", "rm 9Xaq<CR>", "h|%d<CR>", "h|1d<CR>", "h|normal ccq<CR>"};
    static const char *const snippets[] = {"${1:n}\n$0", "n\n${1:n}", "$1n\n"};
    static const char *const written[] = {"n\n", "n\nn", "n\n"};
    for (uint32_t index = 0; index < STARTS * LINES_TYPED * SNIPPETS * 2U; index += 1) {
        const char *start = starts[index % STARTS];
        const char *line = keys[index / STARTS % LINES_TYPED];
        const uint32_t which = index / (STARTS * LINES_TYPED) % SNIPPETS;
        const bool is_told = index / (STARTS * LINES_TYPED * SNIPPETS) != 0;
        vim_world worlds[2];
        char texts[2][256];
        for (uint32_t one = 0; one < 2U; one += 1) {
            vim_world *world = &worlds[one];
            vim_world_open(world, vim_piece("o"), 0, (vim_world_size){0});
            TEST_CHECK(vim_world_keys(world, start) == BLK_OK);
            const blk_snippet snippet = {.size = sizeof(snippet),
                .text = vim_piece(one == 0 ? snippets[which] : written[which])};
            TEST_CHECK(blk_editor_snippet(world->editor, &snippet, NULL) == BLK_OK);
            if (is_told) TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
            (void)vim_world_keys(world, line);
            (void)vim_world_text(world, texts[one], sizeof(texts[one]));
        }
        const bool is_same = strcmp(texts[0], texts[1]) == 0 &&
                             vim_world_state(&worlds[0]).mode == vim_world_state(&worlds[1]).mode;
        if (!is_same) (void)fprintf(stderr, "%s%s: [%s], [%s]\n", start, line, texts[0], texts[1]);
        TEST_CHECK(is_same);
        vim_world_close(&worlds[0]);
        vim_world_close(&worlds[1]);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(replace_mode_gives_back_only_what_it_took),
        TEST_CASE(replace_mode_goes_over_the_line_breaks),
        TEST_CASE(replace_mode_goes_back_blank_by_blank),
        TEST_CASE(a_tab_in_replace_mode_takes_one_letter),
        TEST_CASE(replace_mode_forgets_what_the_app_changed),
        TEST_CASE(replace_mode_is_as_a_list_of_letters),
        TEST_CASE(after_one_command_the_insert_goes_on_where_it_ended),
        TEST_CASE(after_ctrl_o_a_dot_is_a_command),
        TEST_CASE(after_ctrl_o_all_of_a_macro_is_commands),
        TEST_CASE(after_ctrl_o_a_normal_that_inserts_is_one_command),
        TEST_CASE(after_ctrl_o_a_normal_is_as_any_other),
        TEST_CASE(after_ctrl_o_the_line_goes_with_the_text),
        TEST_CASE(ctrl_d_after_a_zero_takes_all_the_indentation),
        TEST_CASE(an_indentation_that_nobody_typed_does_not_stay),
        TEST_CASE(an_indentation_goes_away_with_the_key_after_a_click),
        TEST_CASE(after_a_click_the_indentation_waits_for_who_types),
        TEST_CASE(a_snippet_goes_on_with_the_insert),
        TEST_CASE(a_snippet_is_written_as_without_vim), TEST_CASE(also_with_another_300_snippets),
        TEST_CASE(also_with_300_more), TEST_CASE(also_with_the_last_300),
        TEST_CASE(undo_in_a_place_is_as_in_any_text),
        TEST_CASE(a_dot_after_a_snippet_deletes_nothing),
        TEST_CASE(a_dot_after_a_snippet_for_a_word_deletes_nothing),
        TEST_CASE(places_that_are_joined_go_on_with_the_insert),
        TEST_CASE(u_takes_what_was_accepted), TEST_CASE(u_is_only_for_what_the_keys_did),
        TEST_CASE(in_the_indentation_a_tab_is_a_shiftwidth), TEST_CASE(an_insert_ends_as_in_vim),
        TEST_CASE(a_cursor_key_leaves_the_change_at_the_last_letter),
        TEST_CASE(an_insert_stops_where_it_started), TEST_CASE(a_soft_tab_is_written_as_in_vim),
        TEST_CASE(a_tab_that_nobody_types_goes_by_the_options),
        TEST_CASE(a_paste_is_the_same_each_time), TEST_CASE(the_rows_of_an_insert_wait_for_its_end),
        TEST_CASE(the_rows_of_a_change_wait_for_its_end),
        TEST_CASE(the_rows_that_wait_go_with_other_commands),
        TEST_CASE(a_base_of_a_code_may_come_after_its_digits),
        TEST_CASE(a_blank_with_a_mark_is_no_word),
        TEST_CASE(a_command_in_a_place_undoes_the_same_with_any_room),
        TEST_CASE(keys_of_a_snippet_are_the_same_in_one_call),
        TEST_CASE(a_command_of_an_insert_may_end_after_the_line),
        TEST_CASE(a_snippet_while_a_line_is_open)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
