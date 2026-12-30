// The keys that go by rows of the screen, in a view that wraps and where not all is measured, or
// something is hidden.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define COLUMNS 80U
#define ROWS 24U
#define READ_LINES 200U
#define READ_ROWS 10U

/// Line `n` has `n * 37 % modulo` words. The last one has no line break.
static const char *lines_of_words(uint32_t lines, uint32_t modulo) {
    static char text[WORLD_DOCUMENT_BYTES];
    uint32_t size = 0;
    for (uint32_t line = 0; line < lines; line += 1) {
        for (uint32_t word = 0; word < line * 37U % modulo; word += 1) {
            TEST_CHECK(size + 8U < sizeof(text));
            (void)memcpy(text + size, "word ", 5);
            size += 5;
        }
        if (line + 1U < lines) text[size++] = '\n';
    }
    text[size] = 0;
    return text;
}

static void open_words(vim_world *world, uint32_t lines, uint32_t modulo) {
    vim_world_open(world, vim_piece(lines_of_words(lines, modulo)), 0,
        (vim_world_size){.columns = COLUMNS, .rows = ROWS});
}

static void measure_all(const vim_world *world) {
    uint32_t steps = 0;
    while (blk_view_step(world->view) == 0) {
        steps += 1;
        TEST_CHECK(steps < 100000);
    }
}

/// The line of the cursor, from one.
static uint32_t line_of(vim_world *world) {
    blk_place place = {0};
    const uint64_t cursor = vim_world_state(world).cursor;
    TEST_CHECK(blk_text_place(blk_document_text(world->document), cursor, &place) == BLK_OK);
    return (uint32_t)place.line + 1U;
}

/// Some keys, one after the other. With `is_measured`, all the lines are before each one.
static uint32_t type_all(const char *const *keys, uint32_t lines, bool is_measured) {
    vim_world world;
    open_words(&world, lines, 30);
    for (uint32_t index = 0; keys[index] != NULL; index += 1) {
        if (is_measured) measure_all(&world);
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
    }
    const uint32_t line = line_of(&world);
    vim_world_close(&world);
    return line;
}

/// The rows of many lines are a guess after they change. What the keys do does not depend on it.
static void rows_that_nobody_measured_are_right_too(void) {
    static const char *const keys[][8] = {
        {"G", ":%s/word/longer/<CR>", "<C-d>"},
        {"G", ":%s/word/a/g<CR>", "gj"},
        {"G", ":%s/word/a/g<CR>", "<C-b>"},
        {"G", ":%s/word/a/g<CR>", "<C-u>"},
        {"G", ":%s/word/a/g<CR>", "9gk"},
        {"G", ":%s/word/a/g<CR>", "<C-b>", "<C-f>"},
        {"30G", ":%s/word/longer/g<CR>", "<C-f>", "30gj"},
        {"30G", ":%s/word/longer/g<CR>", "99gk"},
        {"30G", ":%s/word/longer/g<CR>", "<C-u>", "<C-y>", "L"},
        {"G", "qa", "dd", "<C-u>", "q", "5@a"},
        {":nnoremap Q 50G:%s/word/a/g<lt>CR>gj<CR>", "G", "Q"},
    };
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        const uint32_t lines = index < 9 ? 60U : 200U;
        TEST_CHECK(type_all(keys[index], lines, false) == type_all(keys[index], lines, true));
    }
    TEST_CHECK(type_all(keys[2], 60, false) == 45);
}

static void another_width_leaves_the_rows_right(void) {
    uint32_t lines[2] = {0, 0};
    for (uint32_t index = 0; index < 2; index += 1) {
        vim_world world;
        open_words(&world, 60, 30);
        measure_all(&world);
        TEST_CHECK(vim_world_keys(&world, "G") == BLK_OK);
        const blk_view_settings settings = vim_world_settings(COLUMNS - 10U, ROWS);
        TEST_CHECK(blk_view_settings_set(world.view, &settings) == BLK_OK);
        if (index == 1) measure_all(&world);
        TEST_CHECK(vim_world_keys(&world, "30gk") == BLK_OK);
        lines[index] = line_of(&world);
        vim_world_close(&world);
    }
    TEST_CHECK(lines[0] == lines[1]);
}

static void open_any(vim_world *world, uint32_t run) {
    open_words(world, 60U + (run % 3U * 40U), 20U + (run % 50U));
    if (run % 4U == 0) TEST_CHECK(blk_view_lines_hide(world->view, 50, 10) == BLK_OK);
    if (run % 7U == 0) TEST_CHECK(blk_view_lines_hide(world->view, 0, 5) == BLK_OK);
    if (run % 5U == 0) TEST_CHECK(vim_world_command(world, "set scrolloff=3") == BLK_OK);
}

/// An edit and a key of rows in the same call, in any order. Where they go is the same if the app
/// measured everything before.
static void any_edit_may_go_before_a_key_of_rows(void) {
    static const char *const edits[] = {"dd", "p", "J", "yyp", "u", "dG", "3dk", "Aword word<Esc>",
        ":%s/word/a/g<CR>", ":%s/word/longer/g<CR>", ">>", "ggP", "cc<Esc>", "zz", "G", "20G"};
    static const char *const rows[] = {"gj", "gk", "<C-d>", "<C-u>", "<C-f>", "<C-b>", "9gj", "9gk",
        "g$", "H", "L", "M", "<C-e>", "<C-y>", "zt", "zb"};
    enum { EDITS = sizeof(edits) / sizeof(edits[0]) };
    enum { ROW_KEYS = sizeof(rows) / sizeof(rows[0]) };
    test_random random = {.state = 195};
    for (uint32_t run = 0; run < 20; run += 1) {
        vim_world world;
        vim_world measured;
        open_any(&world, run);
        open_any(&measured, run);
        for (uint32_t key = 0; key < 8; key += 1) {
            const char *edit = edits[test_random_next(&random) % EDITS];
            const char *row = rows[test_random_next(&random) % ROW_KEYS];
            char keys[64];
            (void)snprintf(keys, sizeof(keys), "%s%s", edit, row);
            measure_all(&measured);
            TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
            TEST_CHECK(vim_world_keys(&measured, keys) == BLK_OK);
            TEST_CHECK(vim_world_state(&world).cursor == vim_world_state(&measured).cursor);
        }
        vim_world_close(&world);
        vim_world_close(&measured);
    }
}

/// Many rows are gone at once, and it is the same as to go some of them each time.
static void many_rows_are_as_a_few_each_time(void) {
    static const char *const keys[][2] = {{"2000gj", "1000gj1000gj"}, {"G2000gk", "G1000gk1000gk"},
        {"1025gj", "1024gjgj"}, {"99999999gj", "999gj999gj999gj"},
        {"G99999999gk", "G999gk999gk999gk"}};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        uint64_t cursors[2] = {0, 0};
        for (uint32_t way = 0; way < 2; way += 1) {
            vim_world world;
            open_words(&world, 1100, 40);
            TEST_CHECK(blk_view_lines_hide(world.view, 700, 90) == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, keys[index][way]) == BLK_OK);
            cursors[way] = vim_world_state(&world).cursor;
            vim_world_close(&world);
        }
        TEST_CHECK(cursors[0] == cursors[1]);
    }
}

/// What is hidden at the end of the text has no row after it.
/// The app may hide the line of the cursor and tell nobody, and a hidden line has no rows.
static void the_line_of_the_cursor_may_be_hidden(void) {
    static const char *const keys[] = {
        "gj", "gk", "3gj", "g$", "2g$", "g0", "gm", "<C-d>", "<C-u>", "<C-f>", "<C-b>", "<C-e>"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        open_words(&world, 20, 60);
        TEST_CHECK(vim_world_keys(&world, "9Gw") == BLK_OK);
        TEST_CHECK(blk_view_lines_hide(world.view, 6, 5) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        vim_world_close(&world);
    }
}

static void the_last_lines_may_be_hidden(void) {
    vim_world world;
    open_words(&world, 20, 60);
    TEST_CHECK(blk_view_lines_hide(world.view, 17, 3) == BLK_OK);
    measure_all(&world);
    TEST_CHECK(vim_world_keys(&world, "G:%s/word/a/g<CR>") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "gg99gj") == BLK_OK);
    TEST_CHECK(line_of(&world) == 17);
    TEST_CHECK(vim_world_keys(&world, "<C-b><C-f><C-d><C-u>LzbzzztG") == BLK_OK);
    vim_world_close(&world);
}

/// They have the row of the first line that is seen, and are not lines above it.
static void the_first_lines_may_be_hidden(void) {
    static const struct {
        const char *keys;
        uint32_t lines[2]; // Without `'scrolloff'`, and with 3.
    } cases[] = {{"7G", {7, 7}}, {"6G", {6, 6}}, {"gg20G7G", {7, 7}}, {"G7G", {7, 7}},
        {"G6Gzt", {6, 6}}, {"6Gzz", {6, 6}}, {"50G<C-b>", {39, 36}}, {"9G<C-u>", {6, 6}},
        {"7Ggk", {6, 6}}, {"7G9gk", {6, 6}}, {"7G<C-e><C-y><C-y>", {7, 10}}};
    static char text[512];
    for (uint32_t line = 0; line < 100; line += 1)
        (void)memcpy(text + ((size_t)line * 2U), "a\n", 3);
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        for (uint32_t off = 0; off < 2; off += 1) {
            vim_world world;
            vim_world_open(
                &world, vim_piece(text), 10, (vim_world_size){.columns = COLUMNS, .rows = ROWS});
            const char *set = off == 0 ? "set scrolloff=0" : "set scrolloff=3";
            TEST_CHECK(vim_world_command(&world, set) == BLK_OK);
            TEST_CHECK(blk_view_lines_hide(world.view, 0, 5) == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
            TEST_CHECK(line_of(&world) == cases[index].lines[off]);
            vim_world_close(&world);
        }
    }
}

/// Three bytes for each letter that is seen, in a line that is longer than what is measured at
/// once.
static void a_very_long_line_has_rows_too(void) {
    static char text[WORLD_DOCUMENT_BYTES];
    static const char *const keys[] = {"<C-d>", "<C-d>", "<C-f>", "gj", "50gj", "<C-u>", "<C-b>",
        "G", "gk", "<C-u>", "gg", "<C-d>"};
    static const uint32_t sizes[] = {50000, 65600, 80000};
    for (uint32_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index += 1) {
        uint32_t size = 8;
        (void)memcpy(text, "one two ", 8);
        while (size + 7U < sizes[index]) {
            (void)memcpy(text + size, "\xC3\xA9 e\xCC\x81", 6);
            size += 6;
        }
        text[size] = 0;
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 34, .rows = 7});
        for (uint32_t key = 0; key < sizeof(keys) / sizeof(keys[0]); key += 1) {
            const blk_result result = vim_world_keys(&world, keys[key]);
            TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
            TEST_CHECK(vim_world_state(&world).cursor <= size);
        }
        vim_world_close(&world);
    }
}

static blk_view_box row_box(const vim_world *world, uint64_t place) {
    blk_view_box box = {.size = sizeof(box)};
    TEST_CHECK(blk_view_box_get(world->view, place, 0, &box) == BLK_OK);
    return box;
}

/// The view counts the rows of a line of more than 64 KiB in parts, and until then the ones near
/// its end have a number that is a guess. Each world starts without any part counted, and what the
/// view says at the end is the answer.
static void a_row_of_a_very_long_line_is_found_from_its_end(void) {
    static char text[WORLD_DOCUMENT_BYTES];
    static const struct {
        const char *keys;
        uint32_t rows_back; // From the row of the cursor to the one where it goes.
        bool has_column;    // Without one, it is the one of the cursor.
        uint32_t column;
    } moves[] = {{"gk", 1, false, 0}, {"3gk", 3, false, 0}, {"g0", 0, true, 0}, {"gm", 0, true, 11},
        {"g$", 0, true, 21}, {"gkgj", 0, false, 0}, {"40gk", 40, false, 0}, {"gkg$", 1, true, 21}};
    bool is_good = true;
    for (uint32_t size = 66000; size < 100000; size += 6007) {
        for (uint32_t index = 0; index < sizeof(moves) / sizeof(moves[0]); index += 1) {
            (void)memset(text, 'a', size);
            text[size] = 0;
            vim_world world;
            const uint64_t place = size - 40U;
            vim_world_open(
                &world, vim_piece(text), place, (vim_world_size){.columns = 22, .rows = 4});
            TEST_CHECK(vim_world_keys(&world, moves[index].keys) == BLK_OK);
            const uint64_t cursor = vim_world_state(&world).cursor;
            const uint32_t width = row_box(&world, 1).left;
            const blk_view_box now = row_box(&world, cursor);
            const blk_view_box from = row_box(&world, place);
            const uint32_t left = moves[index].has_column ? moves[index].column * width : from.left;
            if (from.row - now.row != moves[index].rows_back || now.left != left) {
                (void)fprintf(stderr, "%s in %u: %u rows and %u\n", moves[index].keys, size,
                    from.row - now.row, now.left);
                is_good = false;
            }
            vim_world_close(&world);
        }
    }
    TEST_CHECK(is_good);
}

/// Keys in a view that measures its letters, and nobody has said how wide any is. NULL as the text
/// of the world that knows them all.
static uint64_t type_without_widths(const char *text, const char *keys, bool wraps, bool measures) {
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 20, .rows = 6});
    blk_view_settings settings = vim_world_settings(20, 6);
    if (measures) settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    settings.wrap = wraps ? BLK_WRAP_ON : BLK_WRAP_OFF;
    TEST_CHECK(blk_view_settings_set(world.view, &settings) == BLK_OK);
    const blk_result result = vim_world_keys(&world, keys);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO || result == BLK_NEEDS_WIDTHS);
    const uint64_t cursor = vim_world_state(&world).cursor;
    vim_world_close(&world);
    return cursor;
}

/// Without a width there is no place in a row, but a line that does not wrap has only one. With
/// wrapping, only that it goes on.
static void letters_of_a_width_that_nobody_knows(void) {
    static char lines[9000];
    static char part[9100];
    static const char *const keys[] = {"jlgj", "jlgk", "jlg0", "jlgm", "jlg$", "jlg^", "jl2g$",
        "jl<C-d>", "jl<C-u>", "jl<C-f>", "jl<C-b>", "jl<C-e>", "jl<C-y>", "jlzt", "jlzz", "jlzb",
        "jlL", "jlM", "jlH", "jl2000gj", "G2000gk", "jl1025gj", "G1025gk", "3jdgj", "Glgkgk",
        "jldgj", "G$<C-b><C-f>"};
    size_t used = 0;
    for (uint32_t line = 0; line < 2800; line += 1) {
        (void)memcpy(&lines[used], line == 0 ? "\n" : "bb\n", line == 0 ? 1 : 3);
        used += line == 0 ? 1 : 3;
    }
    lines[used] = 0;
    // A line that is measured in two parts, and the second one has other letters.
    static const char end[] = "\u00E9\u00E9 b\nbb\n\ncc";
    (void)memset(part, 'a', 9000);
    (void)memcpy(&part[9000], end, sizeof(end));
    const char *const texts[] = {"\nbb", "\nbb\n\n\u00E9\u00E9 b\nbb", lines, part};
    for (uint32_t text = 0; text < sizeof(texts) / sizeof(texts[0]); text += 1) {
        for (uint32_t key = 0; key < sizeof(keys) / sizeof(keys[0]); key += 1) {
            const uint64_t now = type_without_widths(texts[text], keys[key], false, true);
            const uint64_t known = type_without_widths(texts[text], keys[key], false, false);
            // The ones that move the screen need the letters of its first row.
            const bool is_same = text < 3 && strchr(keys[key], '<') == NULL;
            if (is_same && now != known) {
                (void)fprintf(stderr, "%s in the text %u: %u and not %u\n", keys[key], text,
                    (uint32_t)now, (uint32_t)known);
            }
            TEST_CHECK(!is_same || now == known);
            (void)type_without_widths(texts[text], keys[key], true, true);
        }
    }
}

/// Without wrapping a line has one row, so no key counts the letters of the other lines: it would
/// cost as much as all that is out of the screen. The lines after the first three end with the only
/// letter of a width that nobody knows, and the view says if something needed it. The first ones
/// are where the cursor and the top of the screen go, which are looked at whole.
static void without_wrapping_no_key_reads_the_other_lines(void) {
    static const char *const keys[] = {"l", "h", "x", "w", "$", "0", "ia<Esc>", "rb", "dw", "~",
        "yy", "p", "u", "gm", "g$", "zt", "zz", "zb", "<C-e>", "<C-y>", "H", "gUw", "D", "."};
    static char text[8192];
    uint32_t size = 0;
    for (uint32_t line = 0; line < 40; line += 1) {
        (void)memset(&text[size], 'a', 100);
        size += 100;
        const char *end = line < 3 ? "\n" : "\u00E9\n";
        (void)memcpy(&text[size], end, strlen(end));
        size += (uint32_t)strlen(end);
        TEST_CHECK(size + 200U < sizeof(text));
    }
    text[size] = 0;
    blk_letter_width letters['~' - '!' + 1];
    for (uint32_t index = 0; index < sizeof(letters) / sizeof(letters[0]); index += 1) {
        letters[index] = (blk_letter_width){.text_bytes = 1, .width = 8};
        letters[index].text[0] = (uint8_t)('!' + index);
    }
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 20, .rows = 6});
        blk_view_settings settings = vim_world_settings(20, 6);
        settings.flags |= BLK_VIEW_MEASURES_LETTERS;
        settings.wrap = BLK_WRAP_OFF;
        TEST_CHECK(blk_view_settings_set(world.view, &settings) == BLK_OK);
        TEST_CHECK(blk_view_widths_set(world.view, letters, '~' - '!' + 1) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, keys[index]) != BLK_NEEDS_WIDTHS);
        const uint32_t missing = blk_view_widths_missing(world.view, NULL, 0);
        if (missing > 0) (void)fprintf(stderr, "%s asks for %u\n", keys[index], missing);
        TEST_CHECK(missing == 0);
        vim_world_close(&world);
    }
}

/// `3g$` with less than three rows fails, and leaves the cursor at the end of the last one.
static void too_many_rows_go_to_the_last_one(void) {
    static const struct {
        const char *text;
        const char *keys;
        uint64_t cursor;
    } rows[] = {
        {"abc\nde", "2g$", 5}, {"abc\nde", "3g$", 5}, {"abc\nde", "d3g$", 5}, {"abc", "3g$", 2}};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(rows[index].text), 0,
            (vim_world_size){.columns = COLUMNS, .rows = ROWS});
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        vim_world_check(&world, rows[index].text, rows[index].cursor);
        vim_world_close(&world);
    }
}

/// After `g$` with a count, `j` and `gj` go to the end of each row. As Neovim 0.13 with ten
/// columns.
static void the_end_of_some_rows_stays_the_end(void) {
    static const char text[] =
        "abcdefghijklmnopqrstuvwxyz0123456789ABCD\nshort\n"
        "abcdefghijklmnopqrstuvwxyz0123456789ABCDEFGH\nx\nabcdefghijklmnopqrstuvwxyz";
    static const struct {
        const char *keys;
        uint64_t cursor;
    } rows[] = {
        {"g$gj", 19},
        {"2g$gj", 29},
        {"2g$gjgj", 39},
        {"2g$j", 45},
        {"2g$jj", 90},
        {"g$j", 45},
        {"g$jj", 56},
        {"3g$gj", 39},
        {"3g$gk", 19},
        {"3g$gkgk", 9},
        {"2g$gk", 9},
        {"gj2g$gj", 39},
        {"2g$gjgjgjgj", 56},
        {"9g$gj", 90},
        {"5g$gkgk", 29},
        {"2g$k", 19},
        {"j2g$gj", 66},
        {"99g$gk", 113},
        {"4g$gj", 45},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 2, (vim_world_size){.columns = 10, .rows = 22});
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        vim_world_check(&world, text, rows[index].cursor);
        vim_world_close(&world);
    }
}

/// `<S-Up>` and `<S-Down>` are the keys of a page, in all the modes that have them.
static void shift_and_an_arrow_go_a_page(void) {
    static const char *const pairs[][2] = {{"<S-Down>", "<PageDown>"}, {"20G<S-Up>", "20G<PageUp>"},
        {"2<S-Down>", "2<PageDown>"}, {"v<S-Down>d", "v<PageDown>d"},
        {"20GV<S-Up>d", "20GV<PageUp>d"}, {"30Gi<S-Up>x<Esc>", "30Gi<PageUp>x<Esc>"},
        {"3Gi<S-Down>x<Esc>.", "3Gi<PageDown>x<Esc>."}};
    char lines[256] = "10";
    for (uint32_t line = 11; line < 60U; line += 1) {
        const size_t size = strlen(lines);
        (void)snprintf(lines + size, sizeof(lines) - size, "\n%u", line);
    }
    for (uint32_t index = 0; index < sizeof(pairs) / sizeof(pairs[0]); index += 1) {
        char after[2][256];
        uint64_t cursor[2] = {0};
        for (uint32_t way = 0; way < 2U; way += 1) {
            vim_world world;
            vim_world_open(&world, vim_piece(lines), 0, (vim_world_size){.columns = 40, .rows = 8});
            TEST_CHECK(vim_world_keys(&world, pairs[index][way]) == BLK_OK);
            (void)vim_world_text(&world, after[way], sizeof(after[way]));
            cursor[way] = vim_world_state(&world).cursor;
            vim_world_close(&world);
        }
        TEST_CHECK(strcmp(after[0], after[1]) == 0);
        TEST_CHECK(cursor[0] == cursor[1]);
        TEST_CHECK(cursor[0] != 0 || strcmp(after[0], lines) != 0);
    }
}

/// The line of the cursor after some keys, from the first line or from another one.
static uint32_t half_page(uint32_t lines, uint32_t row, const char *keys) {
    static char text[8192];
    char all[64];
    uint32_t used = 0;
    vim_world world;
    for (uint32_t line = 0; line < lines; line += 1) {
        const char *end = line + 1U < lines ? "\n" : "";
        used += (uint32_t)snprintf(text + used, sizeof(text) - used, "%04u%s", line, end);
    }
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 80, .rows = 22});
    (void)snprintf(all, sizeof(all), "%uG%s", row + 1U, keys);
    TEST_CHECK(vim_world_keys(&world, all) == BLK_OK);
    const uint32_t line = (uint32_t)vim_world_state(&world).cursor /
                          5U; // Four digits and a line break.
    vim_world_close(&world);
    return line;
}

/// CTRL-D and CTRL-U go half of the window, also where it cannot scroll so much, and stop only at
/// the ends of the text.
static void half_a_page_is_the_same_near_the_ends(void) {
    // Texts with less than half of the window, with more, with a line more than it, and with more.
    static const uint32_t lengths[] = {1, 12, 23, 34};
    for (uint32_t index = 0; index < sizeof(lengths) / sizeof(lengths[0]); index += 1) {
        const uint32_t lines = lengths[index];
        for (uint32_t row = 0; row < lines; row += 1) {
            const uint32_t down = row + 11U < lines ? row + 11U : lines - 1U;
            TEST_CHECK(half_page(lines, row, "<C-d>") == down);
            TEST_CHECK(half_page(lines, row, "<C-u>") == (row > 11U ? row - 11U : 0U));
            TEST_CHECK(
                half_page(lines, row, "5<C-d>") == (row + 5U < lines ? row + 5U : lines - 1U));
        }
    }
    // What Neovim does in 26 lines.
    static const struct {
        const char *keys;
        uint32_t row;
    } cases[] = {
        {"<C-d>", 11},
        {"<C-d><C-d>", 22},
        {"jj<C-d><C-u>", 2},
        {"<C-d><C-d><C-d>", 25},
        {"3<C-d>", 3},
        {"3<C-d><C-d><C-d>", 9},
        {"20<C-d>", 20},
        {"jjjj<C-d>", 15},
        {"2<C-d>3<C-u>", 0},
        {"9j<C-d><C-u><C-u>", 0},
        {"G<C-u>", 14},
        {"G<C-u><C-d>", 25},
        {"G<C-d>", 25},
        {"<C-u>", 0},
        {"L<C-d><C-u>", 14},
        {"4<C-d><C-d><C-d><C-d>", 16},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        TEST_CHECK(half_page(26, 0, cases[index].keys) == cases[index].row);
    }
}

/// The answers of Neovim 0.13: with the column after the end of a line, an area takes the line
/// break too. Without a view `gj` is `j`, and it is the same.
static void an_area_by_rows_has_the_line_break(void) {
    static const vim_row rows[] = {
        {"abcdefgh\nabc\nxyzxyz", "05lvgjd", "abcdexyzxyz", 5},
        {"abcdefgh\nabc\nxyzxyz", "05lvgjc-<Esc>", "abcde-xyzxyz", 5},
        {"xyzxyz\nabc\nabcdefgh", "jj05lvgkd", "xyzxyz\nabcgh", 10},
        {"abcdefgh\nabc\nxyzxyz", "05l<C-v>gjd", "abcgh\nabc\nxyzxyz", 3},
        {"abcdefgh\nabc\nxyzxyz", "05l<C-v>gjgjd", "abcdegh\nabc\nxyzxy", 5},
        {"abcdefgh\nabc\nxyzxyz", "05lv2gjd", "abcde", 4},
        {"abcdefgh\n\nxyzxyz", "05lvgjd", "abcdexyzxyz", 5},
        {"abcdefgh\nabc\nxyzxyz", "03lvgjd", "abcxyzxyz", 3},
        {"abcdefgh\nabc\nxyzxyz", "05lv$gjd", "abcdexyzxyz", 5},
        {"abcdefgh\nabc\nxyzxyz", "05lv$gjgkd", "abcdeabc\nxyzxyz", 5},
        {"abc\nx", "v$gkd", "x", 0},
        {"abcdefgh\nabc", "05lvjjd", "abcde", 4},
        {"abc\nabcdefgh", "j05lvgkgkd", "abcgh", 3},
        {"abcdefgh\nabc\nxyzxyz", "05lvgj<Esc>rZ", "abcdefgh\nabZ\nxyzxyz", 11},
        {"abcdefgh\nabc\nxyzxyz", "05lvgj<Esc>gvd", "abcdexyzxyz", 5},
        {"abcdefgh\nabc\nxyzxyz", "05lvgjogjd", "abcdefgh\nabcxyzxyz", 12},
    };
    const uint32_t count = (uint32_t)(sizeof(rows) / sizeof(rows[0]));
    vim_world_rows(rows, count);
    for (uint32_t index = 0; index < count; index += 1) {
        vim_world world;
        char after[64];
        vim_world_open(&world, vim_piece(rows[index].text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        (void)vim_world_text(&world, after, sizeof(after));
        TEST_CHECK(strcmp(after, rows[index].after) == 0);
        TEST_CHECK(vim_world_state(&world).cursor == rows[index].cursor);
        vim_world_close(&world);
    }
}

/// The same of the middle of a row, of an operator, and of one after CTRL-O.
static void an_operator_by_rows_goes_to_the_end(void) {
    static const vim_row rows[] = {
        {"abc\nx", "vgmd", "x", 0},
        {"abc\nx", "<C-v>gmd", "\nx", 0},
        {"abcdefgh\nabc\nxyzxyz", "05ldgj", "abcdec\nxyzxyz", 5},
        {"abcdefgh\nabc\nxyzxyz", "05li<C-o>dgjZ<Esc>", "abcdeZ\nxyzxyz", 5},
        {"abcdefgh\nabc\nxyzxyz", "jj05li<C-o>dgkZ<Esc>", "abcdefgh\nabcZz", 12},
        {"abcdefgh\nabc\nxyzxyz", "jj05lA<C-o>dgkZ<Esc>", "abcdefgh\nabcZz", 12},
        {"abc\nx", "i<C-o>dgmZ<Esc>", "Z\nx", 0},
        {"\xE6\x97\xA5\n{ one", "j02li<C-o>ygkZ<Esc>", "\xE6\x97\xA5Z\n{ one", 3},
        {"abc\nabcde", "j04lA<C-o>ygkZ<Esc>", "abcZ\nabcde", 3},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

static uint64_t screen_top(const vim_world *world) {
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(world->view, &info) == BLK_OK);
    return info.scroll_top;
}

/// Whether the line of a place is on the screen. No line of this text needs two rows.
static bool is_read(const vim_world *world, uint64_t place) {
    const uint64_t height = vim_world_settings(COLUMNS, READ_ROWS).row_height;
    const uint64_t top = screen_top(world);
    blk_place at = {0};
    TEST_CHECK(blk_text_place(blk_document_text(world->document), place, &at) == BLK_OK);
    return at.line * height >= top && (at.line + 1U) * height <= top + (READ_ROWS * height);
}

/// Somebody types some keys in the third line, and then goes with the wheel to read the line 100.
static void open_reader(vim_world *world, const char *keys) {
    char text[READ_LINES * 8U];
    uint32_t size = 0;
    for (uint32_t line = 0; line < READ_LINES; line += 1) {
        (void)memcpy(text + size, "one two\n", 8);
        size += 8;
    }
    text[size - 1U] = 0;
    vim_world_open(
        world, vim_piece(text), 18, (vim_world_size){.columns = COLUMNS, .rows = READ_ROWS});
    const blk_result done = vim_world_keys(world, keys);
    TEST_CHECK(done == BLK_OK);
    const uint64_t height = vim_world_settings(COLUMNS, READ_ROWS).row_height;
    TEST_CHECK(blk_view_scroll_set(world->view, 100U * height, 0) == BLK_OK);
}

static const char *const reader_keys[] = {"l", "i", "R", "v", "Vj", "<C-v>j", "d", ":s/o", "iab"};
#define READER_KEYS (sizeof(reader_keys) / sizeof(reader_keys[0]))

/// #768. What others write takes the cursor along, and leaves the screen where somebody reads. It
/// may be more than one edit before the app says it, and in the place of the cursor too.
static void who_reads_stays_there_when_the_text_changes(void) {
    static const struct {
        uint64_t start;
        uint64_t end;
        const char *text;
    } edits[] = {{1500, 1500, "x"}, {820, 823, "x\ny"}, {0, 0, "a line\n"}, {18, 18, "x"},
        {19, 19, "x"}, {21, 21, "xy"}, {8, 40, ""}, {8, 40, "x"}, {17, 18, "abc"}};
    const uint32_t count = sizeof(edits) / sizeof(edits[0]);
    for (uint32_t run = 0; run < READER_KEYS * (count + 1U) * (count + 1U); run += 1) {
        const char *keys = reader_keys[run % READER_KEYS];
        const uint32_t both[] = {
            run / READER_KEYS % (count + 1U), run / READER_KEYS / (count + 1U)};
        vim_world world;
        open_reader(&world, keys);
        for (uint32_t index = 0; index < 2U; index += 1) {
            if (both[index] == count) continue; // Nothing.
            vim_world_edit(
                &world, edits[both[index]].start, edits[both[index]].end, edits[both[index]].text);
        }
        const uint64_t top = screen_top(&world);
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        if (screen_top(&world) != top) {
            (void)fprintf(stderr, "%s and the edits %u and %u\n", keys, both[0], both[1]);
        }
        TEST_CHECK(screen_top(&world) == top);
        // The next key is of the person, and shows where it is.
        TEST_CHECK(vim_world_keys(&world, "<Esc>") == BLK_OK);
        TEST_CHECK(is_read(&world, vim_world_state(&world).cursor));
        vim_world_close(&world);
    }
}

/// What the app selects is seen, also after some edits. With a jump, the place of before too.
static void what_the_app_selects_is_seen(void) {
    for (uint32_t run = 0; run < READER_KEYS * 3U * 2U; run += 1) {
        const uint32_t edits = run / READER_KEYS % 3U;
        const uint32_t is_jump = run / READER_KEYS / 3U;
        vim_world world;
        open_reader(&world, reader_keys[run % READER_KEYS]);
        for (uint32_t index = 0; index < edits; index += 1) vim_world_edit(&world, 0, 0, "a\n");
        vim_world_select(&world, 1200, 1200);
        TEST_CHECK(!is_read(&world, 1200));
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, is_jump) == BLK_OK);
        TEST_CHECK(is_read(&world, 1200));
        const uint64_t height = vim_world_settings(COLUMNS, READ_ROWS).row_height;
        TEST_CHECK(blk_view_scroll_set(world.view, 100U * height, 0) == BLK_OK);
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
        TEST_CHECK(is_read(&world, 1200));
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(rows_that_nobody_measured_are_right_too),
        TEST_CASE(another_width_leaves_the_rows_right),
        TEST_CASE(any_edit_may_go_before_a_key_of_rows),
        TEST_CASE(the_line_of_the_cursor_may_be_hidden), TEST_CASE(the_last_lines_may_be_hidden),
        TEST_CASE(the_first_lines_may_be_hidden), TEST_CASE(many_rows_are_as_a_few_each_time),
        TEST_CASE(a_very_long_line_has_rows_too),
        TEST_CASE(a_row_of_a_very_long_line_is_found_from_its_end),
        TEST_CASE(too_many_rows_go_to_the_last_one),
        TEST_CASE(letters_of_a_width_that_nobody_knows),
        TEST_CASE(without_wrapping_no_key_reads_the_other_lines),
        TEST_CASE(the_end_of_some_rows_stays_the_end), TEST_CASE(shift_and_an_arrow_go_a_page),
        TEST_CASE(half_a_page_is_the_same_near_the_ends),
        TEST_CASE(an_area_by_rows_has_the_line_break),
        TEST_CASE(an_operator_by_rows_goes_to_the_end),
        TEST_CASE(who_reads_stays_there_when_the_text_changes),
        TEST_CASE(what_the_app_selects_is_seen)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
