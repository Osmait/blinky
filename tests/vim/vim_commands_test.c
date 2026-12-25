// What the commands of `:` and the searches do, row by row, as Neovim does it.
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

#define ANYWHERE UINT64_MAX
#define CHECK_ROWS(rows) check_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))

/// Some keys over a text. `says` is how the message has to start, or NULL if it does not matter.
/// Without letters, there is none that says that something failed.
typedef struct commands_row {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
    const char *says;
} commands_row;

static bool row_says(const blk_vim_state *state, const char *says) {
    if (says == NULL) return true;
    if (says[0] == 0) return state->message_level != BLK_VIM_FAILS;
    const size_t size = strlen(says);
    return state->message.text_bytes >= size && memcmp(state->message.text, says, size) == 0;
}

static void check_rows(const commands_row *rows, uint32_t count) {
    static char after[WORLD_DOCUMENT_BYTES + 1U];
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const commands_row *row = &rows[index];
        vim_world world;
        vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, row->keys);
        (void)vim_world_text(&world, after, sizeof(after));
        const blk_vim_state state = vim_world_state(&world);
        const bool is_right = strcmp(after, row->after) == 0 &&
                              (row->cursor == ANYWHERE || row->cursor == state.cursor) &&
                              row_says(&state, row->says);
        if (!is_right) {
            wrong += 1;
            (void)fprintf(stderr, "[%s] %s\n  gives [%s] at %u, and not [%s] at %d: %.*s\n",
                row->text, row->keys, after, (uint32_t)state.cursor, row->after, (int)row->cursor,
                (int)state.message.text_bytes, (const char *)state.message.text);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// Without `g`, what is left of the line where a match ended is looked at too.
static void a_match_over_lines_is_not_found_again_inside(void) {
    static const commands_row rows[] = {
        {"a\n\n\n\nb", ":1,4s/\\n\\{3,}/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":1,4s/\\n\\n\\n\\+/\\r\\r/<CR>", "a\n\nb", ANYWHERE, ""},
        {"a\n\n\n\nb", ":%s/\\n\\{3,}/\\r\\r/c<CR>y", "a\n\nb", ANYWHERE, NULL},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/<CR>", "x\n}", ANYWHERE, ""},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/c<CR>y", "x\n}", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/<CR>", "x x x", ANYWHERE, ""},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/c<CR>yyy", "x x x", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/c<CR>nyn", "a\nb x a\nb", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/c<CR>a", "x x x", ANYWHERE, NULL},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/n<CR>", "a\nb a\nb a\nb", ANYWHERE, "3 matches on 3 lines"},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/<CR>", "x x x", ANYWHERE, "3 substitutions on 1 line"},
        {"a\nb a\nb a\nb", ":%s/a\\nb/x/g<CR>", "x x x", ANYWHERE, "3 substitutions on 1 line"},
        {"a\nb a\nb a\nb", ":1,2s/a\\nb/x/<CR>", "x x a\nb", ANYWHERE, ""},
        {"a\nb a\nb a\nb", ":1s/a\\nb/x/g<CR>", "x a\nb a\nb", ANYWHERE, ""},
        {"a\nb c c\nc c", ":%s/a\\nb\\|c/x/<CR>", "x x c\nx c", ANYWHERE,
            "3 substitutions on 2 lines"},
        {"a\nb c c\nc c", ":%s/a\\nb\\|c/x/c<CR>nyyyy", "a\nb x c\nx c", ANYWHERE, NULL},
        {"a\nb c c\nc c", ":%s/a\\nb\\|c/x/gc<CR>nyyyy", "a\nb x x\nx x", ANYWHERE, NULL},
        {"a\n\n\n\n\n\n\nb c", ":%s/\\n\\{3,4}b\\=/x/gn<CR>", "a\n\n\n\n\n\n\nb c", ANYWHERE, NULL},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/c<CR>ny", "{\nx\n}", ANYWHERE, NULL},
        {"{\n{\n}\n}", ":%s/{\\_.\\{-}}/x/n<CR>", "{\n{\n}\n}", ANYWHERE, "2 matches on 2 lines"},
        {"a a\na a", ":%s/a/x/<CR>", "x a\nx a", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

/// `s//x/` has the pattern of its `:g`.
static void a_global_over_lines_goes_line_by_line(void) {
    static const commands_row rows[] = {
        {"a,\nb\nc,\nd\ne", ":g/,\\n/s//, /<CR>", "a, b\nc, d\ne", ANYWHERE, ""},
        {"x\nfoo\nbar\ny", "/foo\\nbar<CR>:g//s//baz/<CR>", "x\nbaz\ny", ANYWHERE, ""},
        {"x\nfoo\nbar\ny", ":g/foo\\nbar/s/foo\\nbar/baz/<CR>", "x\nbaz\ny", ANYWHERE, ""},
        {"aXc\naXbc\nabX", ":s/X/b/<CR>:g/a~/s//y/<CR>", "yc\naXbc\nabX", ANYWHERE, NULL},
        {"a b\nc d\ne", ":g/b\\_sc/s//-/<CR>", "a - d\ne", ANYWHERE, ""},
        {"a\nb\na\nb", ":g/a\\%x0a/s//-/<CR>", "-b\n-b", ANYWHERE, ""},
        {"a\nb\na\nb", ":g/a[\\n]/s//-/<CR>", "-b\n-b", ANYWHERE, ""},
    };
    CHECK_ROWS(rows);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_match_over_lines_is_not_found_again_inside),
        TEST_CASE(a_global_over_lines_goes_line_by_line)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
