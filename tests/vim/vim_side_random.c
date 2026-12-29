// The arrows, and `h` and `l`, in lines of both directions: with Vim they go where the ones of the
// editor go, over texts made by chance.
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

#define ROUNDS 600U
#define TEXT_MAX 256U

static uint32_t below(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(random) % limit;
}

static void text_make(test_random *random, char *text) {
    static const char *const pieces[] = {"\u05d0\u05d1\u05d2", "\u05d3", " ", "ab", "12", "\n",
        "\u0634\u0645\u0633", "(", ").", "\u05d0\u05b8", "\t", "e\u0301", "\U0001F44D\U0001F3FD"};
    text[0] = 0;
    const uint32_t count = 2U + below(random, 9);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t which = below(random, sizeof(pieces) / sizeof(pieces[0]));
        test_text_add(text, TEXT_MAX, pieces[which]);
    }
}

static uint64_t cursor_of(const vim_world *world) {
    blk_selection main = {0};
    TEST_CHECK(blk_editor_selections(world->editor, &main, 1) == 1);
    TEST_CHECK(main.anchor == main.cursor);
    return main.cursor;
}

/// Where the arrow of the editor goes, which knows nothing of Vim. It stays in its line.
static uint64_t arrow_of_editor(
    const char *text, uint64_t from, vim_world_size size, bool is_left) {
    vim_world world;
    vim_world_open(&world, vim_piece(text), from, size);
    const blk_editor_command what = {
        .size = sizeof(what), .kind = is_left ? BLK_DO_LEFT : BLK_DO_RIGHT};
    const blk_result result = blk_editor_do(world.editor, &what, NULL);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
    const uint64_t to = cursor_of(&world);
    vim_world_close(&world);
    const uint64_t first = from < to ? from : to;
    const uint64_t last = from < to ? to : from;
    return memchr(text + first, '\n', (size_t)(last - first)) == NULL ? to : from;
}

/// Types some keys from a place, and answers where the cursor is.
static uint64_t keys_go(const char *text, uint64_t from, vim_world_size size, const char *keys) {
    vim_world world;
    vim_world_open(&world, vim_piece(text), from, size);
    TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    const uint64_t to = cursor_of(&world);
    vim_world_close(&world);
    return to;
}

static void one_is_checked(const char *text, uint64_t from, vim_world_size size, bool is_left) {
    const uint64_t wanted = arrow_of_editor(text, from, size, is_left);
    const uint64_t inserts = keys_go(text, from, size, is_left ? "i<Left>" : "i<Right>");
    if (inserts != wanted) {
        (void)fprintf(stderr, "[%s] from %u, direction %u, to the %s: wanted %u and it is %u\n",
            text, (uint32_t)from, size.direction, is_left ? "left" : "right", (uint32_t)wanted,
            (uint32_t)inserts);
    }
    TEST_CHECK(inserts == wanted);
    // In Normal mode the end of a line is no place, and the letters go with the arrows.
    const uint64_t moves = keys_go(text, from, size, is_left ? "<Left>" : "<Right>");
    const bool is_end = text[wanted] == '\n' || text[wanted] == 0;
    TEST_CHECK(moves == wanted || is_end);
    TEST_CHECK(keys_go(text, from, size, is_left ? "h" : "l") == moves);
    const uint64_t after = keys_go(text, from, size, is_left ? "i<C-o>h" : "i<C-o>l");
    TEST_CHECK(after == inserts || is_end);
    // A mapping has the keys of the text, and so has what `:normal` types.
    const uint64_t other = keys_go(text, from, size, is_left ? "l" : "h");
    const uint64_t typed = keys_go(text, from, size, is_left ? ":normal! h<CR>" : ":normal! l<CR>");
    TEST_CHECK(typed == moves || typed == other);
}

static void the_arrows_go_where_the_editor_does(void) {
    const test_part part = test_part_asked();
    test_random random = {.state = 738};
    char text[TEXT_MAX];
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        text_make(&random, text);
        const vim_world_size size = {
            .columns = 60, .rows = 10, .bidi_bytes = 1000, .direction = round % 3U};
        // A place where the editor may be: it goes to the start of its letter.
        vim_world world;
        const uint64_t any = below(&random, (uint32_t)strlen(text) + 1U);
        uint64_t from = any;
        while (((uint8_t)text[from] & 0xC0U) == 0x80U) from -= 1U;
        if (round % part.count != part.at) continue;
        vim_world_open(&world, vim_piece(text), from, size);
        TEST_CHECK(vim_world_keys(&world, "i<Esc>") == BLK_OK);
        from = cursor_of(&world);
        vim_world_close(&world);
        if (text[from] == '\n' || text[from] == 0) continue;
        one_is_checked(text, from, size, true);
        one_is_checked(text, from, size, false);
    }
}

typedef struct side_row {
    const char *keys;
    uint32_t cursor;
    const char *after;
} side_row;

/// Commands with these keys, in a line from right to left of letters of two bytes, from the fourth
/// one. As Neovim with `'rightleft'`, but for the last two, where it goes back in the text.
static void a_command_takes_the_side_too(void) {
    static const char text[] = "\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5";
    static const side_row rows[] = {{"h", 8, text}, {"l", 4, text}, {"2h", 10, text},
        {"dh", 6, "\u05d0\u05d1\u05d2\u05d4\u05d5"}, {"dl", 4, "\u05d0\u05d1\u05d3\u05d4\u05d5"},
        {"vhd", 6, "\u05d0\u05d1\u05d2\u05d5"}, {"dhu.", 6, "\u05d0\u05d1\u05d2\u05d4\u05d5"},
        {"<BS>", 4, text}, {"<Space>", 8, text}, {"f\u05d5", 10, text}, {"rh", 6, NULL},
        {":nnoremap Q h<CR>Q", 4, text}, {":normal! h<CR>", 4, text}, {"i<C-v>h<Esc>", 6, NULL},
        {"qahq@a", 10, text}, {"qalq@a", 2, text}};
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        const vim_world_size size = {
            .columns = 60, .rows = 10, .bidi_bytes = 1000, .direction = BLK_DIRECTION_BY_TEXT};
        vim_world_open(&world, vim_piece(text), 6, size);
        (void)vim_world_keys(&world, rows[index].keys);
        char now[TEXT_MAX];
        (void)vim_world_text(&world, now, sizeof(now));
        const uint64_t at = cursor_of(&world);
        const bool is_text = rows[index].after == NULL || strcmp(now, rows[index].after) == 0;
        if (at != rows[index].cursor || !is_text) {
            (void)fprintf(stderr, "%s gives [%s] at %u\n", rows[index].keys, now, (uint32_t)at);
            wrong += 1;
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_command_takes_the_side_too), TEST_CASE(the_arrows_go_where_the_editor_does)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
