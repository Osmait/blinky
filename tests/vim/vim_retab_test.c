// `:retab`, row by row, as Neovim 0.13 does it, and what an app is told about the width of the
// tabs.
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
typedef struct retab_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
    const char *says;
} retab_row;

static bool row_is_right(const retab_row *row, const blk_vim_state *state, const char *after) {
    if (strcmp(after, row->after) != 0 || state->cursor != row->cursor) return false;
    if (row->says == NULL) return state->message_level != BLK_VIM_FAILS;
    const size_t size = strlen(row->says);
    return state->message.text_bytes >= size && memcmp(state->message.text, row->says, size) == 0;
}

static void check_rows(const retab_row *rows, uint32_t count) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const retab_row *row = &rows[index];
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

static void blanks_with_a_tab_are_written_again(void) {
    static const retab_row rows[] = {
        {"\ta\n  \tb \tc\n        d", ":retab<CR>", "\ta\n\tb\tc\n        d", 0, NULL},
        {"\ta\n  \tb \tc\n        d", ":retab!<CR>", "\ta\n\tb\tc\n\td", 0, NULL},
        {"\ta\n  \tb \tc\n        d", ":retab 4<CR>", "\t\ta\n\t\tb\t\tc\n        d", 1, NULL},
        {"\ta\n  \tb \tc\n        d", ":retab! 4<CR>", "\t\ta\n\t\tb\t\tc\n\t\td", 1, NULL},
        {"\ta\n  \tb \tc\n        d", ":2ret 4<CR>", "\ta\n\t\tb\t\tc\n        d", 1, NULL},
        {"\ta\n  \tb \tc\n        d", "jVj:retab! 4<CR>", "\ta\n\t\tb\t\tc\n\t\td", 4, NULL},
        {"\ta\n  \tb \tc\n        d", "jfc:retab 4<CR>", "\t\ta\n\t\tb\t\tc\n        d", 9, NULL},
        {"\ta\n  \tb \tc\n        d", "jfc:retab 4<CR>k", "\t\ta\n\t\tb\t\tc\n        d", 2, NULL},
        {"\ta\n  \tb \tc\n        d", "G$:retab! 4<CR>k", "\t\ta\n\t\tb\t\tc\n\t\td", 9, NULL},
        {"one two  three   four\n    x", ":retab!<CR>", "one two  three\t four\n    x", 0, NULL},
        {"one two  three   four\n    x", ":retab! 4<CR>", "one two  three\t four\n\tx", 0, NULL},
        {"one two  three   four\n    x", ":retab! 1<CR>", "one two  three   four\n    x", 0, NULL},
        {"a \tb\n a\n\t \t c\n", ":retab<CR>", "a\tb\n a\n\t\t c\n", 0, NULL},
        {"a \tb\n a\n\t \t c\n", ":retab! 3<CR>", "a\t\t  b\n a\n\t\t\t\t\t  c\n", 0, NULL},
        {"a       \n        ", ":retab!<CR>", "a\t\n\t", 0, NULL},
        {"a\t", ":retab 4<CR>", "a\t\t", 0, NULL},
        {"", ":retab 4<CR>", "", 0, NULL},
        {"日\tx\n日  \tx\n\t日\ty", ":retab 4<CR>", "日\t\tx\n日\t\tx\n\t\t日\t\ty", 0, NULL},
        {"日\tx\n日      x", ":retab! 2<CR>", "日\t\t\tx\n日\t\t\tx", 0, NULL},
        {"\t日\ty", ":retab! 2<CR>", "\t\t\t\t日\t\t\ty", 3, NULL},
        {"\ta\n  \tb \tc\n        d", ":set et<CR>:retab<CR>",
            "        a\n        b       c\n        d", 7, NULL},
        {"\ta\n  \tb \tc\n        d", "jfc:set et<CR>:retab! 4<CR>",
            "        a\n        b       c\n        d", 26, NULL},
        {"\ta\nb", ":set ts=4<CR>:retab 8<CR>", "    a\nb", 3, NULL},
    };
    CHECK_ROWS(rows);
}

static void only_the_indentation(void) {
    static const retab_row rows[] = {
        {"\ta\n  \tb \tc\n        d", ":retab -indentonly 4<CR>", "\t\ta\n\t\tb \tc\n        d", 1,
            NULL},
        {"\ta\n  \tb \tc\n        d", ":retab!-indentonly  4<CR>", "\t\ta\n\t\tb \tc\n\t\td", 1,
            NULL},
        {"\ta\n  \tb \tc\n        d", ":retab -indentonly<CR>", "\ta\n\tb \tc\n        d", 0, NULL},
    };
    CHECK_ROWS(rows);
}

static void the_width_is_a_number(void) {
    static const retab_row rows[] = {
        {"\ta", ":retab 0<CR>", "\ta", 0, NULL},
        {"\ta", ":retab 04<CR>", "\t\ta", 1, NULL},
        {"\ta", ":retab 9999<CR>", "        a", 7, NULL},
        {"\ta", ":retab -4<CR>", "\ta", 0, "E487: Argument must be positive"},
        {"\ta", ":retab +4<CR>", "\ta", 0, "E475: Invalid argument: +4"},
        {"\ta", ":retab x<CR>", "\ta", 0, "E475: Invalid argument: x"},
        {"\ta", ":retab 4 x<CR>", "\ta", 0, "E475: Invalid argument: 4 x"},
        {"\ta", ":retab 4,<CR>", "\ta", 0, "E475: Invalid argument: 4,"},
        {"\ta", ":retab 10000<CR>", "\ta", 0, "E475: Invalid argument: 10000"},
        {"\ta", ":retab 99999999999<CR>", "\ta", 0, "E475: Invalid argument: 99999999999"},
        {"\ta", ":retab 4 -indentonly<CR>", "\ta", 0, "E475: Invalid argument: 4 -indentonly"},
        {"\ta", ":retab -indentonly4<CR>", "\ta", 0, "E475: Invalid argument: -indentonly4"},
        {"\ta", ":2retab 4<CR>", "\ta", 0, "E16: Invalid range"},
    };
    CHECK_ROWS(rows);
}

static void it_goes_with_other_commands(void) {
    static const retab_row rows[] = {
        {"\ta\n\tb", ":retab 4|2s/b/x/<CR>", "\t\ta\n\t\tx", 6, NULL},
        {"\ta\n\tb", ":g/./.retab! 4<CR>", "\t\ta\n\tb", 5, NULL},
        {"\ta\n\tb", ":g/a/retab 4<CR>", "\t\ta\n\t\tb", 1, NULL},
        {"\ta\n\tb", "d:retab 4<CR>", "\ta\n\t\tb", 0, NULL},
        {"\ta\n\tb", ":nmap Q :retab 4<lt>CR>x<CR>Q", "\ta\n\t\tb", 1, NULL},
        {"\ta\n\tb", "jfb:retab 4<CR>ggu", "\ta\n\tb", 4, NULL},
        {"\ta\n\tb", "jfb:retab 4<CR>uix<Esc>", "\ta\n\txb", 4, NULL},
        {"\ta\nb", "jx:retab<CR>u", "\ta\n", 3, NULL},
        {"\ta\nb", "jx:2retab<CR>u", "\ta\nb", 3, NULL},
        {"        a\nb", "jx:set et<CR>:retab!<CR>u", "        a\n", 10, NULL},
        {"a\nb\n\tc", ":retab 4<CR>`.ix<Esc>", "a\nb\nx\t\tc", 4, NULL},
        {"\ta\n\tb", "gUU:retab 4<CR>j.", "\t\tA\n\t\tB", 5, NULL},
        {"\ta\n\tb", ":retab 4<CR>j@:", "\t\ta\n\t\tb", 5, NULL},
        {"\ta\n\tb", "jmbl:retab 4<CR>`b", "\t\ta\n\t\tb", 4, NULL},
    };
    CHECK_ROWS(rows);
}

/// What the app is told, one after another.
static void check_told(vim_world *world, const char *keys, const char *wanted) {
    char told[TEXT_BYTES] = "";
    size_t size = 0;
    (void)vim_world_keys(world, keys);
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        if (event.kind != BLK_VIM_EVENT_OPTION) continue;
        const int written = snprintf(told + size, sizeof(told) - size, "%.*s=%.*s ",
            (int)event.name.text_bytes, (const char *)event.name.text, (int)event.text.text_bytes,
            (const char *)event.text.text);
        TEST_CHECK(written > 0 && (size_t)written < sizeof(told) - size);
        size += (size_t)written;
    }
    if (strcmp(told, wanted) != 0) (void)fprintf(stderr, "%s told [%s]\n", keys, told);
    TEST_CHECK(strcmp(told, wanted) == 0);
}

static void the_app_is_told_the_width(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("\ta\n\tb"), 0, (vim_world_size){0});
    check_told(&world, ":retab<CR>:retab 0<CR>:retab x<CR>", "");
    check_told(&world, ":2retab 4<CR>", "tabstop=4 ");
    // A line of the app keeps the column where the cursor is now.
    check_told(&world, "jfb", "");
    TEST_CHECK(blk_vim_command(world.vim, world.window, vim_piece("retab! 2"), 0) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == strlen("\t\ta\n\t\t\t\t"));
    check_told(&world, "u:set ts=4<CR>", "tabstop=2 tabstop=4 ");
    // Undo gives the text back, and not the option.
    check_told(&world, "u", "");
    check_told(&world, ":set ts?<CR>", "");
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(state.message.text_bytes == strlen("  tabstop=4"));
    TEST_CHECK(memcmp(state.message.text, "  tabstop=4", (size_t)state.message.text_bytes) == 0);
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(blanks_with_a_tab_are_written_again),
        TEST_CASE(only_the_indentation), TEST_CASE(the_width_is_a_number),
        TEST_CASE(it_goes_with_other_commands), TEST_CASE(the_app_is_told_the_width)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
