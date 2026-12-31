// `'textwidth'` and `'formatoptions'`, row by row, as Neovim 0.13 does them.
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
typedef struct width_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
    const char *says;
} width_row;

static bool row_is_right(const width_row *row, const blk_vim_state *state, const char *after) {
    if (strcmp(after, row->after) != 0 || state->cursor != row->cursor) return false;
    if (row->says == NULL) return state->message_level != BLK_VIM_FAILS;
    const size_t size = strlen(row->says);
    return state->message.text_bytes >= size && memcmp(state->message.text, row->says, size) == 0;
}

static void check_rows(const width_row *rows, uint32_t count) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const width_row *row = &rows[index];
        char after[TEXT_BYTES];
        vim_world world;
        vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
        (void)vim_world_command(&world, "set commentstring=//\\ %s");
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

static void lines_are_broken_while_they_are_typed(void) {
    static const width_row rows[] = {
        {"aaa bbb", ":set tw=10<CR>Accc ddd<Esc>", "aaa bbbccc\nddd", 13, NULL},
        {"aaa bbb", ":set tw=7<CR>Ac<Esc>", "aaa\nbbbc", 7, NULL},
        {"aaaaaaa", ":set tw=7<CR>A x<Esc>", "aaaaaaa\nx", 8, NULL},
        {"aaaaaaa", ":set tw=7<CR>A    x<Esc>", "aaaaaaa\nx", 8, NULL},
        {"aaaaaaa", ":set tw=7<CR>A <Esc>", "aaaaaaa ", 7, NULL},
        {"aaa", ":set tw=7<CR>A bbbbbbbbbbbb cc<Esc>", "aaa\nbbbbbbbbbbbb\ncc", 18, NULL},
        {"aaaaaaaaaaaa", ":set tw=7<CR>Ab<Esc>", "aaaaaaaaaaaab", 12, NULL},
        {"    aaa bbb", ":set tw=10<CR>A ccc<Esc>", "    aaa\n    bbb\n    ccc", 22, NULL},
        {"\taaa bbb", ":set tw=14<CR>A ccc<Esc>", "\taaa\n\tbbb\n\tccc", 13, NULL},
        {"\taaa bbb", ":set tw=14 et<CR>A ccc<Esc>", "\taaa\n        bbb\n        ccc", 27, NULL},
        {"\taaa bbb", ":set tw=14 noai<CR>A ccc<Esc>", "\taaa\nbbb ccc", 11, NULL},
        {"    aaaaaaaaaaaa", ":set tw=7<CR>Ab<Esc>", "    aaaaaaaaaaaab", 16, NULL},
        {"aaa bbb", ":set tw=10 fo=c<CR>A cccc<Esc>", "aaa bbb cccc", 11, NULL},
        {"aaa bbb cc dd ee ff", ":set tw=7<CR>Ax<Esc>", "aaa bbb\ncc dd\nee ffx", 19, NULL},
        {"aaa bbb cc dd ee ff", ":set tw=7 fo+=l<CR>Ax<Esc>", "aaa bbb cc dd ee ffx", 19, NULL},
        {"aaa bbb cc dd ee ff", ":set tw=7 fo+=l<CR>Ax<CR>one two three<Esc>",
            "aaa bbb cc dd ee ffx\none two\nthree", 33, NULL},
        {"aaa bbb", ":set tw=7 fo+=l<CR>A cc<Esc>", "aaa bbb\ncc", 9, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<BS><BS><BS><BS><Esc>", "aaa bbb", 6, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<C-u>x<Esc>", "aaa bbb\nx", 8, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<C-w>x<Esc>", "aaa bbb\nx", 8, NULL},
        {"aaa bbb", ":set tw=7<CR>Accc<C-u>x<Esc>", "aaa\nx", 4, NULL},
        {"aaa bbb", ":set tw=7<CR>Accc<C-w>x<Esc>", "aaa\nx", 4, NULL},
        {"aaa bbb", ":set tw=7<CR>Accc<C-w><C-w>x<Esc>", "aaax", 3, NULL},
        {"日本 日本", ":set tw=9<CR>A日<Esc>", "日本\n日本日", 13, NULL},
        {"日本 日本", ":set tw=10<CR>A日<Esc>", "日本\n日本日", 13, NULL},
        {"日本 日本", ":set tw=11<CR>A日<Esc>", "日本 日本日", 13, NULL},
        {"日本日 本", ":set tw=6<CR>A本<Esc>", "日本日\n本本", 13, NULL},
        {"aaa bbb\nccc ddd", ":set tw=7<CR>$<C-v>jAxx<Esc>", "aaa\nbbbxx\nccc ddd", 8, NULL},
        {"aaa bbb\nccc ddd", ":set tw=7<CR><C-v>jIxx<Esc>", "xxaaa bbb\nxxccc ddd", 0, NULL},
        {"aaa bbb\nccc ddd", ":set tw=7<CR>w<C-v>jcxxxx<Esc>", "aaa\nxxxxbb\nccc dd", 7, NULL},
        {"aaa bbb", ":set tw=7<CR>A<C-v>065<Esc>", "aaa\nbbbA", 7, NULL},
        {"aaa bbb", ":set tw=7<CR>A<C-v>032x<Esc>", "aaa bbb\nx", 8, NULL},
    };
    CHECK_ROWS(rows);
}

static void lines_are_broken_while_they_are_typed_2(void) {
    static const width_row rows[] = {
        {"aaa bbb", ":set tw=7<CR>A<Tab>x<Esc>", "aaa bbb\nx", 8, NULL},
        {"aaa bbb", ":set tw=7 et sw=2<CR>A<Tab>x<Esc>", "aaa bbb\nx", 8, NULL},
        {"aaa bbb", ":set tw=7<CR>A<CR>ccc ddd eee<Esc>", "aaa bbb\nccc ddd\neee", 18, NULL},
        {"aaa bbb\nccc ddd eee", ":set tw=5<CR>jyyk:put<CR>", "aaa bbb\nccc ddd eee\nccc ddd eee",
            8, NULL},
        {"aaa bbb", ":set tw=7<CR>otwo three four<Esc>", "aaa bbb\ntwo\nthree\nfour", 21, NULL},
        {"aaa bbb", ":set tw=7<CR>Otwo three four<Esc>", "two\nthree\nfour\naaa bbb", 13, NULL},
        {"aaa  bbb", ":set tw=7<CR>fbix<Esc>", "aaa  xbbb", 5, NULL},
        {"aaa  bbb", ":set tw=4<CR>llllix<Esc>", "aaa\nxbbb", 4, NULL},
        {"aaa  bbb", ":set tw=4 noai<CR>llllix<Esc>", "aaa\nx bbb", 4, NULL},
        {"aaa   bbb", ":set tw=4 noai<CR>llllix<Esc>", "aaa\nx  bbb", 4, NULL},
        {"aaa   bbb", ":set tw=4<CR>llllix<Esc>", "aaa\nxbbb", 4, NULL},
        {"aaa\tbbb", ":set tw=10<CR>Ax<Esc>", "aaa\nbbbx", 7, NULL},
        {"aaa\tbbb ccc", ":set tw=5<CR>Ax<Esc>", "aaa\nbbb\ncccx", 11, NULL},
        {"aaa bbb", ":set tw=1<CR>A c d<Esc>", "aaa\nbbb\nc\nd", 10, NULL},
        {"a", ":set tw=1<CR>Abcd e<Esc>", "abcd\ne", 5, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<Esc>j", "aaa bbb\nccc", 10, NULL},
        {"aaa bbb", ":set tw=7<CR>A (x<Esc>", "aaa bbb\n(x", 9, NULL},
        {"aaa bbb", ":set tw=7 noai<CR>A ccc ddd<Esc>", "aaa bbb\nccc ddd", 14, NULL},
        {"aaa. bbb", ":set tw=7<CR>Axx<Esc>", "aaa.\nbbbxx", 9, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<Esc>:set tw?<CR>", "aaa bbb\nccc", 10, NULL},
        {"aaa bbb", ":set tw=7<CR>A c<C-o>:set tw=20<CR>dd eee ff<Esc>", "aaa bbb\ncdd eee ff", 17,
            NULL},
        {"aaa bbb ccc ddd", ":set tw=7<CR>A <Esc>", "aaa bbb ccc ddd ", 15, NULL},
        {"aaa bbb ccc ddd", ":set tw=7<CR>A  <Esc>ax<Esc>", "aaa bbb\nccc ddd\nx", 16, NULL},
        {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa bbb", ":set tw=7<CR>Ax<Esc>",
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nbbbx", 59, NULL},
        {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa bbb", ":set tw=7<CR>Ax<Esc>",
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nbbbx", 64, NULL},
        {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa bbb ccc",
            ":set tw=7<CR>Ax<Esc>",
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nbbb\ncccx",
            79, NULL},
        {"aaa bbb ccc ddd eee fff ggg hhh iii jjj kkk lll mmm nnn ooo ppp qqq rrr",
            ":set tw=7<CR>Ax<Esc>",
            "aaa bbb\nccc ddd\neee fff\nggg hhh\niii jjj\nkkk lll\nmmm nnn\nooo ppp\nqqq\nrrrx", 71,
            NULL},
        {"aaaaaaaaaaaaaaa bbb ccc", ":set tw=1<CR>Ax<Esc>", "aaaaaaaaaaaaaaa\nbbb\ncccx", 23, NULL},
        {"aaaaaa bbb ccc", ":set tw=1<CR>Ax<Esc>", "aaaaaa\nbbb\ncccx", 14, NULL},
        {"aaaaaa bb cc", ":set tw=1<CR>Ax<Esc>", "aaaaaa\nbb\nccx", 12, NULL},
        {"aaa bbb", ":set tw=7 fo+=l<CR>A cc<Esc>^kA dd ee<Esc>", "aaa bbb\ndd ee\ncc", 12, NULL},
        {"aaa bbb ccc", ":set tw=7 fo+=l<CR>A<BS><BS><BS><BS> cc<Esc>", "aaa bbb cc", 9, NULL},
    };
    CHECK_ROWS(rows);
}

static void lines_are_broken_while_they_are_typed_3(void) {
    static const width_row rows[] = {
        {"aaa bbb ccc", ":set tw=7 fo+=l<CR>A<Left><Left>xx<Esc>", "aaa bbb cxxcc", 10, NULL},
        {"aaa\nbbb ccc ddd", ":set tw=7 fo+=l<CR>A<Down><End>x<Esc>", "aaa\nbbb ccc dddx", 15,
            NULL},
        {"aaa bbb ccc", ":set tw=7 fo+=l<CR>A<C-o>:set tw=20<CR>dddd eeee<Esc>",
            "aaa bbb cccdddd eeee", 19, NULL},
        {"aaa bbb ccc", ":set tw=7 fo+=l<CR>cwxxxx<Esc>", "xxxx bbb ccc", 3, NULL},
        {"aaa bbb ccc", ":set tw=7 fo+=l<CR>ccxxxx yyyy zz<Esc>", "xxxx\nyyyy zz", 11, NULL},
        {"aaa bbb", ":set tw=7<CR>A(b)<Esc>", "aaa\nbbb(b)", 9, NULL},
        {"aaa\n\nxxx bbb", ":set tw=6<CR>jixxx<C-e>b<C-e><C-e><Esc>", "aaa\nxxx bbb\nxxx bbb", 10,
            NULL},
        {"aaa bbb\ncccccccccc", ":set tw=7<CR>A<C-e><C-e><C-e><Esc>", "aaa bbbccc\ncccccccccc", 9,
            NULL},
        {"aaa bbb", ":set tw=7<CR>Ax yyy zzz<Esc>o<C-a><Esc>", "aaa\nbbbx\nyyy zzz\nx yyy\nzzz", 25,
            NULL},
        {"aaa bbb", ":set tw=7 noai<CR>A  ccc<Esc>", "aaa bbb\nccc", 10, NULL},
        {"aaa bbb", ":set tw=10 fo-=t<CR>Acccccccccc c c c<Esc>", "aaa bbbcccccccccc c c c", 22,
            NULL},
        {"", ":set tw=9<CR>i日本 日本 日本<Esc>", "日本 日本\n日本", 17, NULL},
        {"aaa", ":set tw=5<CR>Abcdefgh i<Esc>", "aaabcdefgh\ni", 11, NULL},
        {"aaaaaa", ":set tw=5<CR>Abc d e<Left><Left><Left><Left>x<End>f gg<Esc>",
            "aaaaaabc\nxd ef\ngg", 16, NULL},
        {"aa\naaaaaa bb", ":set tw=5<CR>jAcc<Up>dd<Down>e<Esc>", "aa\naaaaddaa\nbbcce", 16, NULL},
        {"", ":set tw=5<CR>iaaaaaaaaaaaaa<Left><Left> b<End>c<Esc>", "aaaaaaaaaaa\nbaac", 15, NULL},
        {"", ":set tw=5<CR>iaaaaaaaa<C-w>b c ddd e<Esc>", "b c\nddd e", 8, NULL},
        {"", ":set tw=5<CR>iaaaaaaaa<BS><BS> b<Esc>", "aaaaaa\nb", 7, NULL},
    };
    CHECK_ROWS(rows);
}

static void marks_and_undo_know_the_breaks(void) {
    static const width_row rows[] = {
        {"aaa bbb", ":set tw=7<CR>A ccc<Esc>`[ix<Esc>", "aaa bbxb\nccc", 6, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<Esc>`]ix<Esc>", "aaa bbb\nccxc", 10, NULL},
        {"aaa bbb", ":set tw=7<CR>Accc<Esc>`[ix<Esc>", "aaxa\nbbbccc", 2, NULL},
        {"aaa bbb ccc", ":set tw=7<CR>wmbwmcAx<Esc>`bix<Esc>", "aaa xbbb\ncccx", 4, NULL},
        {"aaa bbb ccc", ":set tw=7<CR>wmbwmcAx<Esc>`cix<Esc>", "aaa bbb\nxcccx", 8, NULL},
        {"aaa bbb", ":set tw=7<CR>ccone two three<Esc>u", "aaa bbb", 0, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<C-g>uddd eee<Esc>u", "aaa bbb\nccc", 10, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<Left><Left>x y zz<Esc>u", "aaa bbb\nccc", 9, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<Esc>gix<Esc>", "aaa bbb\ncccx", 11, NULL},
        {"aaa bbb ccc", ":set tw=7 fo+=l<CR>Axx<Esc>gix<Esc>", "aaa bbb cccxxx", 13, NULL},
        {"aaa bbb", ":set tw=7<CR>Acc dd<Esc>`.ix<Esc>", "aaa\nbbbcc\ndxd", 11, NULL},
        {"aaa bbb", "wi<CR>x<Esc>u", "aaa bbb", 4, NULL},
        {"aaa bbb", "wic<CR>x<Esc>u", "aaa bbb", 4, NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>$hix<Esc>u", "aaa bbb ccc ddd\nyy", 13, NULL},
        {"aaa bbb ccc ddd\nyy",
            ":set tw=7<CR>wmawmbwmc$mdgg0Ax<Esc>`aiA<Esc>`biB<Esc>`ciC<Esc>`diD<Esc>",
            "aaa Abbb\nBccc\nCdDddx\nyy", 16, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wmbwmc0ix<Esc>`biB<Esc>`ciC<Esc>", "xaaaB\nbbCb ccc\nyy",
            8, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wmb$mc0ea xx<Esc>`biB<Esc>`ciC<Esc>",
            "aaa Bxx\nbbCb ccc\nyy", 10, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wmb$mc0wwix<Esc>`biB<Esc>`ciC<Esc>",
            "aaa Bbbb\nxcCcc\nyy", 11, NULL},
        {"aaa bbb ccc\nyy", "wmbi<CR><Esc>`biB<Esc>", "aaaB \nbbb ccc\nyy", 3, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>Ax<Esc>gg0gix<Esc>", "aaa bbb\ncccxx\nyy", 12, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wwv$<Esc>Ax<Esc>gvd", "aaa bbb\n\nyy", 8, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wwyiwAx<Esc>`[iA<Esc>", "aaa bbAb\ncccx\nyy", 6, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wwG<C-o>Ax<Esc>gg``iA<Esc>", "aaa bbb\ncccAx\nyy", 11,
            NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>wmbgg0Ax<Esc>`b", "aaa bbb\nccc\ndddx\nyy", 4, NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>wwmbgg0Ax<Esc>`b", "aaa bbb\nccc\ndddx\nyy", 8, NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>wwwmbgg0Ax<Esc>`b", "aaa bbb\nccc\ndddx\nyy", 12,
            NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>$mbgg0Ax<Esc>`b", "aaa bbb\nccc\ndddx\nyy", 14, NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>wwhmbgg0Ax<Esc>`b", "aaa bbb\nccc\ndddx\nyy", 6,
            NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>jmbgg0Ax<Esc>`b", "aaa bbb\nccc\ndddx\nyy", 17, NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>wwmbgg0Ax<Esc>u`b", "aaa bbb ccc ddd\nyy", 8, NULL},
        {"aaa bbb ccc ddd\nyy", ":set tw=7<CR>wwmbgg0Ax<Esc>u<C-r>`b", "aaa bbb\nccc\ndddx\nyy", 8,
            NULL},
        {"aaa bbb ccc ddd\nyy", "wmbi<CR><Esc>`b", "aaa \nbbb ccc ddd\nyy", 3, NULL},
    };
    CHECK_ROWS(rows);
}

static void marks_and_undo_know_the_breaks_2(void) {
    static const width_row rows[] = {
        {"aaa bbb ccc ddd\nyy", "wwmbwi<CR><Esc>`b", "aaa bbb ccc \nddd\nyy", 8, NULL},
        {"aaa bbb ccc ddd\nyy", "$mbbi<CR><Esc>`b", "aaa bbb ccc \nddd\nyy", 11, NULL},
        {"aaa bbb ccc ddd\nyy", "wmbgg0ea<CR><Esc>`b", "aaa\nbbb ccc ddd\nyy", 2, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wwyiwAx<Esc>`[", "aaa bbb\ncccx\nyy", 6, NULL},
        {"aaa bbb ccc\nyy", ":set tw=7<CR>wwv$<Esc>Ax<Esc>`<", "aaa bbb\ncccx\nyy", 8, NULL},
        {"aaa bbb", ":set tw=7<CR>Ac<Esc>`.ix<Esc>", "aaa\nbbbxc", 7, NULL},
    };
    CHECK_ROWS(rows);
}

static void comments_are_broken_with_their_sign(void) {
    static const width_row rows[] = {
        {"// aaa bbb", ":set tw=10<CR>A ccc<Esc>", "// aaa bbb\n// ccc", 16, NULL},
        {"  //   aaa bbb", ":set tw=14<CR>A ccc<Esc>", "  //   aaa bbb\n  //   ccc", 24, NULL},
        {"//aaa bbb", ":set tw=10<CR>A ccc<Esc>", "//aaa bbb\n//ccc", 14, NULL},
        {"/* aaa bbb", ":set tw=10<CR>A ccc<Esc>", "/* aaa bbb\n * ccc", 16, NULL},
        {"/*aaa bbb", ":set tw=10<CR>A ccc<Esc>", "/*aaa bbb\n * ccc", 15, NULL},
        {"/*   aaa bbb", ":set tw=12<CR>A ccc<Esc>", "/*   aaa bbb\n *   ccc", 20, NULL},
        {"/** aaa bbb", ":set tw=10<CR>A ccc<Esc>", "/** aaa\n * bbb ccc", 17, NULL},
        {"\t/* aaa bbb", ":set tw=18<CR>A ccc<Esc>", "\t/* aaa bbb\n\t * ccc", 18, NULL},
        {"\t/*\taaa bbb", ":set tw=26<CR>A ccc<Esc>", "\t/*\taaa bbb\n\t *\tccc", 18, NULL},
        {" * aaa bbb", ":set tw=10<CR>A ccc ddd eee<Esc>", " * aaa bbb\n * ccc ddd\n * eee", 27,
            NULL},
        {" *aaa bbb", ":set tw=10<CR>A ccc<Esc>", " *aaa bbb\n ccc", 13, NULL},
        {" */ aaa bbb", ":set tw=10<CR>A ccc<Esc>", " */ aaa\n bbb ccc", 15, NULL},
        {"/* aa */ bb", ":set tw=10<CR>A ccc<Esc>", "/* aa */\nbb ccc", 14, NULL},
        {"  /* aa\n   */ bb", ":set tw=10<CR>jA ccc<Esc>", "  /* aa\n   */ bb\n  ccc", 21, NULL},
        {"// aaa bbb", ":set tw=10 noai<CR>A ccc<Esc>", "// aaa bbb\n// ccc", 16, NULL},
        {"  // aaa bbb", ":set tw=10 noai<CR>A ccc<Esc>", "  // aaa\n  // bbb\n  // ccc", 25, NULL},
        {"  /* aaa bbb", ":set tw=10 noai<CR>A ccc<Esc>", "  /* aaa\n * bbb ccc", 18, NULL},
        {"// aaa bbb", ":set tw=10 fo=t<CR>A ccc<Esc>", "// aaa bbb\nccc", 13, NULL},
        {"// aaa bbb", ":set tw=10 fo=c<CR>A ccc<Esc>", "// aaa bbb\n// ccc", 16, NULL},
        {"aaa // bbb", ":set tw=10 fo=c<CR>A cccc<Esc>", "aaa // bbb cccc", 14, NULL},
        {"aaa // bbb", ":set tw=10<CR>A cccc // ddd eee<Esc>", "aaa // bbb\ncccc //\nddd eee", 25,
            NULL},
        {"// aaaaaaaaaa", ":set tw=7<CR>Ab c<Esc>", "// aaaaaaaaaab\n// c", 18, NULL},
        {"//    aaaaaaaaaa", ":set tw=7<CR>Ab c<Esc>", "//    aaaaaaaaaab\n//    c", 24, NULL},
        {"/*\n * aaa bbb", ":set tw=9<CR>jAc d<Esc>", "/*\n * aaa\n * bbbc d", 18, NULL},
        {"// a\n// b", "J", "// a b", 4, NULL},
        {"// a\n// b", ":set fo-=j<CR>J", "// a // b", 4, NULL},
        {"/* a\n * b", ":set fo-=j<CR>J", "/* a * b", 4, NULL},
        {"// a\n// b\n// c", ":set fo=<CR>:1,3j<CR>", "// a // b // c", 0, NULL},
        {"/*\n * aaa bbb */ ccc", ":set tw=15<CR>jA ddd<Esc>", "/*\n * aaa bbb */\nccc ddd", 23,
            NULL},
        {"/*\n * aaa */ bbb", ":set tw=8<CR>jAb<Esc>", "/*\n * aaa\n * */\nbbbb", 19, NULL},
        {"   */", "A<CR>x<Esc>", "   */\n   x", 9, NULL},
        {"  /*\n   */", "jA<CR>x<Esc>", "  /*\n   */\n   x", 14, NULL},
        {"/* \tx", ":set tw=9<CR>A yyyy<Esc>", "/* \tx\n *  \tyyyy", 14, NULL},
        {"/*\t x", ":set tw=9<CR>A yyyy<Esc>", "/*\t x\n *\t yyyy", 13, NULL},
        {"/** \tx", ":set tw=9<CR>A yyyy<Esc>", "/** \tx\n * yyyy", 13, NULL},
    };
    CHECK_ROWS(rows);
}

static void comments_are_broken_with_their_sign_2(void) {
    static const width_row rows[] = {
        {"  /*\n   */", "jox<Esc>", "  /*\n   */\n   x", 14, NULL},
        {"  /* a\n   b */ c", ":set tw=9<CR>jAcc d<Esc>", "  /* a\n   b */\n   ccc d", 22, NULL},
        {"  /* a */ b", ":set tw=9<CR>Abb c<Esc>", "  /* a */\n  bbb c", 16, NULL},
        {"// aaa bbb\nyy", ":set tw=7<CR>wma$mc0Ax<Esc>`aiA<Esc>`ciC<Esc>", "// Aaaa\n// bbCbx\nyy",
            13, NULL},
        {"if (x) { // aaa bbb", ":set tw=20<CR>A ccc ddd<Esc>", "if (x) { // aaa bbb\nccc ddd", 26,
            NULL},
        {"", ":set tw=20<CR>i/* aaa bbb ccc ddd eee fff ggg */ hhh iii jjj kkk<Esc>",
            "/* aaa bbb ccc ddd\n * eee fff ggg */\nhhh iii jjj kkk", 51, NULL},
        {"/*\n * aaa\n */", ":set tw=10<CR>jA bbb ccc ddd<Esc>", "/*\n * aaa bbb\n * ccc ddd\n */",
            23, NULL},
        {"// aaaaaaa", ":set tw=5<CR>Abc<C-o>:set fo-=c<CR>d<Esc>", "//\naaaaaaabcd", 12, NULL},
    };
    CHECK_ROWS(rows);
}

static void comments_go_on_with_new_lines(void) {
    static const width_row rows[] = {
        {"// aaa", ":set fo+=r<CR>A<CR>bbb<Esc>", "// aaa\n// bbb", 12, NULL},
        {"// aaa", ":set fo+=r<CR>A<CR><Esc>", "// aaa\n//", 8, NULL},
        {"// aaa", ":set fo+=r<CR>A<CR><CR><Esc>", "// aaa\n//\n//", 11, NULL},
        {"// aaa", ":set fo+=r<CR>A<CR><CR>x<Esc>", "// aaa\n//\n// x", 13, NULL},
        {"// aaa bbb", ":set fo+=r<CR>fbi<CR>x<Esc>", "// aaa \n// xbbb", 11, NULL},
        {"// aaa bbb", ":set fo+=r<CR>lli<CR>x<Esc>", "//\n//xaaa bbb", 5, NULL},
        {"// aaa bbb", ":set fo+=r<CR>li<CR>x<Esc>", "/\nx/ aaa bbb", 2, NULL},
        {"// aaa bbb", ":set fo+=r<CR>i<CR>x<Esc>", "\nx// aaa bbb", 1, NULL},
        {"  // aaa", ":set fo+=r<CR>A<CR>x<Esc>", "  // aaa\n  // x", 14, NULL},
        {"  // aaa", ":set fo+=r noai<CR>A<CR>x<Esc>", "  // aaa\n  // x", 14, NULL},
        {"aaa // bbb", ":set fo+=r<CR>A<CR>x<Esc>", "aaa // bbb\nx", 11, NULL},
        {"  /* aaa", ":set fo+=r<CR>A<CR>x<Esc>", "  /* aaa\n   * x", 14, NULL},
        {"  /*", ":set fo+=r<CR>A<CR>x<Esc>", "  /*\n   * x", 10, NULL},
        {"  /**", ":set fo+=r<CR>A<CR>x<Esc>", "  /**\n   * x", 11, NULL},
        {"  /**", ":set fo+=r<CR>A<CR>x<CR>/<Esc>", "  /**\n   * x\n   */", 17, NULL},
        {"  /**", ":set fo+=r<CR>A<CR>x<CR>/<CR>y<Esc>", "  /**\n   * x\n   */\n  y", 21, NULL},
        {"   * aaa", ":set fo+=r<CR>A<CR>/<Esc>", "   * aaa\n   */", 13, NULL},
        {"   *", ":set fo+=r<CR>A<CR>x<Esc>", "   *\n   * x", 10, NULL},
        {"   * a */", ":set fo+=r<CR>A<CR>x<Esc>", "   * a */\n   x", 13, NULL},
        {"  /* a */", ":set fo+=r<CR>A<CR>x<Esc>", "  /* a */\n  x", 12, NULL},
        {"  /* a\n   */", ":set fo+=r<CR>jA<CR>x<Esc>", "  /* a\n   */\n  x", 15, NULL},
        {"  /* a\n   */", ":set fo+=o<CR>jox<Esc>", "  /* a\n   */\n  x", 15, NULL},
        {"  /* a\n   */", ":set fo+=o<CR>jOx<Esc>", "  /* a\n   * x\n   */", 12, NULL},
        {"  /* a\n   */", ":set fo+=o<CR>Ox<Esc>", "  x\n  /* a\n   */", 2, NULL},
        {"  /* a\n   */", ":set fo+=o<CR>ox<Esc>", "  /* a\n   * x\n   */", 12, NULL},
        {"  /* a */", ":set fo+=o<CR>ox<Esc>", "  /* a */\n  x", 12, NULL},
        {"  /* a */", ":set fo+=o<CR>Ox<Esc>", "  x\n  /* a */", 2, NULL},
        {"   * a", ":set fo+=o<CR>Ox<Esc>", "   * x\n   * a", 5, NULL},
        {"  // a", ":set fo+=o<CR>Ox<Esc>", "  // x\n  // a", 5, NULL},
        {"  // a", ":set fo+=o<CR>ox<Esc>", "  // a\n  // x", 12, NULL},
        {"  // a", ":set fo+=o<CR>o<Esc>", "  // a\n  //", 10, NULL},
        {"  // a", ":set fo+=o<CR>o<C-u>x<Esc>", "  // a\n  x", 9, NULL},
    };
    CHECK_ROWS(rows);
}

static void comments_go_on_with_new_lines_2(void) {
    static const width_row rows[] = {
        {"  // a", ":set fo+=o<CR>o<BS>x<Esc>", "  // a\n  //x", 11, NULL},
        {"  // a", ":set fo+=o<CR>o<C-w>x<Esc>", "  // a\n  x", 9, NULL},
        {"  // a", ":set fo+=o<CR>o<Esc>u", "  // a", 0, NULL},
        {"  // a\nb", ":set fo+=r<CR>A<CR><Esc>jx", "  // a\n  //\n", 12, NULL},
        {"//", ":set fo+=r<CR>A<CR>x<Esc>", "//\n//x", 5, NULL},
        {"//a", ":set fo+=r<CR>A<CR>x<Esc>", "//a\n//x", 6, NULL},
        {"//a", ":set fo+=r<CR>A<CR><CR>x<Esc>", "//a\n//\n//x", 9, NULL},
        {"// aaa", ":set fo+=r tw=8<CR>A<CR>bbb ccc ddd<Esc>", "// aaa\n// bbb\n// ccc\n// ddd", 26,
            NULL},
        {"/* aaa", ":set fo+=r tw=8<CR>A<CR>bbb ccc ddd<Esc>", "/* aaa\n * bbb\n * ccc\n * ddd", 26,
            NULL},
        {"// a", ":set fo+=r<CR>A<CR><Tab>x<Esc>", "// a\n// \tx", 9, NULL},
        {"   * aaa", ":set fo+=r<CR>A<CR> /<Esc>", "   * aaa\n   *  /", 15, NULL},
        {"   * aaa", ":set fo+=r<CR>A<CR>x/<Esc>", "   * aaa\n   * x/", 15, NULL},
        {"   * aaa", ":set fo+=o<CR>o/<Esc>", "   * aaa\n   */", 13, NULL},
        {"  /*\n   * aaa */", ":set tw=8 fo+=r<CR>jA<CR>x<Esc>", "  /*\n   * aaa */\n  x", 19,
            NULL},
        {"   * aaa */", ":set tw=8 fo+=r<CR>A<CR>x<Esc>", "   * aaa */\n   x", 15, NULL},
        {"   */", ":set tw=8 fo+=r<CR>A<CR>x<Esc>", "   */\n   x", 9, NULL},
        {"  /*\n   */ aa", ":set fo+=r<CR>jli<CR>x<Esc>", "  /*\n \n x*/ aa", 8, NULL},
        {"  /*\n   */ aa bb", ":set fo+=r<CR>jwwi<CR>x<Esc>", "  /*\n   */ \n  xaa bb", 14, NULL},
        {"  /*\n   */ aa bb", ":set fo+=r<CR>jwwwi<CR>x<Esc>", "  /*\n   */ aa \n  xbb", 17, NULL},
        {"  /*\n\n   * a */", ":set fo+=o<CR>jox<Esc>", "  /*\n\nx\n   * a */", 6, NULL},
        {"  /* a\n   b */", ":set fo+=o<CR>jox<Esc>", "  /* a\n   b */\n   x", 18, NULL},
        {"  // a", ":set fo+=r<CR>A<CR><CR><Esc>k.", "  // a\n  //\n  //\n  //\n  //", 20, NULL},
        {"  * a", ":set fo+=r<CR>A<CR><C-u>x<Esc>", "  * a\n  x", 8, NULL},
        {"  * a", ":set fo+=r<CR>A<CR><BS>x<Esc>", "  * a\n  *x", 9, NULL},
        {"  * a", ":set fo+=r<CR>A<CR><BS><Esc>", "  * a\n  *", 8, NULL},
        {"  * a", ":set fo+=r<CR>A<CR><C-d>x<Esc>", "  * a\n* x", 8, NULL},
        {"  // a", ":set fo+=r<CR>A<CR><C-t>x<Esc>", "  // a\n\t// x", 11, NULL},
        {"  // a", ":set fo+=r<CR>A<CR><C-t><Esc>", "  // a\n\t// ", 10, NULL},
        {"  // a", ":set fo+=r<CR>A<CR><Left><Esc>", "  // a\n  // ", 10, NULL},
        {"  // a", ":set fo+=r<CR>A<CR><Up><Esc>", "  // a\n  //", 4, NULL},
        {"  // a", ":set fo+=r<CR>A<CR><C-o>x<Esc>", "  // a\n  /", 9, NULL},
        {"  // a", ":set fo+=o<CR>O<Esc>", "  //\n  // a", 3, NULL},
    };
    CHECK_ROWS(rows);
}

static void comments_go_on_with_new_lines_3(void) {
    static const width_row rows[] = {
        {"  // a", ":set fo+=o<CR>O<Esc>j.", "  //\n  //\n  // a", 8, NULL},
        {"  // a\n  b", ":set fo+=o<CR>jOx<Esc>", "  // a\n  x\n  b", 9, NULL},
        {"  // a\n  b", ":set fo+=o<CR>jox<Esc>", "  // a\n  b\n  x", 13, NULL},
        {"  /*\n  b", ":set fo+=o<CR>jOx<Esc>", "  /*\n  x\n  b", 7, NULL},
        {"  /* c */\n  b", ":set fo+=o<CR>jOx<Esc>", "  /* c */\n  x\n  b", 12, NULL},
        {"   */\n  b", ":set fo+=o<CR>jOx<Esc>", "   */\n  x\n  b", 8, NULL},
        {"   */\n  b", ":set fo+=o<CR>Ox<Esc>", "   * x\n   */\n  b", 5, NULL},
        {"   * a */\n  b", ":set fo+=o<CR>Ox<Esc>", "   * x\n   * a */\n  b", 5, NULL},
        {"\t* a", ":set fo+=o et<CR>Ox<Esc>", "        * x\n\t* a", 10, NULL},
        {"\t* a", ":set fo+=o et<CR>ox<Esc>", "\t* a\n        * x", 15, NULL},
        {"\t// a", ":set fo+=o et<CR>ox<Esc>", "\t// a\n        // x", 17, NULL},
        {"\t// a", ":set fo+=r et<CR>A<CR>x<Esc>", "\t// a\n        // x", 17, NULL},
        {"\t/* a", ":set fo+=r et<CR>A<CR>x<Esc>", "\t/* a\n         * x", 17, NULL},
        {"\t/* a", ":set fo+=o noai<CR>ox<Esc>", "\t/* a\n * x", 9, NULL},
        {"\t* a", ":set fo+=o noai<CR>ox<Esc>", "\t* a\n\t* x", 8, NULL},
        {"  //\ta", ":set fo+=o<CR>ox<Esc>", "  //\ta\n  //\tx", 12, NULL},
        {"  // a", ":set fo+=o<CR>ccx<Esc>", "  x", 2, NULL},
        {"  // a", ":set fo+=o<CR>Sx<Esc>", "  x", 2, NULL},
        {"  // a\nb", ":set fo+=o<CR>:normal! ox<CR>", "  // a\n  // x\nb", 12, NULL},
        {"  // a b", ":set fo+=r<CR>$i<CR><Esc>", "  // a \n  // b", 12, NULL},
        {"  // a b", ":set fo+=r<CR>$i<CR><CR><Esc>", "  // a \n  //\n  // b", 17, NULL},
        {"  // a b", ":set fo+=r<CR>$xa<CR>b<Esc>u", "  // a ", 6, NULL},
        {" * a", ":set fo+=r<CR>A<CR>/<BS>x<Esc>", " * a\n *x", 7, NULL},
        {" * a", ":set fo+=r tw=8<CR>A bbb /c<Esc>", " * a bbb\n * /c", 13, NULL},
        {"  // a", ":set fo+=r noai<CR>A<CR><Esc>", "  // a\n  //", 10, NULL},
        {"  // a", ":set fo+=r noai<CR>A<CR><CR>x<Esc>", "  // a\n  //\n  // x", 17, NULL},
        {"  // a b", ":set fo+=r noai<CR>$hi<CR>x<Esc>", "  // a\n  // x b", 12, NULL},
        {" * a", ":set fo+=r noai<CR>A<CR>/<Esc>", " * a\n */", 7, NULL},
    };
    CHECK_ROWS(rows);
}

static void registers_and_repeats_are_broken(void) {
    static const width_row rows[] = {
        {"aaa bbb cc dd ee ff", ":set tw=7<CR>0fdix<Esc>", "aaa bbb\ncc xdd ee ff", 11, NULL},
        {"aaa bbb", ":set tw=7<CR>A ccc<Esc>.", "aaa bbb\nccc ccc", 14, NULL},
        {"aaa bbb", ":set tw=7<CR>3A ccc<Esc>", "aaa bbb\nccc ccc\nccc", 18, NULL},
        {"aaa bbb", ":set tw=7<CR>3ifoo <Esc>", "foo foo\nfoo aaa bbb", 11, NULL},
        {"aaa bbb", ":set tw=7<CR>3ifoo <Esc>u", "aaa bbb", 0, NULL},
        {"aaa bbb", ":set tw=7<CR>Accc<Esc>\".p", "aaa\nbbbcccccc", 12, NULL},
        {"aaa bbb", ":let @a=\"one two three four\"<CR>:set tw=7<CR>A <C-r>a<Esc>",
            "aaa bbb\none two\nthree\nfour", 25, NULL},
        {"aaa bbb",
            ":let @a=\"one two three four\\\\nfive six seven\\\\n\"<CR>:set tw=7<CR>A <C-r>a<Esc>",
            "aaa bbb\none two\nthree\nfour\\nfive\nsix\nseven\\n", 43, NULL},
        {"aaa bbb", ":let @\"=\"one two three four\"<CR>:set tw=7<CR>A <C-r>\"<Esc>",
            "aaa bbb\none two\nthree\nfour", 25, NULL},
        {"aaa bbb", ":let @a=\"one two three four\"<CR>:set tw=7<CR>A <C-r><C-o>a<Esc>",
            "aaa bbb one two three four", 25, NULL},
        {"aaa bbb", ":let @a=\"one two three four\"<CR>:set tw=7<CR>A <C-r><C-r>a<Esc>",
            "aaa bbb\none two\nthree\nfour", 25, NULL},
        {"aaaaa   bbb", ":set tw=4<CR>05lix<Esc>", "aaaaax   bbb", 5, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>\"ayjo<C-r>a<Esc>",
            "aaa bbb ccc\naaa bbb ccc\nddd eee fff\n\nddd eee fff", 36, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>yjo<C-r>\"<Esc>",
            "aaa bbb ccc\naaa bbb\nccc\nddd eee\nfff\n\nddd eee fff", 36, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>yyo<C-r>0<Esc>",
            "aaa bbb ccc\naaa bbb\nccc\n\nddd eee fff", 24, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>\"ayjo<C-r><C-r>a<Esc>",
            "aaa bbb ccc\naaa bbb ccc\nddd eee fff\n\nddd eee fff", 36, NULL},
        {"  // a", ":set fo+=o<CR>3ox<Esc>", "  // a\n  // x\n  x\n  x", 20, NULL},
        {"  // a", ":set fo+=o<CR>ox<Esc>.", "  // a\n  // x\n  // x", 19, NULL},
        {"// a\n// b\n// c", ":set fo=<CR>3J", "// a // b // c", 9, NULL},
        {"// aaa", ":set fo+=r<CR>A<CR>b<Esc>.", "// aaa\n// b\n// b", 15, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>\"ayyo<C-r>a<Esc>",
            "aaa bbb ccc\naaa bbb\nccc\n\nddd eee fff", 24, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>wv/eee<CR>\"ayo<C-r>a<Esc>",
            "aaa bbb ccc\nbbb ccc\nddd e\nddd eee fff", 24, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>wv/eee<CR>yo<C-r>\"<Esc>",
            "aaa bbb ccc\nbbb ccc\nddd e\nddd eee fff", 24, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>wv/eee<CR>yo<C-r>0<Esc>",
            "aaa bbb ccc\nbbb ccc\nddd e\nddd eee fff", 24, NULL},
        {"aaa bbb ccc\nddd eee fff", ":set tw=7<CR>yjo<C-r>0<Esc>",
            "aaa bbb ccc\naaa bbb ccc\nddd eee fff\n\nddd eee fff", 36, NULL},
        {"aaa bbb ccc ddd eee fff", ":set tw=7<CR>\"ay$o<C-r>a<Esc>",
            "aaa bbb ccc ddd eee fff\naaa bbb\nccc ddd\neee fff", 46, NULL},
        {"  aaa bbb ccc\n  ddd eee fff", "yjo<C-r>\"<Esc>",
            "  aaa bbb ccc\n    aaa bbb ccc\n      ddd eee fff\n\n  ddd eee fff", 48, NULL},
        {"aa bb\ncccc dddd eeee\nff gg", ":set tw=7<CR>lv2j\"ayGo<C-r>a<Esc>",
            "aa bb\ncccc dddd eeee\nff gg\na bb\ncccc dddd eeee\nff", 48, NULL},
        {"aaaa bbbb cccc\ndddd eeee\nff gg", ":set tw=7<CR>vj$\"ayGo<C-r>a<Esc>",
            "aaaa bbbb cccc\ndddd eeee\nff gg\naaaa bbbb cccc\ndddd eeee\n", 56, NULL},
        {"  aaaa bbbb cccc\n  dddd eeee ff\nff gg", "v2jyGo<C-r>\"<Esc>",
            "  aaaa bbbb cccc\n  dddd eeee ff\nff gg\n  aaaa bbbb cccc\n    dddd eeee ff\n    f",
            76, NULL},
        {"  aaaa bbbb cccc\n  dddd eeee ff\nff gg", "yyo<C-r>0x<Esc>",
            "  aaaa bbbb cccc\n    aaaa bbbb cccc\n    x\n  dddd eeee ff\nff gg", 40, NULL},
        {"  aaaa bbbb cccc\n  dddd eeee ff\nff gg", ":set tw=7<CR>ddo<C-r>-<Esc>",
            "  dddd eeee ff\n\nff gg", 15, NULL},
    };
    CHECK_ROWS(rows);
}

static void registers_and_repeats_are_broken_2(void) {
    static const width_row rows[] = {
        {"// aa\n// bb\nx", ":set fo+=r<CR>yjA<CR><C-r>\"<Esc>",
            "// aa\n// // aa\n// // bb\n//\n// bb\nx", 25, NULL},
        {"// aa\n// bb\nx", ":set fo+=r<CR>yyA<CR><C-r>0y<Esc>", "// aa\n// // aa\n// y\n// bb\nx",
            18, NULL},
        {"// aa\n// bb\nx", ":set fo+=r<CR>vjyA<CR><C-r>0y<Esc>", "// aa\n// // aa\n/y\n// bb\nx",
            16, NULL},
        {"aaaa bbbb cccc\ndddd eeee\nff gg", ":set tw=7<CR>qqyjo<C-r>0<Esc>qu@q",
            "aaaa bbbb cccc\naaaa bbbb cccc\ndddd eeee\n\ndddd eeee\nff gg", 40, NULL},
        {"aaa bbb", ":set tw=7<CR>Ax<Esc>o<C-r>.<Esc>", "aaa\nbbbx\nx", 9, NULL},
        {"aaa bbb", ":set tw=7<CR>Ax yyy zzz<Esc>o<C-r>.<Esc>", "aaa\nbbbx\nyyy zzz\nx yyy\nzzz",
            25, NULL},
        {"/* a", ":set fo+=r<CR>A<CR>b<CR>/<Esc>.", "/* a\n * b\n */\nb\n/", 16, NULL},
        {"aaa   bbb\nyy", ":set tw=7<CR>4lma2lmb$mc0Ax<Esc>`aiA<Esc>`biB<Esc>`ciC<Esc>",
            "aaAa\nBbCbbx\nyy", 7, NULL},
        {"aaa bbb ccc", "w\"adwo<C-r>a<Esc>", "aaa ccc\nbbb ", 11, NULL},
        {"aaa bbb ccc", "w\"adwAx<C-r>a<Esc>", "aaa cccxbbb ", 11, NULL},
        {"aa\nbb\ncc", "yjA<C-r>\"x<Esc>", "aaaa\nbb\nx\nbb\ncc", 8, NULL},
        {"aaa   bbb\nyy", ":set tw=7<CR>4lmagg0Ax<Esc>`a", "aaa\nbbbx\nyy", 2, NULL},
        {"aaa   bbb\nyy", ":set tw=7<CR>5lmagg0Ax<Esc>`a", "aaa\nbbbx\nyy", 2, NULL},
        {"aaa   bbb\nyy", ":set tw=7<CR>3lmagg0Ax<Esc>`a", "aaa\nbbbx\nyy", 2, NULL},
        {"aaa   bbb\nyy", ":set tw=7<CR>4lmagg0Ax<Esc>`aiA<Esc>", "aaAa\nbbbx\nyy", 2, NULL},
        {"aaa   bbb\nyy", ":set tw=7<CR>6lmagg0Ax<Esc>`aiB<Esc>", "aaa\nBbbbx\nyy", 4, NULL},
    };
    CHECK_ROWS(rows);
}

static void replace_mode_gives_letters_back(void) {
    static const width_row rows[] = {
        {"aaa bbb", ":set tw=7<CR>R c<Esc>", " ca bbb", 1, NULL},
        {"aaa bbb", ":set tw=7<CR>A<Insert> ccc<Esc>", "aaa bbb\nccc", 10, NULL},
        {"aaa bbb", ":set tw=7<CR>A<Insert> ccc<BS><BS><BS><Esc>", "aaa bbb\n", 8, NULL},
        {"aaa bbb", ":set tw=7<CR>A<Insert> ccc<BS><BS><BS><BS><BS><Esc>", "aaa bbb ", 5, NULL},
        {"aaa bbb", ":set tw=7<CR>wRbbbcc<BS><Esc>", "aaa\nbbbc", 7, NULL},
        {"// aaa", ":set fo+=r<CR>R<CR>b<Esc>", "\nb/ aaa", 1, NULL},
        {"aaa bbb", ":set tw=7<CR>wR<CR>ccc ddd<Esc>", "aaa \nccc ddd", 11, NULL},
        {"aaa bbb", ":set tw=7<CR>Rxxxxxxx yy<BS><BS><BS><BS><Esc>", "xxxxxxb ", 5, NULL},
        {"aaa bbb", ":set tw=7<CR>Rxxxxxxx yy<BS><BS><BS><Esc>", "xxxxxxx ", 6, NULL},
        {"aaa bbb", ":set tw=7<CR>RAAA BBBC<BS><BS><Esc>", "AAA\nBBb", 5, NULL},
        {"    aaa bbb", ":set tw=11<CR>wRBBBC<BS><BS><Esc>", "    BBa bbb", 5, NULL},
        {"    aaa bbb", ":set tw=11<CR>wRBBBC<BS><BS><BS><BS><BS><Esc>", "    aaa bbb", 2, NULL},
        {"// a", ":set fo+=r<CR>A<Insert><CR>bc<BS><BS><BS><BS><BS><Esc>", "// a\n", 5, NULL},
    };
    CHECK_ROWS(rows);
}

/// What is not as in Neovim, which `docs/DIVERGENCES.md` says.
static void what_is_another_way_on_purpose(void) {
    static const width_row rows[] = {
        // `///` is one sign.
        {"/// aaa bbb", ":set tw=10<CR>A ccc<Esc>", "/// aaa\n/// bbb\n/// ccc", 22, NULL},
        // Each letter goes back to its place, and a break gives its blanks back.
        {"aaa bbb", ":set tw=7<CR>wRxxxcc<BS><BS><BS><BS><BS><Esc>", "aaa\nbbb", 4, NULL},
        {"aaa bbb", ":set tw=7<CR>wRxxxcc<BS><BS><BS><BS><BS><BS><BS><Esc>", "aaa bbb", 1, NULL},
        {"aaa bbb", ":set tw=7<CR>RAAA BBBC<BS><BS><BS><BS><BS><Esc>", "AAA bbb", 2, NULL},
        // Undo leaves the cursor at the change, and not where the command was typed.
        {"zz\naaa bbb", ":set tw=7<CR>jA ccc ddd<Esc>u", "zz\naaa bbb", 3, NULL},
        {"zz\naaa bbb ccc ddd\nyy", ":set tw=7<CR>jAc<Esc>u<C-r>", "zz\naaa bbb\nccc\ndddc\nyy", 3,
            NULL},
        // The lines are others, so `U` has none.
        {"aa bb\ncc", ":set tw=5<CR>Ax dd<Esc>U", "aa\nbbx\ndd\ncc", 8, NULL},
        // The end of a comment after CTRL-V is two letters.
        {" * a", ":set fo+=r<CR>A<CR><C-v>/<Esc>", " * a\n * /", 8, NULL},
    };
    CHECK_ROWS(rows);
}

/// Text that comes in one piece, as from an input method, is written as it is.
static void text_of_the_app_is_not_broken(void) {
    char after[TEXT_BYTES];
    vim_world world;
    vim_world_open(&world, vim_piece("aaa bbb"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_command(&world, "set textwidth=7") == BLK_OK);
    (void)vim_world_keys(&world, "A");
    const blk_result typed = blk_vim_text(world.vim, world.window, vim_piece(" ccc ddd"), 0);
    TEST_CHECK(vim_world_give_room(&world, typed) == BLK_OK);
    (void)vim_world_text(&world, after, sizeof(after));
    TEST_CHECK(strcmp(after, "aaa bbb ccc ddd") == 0);
    (void)vim_world_keys(&world, "x");
    (void)vim_world_text(&world, after, sizeof(after));
    TEST_CHECK(strcmp(after, "aaa bbb\nccc\ndddx") == 0);
    vim_world_close(&world);
}

/// `:set` over the value of the start, and what `:set fo?` says after it.
static void the_letters_of_formatoptions(void) {
    static const struct {
        const char *item;
        const char *after;
    } rows[] = {{"fo+=t", "cqjt"}, {"fo+=qt", "cjqt"}, {"fo^=qt", "tcqj"}, {"fo^=jq", "tcqj"},
        {"fo^=r", "rtcqj"}, {"fo+=r fo+=r", "tcqjr"}, {"fo-=t,c", "tcqj"}, {"fo-=qc", "tcqj"},
        {"fo-=tc", "qj"}, {"fo=t,c,,", "tc,"}, {"fo=tct", "ct"}, {"fo-=Z", "tcqj"},
        {"fo+=Z", "tcqj"}, {"fo=Z", "tcqj"}, {"fo=", ""}, {"fo+=", "tcqj"}, {"fo-=", "tcqj"},
        {"fo+=ro", "tcqjro"}, {"fo+=tq", "cjtq"}, {"fo+=aw", "tcqjaw"}, {"fo+=cq", "tjcq"},
        {"fo=n1 fo&", "tcqj"}};
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        char command[64];
        char wanted[64];
        vim_world world;
        vim_world_open(&world, vim_piece("a"), 0, (vim_world_size){0});
        (void)snprintf(command, sizeof(command), "set %s", rows[index].item);
        (void)snprintf(wanted, sizeof(wanted), "formatoptions=%s", rows[index].after);
        (void)vim_world_command(&world, command);
        (void)vim_world_command(&world, "set fo?");
        const blk_vim_state state = vim_world_state(&world);
        const char *said = (const char *)state.message.text;
        const size_t size = (size_t)state.message.text_bytes;
        while (size > 0 && *said == ' ') said += 1;
        const size_t left = size - (size_t)(said - (const char *)state.message.text);
        if (left != strlen(wanted) || memcmp(said, wanted, left) != 0) {
            wrong += 1;
            (void)fprintf(stderr, "%s says %.*s\n", command, (int)left, said);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(lines_are_broken_while_they_are_typed),
        TEST_CASE(lines_are_broken_while_they_are_typed_2),
        TEST_CASE(lines_are_broken_while_they_are_typed_3),
        TEST_CASE(marks_and_undo_know_the_breaks), TEST_CASE(marks_and_undo_know_the_breaks_2),
        TEST_CASE(comments_are_broken_with_their_sign),
        TEST_CASE(comments_are_broken_with_their_sign_2), TEST_CASE(comments_go_on_with_new_lines),
        TEST_CASE(comments_go_on_with_new_lines_2), TEST_CASE(comments_go_on_with_new_lines_3),
        TEST_CASE(registers_and_repeats_are_broken), TEST_CASE(registers_and_repeats_are_broken_2),
        TEST_CASE(replace_mode_gives_letters_back), TEST_CASE(what_is_another_way_on_purpose),
        TEST_CASE(text_of_the_app_is_not_broken), TEST_CASE(the_letters_of_formatoptions)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
