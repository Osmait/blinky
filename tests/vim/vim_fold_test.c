// What is folded is one line for the operations by lines, as in Vim.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "text/app.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINES "int a() {\n  one;\n  two;\n}\nint b() {\n  two;\n}\nend"

typedef struct fold_case {
    const char *keys;
    uint32_t line; // From one, with the column too.
    uint32_t column;
    const char *text; // With `~` for each line break.
    // The lines of the closed folds. NULL where it is not as in Vim: here the app opens the one
    // that has the cursor, lines that move leave theirs, and some that go inside of one stay in it.
    const char *closed;
} fold_case;

/// What Neovim 0.13 does with the lines 1 to 3 and 5 to 6 folded and `set foldopen=`, as here only
/// the app opens a fold. With keys that wait, `V` takes less there.
static const fold_case cases_of_vim[] = {
    {"jj", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"Gkkk", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"Gkk", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"dd", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"Vd", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"yyGp", 9, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;",
        "1-3 5-6"},
    {"ddp", 2, 1, "}~int a() {~  one;~  two;~int b() {~  two;~}~end", "5-6"},
    {"2j", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"9j", 8, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"9jk", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"G9k", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"5Gk", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"+", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"2+", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"G2-", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"3_", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"2dd", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"9dd", 1, 1, "", ""},
    {"dj", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"dk", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"jdk", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"jdj", 4, 1, "int a() {~  one;~  two;~}~end", "1-3"},
    {"jjdk", 4, 1, "int a() {~  one;~  two;~}~end", "1-3"},
    {"yy2jp", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~int a() {~  one;~  two;~}~end",
        "1-3 5-6"},
    {">>", 1, 1, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end", NULL},
    {"2>>", 1, 1, "\tint a() {~\t  one;~\t  two;~\t}~int b() {~  two;~}~end", NULL},
    {"gUU", 1, 1, "INT A() {~  ONE;~  TWO;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"2gUU", 1, 1, "INT A() {~  ONE;~  TWO;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"ccx<Esc>", 1, 1, "x~}~int b() {~  two;~}~end", "3-4"},
    {"Sx<Esc>", 1, 1, "x~}~int b() {~  two;~}~end", "3-4"},
    {"ox<Esc>", 4, 1, "int a() {~  one;~  two;~x~}~int b() {~  two;~}~end", "1-3 6-7"},
    {"Ox<Esc>", 1, 1, "x~int a() {~  one;~  two;~}~int b() {~  two;~}~end", "2-4 6-7"},
    {"jjox<Esc>", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~x~}~end", "1-3 5-6"},
    {"jjOx<Esc>", 5, 1, "int a() {~  one;~  two;~}~x~int b() {~  two;~}~end", "1-3 6-7"},
    {"yyP", 1, 1, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end",
        "4-6 8-9"},
    {"yyp", 4, 1, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end",
        "1-3 8-9"},
    {"jyyjp", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~}~end", "1-3 5-6"},
    {"jyyjP", 5, 1, "int a() {~  one;~  two;~}~}~int b() {~  two;~}~end", "1-3 6-7"},
    {"jyyjgp", 8, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~}~end", "1-3 5-6"},
    {"yyjj]p", 7, 3,
        "int a() {~  one;~  two;~}~int b() {~  two;~  int a() {~    one;~    two;~}~end",
        "1-3 5-6"},
    {"Vy", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"Vjy", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"Vjd", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"Vjjd", 1, 1, "}~end", NULL},
    {"jVkd", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"V9jd", 1, 1, "", ""},
    {"V>", 1, 1, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end", NULL},
    {"Vjo<Esc>", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"VjjkkyP", 1, 1, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end",
        NULL},
    {"Vcx<Esc>", 1, 1, "x~}~int b() {~  two;~}~end", "3-4"},
    {"VyjjVp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~}~end", NULL},
    {"Vyjp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~int b() {~  two;~}~end",
        "1-3 8-9"},
    {"jjVkyP", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~int b() {~  two;~}~end", NULL},
    {"dG", 1, 1, "", ""},
    {"dgg", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"Gdgg", 1, 1, "", ""},
    {"jdG", 1, 1, "int a() {~  one;~  two;", "1-3"},
    {"d2j", 1, 1, "}~end", ""},
    {"2ddu", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", NULL},
    {"ddu", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "5-6"},
    {"ddjj.", 4, 1, "}~int b() {~  two;~end", "2-3"},
    {"ddj.", 2, 1, "}~}~end", ""},
    {"VdVd", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"Yjp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~int b() {~  two;~}~end", NULL},
    {"jVd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end", "1-3 4-5"},
    {"jVjd", 4, 1, "int a() {~  one;~  two;~}~end", NULL},
    {"jddP", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"jjddP", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3"},
    {"2ddp", 3, 1, "int b() {~  two;~int a() {~  one;~  two;~}~}~end", "1-2"},
    {"ddGp", 6, 1, "}~int b() {~  two;~}~end~int a() {~  one;~  two;", "2-3"},
    {"YGp", 9, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;", NULL},
    {"jddjp", 7, 1, "int a() {~  one;~  two;~int b() {~  two;~}~}~end", "1-3 4-5"},
    {"9j3k", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"d_", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"d+", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"jd-", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"jy-P", 1, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~}~int b() {~  two;~}~end",
        "5-7 9-10"},
    {"yjjp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~}~int b() {~  two;~}~end",
        "1-3 9-10"},
    {"<C-n>dd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end", "1-3 4-5"},
    {"jj<C-p>dd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end", "1-3 4-5"},
    {"jjj5kdd", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"dVl", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"dVjp", 3, 1, "int b() {~  two;~int a() {~  one;~  two;~}~}~end", "1-2"},
    {"V2jd", 1, 1, "}~end", NULL},
    {"VjVd", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"yVl", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"V<Esc>dd", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"Vj<Esc>dd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end", "1-3 4-5"},
    {"jVj<Esc>kdd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end", "1-3 4-5"},
    {"Vj:d<CR>", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"Vjygvd", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"VydGu", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", ""},
    {"Vjkd", 1, 1, "}~int b() {~  two;~}~end", NULL},
    // A line of a closed fold in a range of `:` is all of the fold.
    {":2d<CR>", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {":2,3d<CR>", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {":3,4d<CR>", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {":4,5d<CR>", 4, 1, "int a() {~  one;~  two;~}~end", "1-3"},
    {"j:.,+1d<CR>", 4, 1, "int a() {~  one;~  two;~}~end", "1-3"},
    {":.,.+1d<CR>", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {"2:d<CR>", 1, 1, "int b() {~  two;~}~end", "1-2"},
    {":3d 2<CR>", 3, 1, "int a() {~  one;~int b() {~  two;~}~end", NULL},
    {":2y<CR>Gp", 9, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;",
        "1-3 5-6"},
    {":2><CR>", 3, 4, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end", "5-6"},
    {":2,2><CR>", 3, 4, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end", "5-6"},
    {":2j<CR>", 1, 1, "int a() { one; two;~}~int b() {~  two;~}~end", "3-4"},
    {":2m$<CR>", 8, 1, "}~int b() {~  two;~}~end~int a() {~  one;~  two;", NULL},
    {":2t$<CR>", 11, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;",
        "1-3 5-6"},
    {":5t3<CR>", 5, 1, "int a() {~  one;~  two;~int b() {~  two;~}~int b() {~  two;~}~end",
        "1-3 7-8"},
    {":2s/$/x/<CR>", 3, 3, "int a() {x~  one;x~  two;x~}~int b() {~  two;~}~end", NULL},
    {":s/$/x/<CR>", 3, 3, "int a() {x~  one;x~  two;x~}~int b() {~  two;~}~end", NULL},
    {":2s/$/x/ 2<CR>", 4, 1, "int a() {~  one;~  two;x~}x~int b() {~  two;~}~end", "1-3 5-6"},
    {":2g/n/s/$/x/<CR>", 2, 3, "int a() {x~  one;x~  two;~}~int b() {~  two;~}~end", NULL},
    {":g/one/d<CR>", 2, 3, "int a() {~  two;~}~int b() {~  two;~}~end", NULL},
    {":2normal Ax<CR>", 2, 7, "int a() {~  one;x~  two;~}~int b() {~  two;~}~end", "5-6"},
    {":2,2normal Ax<CR>", 3, 7, "int a() {x~  one;x~  two;x~}~int b() {~  two;~}~end", "5-6"},
    {":2sort!<CR>", 1, 1, "int a() {~  two;~  one;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {":%s/$/x/<CR>", 8, 1, "int a() {x~  one;x~  two;x~}x~int b() {x~  two;x~}x~endx", "1-3 5-6"},
    {":2m2<CR>", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"3ox<Esc>", 6, 1, "int a() {~  one;~  two;~x~x~x~}~int b() {~  two;~}~end", "1-3 8-9"},
    {"ox<Esc>u", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"ox<Esc>u<C-r>", 4, 1, "int a() {~  one;~  two;~x~}~int b() {~  two;~}~end", "1-3 6-7"},
    {"ox<Esc>.", 5, 1, "int a() {~  one;~  two;~x~x~}~int b() {~  two;~}~end", "1-3 7-8"},
    {"yypu", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"yy2p", 4, 1,
        "int a() {~  one;~  two;~int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  "
        "two;~}~end",
        "1-3 11-12"},
    {"yyp.", 5, 1,
        "int a() {~  one;~  two;~int a() {~int a() {~  one;~  two;~  one;~  two;~}~int b() {~  "
        "two;~}~end",
        "1-3 11-12"},
    {"yygp", 7, 1, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end",
        "1-3 8-9"},
    {"jjyyp", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~int b() {~  two;~}~end", "1-3 5-6"},
    {"Vypdd", 4, 1, "int a() {~  one;~  two;~  one;~  two;~}~int b() {~  two;~}~end", "1-3 7-8"},
    {"yyp:put<CR>", 7, 3,
        "int a() {~  one;~  two;~int a() {~int a() {~  one;~  two;~  one;~  two;~}~int b() {~  "
        "two;~}~end",
        "1-3 11-12"},
    {"yy:put<CR>", 6, 3, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end",
        "1-3 8-9"},
    {"yy:2put<CR>", 6, 3,
        "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 8-9"},
    {":5m3<CR>", 5, 1, "int a() {~  one;~  two;~int b() {~  two;~}~}~end", NULL},
    {":8t3<CR>", 4, 1, "int a() {~  one;~  two;~end~}~int b() {~  two;~}~end", "1-3 6-7"},
    {":8t6<CR>", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~end~}~end", "1-3 5-6"},
    {":8m6<CR>", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~end~}", "1-3 5-6"},
    {"Gyykkp", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~end~}~end", "1-3 5-6"},
    {"Gyykpk", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~end", "1-3 5-6"},
    {"yyj]p", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~int b() {~  two;~}~end",
        "1-3 8-9"},
    {"oa<CR>b<Esc>", 5, 1, "int a() {~  one;~  two;~a~b~}~int b() {~  two;~}~end", "1-3 7-8"},
    {"Gyykkkp", 5, 1, "int a() {~  one;~  two;~}~end~int b() {~  two;~}~end", "1-3 6-7"},
    {"o<Esc>", 4, 1, "int a() {~  one;~  two;~~}~int b() {~  two;~}~end", "1-3 6-7"},
    {"yy3p", 4, 1,
        "int a() {~  one;~  two;~int a() {~  one;~  two;~int a() {~  one;~  two;~int a() {~  one;~ "
        " two;~}~int b() {~  two;~}~end",
        "1-3 14-15"},
    {"Gddkp", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~end~}", "1-3 5-6"},
    {"jjGddp", 8, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"yyppp", 6, 1,
        "int a() {~  one;~  two;~int a() {~int a() {~int a() {~  one;~  two;~  one;~  two;~  one;~ "
        " two;~}~int b() {~  two;~}~end",
        "1-3 14-15"},
    {"Gylggp", 1, 2, "ient a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"jyygg]p", 4, 3, "int a() {~  one;~  two;~  }~}~int b() {~  two;~}~end", "1-3 6-7"},
    {":1,3y<CR>jp", 5, 1,
        "int a() {~  one;~  two;~}~int a() {~  one;~  two;~int b() {~  two;~}~end", "1-3 8-9"},
    {"qaox<Esc>q@a", 5, 1, "int a() {~  one;~  two;~x~x~}~int b() {~  two;~}~end", "1-3 7-8"},
    {"ox<C-u>y<Esc>", 4, 1, "int a() {~  one;~  two;~y~}~int b() {~  two;~}~end", "1-3 6-7"},
    {"o<BS><Esc>", 3, 6, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", NULL},
    // The cursor is at the first line of a fold, as Neovim leaves it when it paints.
    {"2H", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"3H", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"4H", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"9H", 8, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"2L", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"3L", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"4L", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"5L", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"9L", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end", "1-3 5-6"},
    {"Gd2H", 1, 1, "int a() {~  one;~  two;", "1-3"},
    {"Gd3H", 4, 1, "int a() {~  one;~  two;~}", "1-3"},
    {"Gd9H", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}", "1-3 5-6"},
    {"d2L", 1, 1, "end", ""},
    {"d3L", 1, 1, "}~end", ""},
    {"d9L", 1, 1, "}~int b() {~  two;~}~end", "2-3"},
    {"jd2L", 4, 1, "int a() {~  one;~  two;~end", "1-3"},
    {"jjd2H", 4, 1, "int a() {~  one;~  two;~}~end", "1-3"},
    {"jjy2LGp", 9, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int b() {~  two;~}",
        "1-3 5-6"},
    {"2Hix<Esc>", 4, 1, "int a() {~  one;~  two;~x}~int b() {~  two;~}~end", "1-3 5-6"},
    {"GV2Hd", 1, 1, "int a() {~  one;~  two;", "1-3"},
};

typedef struct fold_world {
    vim_world world;
    blk_document_indents *indents;
    blk_folds *folds; // NULL if the app hides the lines.
    bool are_made;
} fold_world;

static void folds_settle(blk_folds *folds) {
    uint32_t state = BLK_FOLDS_MORE;
    for (uint32_t step = 0; step < 100 && state == BLK_FOLDS_MORE; step += 1) {
        TEST_CHECK(blk_folds_step(folds, &state) == BLK_OK);
    }
    TEST_CHECK(state != BLK_FOLDS_MORE);
}

static void folds_open(fold_world *self, bool are_made) {
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = app_allocator(&self->world.memory),
        .document = self->world.document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, self->indents) == BLK_OK);
    const blk_folds_options options = {.size = sizeof(options),
        .limit = 100,
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
    TEST_CHECK(blk_folds_create(&options, &self->folds) == BLK_OK);
    folds_settle(self->folds);
    if (are_made) {
        static const blk_fold_saved made[] = {
            {.start_line = 0, .end_line = 2, .source = BLK_FOLD_MADE, .is_collapsed = 1},
            {.start_line = 4, .end_line = 5, .source = BLK_FOLD_MADE, .is_collapsed = 1}};
        TEST_CHECK(blk_folds_restore(self->folds, made, 2, 0) == BLK_OK);
        return;
    }
    const blk_folds_command all = {.size = sizeof(all), .kind = BLK_FOLDS_DO_FOLD_ALL};
    TEST_CHECK(blk_folds_do(self->folds, &all) == BLK_OK);
}

typedef enum fold_kind {
    FOLD_HIDDEN, // The app hides the lines.
    FOLD_FOUND,  // By the indentation, and folded.
    FOLD_MADE,   // By hand, as with `zf`.
} fold_kind;

static void fold_open(fold_world *self, fold_kind kind) {
    *self = (fold_world){.are_made = kind == FOLD_MADE};
    vim_world_open(&self->world, vim_piece(LINES), 0, (vim_world_size){.columns = 40, .rows = 10});
    TEST_CHECK(vim_world_command(&self->world, "set noautoindent") == BLK_OK);
    if (kind != FOLD_HIDDEN) {
        folds_open(self, kind == FOLD_MADE);
    } else {
        TEST_CHECK(blk_view_lines_hide(self->world.view, 1, 2) == BLK_OK);
        TEST_CHECK(blk_view_lines_hide(self->world.view, 5, 1) == BLK_OK);
    }
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(self->world.view, &info) == BLK_OK);
    TEST_CHECK(info.rows_count == 5);
}

static void fold_close(fold_world *self) {
    if (self->folds != NULL) {
        blk_folds_destroy(self->folds);
        TEST_CHECK(blk_editor_indents_set(self->world.editor, NULL) == BLK_OK);
        blk_document_indents_destroy(self->indents);
    }
    vim_world_close(&self->world);
}

/// One by one. After each key the app finds the folds again, and opens the ones that have the
/// cursor.
static void fold_type(fold_world *self, const char *keys) {
    for (const char *at = keys; *at != 0;) {
        const char *end = *at == '<' && at[1] >= 'A' ? strchr(at, '>') : NULL;
        const size_t size = end == NULL ? 1U : (size_t)(end - at) + 1U;
        char key[16] = {0};
        TEST_CHECK(size < sizeof(key));
        (void)memcpy(key, at, size);
        TEST_CHECK(vim_world_keys(&self->world, strcmp(key, "<") == 0 ? "<lt>" : key) == BLK_OK);
        at += size;
        if (self->folds == NULL) continue;
        folds_settle(self->folds);
        const blk_result revealed = blk_folds_reveal(self->folds);
        TEST_CHECK(revealed == BLK_OK || revealed == BLK_NOTHING_TO_DO);
    }
}

/// The lines of the closed folds, as `1-3 5-6`. No line of these texts takes two rows.
static void fold_closed(const fold_world *self, char *closed, size_t room) {
    const blk_text *now = blk_document_text(self->world.document);
    const uint64_t lines = blk_text_end(now).line + 1U;
    uint32_t row = UINT32_MAX;
    uint32_t first = 0;
    size_t size = 0;
    closed[0] = 0;
    for (uint32_t line = 0; line <= lines; line += 1) {
        uint64_t start = 0;
        uint64_t end = 0;
        blk_view_box box = {.size = sizeof(box), .row = UINT32_MAX - 1U};
        if (line < lines) {
            TEST_CHECK(blk_text_line(now, line, &start, &end) == BLK_OK);
            TEST_CHECK(blk_view_box_get(self->world.view, start, 0, &box) == BLK_OK);
        }
        if (box.row == row) continue;
        if (line > first + 1U) {
            const char *between = size == 0 ? "" : " ";
            size += (size_t)snprintf(
                closed + size, room - size, "%s%u-%u", between, first + 1U, line);
            TEST_CHECK(size < room);
        }
        row = box.row;
        first = line;
    }
}

/// Whether it is as in Vim. If not, it says how it is.
static bool fold_is_as(fold_world *self, const fold_case *wanted) {
    char text[256];
    blk_place place = {0};
    uint64_t start = 0;
    uint64_t end = 0;
    const uint32_t size = vim_world_text(&self->world, text, sizeof(text));
    for (uint32_t at = 0; at < size; at += 1) {
        if (text[at] == '\n') text[at] = '~';
    }
    const uint64_t cursor = vim_world_state(&self->world).cursor;
    const blk_text *now = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_place(now, cursor, &place) == BLK_OK);
    TEST_CHECK(blk_text_line(now, place.line, &start, &end) == BLK_OK);
    const uint32_t line = (uint32_t)place.line + 1U;
    const uint32_t column = (uint32_t)(cursor - start) + 1U;
    char closed[64];
    fold_closed(self, closed, sizeof(closed));
    const bool is_text = strcmp(text, wanted->text) == 0;
    // The indentation finds other folds than a person in a text that changed.
    const bool is_closed = !self->are_made || wanted->closed == NULL ||
                           strcmp(closed, wanted->closed) == 0;
    if (line == wanted->line && column == wanted->column && is_text && is_closed) return true;
    (void)printf("%s: %u,%u %s [%s] and not [%s]\n", wanted->keys, line, column, text, closed,
        wanted->closed == NULL ? "" : wanted->closed);
    return false;
}

static void check_all(fold_kind kind) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(cases_of_vim) / sizeof(cases_of_vim[0]); index += 1) {
        fold_world self;
        fold_open(&self, kind);
        fold_type(&self, cases_of_vim[index].keys);
        if (!fold_is_as(&self, &cases_of_vim[index])) wrong += 1;
        fold_close(&self);
    }
    TEST_CHECK(wrong == 0);
}

static void what_the_app_hides_is_one_line(void) {
    check_all(FOLD_HIDDEN);
}

static void a_fold_is_one_line(void) {
    check_all(FOLD_FOUND);
}

static void a_fold_made_by_hand_is_one_line(void) {
    check_all(FOLD_MADE);
}

#define SHOWN_MAX 12U // Lines that are seen, in a screen of 14.
#define HIDDEN_MAX 3U // After each one of them.

/// The same keys over a text with folds, and over one that has only the lines that are seen.
typedef struct both_texts {
    vim_world folded;
    vim_world plain;
    char texts[2][256];
    uint32_t hidden[SHOWN_MAX]; // After each line that is seen.
    uint32_t shown;
} both_texts;

/// The lines that are left of the text with folds have to be the ones of the other one, each one
/// with what is hidden after it.
static void both_check(both_texts *self, const char *keys) {
    char left[256];
    char wanted[256] = "";
    size_t size = 0;
    const uint32_t bytes = vim_world_text(&self->plain, left, sizeof(left));
    const uint64_t cursor = vim_world_state(&self->plain).cursor;
    uint64_t wanted_cursor = 0;
    for (uint32_t at = 0; at < bytes;) {
        const uint32_t line = (uint32_t)(left[at] - 'a');
        TEST_CHECK(line < self->shown);
        if (at <= cursor) wanted_cursor = size;
        for (uint32_t one = 0; one <= self->hidden[line]; one += 1) {
            size += (size_t)snprintf(&wanted[size], sizeof(wanted) - size, "%s%c%u",
                size == 0 ? "" : "\n", left[at], one);
            if (one == 0 && at <= cursor) wanted_cursor = size - 2U;
        }
        while (at < bytes && left[at] != '\n') at += 1;
        at += 1;
    }
    char text[256];
    (void)vim_world_text(&self->folded, text, sizeof(text));
    const uint64_t place = vim_world_state(&self->folded).cursor;
    const bool is_same = strcmp(text, wanted) == 0 && place == wanted_cursor;
    if (!is_same) {
        (void)printf("%s over [%s]: [%s] at %llu, and not [%s] at %llu\n", keys, self->texts[0],
            text, (unsigned long long)place, wanted, (unsigned long long)wanted_cursor);
    }
    TEST_CHECK(is_same);
}

/// Lines of one letter and a number, some of them with others that are hidden after them.
static void both_open(both_texts *self, test_random *random) {
    size_t sizes[2] = {0};
    *self = (both_texts){.shown = 2U + (test_random_next(random) % (SHOWN_MAX - 1U))};
    for (uint32_t line = 0; line < self->shown; line += 1) {
        const bool has_fold = test_random_next(random) % 3U == 0;
        if (has_fold) self->hidden[line] = 1U + (test_random_next(random) % HIDDEN_MAX);
        for (uint32_t one = 0; one <= self->hidden[line]; one += 1) {
            for (uint32_t text = 0; text < (one == 0 ? 2U : 1U); text += 1) {
                sizes[text] += (size_t)snprintf(&self->texts[text][sizes[text]],
                    sizeof(self->texts[text]) - sizes[text], "%s%c%u", sizes[text] == 0 ? "" : "\n",
                    (char)('a' + (char)line), one);
            }
        }
    }
    const vim_world_size size = {.columns = 40, .rows = SHOWN_MAX + 2U};
    vim_world_open(&self->folded, vim_piece(self->texts[0]), 0, size);
    vim_world_open(&self->plain, vim_piece(self->texts[1]), 0, size);
    uint32_t first = 0;
    for (uint32_t line = 0; line < self->shown; line += 1) {
        const uint32_t hidden = self->hidden[line];
        if (hidden > 0) {
            TEST_CHECK(blk_view_lines_hide(self->folded.view, first + 1U, hidden) == BLK_OK);
        }
        first += 1U + hidden;
    }
}

/// What goes by lines counts each closed fold as one, whatever the motion is (#827).
static void a_count_goes_over_folds_as_over_lines(void) {
    static const char *const moves[] = {
        "H", "L", "H", "L", "j", "k", "+", "-", "_", "<CR>", "<C-n>", "<C-p>"};
    static const char *const before[] = {"", "d", "", "d", "dV", "V", "yyd"};
    test_random random = {.state = 827};
    for (uint32_t run = 0; run < 600; run += 1) {
        static both_texts self;
        both_open(&self, &random);
        // It goes there once the folds are made, so that both screens start at the first line.
        const uint32_t start = test_random_next(&random) % self.shown;
        for (uint32_t line = 0; line < start; line += 1) {
            TEST_CHECK(vim_world_keys(&self.plain, "j") == BLK_OK);
            TEST_CHECK(vim_world_keys(&self.folded, "j") == BLK_OK);
        }
        char keys[32];
        const char *op = before[test_random_next(&random) % (sizeof(before) / sizeof(before[0]))];
        const char *move = moves[test_random_next(&random) % (sizeof(moves) / sizeof(moves[0]))];
        const uint32_t count = 1U + (test_random_next(&random) % (SHOWN_MAX + 2U));
        (void)snprintf(keys, sizeof(keys), "%s%u%s%s", op, count, move, op[0] == 'V' ? "d" : "");
        const blk_result done = vim_world_keys(&self.plain, keys);
        TEST_CHECK(vim_world_keys(&self.folded, keys) == done);
        both_check(&self, keys);
        vim_world_close(&self.folded);
        vim_world_close(&self.plain);
    }
}

/// Until the app says how wide a letter is, nobody knows which lines have a row. Then each one is
/// alone: `dd` takes one line, and `j` goes to the next one.
static void what_is_not_known_is_not_folded(void) {
    static const char *const keys[] = {"30Gdd", "30GVd", "29Gjdd", "31Gkdd", "28G2jdd", "29GjVd"};
    enum { LINES_COUNT = 40 };
    for (uint32_t run = 0; run < sizeof(keys) / sizeof(keys[0]); run += 1) {
        char text[(LINES_COUNT * 2) + 1];
        for (uint32_t line = 0; line < LINES_COUNT; line += 1) {
            (void)memcpy(text + ((size_t)line * 2U), "a\n", 3);
        }
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 40, .rows = 10});
        blk_view_settings settings = vim_world_settings(40, 10);
        settings.flags |= BLK_VIEW_MEASURES_LETTERS;
        TEST_CHECK(blk_view_settings_set(world.view, &settings) == BLK_OK);
        TEST_CHECK(blk_view_lines_hide(world.view, 28, 8) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, keys[run]) == BLK_OK);
        text[(LINES_COUNT * 2) - 2] = 0;
        vim_world_check(&world, text, 58);
        vim_world_close(&world);
    }
}

/// `:w` of a line of a closed fold asks the app for the fold. A command that the app made only has
/// it if two lines are said, as in Vim.
static void a_command_of_the_app_has_all_of_the_fold(void) {
    static const struct {
        const char *line;
        uint32_t first;
        uint32_t last;
    } cases[] = {{"2w x", 0, 2}, {"w x", 0, 7}, {"4w x", 3, 3}, {"4,5w x", 3, 5}, {"Own", 0, 0},
        {"2Own", 1, 1}, {"2,2Own", 0, 2}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        fold_world self;
        blk_vim_event event = {.size = sizeof(event)};
        fold_open(&self, FOLD_HIDDEN);
        TEST_CHECK(blk_vim_command_define(
                       self.world.vim, vim_piece("Own"), 3, BLK_VIM_COMMAND_RANGE) == BLK_OK);
        TEST_CHECK(vim_world_command(&self.world, cases[index].line) == BLK_OK);
        while (event.kind != BLK_VIM_EVENT_REQUEST) {
            TEST_CHECK(blk_vim_event_next(self.world.vim, &event) == BLK_OK);
        }
        TEST_CHECK(event.request == BLK_VIM_REQUEST_COMMAND);
        TEST_CHECK(event.line_first == cases[index].first);
        TEST_CHECK(event.line_last == cases[index].last);
        fold_close(&self);
    }
}

/// CTRL-E and CTRL-Y go over a closed fold in one step, and the cursor is never inside of it. The
/// answers are of Neovim 0.13, in a window of 10 rows with a number in each line.
static void a_scroll_goes_over_a_fold(void) {
    static const struct {
        uint32_t lines;
        uint32_t first; // The lines of the fold, from one.
        uint32_t last;
        uint32_t scroll_off;
        const char *keys;
        uint32_t line;
    } cases[] = {
        {15, 1, 3, 0, "<C-e>", 4},
        {15, 1, 3, 0, "2<C-e>", 5},
        {15, 1, 3, 0, "9<C-e>", 12},
        {15, 1, 3, 0, "5<C-e><C-y>", 8},
        {15, 1, 3, 0, "5<C-e>2<C-y>", 8},
        {15, 1, 3, 0, "5<C-e>9<C-y>H", 1},
        {40, 4, 9, 0, "3Gzt2<C-e>", 10},
        {40, 4, 9, 0, "3Gzt<C-e>", 4},
        {40, 4, 9, 0, "3Gzt<C-e><C-e>", 10},
        {40, 5, 20, 0, "9<C-e>H", 25},
        {40, 5, 20, 0, "21Gzt2<C-y>H", 4},
        {40, 5, 20, 0, "21Gzt<C-y>H", 5},
        {40, 5, 20, 0, "21Gzt<C-y><C-y>H", 4},
        {40, 5, 20, 0, "30Gzt9<C-y>H", 21},
        {40, 5, 20, 0, "30Gzt9<C-y>L", 30},
        {40, 5, 20, 0, "30Gzt99<C-y>", 25},
        {40, 5, 20, 0, "99<C-e>", 40},
        {40, 5, 20, 2, "3<C-e>", 21},
        {40, 5, 20, 2, "9<C-e>", 27},
        {40, 5, 20, 2, "30Gzt9<C-y>", 26},
        {40, 5, 20, 2, "25Gzt5<C-y>H", 5},
        {40, 30, 40, 0, "99<C-e>", 30},
        {40, 30, 40, 0, "25<C-e>", 26},
        {40, 30, 40, 0, "99<C-e><C-y>H", 29},
        {40, 30, 40, 3, "99<C-e>", 30},
        {40, 5, 20, 20, "<C-e>", 21},
        {40, 5, 20, 20, "G<C-y>", 34},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        char text[256];
        uint32_t starts[64];
        uint32_t size = 0;
        for (uint32_t line = 1; line <= cases[index].lines; line += 1) {
            starts[line] = size;
            const char *end = line == cases[index].lines ? "" : "\n";
            size += (uint32_t)snprintf(text + size, sizeof(text) - size, "%u%s", line, end);
        }
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 20, .rows = 10});
        const uint32_t hidden = cases[index].last - cases[index].first;
        TEST_CHECK(blk_view_lines_hide(world.view, cases[index].first, hidden) == BLK_OK);
        char option[32];
        (void)snprintf(option, sizeof(option), "set so=%u", cases[index].scroll_off);
        TEST_CHECK(vim_world_command(&world, option) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        const uint32_t cursor = (uint32_t)vim_world_state(&world).cursor;
        if (cursor != starts[cases[index].line]) {
            (void)fprintf(stderr, "%u: %s so=%u is at byte %u and not in line %u\n", index,
                cases[index].keys, cases[index].scroll_off, cursor, cases[index].line);
        }
        TEST_CHECK(cursor == starts[cases[index].line]);
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(what_the_app_hides_is_one_line),
        TEST_CASE(a_fold_is_one_line), TEST_CASE(a_fold_made_by_hand_is_one_line),
        TEST_CASE(a_count_goes_over_folds_as_over_lines),
        TEST_CASE(what_is_not_known_is_not_folded), TEST_CASE(a_scroll_goes_over_a_fold),
        TEST_CASE(a_command_of_the_app_has_all_of_the_fold)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
