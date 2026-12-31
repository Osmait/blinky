// What `.` types again, row by row, as Neovim 0.13 does it: the keys of an area and not its size,
// and the arrows of an insert.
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

typedef struct repeat_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
} repeat_row;

static void check_rows(const repeat_row *rows, uint32_t count) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const repeat_row *row = &rows[index];
        char after[TEXT_BYTES];
        vim_world world;
        vim_world_open(
            &world, vim_piece(row->text), 0, (vim_world_size){.columns = 80, .rows = 22});
        (void)vim_world_keys(&world, row->keys);
        (void)vim_world_text(&world, after, sizeof(after));
        const blk_vim_state state = vim_world_state(&world);
        if (strcmp(after, row->after) != 0 || state.cursor != row->cursor ||
            state.mode != BLK_VIM_NORMAL) {
            wrong += 1;
            (void)fprintf(stderr, "[%s] %s\n  gives [%s] at %u, and not [%s] at %u\n", row->text,
                row->keys, after, (uint32_t)state.cursor, row->after, (uint32_t)row->cursor);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// The keys of the selection, and not its size.
static void an_area_is_typed_again(void) {
    static const repeat_row rows[] = {
        {"aaa bbbbb cc ddddddd", "viwdw.", "  cc ddddddd", 1},
        {"aaa bbbbb cc ddddddd", "viwcX<Esc>w.", "X X cc ddddddd", 2},
        {"a(b)c d(eee)f", "f(va(dfd.", "ac df", 4},
        {"aa bb. cc. dd", "v)d..", "", 0},
        {"one\ntwo\n\nthree\nfour\nfive\n\nsix", "vipdjj.", "\n\nsix", 1},
        {"aaa bbbbb cc", "v/cc<CR>hd.", "cc", 0},
        {"aaa bbbbb cc bb cc", "v/b<BS>cc<CR>hd.", "cc", 0},
        {"aaaa\nbbbbbb\ncc\nddddd", "<C-v>j$AX<Esc>jj.", "aaaaX\nbbbbbbX\nccX\ndddddX", 14},
        {"aaaa\nbbbbbb\ncc\nddddd", "<C-v>jlrzjj.", "zzaa\nzzbbbb\nzz\nzzddd", 12},
        {"aa bb cc dd ee", "vllohd.", "cc dd ee", 0},
        {"abcd efgh", "vlr<C-v>065w.", "AAcd AAgh", 5},
        {"a1\na1\na1\na1", "Vj3g<C-a>jj.", "a4\na7\na4\na7", 6},
        {"aaa bbb ccc", "xviw~w.", "AA BBB ccc", 3},
    };
    CHECK_ROWS(rows);
}

/// `.` is that put, and not the command before it: `dd"qp.` took another line away.
static void a_put_of_nothing_is_the_last_command(void) {
    static const repeat_row rows[] = {
        {"one\ntwo\nsix", "dd\"qp.", "two\nsix", 0},
        {"one\ntwo\nsix", "dd3\"qPj.", "two\nsix", 4},
        {"one\ntwo\nsix", "dd\"qgpj.", "two\nsix", 4},
        {"one\ntwo\nsix", "dd\"q]pj.", "two\nsix", 4},
        {"one\ntwo\nsix", "x\"1p.", "ne\ntwo\nsix", 0},
        {"one\ntwo\nsix", "ddu\"qp:s/o/O/<CR>.", "One\ntwo\nsix", 0},
    };
    CHECK_ROWS(rows);
}

/// `D`, `S`, `R`, `C` and `X`.
static void the_command_of_lines_is_the_plain_one(void) {
    static const repeat_row rows[] = {
        {"aaaa\nbbbbbb\ncc\nddddd", "vjD.", "dddd", 0},
        {"aaaa\nbbbbbb\ncc\nddddd", "vlRX<Esc>j.", "X\nXbbbb\ncc\nddddd", 2},
        {"ab\nabcd\nabcd\nab\nab", "<C-v>jDjj.", "\n\nbcd\nb\nab", 2},
        {"ab\nabcd\nabcd\nab\nab", "<C-v>jC1<Esc>jj.", "1\n1\n1bcd\n1b\nab", 4},
    };
    CHECK_ROWS(rows);
}

/// And nothing changes, but the cursor stays where it got.
static void a_motion_that_fails_ends_it(void) {
    static const repeat_row rows[] = {
        {"aaa bbbbb\ncc", "vfbdj.", "bbbb\ncc", 5},
        {"a\nb\nc\nd\ne", "Vjjd.", "d\ne", 2},
        {"aaa bbbbb cc ddddddd e", "v2wd2.", "c ddddddd e", 10},
        {"c d", "$vwd0.", "", 0},
        {"c dd", "vwd.", "d", 0},
        {"aaa bbbbb\ncc ccc", "vfbdjqa.xqu0@a", "bbbb\n ccc", 5},
        {"aaa bbbbb cc ddddddd e", "vfzld.", "bbbbb cc ddddddd e", 0},
        {"aaa bbbbb cc bb cc", "v/cc<Esc>ld.", "bbbbb cc bb cc", 0},
    };
    CHECK_ROWS(rows);
}

static void a_count_is_of_the_first_command(void) {
    static const repeat_row rows[] = {
        {"aaa bbbbb cc ddddddd e", "viwdw3.", "  e", 1},
        {"aaa bbbbb cc ddddddd e", "vld3.", " cc ddddddd e", 0},
        {"a\nb\nc\nd\ne\nf\ng", "Vjd2.", "", 0},
        {"a\nb\nc\nd\ne\nf\ng", "Vj2>jj.", "\t\ta\n\t\tb\n\t\tc\n\t\td\ne\nf\ng", 8},
        {"aaaa\nbbbbbb\ncc\nddddd", "<C-v>jl2AX<Esc>jj.", "aaXXaa\nbbXXbbbb\nccX\nddXddd", 16},
        {"aaaa\nbbbbbb\ncc\nddddd", "vl2IX<Esc>jj.", "XXaaaa\nbbbbbb\nXcc\nddddd", 14},
    };
    CHECK_ROWS(rows);
}

/// `gv`, a page and Backspace.
static void what_no_key_makes_again_has_the_same_size(void) {
    static const repeat_row rows[] = {
        {"aaa bbbbb cc ddddddd e", "vll<Esc>0gvd.", "bbb cc ddddddd e", 0},
        {"aaa bbbbb cc ddddddd e", "vll<Esc>0gvld.", "b cc ddddddd e", 0},
        {"aaa bbbbb cc ddddddd e", "wvh<BS>dw.", "aabbbb ddddddd e", 7},
        {"aaa bbbbb cc ddddddd e", "vl<Esc>0gvdw.w.", "a bbb  ddddddd e", 6},
        {"aaa bbbbb cc ddddddd e", "vl<Esc>0gvcX<Esc>w.w.", "Xa Xbbb X ddddddd e", 8},
        {"aaa bbbbb cc ddddddd e", "iab<Esc>wviw\".pw.w.", "abaaa ab abddddd ab", 18},
        {"a\nb\nc\nd\ne\nf\ng", "ix<Esc>Vj\".pjj.", "x\nc\nxd\ne\nf\ng", 4},
        {"r0\nr1\nr2\nr3\nr4\nr5\nr6", "V<C-e>djj.", "r2\nr3\nr6", 6},
    };
    CHECK_ROWS(rows);
}

static void the_register_is_of_the_command(void) {
    static const repeat_row rows[] = {
        {"aaa bbbbb cc ddddddd e", "vl\"bd\"c.\"bp", "ba bbbb cc ddddddd e", 2},
        {"aaa bbbbb cc ddddddd e", "ylvld\"b.\"bp", "bbbbb cc ddddddd e", 0},
        {"a\nb\nc\nd\ne\nf", "ddddVj\"1p.", "c\nd\nf", 0},
    };
    CHECK_ROWS(rows);
}

static void an_insert_types_its_arrows(void) {
    static const repeat_row rows[] = {
        {"one two\nthree four\nfive six", "iab<Left>c<Esc>j0.",
            "acbone two\nacbthree four\nfive six", 12},
        {"one two\nthree four\nfive six", "iab<Left>c<Left>d<Left>e<Esc>j0.u",
            "aedcbone two\nthree four\nfive six", 13},
        {"one two\nthree four\nfive six", "iab<Down>c<Esc>gg0.",
            "ababone two\nthccree four\nfive six", 14},
        {"one two\nthree four\nfive six", "Aab<Home>c<Esc>j0.",
            "cone twoab\ncthree fourab\nfive six", 11},
        {"one two\nthree four\nfive six", "iab<S-Right>c<Esc>j0.",
            "abone ctwo\nabthree cfour\nfive six", 19},
        {"one two\nthree four\nfive six", "iab<Left><BS>c<Esc>j0.",
            "cbone two\ncbthree four\nfive six", 10},
        {"one two\nthree four\nfive six", "oab<Left>c<Esc>j.",
            "one two\nacb\nthree four\nacb\nfive six", 24},
        {"one two\nthree four\nfive six", "cwab<Left>c<Esc>j0.", "acb two\nacb four\nfive six", 9},
        {"one two\nthree four\nfive six", "viwcab<Left>c<Esc>j0.", "acb two\nacb four\nfive six",
            9},
        {"one two\nthree four\nfive six", "Rab<Left>c<Esc>j0.", "ace two\nacree four\nfive six", 9},
        {"one two\nthree four\nfive six", "2iab<Left>c<Esc>j03.",
            "acbone two\nacbthree four\nfive six", 12},
        {"one two\nthree four\nfive six", "iab<Left><Esc>j0.", "abone two\nabthree four\nfive six",
            10},
        {"one two\nthree four\nfive six", "i<Left>c<Esc>jw.", "cone two\nthree cfour\nfive six",
            15},
        {"one two\nthree four\nfive six", "iab<Left>c<Esc>jA<C-o>.d<Esc>",
            "acbone two\nthree fouadcbr\nfive six", 21},
    };
    CHECK_ROWS(rows);
}

/// A page, and a command of CTRL-O.
static void after_a_jump_only_the_last_part(void) {
    static const repeat_row rows[] = {
        {"one two\nthree four\nfive six", "iab<PageDown>c<Left>d<Esc>gg0.",
            "dcabone two\nthree four\nfidcve six", 0},
        {"one two\nthree four\nfive six", "i<S-Down>x<Esc>gg0.", "xone two\nthree four\nxfive six",
            0},
        {"one two\nthree four\nfive six", "ix<C-o>lc<Left>d<Esc>gg0.",
            "dcxodcne two\nthree four\nfive six", 0},
        {"one two\nthree four\nfive six", "ix<Left><C-o>l<Esc>gg0.",
            "xxone two\nthree four\nfive six", 0},
    };
    CHECK_ROWS(rows);
}

static const repeat_row waiting_rows[] = {
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "2:normal! l<CR>dj", "a a a\nd d d\ne\nf\ng\nh", 7},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "3:normal! l<CR>dj", "a a a\nb b b\ne\nf\ng\nh", 12},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "3:<C-u>normal! l<CR>dj", "c c c\nd d d\ne\nf\ng\nh",
        1},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "3:<C-u>noh<CR>dj", "c c c\nd d d\ne\nf\ng\nh", 0},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "3:p<CR>dj", "a a a\nb b b\ne\nf\ng\nh", 12},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "3:p<CR>j", "a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh",
        18},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "3ldj", "c c c\nd d d\ne\nf\ng\nh", 3},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.w",
        " a a\nb\nc c c\nd d d\ne\nf\ng\nh", 5},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d3.j",
        " a a\nb b b\n c c\nd d d\ne\nf\ng\nh", 16},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.d", " a a\nd d d\ne\nf\ng\nh", 5},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.2j", " a a\ng\nh", 5},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! V<CR>d2.j", "b b b\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>~2.w",
        "A a a\nB B b\nc c c\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>rx2.",
        "x a a\nx b b\nc c c\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "v:<C-u>normal! v<CR>d2.j",
        "a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", 4},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "2:normal! v<CR>dj", "a a a\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "3:normal! v<CR>d",
        "a a a\nb b b\n c c\nd d d\ne\nf\ng\nh", 12},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.<Esc>dj",
        " a a\nd d d\ne\nf\ng\nh", 5},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":nmap Q 2:normal! v<lt>CR>d<CR>Qj",
        "a a a\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! wv<CR>dj02.j", "a  a\nb b b\nf\ng\nh", 11},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":nmap Q 2:p<lt>CR>d<CR>Qj",
        "a a a\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "qq2:p<CR>dq@qj",
        "a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", 12},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.jj.", " a a\ne", 5},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.<Esc>j.",
        " a a\nb b b\n c c\nd d d\ne\nf\ng\nh", 11},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.<Esc>u",
        "a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", 0},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>>2.j",
        "\ta a a\n\tb b b\n\tc c c\n\td d d\ne\nf\ng\nh", 7},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>>2.>",
        "\ta a a\n\tb b b\n\tc c c\nd d d\ne\nf\ng\nh", 7},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>y2.jP",
        "a a a\nab b b\nc c c\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>c<Esc>2.wx<Esc>",
        " a a\nb  b\nc c c\nd d d\ne\nf\ng\nh", 7},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.\"aj<Esc>",
        " a a\nbj b b\nc c c\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d2.gg",
        " a a\nc c c\nd d d\ne\nf\ng\nh", 5},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", "v:normal! gg<CR>d2.j",
        "a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", 6},
    {"a a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", ":normal! v<CR>d.j",
        "a a\nb b b\nc c c\nd d d\ne\nf\ng\nh", 4},
    {"one two xx\nfoooo barrr yy\nthree four zz\nfive six", ":normal! v<CR>dj03.",
        "ne two xx\nfoooo barrr yy\nthree four zz\nive six", 39},
    {"one two xx\nfoooo barrr yy\nthree four zz\nfive six", ":normal! v<CR>ldj03.",
        "e two xx\nfoooo barrr yy\nthree four zz\nve six", 38},
    {"one two xx\nfoooo barrr yy\nthree four zz\nfive six", ":normal! wv<CR>dj03.",
        "one wo xx\nfoooo barrr yy\nthree four zz\nfive ix", 44},
    {"one two xx\nfoooo barrr yy\nthree four zz\nfive six", "wvdj03.",
        "one wo xx\noo barrr yy\nthree four zz\nfive six", 10},
    {"one two\nfoo bar\nthree\nfour\nfive", ":normal! wv<CR>dj02.j", "one wo\nfoo bar\nthree", 15},
    {"one two\nfoo bar\nthree\nfour\nfive\nsix", ":normal v<CR>d3.",
        "ne two\nfoo bar\nhree\nfour\nfive\nsix", 15},
    {"one two\nfoo bar\nthree\nfour\nfive\nsix", ":normal! v<CR>d2.j", "ne two\nfive\nsix", 7},
    {"one two\nfoo bar\nthree\nfour\nfive\nsix", "vd2.j", " two\nfoo bar\nthree\nfour\nfive\nsix",
        5},
    // The second `v` closes the area of the first one, and the count is of the motion (#792).
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.w",
        "ne two three four\nsix\nseven eight", 18},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.2w",
        "ne two three four\n\nseven eight", 18},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>g~yj.3l",
        "One two three four\nFIVe six\nseven eight", 19},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj3.2l",
        "ne two three four\nfive six\neven eight", 29},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.2d",
        "ne two three four", 0},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.<Esc>2x",
        "ne two three four\nve six\nseven eight", 18},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.2wu",
        "ne two three four\nfive six\nseven eight", 0},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.2w.",
        "ne two three four\neight", 18},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.0",
        "ne two three four\nfive six\nseven eight", 18},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.10l",
        "ne two three four\n\nseven eight", 18},
    {"one two three four\nfive six\nseven eight", "yy:'[,']normal! v<CR>dyj.\"a2w<Esc>",
        "ne two three four\nf2wive six\nseven eight", 20},
    {"one two three four\nfive six\nseven eight\nnine ten\nend", "yy:'[,']normal! v<CR>2dyj.w",
        "ne two three four\nsix\nseven eight\nnine ten\nend", 18},
    {"one two three four\nfive six\nseven eight\nnine ten\nend", "yy:'[,']normal! v<CR>2dyj3.w",
        "ne two three four\nfive six\neven eight\nnine ten\nend", 32},
    {"one two three four\nfive six\nseven eight\nnine ten\nend", "yy:'[,']normal! v<CR>2dyj.3w",
        "ne two three four\neight\nnine ten\nend", 18},
    {"one two three four\nfive six\nseven eight\nnine ten\nend", "yy:'[,']normal! v<CR>2dyj2.3l",
        "ne two three four\nix\nseven eight\nnine ten\nend", 18},
    {"one two three four\nfive six\nseven eight\nnine ten\nend", "yy:'[,']normal! v<CR>dyj2.3l",
        "ne two three four\nix\nseven eight\nnine ten\nend", 18},
    {"one two three four\nfive six\nseven eight\nnine ten\nend", "yy:'[,']normal! v<CR>dyj2.w",
        "ne two three four\n\nseven eight\nnine ten\nend", 18},
};

/// The line that `.` types again may leave no area, as `v` over two lines. Then its operator waits
/// for a motion, and has the count of the `.`. The answers are of Neovim 0.13.
static void an_operator_of_a_repeat_that_waits_has_its_count(void) {
    check_rows(waiting_rows, sizeof(waiting_rows) / sizeof(waiting_rows[0]));
}

/// A `*` that finds no word, or another place of it, ends in an error, and `.` types it again:
/// there may be a word where it is typed then. The answers are of Neovim 0.13.
static void a_star_that_fails_is_typed_again(void) {
    static const repeat_row rows[] = {
        {"\nab cd ab\nz", "v*d.", "b\nz", 0},
        {"\nab cd ab\nz", "v#d.", "b\nz", 0},
        {"\nab cd ab\nz", "vg*d.", "b\nz", 0},
        {"\nab cd ab\nz", "v*jd.", "", 0},
        {"\nab cd ab\nz", "vf\"d.", "b cd ab\nz", 0},
        {"\nab cd ab\nz", "v9kd.", "b cd ab\nz", 0},
        {"\nab cd ab\nz", "vi(d.", "b cd ab\nz", 0},
        {"\nab cd ab\nz", "v%d.", "b cd ab\nz", 0},
        {"\nab cd ab\nz", "v'qd", "ab cd ab\nz", 0},
        {"\nab cd ab\nz", "v/QQ<CR>d.", "b cd ab\nz", 0},
        {"\nab cd ab\nz", "vnd", "ab cd ab\nz", 0},
        {"\nab cd ab\nz", "vhd.", "b cd ab\nz", 0},
        {"\nab cd ab\nz", "v2*d.", "b cd ab\nz", 0},
        {"\nab cd ab\nz", "v*d.", "b\nz", 0},
        {"\nab cd ab\nab z", "v*dj.", "b z", 0},
        {"\nab cd ab\nab z", "V*d.", "ab z", 3},
        {"\nab cd ab\nab z", "*vd.", "b cd ab\nab z", 0},
        {"ab cd ab\nx\ny\nab", "jjj:set nows<CR>v*dgg.", "b\nx\ny\nb", 0},
        {"ab cd ab\nx\ny\nab", "jjj:set nows<CR>v*dgg..", "", 0},
        {"ab cd ab\nx\ny\nab", "jjj:set nows<CR>vnd", "ab cd ab\nx\ny\nb", 13},
        {"ab cd ab\nx\ny\nab", "jjjv*dgg.", "", 0},
        {"\nab cd ab\nz", "v*djj.", "ab cd ab\n", 9},
        {"\nab cd ab\n\nz\nx", "v*d", "ab cd ab\n\nz\nx", 0},
        {"\nab cd ab\n\nz\nx", "v*jd", "b cd ab\n\nz\nx", 0},
        {"\nab cd ab\n\nz\nx", "v*jdjj.", "b cd ab\n\n", 9},
        {"\nab cd ab\n\nz\nx", "v:<C-u>normal! gv*<CR>d.", "b\n\nz\nx", 0},
        {"\nab cd ab\n\nz\nx", "v*:<C-u>normal! gv<CR>d.", "b\n\nz\nx", 0},
    };
    check_rows(rows, sizeof(rows) / sizeof(rows[0]));
}

/// `.` types that line again, with its range, and not the keys that it did.
static void an_area_that_a_line_left_is_of_the_line(void) {
    static const repeat_row rows[] = {
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wv<CR>dj0.",
            "one wo three\nfive ix seven\neight nine ten\none two", 18},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wviw<CR>dj0.",
            "one  three\nfive  seven\neight nine ten\none two", 16},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wv<CR>edj0.",
            "one  three\nfive  seven\neight nine ten\none two", 16},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wviwdwv<CR>dj0.",
            "one  hree\nfive  even\neight nine ten\none two", 16},
        {"one two three\nfive six seven\neight nine ten\none two", "yiw:normal! `[v`]<CR>dj.",
            "two three\nfive six seven\neight nine ten\none two", 0},
        {"one two three\nfive six seven\neight nine ten\none two",
            "wviw<Esc>j0:normal! gv<CR>djj0.", "one ree\nfive six seven\neight nine ten\none two",
            4},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! 2wv<CR>dj09.",
            "one two hree\nfive six seven\neight nine ten\none two", 13},
        {"one two three\nfive six seven\neight nine ten\none two", "3:normal! wv<CR>dgg0.",
            "one two three\nfive six seven\neight ne ten\none two", 35},
        {"one two three\nfive six seven\neight nine ten\none two", "2:<C-u>normal! wv<CR>dj0.",
            "one wo three\nfive ix seven\neight nine ten\none two", 18},
        {"one two three\nfive six seven\neight nine ten\none two", "ve:<C-u>normal! 0wviw<CR>dj$.",
            "one  three\nfive  seven\neight nine ten\none two", 16},
        {"one two three\nfive six seven\neight nine ten\none two", "ve:normal! wviw<CR>dj0.",
            "one  three\nfive  seven\neight nine ten\none two", 16},
        {"one two three\nfive six seven\neight nine ten\none two",
            ":nnoremap Q :normal! wv<lt>CR><CR>Qdj0.j0.",
            "one wo three\nfive ix seven\neight ine ten\none two", 33},
        {"one two three\nfive six seven\neight nine ten\none two",
            ":nnoremap Q :normal W<lt>CR>|nnoremap W wviw<CR>Qdj0.",
            "one  three\nfive  seven\neight nine ten\none two", 16},
        {"one two three\nfive six seven\neight nine ten\none two",
            ":nmap Q :normal W<lt>CR><CR>:nnoremap W wviw<CR>Qdj0.",
            "one  three\nfive  seven\neight nine ten\none two", 16},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wVj<CR>>jj.",
            "\tone two three\n\tfive six seven\n\teight nine ten\n\tone two", 35},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wv<CR>cX<Esc>j0.",
            "one Xwo three\nfive Xix seven\neight nine ten\none two", 19},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wviw<CR>rxj0.",
            "one xxx three\nfive xxx seven\neight nine ten\none two", 19},
        {"one two three\nfive six seven\neight nine ten\none two", ":keepjumps normal! wv<CR>dj0.",
            "one wo three\nfive ix seven\neight nine ten\none two", 18},
        {"one two three\nfive six seven\neight nine ten\none two", "qa:normal! wv<CR>edj0q0@a",
            "one  three\nfive  seven\neight nine ten\none two", 23},
        {"one two three\nfive six seven\neight nine ten\none two", ":g/two/normal! wv<CR>dG0.",
            "one two three\nfive six seven", 14},
        {"one two three\nfive six seven\neight nine ten\none two", ":normal! wv<CR>d:s/e/X/<CR>j0.",
            "onX wo three\nfive ix seven\neight nine ten\none two", 18},
        // The count of a `.` goes before the line as it was, with its range or without it.
        {"one two x\nthree four x\nfive six x\nend end end\nlast one x",
            "2:<C-u>normal! wv<CR>dj03.",
            "one wo x\nthree four x\nfive six x\nend nd end\nlast one x", 37},
        {"one two x\nthree four x\nfive six x\nend end end\nlast one x", "3:normal! wv<CR>dgg01.",
            "one wo x\nthree four x\nfive ix x\nend end end\nlast one x", 4},
        // The line fails in the middle, or leaves no area, and the operator is still there.
        {"one two\nthree four\nfive six\nend", ":normal! V<CR>~4.<Esc>",
            "ONE TWO\nthree four\nfive six\nend", 28},
        {"one two\nthree four\nfive six\nend", ":normal! V<CR>U2.<Esc>",
            "ONE TWO\nthree four\nfive six\nend", 8},
        {"one two\nthree four\nfive six\nend", ":normal! V<CR>u2.<Esc>",
            "one two\nthree four\nfive six\nend", 8},
        {"one two\nthree four\nfive six\nend", "G:normal! Vj<CR>>.",
            "one two\nthree four\nfive six\n\t\tend", 28},
        {"one two\nthree four\nfive six\nend", ":normal! Vj<CR>>G.",
            "\tone two\n\tthree four\nfive six\n\tend", 30},
        {"one two\nthree four\nfive six\nend", ":normal! Vj<CR>rZG.",
            "ZZZZZZZ\nZZZZZZZZZZ\nfive six\nZZZ", 28},
    };
    CHECK_ROWS(rows);
}

/// `repeat-count` and `repeat-normal` of `docs/DIVERGENCES.md`.
static void what_is_another_way_on_purpose(void) {
    static const repeat_row rows[] = {
        {"aaa bbbbb cc ddddddd e", "vll<Esc>0gvd2.", " cc ddddddd e", 0},
        {"aaa bbbbb cc ddddddd e", "vld1vd03.", "cc ddddddd e", 0},
        {"aa bb ccc dddd", "viwd:normal w.<CR>w.", "   dddd", 2},
    };
    CHECK_ROWS(rows);
}

/// The keys of an area are of its window, and the ones of another one do not go in the middle.
static void another_window_has_its_own_area(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("aaa bbbbb cc ddddddd"), 0, (vim_world_size){0});
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "viw") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "wvl<Esc>0") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "d") == BLK_OK);
    vim_world_check(&world, " bbbbb cc ddddddd", 0);
    // Nobody knows the keys any more, so it is an area of three letters.
    TEST_CHECK(vim_world_keys(&world, "w.") == BLK_OK);
    vim_world_check(&world, " bb cc ddddddd", 1);
    vim_world_close(&world);
}

/// What the mouse selects has no keys, and the ones after it are not enough.
static void an_area_of_the_mouse_has_its_size(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("aaa bbbbb cc ddddddd"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "viw<Esc>0") == BLK_OK);
    vim_world_select(&world, 0, 2);
    TEST_CHECK(vim_world_keys(&world, "ld") == BLK_OK);
    vim_world_check(&world, " bbbbb cc ddddddd", 0);
    TEST_CHECK(vim_world_keys(&world, "w.") == BLK_OK);
    vim_world_check(&world, " bb cc ddddddd", 1);
    vim_world_close(&world);
}

/// `.` did nothing after them.
static void a_command_of_a_plugin_is_over_an_area_too(void) {
    static const struct {
        const char *keys;
        const char *after;
        uint64_t cursor;
    } rows[] = {
        {"Vjgcjj.", "// a b\n// ccc d\n// e\n// f g\nh", 16},
        {"vipgcu.", "// a b\n// ccc d\n// e\n// f g\n// h", 0},
        {"Vgcj2..", "// a b\n// // ccc d\n// // e\n// f g\n// h", 7},
        {"viw<Esc>gvgcj.", "// a b\n// ccc d\ne\nf g\nh", 7},
        {"Vgcjgccj.", "// a b\n// ccc d\n// e\nf g\nh", 16},
        {"viwS)jw0.", "(a) b\n(ccc) d\ne\nf g\nh", 6},
        {"VjS)jjj.", "(a b\nccc d)\ne\n(f g\nh)", 14},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("a b\nccc d\ne\nf g\nh"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "nmap gc <Plug>(comment)") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "nmap gcc <Plug>(comment-line)") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "xmap gc <Plug>(comment)") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "xmap S <Plug>(surround-visual)") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "set commentstring=//\\ %s") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        vim_world_check(&world, rows[index].after, rows[index].cursor);
        vim_world_close(&world);
    }
}

/// The clipboard comes in the middle of the command, and its keys are done twice.
static void a_command_that_waited_is_typed_once(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("aaa bbbbb cc"), 0, (vim_world_size){0});
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        TEST_CHECK(vim_world_keys(&world, turn == 0 ? "viw\"+p" : "w.") == BLK_OK);
        blk_vim_event event = {.size = sizeof(event)};
        uint32_t number = 0;
        while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
            if (event.request == BLK_VIM_REQUEST_CLIPBOARD_READ) number = event.request_number;
        }
        TEST_CHECK(number != 0);
        const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece("X")};
        TEST_CHECK(blk_vim_answer(world.vim, number, &reply, world.time) == BLK_OK);
    }
    vim_world_check(&world, "X X cc", 2);
    vim_world_close(&world);
}

/// The number of the clipboard that the app is asked for, or zero.
static uint32_t clipboard_asked(const vim_world *world) {
    blk_vim_event event = {.size = sizeof(event)};
    uint32_t number = 0;
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        if (event.request == BLK_VIM_REQUEST_CLIPBOARD_READ) number = event.request_number;
    }
    return number;
}

typedef struct late_row {
    const char *text;
    const char *keys; // Up to the `.`.
    const char *more;
    const char *after;
    uint64_t cursor;
} late_row;

/// The clipboard has `xy`. The first answer is of the change that `.` does again, and the other one
/// comes before `more`, or after it.
static void late_run(const late_row *row, bool is_late) {
    vim_world world;
    vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, row->keys) == BLK_OK);
    for (uint32_t answers = 0; answers < 2; answers += 1) {
        const uint32_t number = clipboard_asked(&world);
        TEST_CHECK(number != 0);
        const bool goes_on = answers == 1 && is_late;
        if (goes_on) TEST_CHECK(vim_world_keys(&world, row->more) == BLK_OK);
        const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece("xy")};
        TEST_CHECK(blk_vim_answer(world.vim, number, &reply, world.time) == BLK_OK);
    }
    if (!is_late) TEST_CHECK(vim_world_keys(&world, row->more) == BLK_OK);
    TEST_CHECK(clipboard_asked(&world) == 0);
    vim_world_check(&world, row->after, row->cursor);
    vim_world_close(&world);
}

/// After CTRL-O a `.` asks for the clipboard again, and the person goes on typing before it comes.
/// Those keys are for the insert, whenever the app answers (#780). The answers are the ones of
/// Neovim 0.13.
static void what_is_typed_before_the_clipboard_comes_waits(void) {
    static const late_row rows[] = {
        {"one\ntwo\nthree", "\"+pA<C-o>.", "dd<Esc>", "oxynexydd\ntwo\nthree", 8},
        {"ab", "\"+pi<C-o>.", "Jx<Esc>", "axyxyJxb", 6},
        {"ab", "\"+pS<C-o>.", "a<C-o><Esc><Esc>", "xya", 2},
        {"o a\nb o", "\"+pqq<C-v>jR<C-o>.", "u<Esc>", "xyu", 2},
        {"ab cd", "viw\"+pi<C-o>.", "xyz<Esc>", "xyxyz cd", 4},
        {"ab cd ef", "viw\"+pwi<C-o>.", "xyz<Esc>", "xy xyxyz ef", 7},
        {"ab\ncd\nef", "v\"+pji<C-o>.", "fzdd<Esc>", "xyb\ncxyfzdd\nef", 10},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        late_run(&rows[row], false);
        late_run(&rows[row], true);
    }
}

/// `@:` and the register of `:` have the last line that a person typed some key of, and that ended.
/// One that ran `@:` is not it. The answers are the ones of Neovim 0.13.
static void the_last_line_is_one_that_ended(void) {
    static const vim_row rows[] = {
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:%norm @:<CR>",
            "X one X\nb X a a\nX a a a\nend", 24},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:2norm @:@@<CR>",
            "X one a\nb X X a\na a a a\nend", 8},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:g/a/norm @:<CR>",
            "X one X\nb X a a\nX a a a\nend", 16},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:norm @:<CR>jj@:G\":p",
            "X one X\nb a a a\nX a a a\nes/a/X/nd", 30},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/|s/one/T/<CR>:%norm @:<CR>G\":p",
            "X T X\nb X a a\nX a a a\nes/a/X/|s/one/T/nd", 37},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:norm \":p<CR>G\":p",
            "Xs/a/X/ one a\nb a a a\na a a a\nendnorm \":p", 40},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:put :<CR>G\":p",
            "X one a\ns/a/X/\nb a a a\na a a a\neput :nd", 36},
        {"a one a\nb a a a\na a a a\nend", "qa:s/a/Z/<CR>q:s/o/P/<CR>@aG\":p",
            "Z Pne Z\nb a a a\na a a a\nes/o/P/nd", 30},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:nnoremap Q :s/a/M/<lt>CR><CR>jQG\":p",
            "X one a\nb M a a\na a a a\nennoremap Q :s/a/M/<CR>nd", 46},
        {"a one a\nb a a a\na a a a\nend", ":nnoremap Q :s/a/M/<CR>:s/a/X/<CR>jQ<CR>G\":p",
            "X one a\nb M a a\na a a a\nes/a/M/nd", 30},
        {"a one a\nb a a a\na a a a\nend", ":nnoremap Q :s/a/M/<lt>CR><CR>:s/a/X/<CR>jQj:<Up><CR>",
            "X one a\nb M a a\nX a a a\nend", 16},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>j&G\":p", "X one a\nb X a a\na a a a\nesnd",
            25},
        {"a one a\nb a a a\na a a a\nend", ":s/a/X/<CR>:norm! j&<CR>G\":p",
            "X one a\nb X a a\na a a a\nenorm! j&nd", 32},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// `@.` types the last insert as commands.
static void the_last_insert_may_be_commands(void) {
    static const vim_row rows[] = {
        {"foo bar\nab cd ef gh\nij kl", "ix<Esc>j@.", "xfoo bar\nb cd ef gh\nij kl", 9},
        {"foo bar\nab cd ef gh\nij kl", "ix<Esc>j2@.@@", "xfoo bar\ncd ef gh\nij kl", 9},
        {"foo bar\nab cd ef gh\nij kl", "ix<BS>dw<Esc>j@.", "dwfoo bar\ncd ef gh\nij kl", 10},
        {"foo bar\nab cd ef gh\nij kl", "ix<Esc>qaj@.qgg2@a", "xfoo bar\n cd ef gh\nj kl", 19},
        {"foo bar\nab cd ef gh\nij kl", "ix<Esc>:2norm @.<CR>@@", "xfoo bar\n cd ef gh\nij kl", 9},
        {"foo bar\nab cd ef gh\nij kl", "odw<CR>x<Esc>gg@.", "bar\nw\nx\nab cd ef gh\nij kl", 4},
        {"foo bar\nab cd ef gh\nij kl", "qa@.xq", "oo bar\nab cd ef gh\nij kl", 0},
        {"foo bar\nab cd ef gh\nij kl", ":norm @.x<CR>", "foo bar\nab cd ef gh\nij kl", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// The zero of a count is not looked for in the mappings, and any other one is.
// A `J` that had no line to join is the last change too, but not one of two lines.
static void a_join_of_nothing_is_done_again(void) {
    static const vim_row rows[] = {
        {"ab cd\nend", "jxVJ.", "ab cd\nnd", 6},
        {"ab cd\nend", "jxVJk.", "ab cd nd", 5},
        {"ab cd\nend", "jxvgJk.", "ab cdnd", 5},
        {"ab cd\nend", "jx<C-v>J.", "ab cd\nnd", 6},
        {"ab cd\nend", "jx5J.", "ab cd\nnd", 6},
        {"ab cd\nend", "jx3gJ.", "ab cd\nnd", 6},
        {"ab cd\nend", "jx2J.", "ab cd\nd", 6},
        {"a\nb\nc\nd\ne", "3j5Jgg.", "a b\nc\nd e", 1},
        {"a\nb\nc\nd\ne", "3j5Jgg..", "a b c\nd e", 3},
        {"a\nb\nc\nd\ne", "2j3gJgg.", "abcde", 2},
        {"a\nb\nc\nd\ne", "4j9Jgg.", "a b\nc\nd\ne", 1},
        {"a\nb\nc\nd\ne", "3jJgg3..", "a b c d e", 5},
        {"a", "iz<Esc>VJu.", "a", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

static void a_zero_of_a_count_has_no_mapping(void) {
    static const vim_row rows[] = {
        {"abcdefghijklmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12",
            ":noremap 0 ^<CR>10lx",
            "abcdefghijlmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12", 10},
        {"abcdefghijklmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12",
            ":noremap 0 ^<CR>d10l",
            "klmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12", 0},
        {"abcdefghijklmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12",
            ":noremap 0 ^<CR>10dd", "l11\nl12", 0},
        {"abcdefghijklmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12",
            ":noremap 0 ^<CR>V10jd", "l12", 0},
        {"abcdefghijklmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12",
            ":noremap 0 $<CR>0x",
            "abcdefghijklmnopqrstuvwxy\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12", 24},
        {"abcdefghijklmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12",
            ":noremap 0 $<CR>5l2d0", "abcde\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12", 4},
        {"abcdefghijklmnopqrstuvwxyz\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12",
            ":noremap 01 x<CR>201lx01",
            "abcdefghijklmnopqrstuvwx\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\nl12", 23},
        {"ab0cd\nef0", ":noremap 0 $<CR>f0r0x:s/0/<C-v>0/<CR>", "abcd\nef0", 2},
        {"ab0cd\nef0", ":noremap 0 $<CR>20i0<Esc>", "00000000000000000000ab0cd\nef0", 19},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// What the keys leave with room for so many of them, and what `.` leaves after it.
static void limit_type(uint32_t repeat_keys, const char *keys, char after[2][TEXT_BYTES]) {
    static const char text[] = "a\nb\nc\nd\ne\nf\ng\nh";
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.repeat_keys = repeat_keys});
    TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    (void)vim_world_text(&world, after[0], TEXT_BYTES);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    (void)vim_world_keys(&world, ".");
    (void)vim_world_text(&world, after[1], TEXT_BYTES);
    vim_world_close(&world);
}

/// The command is done as with room for all of its keys. Then `.` does the same too, over as many
/// lines, or nothing if its own command did not fit either.
static void limit_check(uint32_t repeat_keys, const char *keys) {
    static char want[2][TEXT_BYTES];
    static char got[2][TEXT_BYTES];
    limit_type(4096, keys, want);
    limit_type(repeat_keys, keys, got);
    const bool is_right = strcmp(got[0], want[0]) == 0;
    const bool is_again = strcmp(got[1], want[1]) == 0 || strcmp(got[1], got[0]) == 0;
    if (!is_right || !is_again) (void)fprintf(stderr, "%s with room for %u\n", keys, repeat_keys);
    TEST_CHECK(is_right);
    TEST_CHECK(is_again);
}

/// #771. Any of the keys may be the one that does not fit, also between the two of a command.
static void a_selection_may_have_more_keys_than_fit(void) {
    static const char *const ends[] = {"g~", "3jg~", "j3jg~", "kjg~", "og~", "iwg~", "3kjg~"};
    static const char *const others[] = {
        "dd", ">>", "cwX<Esc>", "gUiw", "3dd", "\"add", "/c<CR>dd", "v/c<CR>>", "gvd", "qaq@add"};
    char keys[256];
    for (uint32_t most = 1; most <= 64U; most += 1) {
        for (uint32_t row = 0; row < 5U * (sizeof(ends) / sizeof(ends[0])); row += 1) {
            uint32_t size = 1;
            keys[0] = 'V';
            for (; size + 4U < most + (row % 5U); size += 1) keys[size] = "kj"[size % 2U];
            keys[size] = 0;
            test_text_add(keys, sizeof(keys), ends[row / 5U]);
            limit_check(most, keys);
        }
        for (uint32_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
            limit_check(most, others[index]);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_area_is_typed_again),
        TEST_CASE(the_command_of_lines_is_the_plain_one),
        TEST_CASE(a_put_of_nothing_is_the_last_command),
        TEST_CASE(a_motion_that_fails_ends_it),
        TEST_CASE(a_count_is_of_the_first_command),
        TEST_CASE(what_no_key_makes_again_has_the_same_size),
        TEST_CASE(the_register_is_of_the_command),
        TEST_CASE(an_insert_types_its_arrows),
        TEST_CASE(after_a_jump_only_the_last_part),
        TEST_CASE(what_is_another_way_on_purpose),
        TEST_CASE(an_area_that_a_line_left_is_of_the_line),
        TEST_CASE(a_star_that_fails_is_typed_again),
        TEST_CASE(an_operator_of_a_repeat_that_waits_has_its_count),
        TEST_CASE(another_window_has_its_own_area),
        TEST_CASE(an_area_of_the_mouse_has_its_size),
        TEST_CASE(a_command_of_a_plugin_is_over_an_area_too),
        TEST_CASE(a_command_that_waited_is_typed_once),
        TEST_CASE(what_is_typed_before_the_clipboard_comes_waits),
        TEST_CASE(the_last_line_is_one_that_ended),
        TEST_CASE(the_last_insert_may_be_commands),
        TEST_CASE(a_zero_of_a_count_has_no_mapping),
        TEST_CASE(a_selection_may_have_more_keys_than_fit),
        TEST_CASE(a_join_of_nothing_is_done_again),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
