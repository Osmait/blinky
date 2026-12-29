// `gw` with a `'textwidth'`, row by row, as Neovim 0.13 does it.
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

typedef struct wrap_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
} wrap_row;

static void check_rows(const wrap_row *rows, uint32_t count) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const wrap_row *row = &rows[index];
        char after[TEXT_BYTES];
        vim_world world;
        vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
        (void)vim_world_command(&world, "set commentstring=//\\ %s");
        (void)vim_world_keys(&world, row->keys);
        (void)vim_world_text(&world, after, sizeof(after));
        const uint32_t cursor = (uint32_t)vim_world_state(&world).cursor;
        if (strcmp(after, row->after) != 0 || cursor != row->cursor) {
            wrong += 1;
            (void)fprintf(stderr, "[%s] %s\n  gives [%s] at %u, and not [%s] at %u\n", row->text,
                row->keys, after, cursor, row->after, (uint32_t)row->cursor);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

static void paragraphs_are_joined_and_broken(void) {
    static const wrap_row rows[] = {
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>gwj", "aaa bbb\nccc ddd\neee fff", 0},
        {"aaa bbb ccc ddd\neee", ":set tw=8<CR>gwgw", "aaa bbb\nccc ddd\neee", 0},
        {"aaa\nbbb ccc\n\nddd", ":set tw=20<CR>gwG", "aaa bbb ccc\n\nddd", 0},
        {"aaa\n\n\nbbb\nccc", ":set tw=20<CR>gwG", "aaa\n\n\nbbb ccc", 0},
        {"aaa  bbb   ccc\nddd", ":set tw=20<CR>gwj", "aaa  bbb   ccc ddd", 0},
        {"aaa   \nbbb  ", ":set tw=20<CR>gwj", "aaa   bbb  ", 0},
        {"aaa   \nbbb", ":set tw=4<CR>gwj", "aaa\nbbb", 0},
        {"aaaaaaaaaaaa bb\ncc", ":set tw=8<CR>gwj", "aaaaaaaaaaaa\nbb cc", 0},
        {"aa bb cc", ":set tw=1<CR>gwgw", "aa\nbb\ncc", 0},
        {"aaa.\nbbb", ":set tw=20<CR>gwj", "aaa. bbb", 0},
        {"aaa.\nbbb", ":set tw=20 js<CR>gwj", "aaa.  bbb", 0},
        {"aaa\n)bbb ccc", ":set tw=5<CR>gwj", "aaa)bbb\nccc", 0},
        {"a aaa\n)b\n)c dd", ":set tw=6<CR>gwG", "a\naaa)b)c\ndd", 0},
        {"\xC3\xA9\xE6\x97\xA5 \xE6\x97\xA5 aaa\nbbb", ":set tw=8<CR>gwj",
            "\xC3\xA9\xE6\x97\xA5 \xE6\x97\xA5\naaa bbb", 0},
        {"aaa\tbbb ccc", ":set tw=11<CR>gwgw", "aaa\tbbb\nccc", 0},
        {"aaa\n.PP\nbbb", ":set tw=20<CR>gwG", "aaa\n.PP\nbbb", 0},
        {"", ":set tw=5<CR>gwgw", "", 0},
        {"   ", ":set tw=1<CR>gwgw", "   ", 0},
    };
    CHECK_ROWS(rows);
}

static void the_indentation_is_the_one_of_the_first_line(void) {
    static const wrap_row rows[] = {
        {"  aaa bbb ccc\nddd", ":set tw=8<CR>gwj", "  aaa\n  bbb\n  ccc\n  ddd", 0},
        {"  aaa bbb ccc\nddd", ":set tw=8 noai<CR>gwj", "  aaa\nbbb ccc\nddd", 0},
        {"aaa\n    bbb\nccc", ":set tw=20<CR>gwG", "aaa bbb ccc", 0},
        {"        aaa", ":set tw=16 noet<CR>gwgw", "\taaa", 0},
        {"\taaa bbb ccc", ":set tw=16 et<CR>gwgw", "        aaa bbb\n        ccc", 0},
        {"aaa\n\n        bbb\n        ccc", ":set tw=20 noet<CR>gwG`.", "aaa\n\n\tbbb ccc", 5},
    };
    CHECK_ROWS(rows);
}

static void comments_keep_their_sign(void) {
    static const wrap_row rows[] = {
        {"// aaa bbb\n// ccc ddd eee", ":set tw=14<CR>gwj", "// aaa bbb ccc\n// ddd eee", 0},
        {"//aaa bbb\n//ccc", ":set tw=6<CR>gwj", "//aaa\n//bbb\n//ccc", 0},
        {"// aaa\n//\n// bbb\n// ccc", ":set tw=40<CR>gwG", "// aaa\n//\n// bbb ccc", 0},
        {"// aaa\n/// bbb", ":set tw=40<CR>gwj", "// aaa bbb", 0},
        {"fff\n// aaa", ":set tw=40<CR>gwj", "fff\n// aaa", 0},
        {"aaa // bbb\n// ccc", ":set tw=40<CR>gwj", "aaa // bbb ccc", 0},
        {"aaa \"//\" b\n// ccc", ":set tw=40<CR>gwj", "aaa \"//\" b\n// ccc", 0},
        {"/* aaa\n * bbb\n * ccc\n */\nddd\neee", ":set tw=40<CR>gwG",
            "/* aaa bbb ccc\n */\nddd eee", 0},
        {"/* aaa bbb ccc ddd */", ":set tw=10<CR>gwgw", "/* aaa bbb\n * ccc ddd\n * */", 0},
        {"/* aaa bbb */ ccc ddd eee", ":set tw=10<CR>gwgw", "/* aaa bbb\n * */ ccc\nddd eee", 0},
        {" * aaa bbb */ ccc ddd eee", ":set tw=10<CR>gwgw", " * aaa bbb\n * */ ccc\n ddd eee", 0},
        {"aaa bbb\n* ccc ddd", ":set tw=7<CR>gwj", "aaa bbb\n* ccc\n* ddd", 0},
        {"/* aaa\n   bbb */", ":set tw=40<CR>gwj", "/* aaa\n   bbb */", 0},
        {"// aaa\n// bbb ccc ddd", ":set tw=10 fo-=q<CR>gwj", "// aaa //\nbbb ccc\nddd", 0},
        {"  // aaa\n  bbb", ":set cms=<CR>:set tw=40<CR>gwj", "  // aaa bbb", 0},
        {"\t// aaa bbb ccc ddd\n\t// eee", ":set tw=20 noai<CR>gwj",
            "\t// aaa bbb\n\t// ccc ddd\n\t// eee", 0},
    };
    CHECK_ROWS(rows);
}

/// The names are of `docs/DIVERGENCES.md`. A `//` that Neovim puts before code takes it out of the
/// program, and nobody sees it.
// A blank with a mark over it, as U+0301, is a letter of its word.
static void a_blank_with_a_mark_is_no_gap(void) {
    static const wrap_row rows[] = {
        {"  \xCC\x81"
         "bb cc dd ee",
            ":set tw=6<CR>gwgw",
            "  \xCC\x81"
            "bb\n  cc\n  dd\n  ee",
            0},
        {"aa \xCC\x81"
         "bb cc dd",
            ":set tw=6<CR>gwgw",
            "aa \xCC\x81"
            "bb\ncc dd",
            0},
        {"aa  \xCC\x81"
         "bb cc dd",
            ":set tw=6<CR>gwgw",
            "aa  \xCC\x81"
            "bb\ncc dd",
            0},
        {" \xCC\x81 aa bb", ":set tw=4<CR>gwgw", " \xCC\x81 aa\n bb", 0},
        {"// \xCC\x81"
         "aa bb cc",
            ":set tw=8<CR>gwgw",
            "// \xCC\x81"
            "aa bb\n// cc",
            0},
        {"aa bb \xCC\x81 cc", ":set tw=5<CR>gwgw", "aa\nbb \xCC\x81\ncc", 0},
        {"  \xCC\x81", ":set tw=5<CR>gwgw", "  \xCC\x81", 0},
        {"aa\n \xCC\x81"
         "bb",
            ":set tw=20<CR>gwj",
            "aa \xCC\x81"
            "bb",
            0},
        // At the end of a line it is what goes between two words.
        {"a \xEF\xB8\x8F\nb", ":set tw=40<CR>gwip",
            "a \xEF\xB8\x8F"
            "b",
            0},
        {"a \xEF\xB8\x8F\nb", ":set tw=3<CR>gwG",
            "a \xEF\xB8\x8F"
            "b",
            0},
        {"aa bb \xCC\x81\ncc\n", ":set tw=5<CR>gwG",
            "aa\nbb \xCC\x81"
            "cc\n",
            0},
        {"",
            ":set tw=6<CR>iaa \xCC\x81"
            "bb cc dd<Esc>",
            "aa \xCC\x81"
            "bb\ncc dd",
            12},
    };
    CHECK_ROWS(rows);
}

static void what_is_another_way_on_purpose(void) {
    static const wrap_row rows[] = {
        // `wrap-comment`: `// aaa int x = 1;` there.
        {"// aaa\nint x = 1;", ":set tw=40<CR>gwj", "// aaa\nint x = 1;", 0},
        {"// aaa\n// bbb\nfff\nggg", ":set tw=40<CR>gwG", "// aaa bbb\nfff ggg", 0},
        {"aaa bbb // ccc ddd eee", ":set tw=7<CR>gwgw", "aaa bbb\n// ccc\nddd eee", 0},
        // `wrap-indentation`: at the end of the first line there, and at the start of this one.
        {"  aaa bbb\n  ccc\n", ":set tw=9<CR>j0gwk", "  aaa bbb\n  ccc\n", 10},
        {"a\n    b", ":set tw=9<CR>jgwk", "a b", 1},
        // `wrap-nothing`: it is a step of undo there, so the letter does not come back.
        {"aaa bbb", "x:set tw=9<CR>gwgwu", "aaa bbb", 0},
    };
    CHECK_ROWS(rows);
}

static void the_cursor_stays_on_its_letter(void) {
    static const wrap_row rows[] = {
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>9lgwj", "aaa bbb\nccc ddd\neee fff", 9},
        {"aaa bbb ccc ddd", ":set tw=8<CR>7lgwgw", "aaa bbb\nccc ddd", 6},
        {"aaa bbb ccc ddd", ":set tw=8<CR>7lgwgwjix<Esc>", "aaa bbb\nccc ddxd", 14},
        {"aaa\n   bbb\nccc", ":set tw=20<CR>jlgwk", "aaa bbb\nccc", 3},
        {"aaa\n   bbb\nccc", ":set tw=20<CR>j4lgwk", "aaa bbb\nccc", 5},
        {"// aaa\n// bbb", ":set tw=20<CR>jlgwk", "// aaa bbb", 7},
        {"// aaa bbb\n// ccc", ":set tw=10<CR>jgwk", "// aaa bbb\n// ccc", 14},
        {"aaa bbb ccc ddd\neee fff\nggg", ":set tw=8<CR>lvjgw", "aaa bbb\nccc ddd\neee fff\nggg",
            17},
        {"aaa bbb ccc ddd\neee fff\nggg", ":set tw=8<CR>lvjgwu", "aaa bbb ccc ddd\neee fff\nggg",
            1},
        {"aaa\nbbb\nccc", ":set tw=8<CR><C-v>jgw", "aaa bbb\nccc", 4},
        {"aaa\nbbb\nccc\nddd", ":set tw=8<CR>Vjgwj.", "aaa bbb\nccc ddd", 14},
    };
    CHECK_ROWS(rows);
}

static void marks_undo_and_repeat_know_it(void) {
    static const wrap_row rows[] = {
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>gwju", "aaa bbb ccc ddd\neee fff", 0},
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>4lgwju.", "aaa bbb\nccc ddd\neee fff", 4},
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>fdma0gwj`a", "aaa bbb\nccc ddd\neee fff", 12},
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>gwj`.", "aaa bbb\nccc ddd\neee fff", 14},
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>9lgwj`[", "aaa bbb\nccc ddd\neee fff", 6},
        {"aaa bbb ccc ddd", ":set tw=8<CR>9lgwgw`[", "aaa bbb\nccc ddd", 0},
        {"  aaa bbb ccc ddd\neee", ":set tw=8<CR>9lgww`[", "  aaa\n  bbb\n  ccc\n  ddd\neee", 4},
        {"aaa bbb ccc ddd\neee fff", ":set tw=8<CR>gwj`]", "aaa bbb\nccc ddd\neee fff", 16},
        {"aaa\nbbb\nccc", ":set tw=20<CR>gwj`.", "aaa bbb\nccc", 8},
        {"aaa bbb\ncccx\nddd", ":set tw=8<CR>gwG`.", "aaa bbb\ncccx ddd", 6},
        {"    aaa\n\nbbb", ":set tw=20 noet ts=2<CR>2lma0gwgw`a", "\t\taaa\n\nbbb", 2},
        // `U` is of one line, and this is not.
        {"aaa bbb ccc\nd", ":set tw=8<CR>xgwgwU", "aa bbb\nccc\nd", 0},
        {"        aaa\nd", ":set tw=20 noet<CR>gwgwU", "        aaa\nd", 0},
    };
    CHECK_ROWS(rows);
}

static void the_lines_are_the_ones_of_the_motion(void) {
    static const wrap_row rows[] = {
        // `gww` is `gw` up to the next word.
        {"aaa bbb ccc\nddd", ":set tw=8<CR>gww", "aaa bbb\nccc\nddd", 0},
        {"(aa\nbb", ":set tw=12<CR>2gww", "(aa\nbb", 0},
        {"aaa\n;b\nccc", ":set tw=12<CR>3gww", "aaa ;b\nccc", 0},
        {"aaa\n;b\nccc", ":set tw=12<CR>3gwgw", "aaa ;b ccc", 0},
        {"aaa\nbbb\nccc", ":set tw=12<CR>9gwgw", "aaa bbb ccc", 0},
        {"aaa\nbbb ccc", ":set tw=5<CR>j2gwgw", "aaa\nbbb ccc", 4},
        {"aaa\nbbb\n\nccc", ":set tw=12<CR>gwap", "aaa bbb\n\nccc", 0},
        {"aaa\nbbb\n\nccc", ":set tw=12<CR>gw}`]", "aaa bbb\n\nccc", 8},
        {"aaa bbb ccc", ":set tw=8<CR>gwgq", "aaa bbb ccc", 0},
        {"aaa bbb ccc", ":set tw=8<CR>gqgw", "aaa bbb ccc", 0},
    };
    CHECK_ROWS(rows);
}

/// Without a width, and always for `gq`, the app does it.
static void without_a_width_the_app_is_asked(void) {
    static const char *const keys[] = {"gwj", ":set tw=5<CR>gqj", ":set tw=5<CR>gwj"};
    for (uint32_t index = 0; index < 3; index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("aaa bbb\nccc"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        blk_vim_event event = {.size = sizeof(event)};
        uint32_t asked = 0;
        while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
            asked += event.kind == BLK_VIM_EVENT_REQUEST ? 1U : 0U;
        }
        TEST_CHECK(asked == (index < 2 ? 1U : 0U));
        vim_world_check(&world, index < 2 ? "aaa bbb\nccc" : "aaa\nbbb\nccc", 0);
        vim_world_close(&world);
    }
}

/// The first corner of the block, and not the start of its first line.
static void the_mark_of_a_wrapped_block_is_its_corner(void) {
    static const wrap_row rows[] = {{"-7", ":set tw=5<CR>l<C-v>gw0`[", "-7", 1},
        {"-7\nx", ":set tw=5<CR>l<C-v>jgw0`[", "-7 x", 1},
        {"-7 a b", ":set tw=4<CR>l<C-v>gw0`[", "-7 a\nb", 1},
        {"abcd\nefgh", ":set tw=20<CR>3l<C-v>jhgw0`[", "abcd efgh", 2},
        {"\xE6\x97\xA5xy\nab", ":set tw=20<CR>l<C-v>jgw0`[", "\xE6\x97\xA5xy ab", 3}};
    CHECK_ROWS(rows);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(paragraphs_are_joined_and_broken),
        TEST_CASE(the_indentation_is_the_one_of_the_first_line),
        TEST_CASE(comments_keep_their_sign), TEST_CASE(a_blank_with_a_mark_is_no_gap),
        TEST_CASE(what_is_another_way_on_purpose), TEST_CASE(the_cursor_stays_on_its_letter),
        TEST_CASE(marks_undo_and_repeat_know_it), TEST_CASE(the_lines_are_the_ones_of_the_motion),
        TEST_CASE(without_a_width_the_app_is_asked),
        TEST_CASE(the_mark_of_a_wrapped_block_is_its_corner)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
