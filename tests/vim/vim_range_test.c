// What the range of a command of `:` is when it was opened from an area, what takes none, and what
// `:silent!` ends, row by row, as Neovim does it.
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

/// Some keys over a text. `says` is how the message starts, or NULL if it does not matter.
typedef struct range_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
    const char *says;
} range_row;

static bool row_is_right(const range_row *row, const blk_vim_state *state, const char *after) {
    if (strcmp(after, row->after) != 0 || state->cursor != row->cursor) return false;
    if (row->says == NULL) return true;
    const size_t size = strlen(row->says);
    return state->message.text_bytes >= size && memcmp(state->message.text, row->says, size) == 0;
}

static void check_rows(const range_row *rows, uint32_t count) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const range_row *row = &rows[index];
        char after[TEXT_BYTES];
        vim_world world;
        vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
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

/// After `:silent!`, and in what it runs, the keys and the commands that wait go on.
static void a_silent_error_ends_only_its_command(void) {
    static const range_row rows[] = {
        {"one two\nfoo, bar\nbaz one", "wd:silent! normal! f(j<CR>", "one  bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:g/./silent! normal! f,xA;<CR>",
            "ne two;\nfoo bar;\naz one;", 23, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! g/./normal! f,xA;<CR>",
            "ne two;\nfoo bar;\naz one;", 23, NULL},
        {"one two\nfoo, bar\nbaz one", "w:g/./normal! f,xA;<CR>", "one two\nfoo bar;\nbaz one", 17,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:let @q='f,xix'<CR>:silent! normal! 3@q<CR>",
            "one xf,xixf,xixwo\nfoo, bar\nbaz one", 14, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! f,xix<C-v><Esc><CR>",
            "one xwo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! :foo<C-v><CR>x<CR>",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal :foo<C-v><CR>x<CR>",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! `kx<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "wd:silent! normal! l`k<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "wc:silent! normal! l`k<CR>z<Esc>",
            "one zwo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "wc:silent! normal! l`kh<CR>z<Esc>",
            "one ztwo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "wc:silent! foo<CR>z<Esc>", "one ztwo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "wc:foo<CR>z<Esc>", "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q :silent! foo<lt>CR>x<CR>Q",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q :foo<lt>CR>x<CR>Q",
            "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q :silent! normal! f(<lt>CR>x<CR>Q",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q :normal! f(<lt>CR>x<CR>Q",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q :silent! s/zz/x/<lt>CR>x<CR>Q",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q :s/zz/x/<lt>CR>x<CR>Q",
            "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! foo|d<CR>", "one two\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:foo|d<CR>", "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! s/zz/x/|d<CR>", "foo, bar\nbaz one", 0, NULL},
        {"one two\nfoo, bar\nbaz one", "w:s/zz/x/|d<CR>", "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! g/./s/a/z/|s/o/0/<CR>",
            "0ne two\nf0o, bzr\nbzz 0ne", 17, NULL},
        {"one two\nfoo, bar\nbaz one", "w:g/./silent! s/a/z/|s/o/0/<CR>",
            "0ne two\nf0o, bzr\nbzz 0ne", 17, NULL},
        {"one two\nfoo, bar\nbaz one", "w:g/./s/zz/z/|s/o/0/<CR>", "0ne two\nf0o, bar\nbaz 0ne", 17,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! g/./foo<CR>", "one two\nfoo, bar\nbaz one", 17,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:g/./silent! foo|s/o/0/<CR>", "one two\nfoo, bar\nbaz one",
            17, NULL}};
    CHECK_ROWS(rows);
}

static void a_silent_error_waits_for_nobody(void) {
    static const range_row rows[] = {
        {"one two\nfoo, bar\nbaz one", "w:silent! g/./foo|s/o/0/<CR>", "one two\nfoo, bar\nbaz one",
            17, NULL},
        {"one two\nfoo, bar\nbaz one", "w:g/./foo|s/o/0/<CR>", "one two\nfoo, bar\nbaz one", 0,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! d|foo|d<CR>", "foo, bar\nbaz one", 0, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! i{<C-v><Esc>f(x<CR>",
            "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! 9999k2x<CR>", "one o\nfoo, bar\nbaz one",
            4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! d9kx<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! cwz<C-v><Esc>kx<CR>",
            "one \nfoo, bar\nbaz one", 3, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! rx<CR>", "one xwo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! 99rzx<CR>", "one wo\nfoo, bar\nbaz one",
            4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:onoremap ae :<lt>C-u>silent! normal! kV1j<lt>CR><CR>dae",
            "baz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one",
            "w:onoremap ae :<lt>C-u>silent! normal! kV1j<lt>CR><CR>caeNEW<Esc>", "NEW\nbaz one", 2,
            NULL},
        {"one two\nfoo, bar\nbaz one",
            "w:onoremap ae :<lt>C-u>silent! normal! kV1j<lt>CR><CR>caeNEW<Esc>j.", "NEW", 2, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent normal! f(x<CR>", "one two\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:sil! normal! f(x<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! keepjumps normal! f(x<CR>",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:keepjumps silent! normal! f(x<CR>",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! 2normal! f(x<CR>", "one two\noo, bar\nbaz one", 8,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! %normal! f,x<CR>", "ne two\nfoo bar\naz one", 15,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:%normal! f,x<CR>", "one two\nfoo bar\nbaz one", 16, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q f(x<CR>:silent! normal Qx<CR>",
            "one o\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:nnoremap Q f(x<CR>:normal Qx<CR>",
            "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! f(<CR>x", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "wv:<C-u>silent! normal! f(x<CR>",
            "one wo\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! vf(d<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! vi(d<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! ci(z<CR>", "one two\nfoo, bar\nbaz one",
            4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:normal! ci(z<CR>", "one two\nfoo, bar\nbaz one", 4, NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! di(x<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! d`kx<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
        {"one two\nfoo, bar\nbaz one", "w:silent! normal! >`kx<CR>", "one wo\nfoo, bar\nbaz one", 4,
            NULL},
    };
    CHECK_ROWS(rows);
}

/// `:'<,'>silent! 1d` is `:silent! '<,'>1d`, and that is one line more.
static void a_range_from_an_area_goes_on(void) {
    static const range_row rows[] = {
        {"// b\nfoo\nbar\nbaz", "Vj:silent! normal! iZ<C-v><Esc><CR>", "Z// b\nZfoo\nbar\nbaz", 6,
            NULL},
        {"// b\nfoo\nbar\nbaz", "Vj:silent! 1,2normal! iZ<C-v><Esc><CR>", "// b\nZfoo\nZbar\nbaz",
            10, NULL},
        {"// b\nfoo\nbar\nbaz", "jjv:silent! 1normal! iZ<C-v><Esc><CR>", "// b\nfoo\nZbar\nZbaz",
            14, NULL},
        {"// b\nfoo\nbar\nbaz", "jv:silent! 1d<CR>", "// b\nbaz", 5, NULL},
        {"// b\nfoo\nbar\nbaz", "jv:keepjumps 1d<CR>", "// b\nbaz", 5, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! +1d<CR>", "bar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! ,3d<CR>", "baz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! %d<CR>", "foo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! .,2d<CR>", "foo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v::1d<CR>", "bar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v: 1d<CR>", "bar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent!:1d<CR>", "bar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! 3<CR>", "// b\nfoo\nbar\nbaz", 13, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent!<CR>", "// b\nfoo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! 1normal! x|x<CR>", " b\no\nbar\nbaz", 3, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! 1y|d<CR>", "foo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! d|silent! foo|d<CR>", "foo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:silent! g/o/d<CR>", "// b\nfoo\nbar\nbaz", 0, NULL},
    };
    CHECK_ROWS(rows);
}

/// Also the one that `:` writes from an area. A `!` is refused too.
static void a_command_without_a_range_refuses_one(void) {
    static const range_row rows[] = {
        {"// b\nfoo\nbar\nbaz", "v:noh|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        {"// b\nfoo\nbar\nbaz", "v:set sw=3<CR>>>", "\t// b\nfoo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:let @a='x'<CR>\"aP", "// b\nfoo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:nnoremap Q x<CR>Qx", "/ b\nfoo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", ":1noh|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        // A number is of a window, a text or a step here, and so a mark or a search is none.
        {"// b\nfoo\nbar\nbaz", "V:q!<CR>", "// b\nfoo\nbar\nbaz", 0, "E16: Invalid range"},
        {"// b\nfoo\nbar\nbaz", ":/foo/bnext|d<CR>", "// b\nfoo\nbar\nbaz", 0,
            "E16: Invalid range"},
        {"// b\nfoo\nbar\nbaz", "v:undo|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E16: Invalid range"},
        {"// b\nfoo\nbar\nbaz", "V:qa!<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        {"// b\nfoo\nbar\nbaz", ":g/o/1noh<CR>", "// b\nfoo\nbar\nbaz", 5, "E481"},
        {"// b\nfoo\nbar\nbaz", ":%redo|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        {"// b\nfoo\nbar\nbaz", ":d!<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":g/o/d!<CR>", "// b\nfoo\nbar\nbaz", 5, "E477"},
        {"// b\nfoo\nbar\nbaz", ":1v!/o/d<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":t!.<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":m!0<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":>!<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":noh!|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":let! @a='x'|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":nmap! Q x|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":y!|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E477"},
        {"// b\nfoo\nbar\nbaz", ":set! sw=3|d<CR>", "foo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:marks|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        {"// b\nfoo\nbar\nbaz", "v:delm a|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        {"// b\nfoo\nbar\nbaz", "v:undo|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E16"},
        {"// b\nfoo\nbar\nbaz", "v:reg|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        {"// b\nfoo\nbar\nbaz", "v:mapclear|d<CR>", "// b\nfoo\nbar\nbaz", 0, "E481"},
        {"// b\nfoo\nbar\nbaz", "v:k a|d<CR>", "foo\nbar\nbaz", 0, NULL},
        {"// b\nfoo\nbar\nbaz", "v:=|d<CR>", "foo\nbar\nbaz", 0, NULL},
    };
    CHECK_ROWS(rows);
}

/// The one of the end that moved, for the commands that go to another line.
static void a_line_from_an_area_has_its_column(void) {
    static const range_row rows[] = {
        {"// b\nfoo\nbar\nbaz", "lvl:<CR>", "// b\nfoo\nbar\nbaz", 2, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:2<CR>", "// b\nfoo\nbar\nbaz", 11, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<C-u>2<CR>", "// b\nfoo\nbar\nbaz", 7, NULL},
        {"// b\nfoo\nbar\nbaz", "lv$:<CR>", "// b\nfoo\nbar\nbaz", 3, NULL},
        {"// b\nfoo\nbar\nbaz", "llvjh:2<CR>", "// b\nfoo\nbar\nbaz", 14, NULL},
        {"// b\nfoo\nbar\nbaz", "llvjo:1<CR>", "// b\nfoo\nbar\nbaz", 11, NULL},
        {"// b\nfoo\nbar\nbaz", "llVjk:<CR>", "// b\nfoo\nbar\nbaz", 2, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:t.<CR>", "// b\n// b\nfoo\nbar\nbaz", 7, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:t.<CR>j", "// b\n// b\nfoo\nbar\nbaz", 12, NULL},
        {"// b\nfoo\nbar\nbaz", "lv$:t.<CR>j", "// b\n// b\nfoo\nbar\nbaz", 12, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:m1<CR>", "// b\nfoo\nbar\nbaz", 2, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:p<CR>", "// b\nfoo\nbar\nbaz", 2, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<C-u>2|t.<CR>", "// b\nfoo\nfoo\nbar\nbaz", 11, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<C-u>noh|2<CR>", "// b\nfoo\nbar\nbaz", 7, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<C-u>2|noh<CR>", "// b\nfoo\nbar\nbaz", 7, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<Esc>j", "// b\nfoo\nbar\nbaz", 6, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:noh<CR>j", "// b\nfoo\nbar\nbaz", 6, NULL},
        {"// b\nfoo\nbar\nbaz", "lv$:<Esc>j", "// b\nfoo\nbar\nbaz", 6, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<C-u>normal! j<CR>", "// b\nfoo\nbar\nbaz", 6, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<C-u>2y<CR>j", "// b\nfoo\nbar\nbaz", 6, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:s/QQ/x/<CR>j", "// b\nfoo\nbar\nbaz", 6, NULL},
        {"// b\nfoo\nbar\nbaz", "lvl:<C-u>normal! :2<C-v><CR><CR>", "// b\nfoo\nbar\nbaz", 6, NULL},
        {"// b\nfoo\nbar\nbaz", ":normal! vl:2<C-v><CR><CR>", "// b\nfoo\nbar\nbaz", 10, NULL},
        {"// b\nfoo\nbar\nbaz", "d:normal! vl:2<C-v><CR><CR>", "ar\nbaz", 0, NULL},
    };
    CHECK_ROWS(rows);
}

static void a_hash_that_is_no_condition_is_a_letter(void) {
    static const range_row rows[] = {
        {"#define (a)", "%x", "#define (a", 9, NULL},
        {"#[a]foo_bar", "%iZ<Esc>", "#[aZ]foo_bar", 3, NULL},
        {"# [ ] (a)", "d%", " (a)", 0, NULL},
        {" # {a}\n#endif", "v%d", "\n#endif", 0, NULL},
        {"#if (a)\n(b)\n#endif", "%x", "#if (a)\n(b)\nendif", 12, NULL},
        {"#if (a)\n(b)\n#endif", "l%x", "#if (a\n(b)\n#endif", 5, NULL},
        {"#else (a)", "%x", "else (a)", 0, NULL},
        {"#endif (a)", "%x", "endif (a)", 0, NULL},
        {"#end (a)", "%x", "#end (a", 6, NULL},
        {"#\n(b)", "%x", "\n(b)", 0, NULL},
        {"  #if (a)\n  #endif", "%x", "  #if (a)\n  endif", 12, NULL},
    };
    CHECK_ROWS(rows);
}

/// `:9` alone goes to the last line. Before a `|` it is E16, and what follows is not done.
static void a_line_past_the_end_ends_what_follows(void) {
    static const range_row rows[] = {
        {"one\ntwo\nfoo", "l:9<CR>", "one\ntwo\nfoo", 9, NULL},
        {"one\ntwo\nfoo", "l:9|d<CR>", "one\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "l:9|<CR>", "one\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "l:1,9|d<CR>", "one\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "l:+9|d<CR>", "one\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "l:2|9|d<CR>", "one\ntwo\nfoo", 5, NULL},
        {"one\ntwo\nfoo", "l:9|noh<CR>", "one\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "l:9 \"x<CR>", "one\ntwo\nfoo", 9, NULL},
        {"one\ntwo\nfoo", "l:3|d<CR>", "one\ntwo", 4, NULL},
        {"one\ntwo\nfoo", "l:silent! 9|d<CR>", "two\nfoo", 0, NULL},
        {"one\ntwo\nfoo", "l:g/one/9|d<CR>", "one\ntwo\nfoo", 0, NULL},
        {"one\ntwo\nfoo", "lvj:keepjumps<CR>x", "oe\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "lvj:silent! <CR>x", "oe\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "lvj:keepjumps \"x<CR>x", "oe\ntwo\nfoo", 1, NULL},
        {"one\ntwo\nfoo", "lvj:keepjumps|d<CR>", "one\nfoo", 4, NULL},
        {"one\ntwo\nfoo", "lvj:keepjumps 2<CR>x", "one\ntwo\nfo", 9, NULL},
    };
    CHECK_ROWS(rows);
}

/// `range-turned` of docs/DIVERGENCES.md: nobody is asked, as Neovim does after `:silent`. The last
/// two are not so there, where a `:g` turns nothing.
static void a_turned_range_asks_nobody(void) {
    static const range_row rows[] = {
        {"a\nb\nc\nd", ":3,2d<CR>", "a\nd", 2, ""},
        {"a\nb\nc\nd", ":silent 3,2d<CR>", "a\nd", 2, ""},
        {"a\nb\nc\nd", ":silent 3,2m0<CR>", "b\nc\na\nd", 2, ""},
        {"a\nb\nc\nd", ":silent 3,2<CR>", "a\nb\nc\nd", 2, ""},
        {"a\nb\nc\nd", ":3,2d<CR>u", "a\nb\nc\nd", 0, NULL},
        {"a\nb\nc\nd", ":g/a/3,2d<CR>", "a\nd", 2, ""},
        {"a\nb\nc\nd", ":g/a/silent 3,2d<CR>", "a\nd", 2, ""},
    };
    CHECK_ROWS(rows);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_silent_error_ends_only_its_command),
        TEST_CASE(a_silent_error_waits_for_nobody), TEST_CASE(a_range_from_an_area_goes_on),
        TEST_CASE(a_command_without_a_range_refuses_one),
        TEST_CASE(a_line_from_an_area_has_its_column),
        TEST_CASE(a_hash_that_is_no_condition_is_a_letter),
        TEST_CASE(a_line_past_the_end_ends_what_follows), TEST_CASE(a_turned_range_asks_nobody)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
