// The keys of Vim in an editor that is read-only: what would change its text fails with E21, and
// the rest is as always. What each command leaves was asked to Neovim 0.13 with `nomodifiable`.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 256U
#define E21 "E21: Cannot make changes, 'modifiable' is off"

#define ROWS "one two\nfoo bar\none\nend"

static const char closed_text[] = "one two\nf(oo) bar\none\nend";

/// Whether nobody may write in an editor.
static void closed_set(blk_editor *editor, bool is_closed) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(editor, &settings) == BLK_OK);
    settings.flags &= ~BLK_SETTING_READ_ONLY;
    if (is_closed) settings.flags |= BLK_SETTING_READ_ONLY;
    TEST_CHECK(blk_editor_settings_set(editor, &settings) == BLK_OK);
}

static bool closed_piece_is(blk_piece piece, const char *text) {
    const size_t size = strlen(text);
    return piece.text_bytes == size && (size == 0 || memcmp(piece.text, text, size) == 0);
}

static bool closed_text_is(vim_world *world, const char *text) {
    static char now[TEXT_MAX * 2U];
    const uint32_t size = vim_world_text(world, now, sizeof(now));
    return closed_piece_is((blk_piece){.text = (const uint8_t *)now, .text_bytes = size}, text);
}

static bool closed_register_is(vim_world *world, uint32_t name, const char *text) {
    blk_piece now = {.text = NULL};
    uint32_t kind = 0;
    const blk_result got = blk_vim_register_get(world->vim, name, &now, &kind);
    return got == (text[0] == 0 ? BLK_NOTHING_TO_DO : BLK_OK) && closed_piece_is(now, text);
}

static bool closed_says_e21(vim_world *world) {
    const blk_vim_state state = vim_world_state(world);
    return state.message_level == BLK_VIM_FAILS && closed_piece_is(state.message, E21);
}

/// Each one would change the text. From the first `o` of `oo`, with something in the registers, a
/// pattern, a change that `.` would do again, and one that was taken back.
static void what_writes_fails(void) {
    static const char *const keys[] = {"x", "X", "dd", "3dd", "D", "dw", "de", "dl", "dh", "dj",
        "dk", "d0", "d$", "dG", "dgg", "diw", "daw", "ciw", "cw", "cc", "C", "s", "S", "\"add",
        "\"ax", "\"_dd", "p", "P", "gp", "gP", "]p", "\"ap", "yiwP", "i", "a", "I", "A", "gi", "gI",
        "o", "O", "R", "gR", "<Insert>", "A!<Esc>", "3ix<Esc>", "ofoo<Esc>", "Ofoo<Esc>", "r-",
        "r<CR>", "~", "g~w", "guu", "gUU", "gUiw", "g??", "J", "gJ", "3J", ">>", "<lt><lt>", ">j",
        "==", "gww", "gwap", "gqq", "gqip", "u", "<C-r>", "U", "g-", "g+", ".", "3.", "&", "g&",
        "vd", "vx", "vc", "vs", "v~", "vu", "vU", "vrx", "vJ", "v>", "vp", "vP", "Vd", "Vp", "Vjd",
        "V>", "V=", "Vgw", "Vgq", "viwd", "<C-v>jd", "<C-v>jc", "<C-v>jIx<Esc>", "<C-v>jAx<Esc>",
        "<C-v>j$Ax<Esc>", "<C-v>jrx", "<C-v>j>", ":s/o/0/<CR>", ":s/o/0/c<CR>", ":%s/o/0/<CR>",
        ":%s/o/0/g<CR>", ":s//0/<CR>", ":&&<CR>", ":d<CR>", ":d a<CR>", ":2,3d<CR>", ":%d<CR>",
        ":m0<CR>", ":m$<CR>", ":t.<CR>", ":co0<CR>", ":j<CR>", ":%j<CR>", ":><CR>", ":<lt><CR>",
        ":sort<CR>", ":put<CR>", ":put! a<CR>", ":normal dd<CR>", ":normal! ix<CR>",
        ":normal ddj<CR>", ":%normal x<CR>", ":undo<CR>", ":redo<CR>", ":earlier 1<CR>",
        ":g/o/d<CR>", ":g/o/s/o/0/<CR>", ":g/o/s/o/0/g<CR>", ":g/o/normal x<CR>", ":g/o/m0<CR>",
        ":g/o/t.<CR>", ":g/o/j<CR>", ":v/o/d<CR>", "gcc", "gcj", "ysiw)", "yss)", "vS)", "ds)",
        ":s/o/0/|normal j<CR>", ":1<CR>:2<CR>:d|normal j<CR>", "@b", ":normal @b<CR>"};
    static const char *const maps[] = {"nmap gcc <Plug>(comment-line)", "nmap gc <Plug>(comment)",
        "nmap ys <Plug>(surround-add)", "nmap yss <Plug>(surround-line)",
        "nmap ds <Plug>(surround-delete)", "xmap S <Plug>(surround-visual)",
        "set commentstring=#\\ %s"};
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        vim_world_open(
            &world, vim_piece(closed_text), 10, (vim_world_size){.columns = 80, .rows = 22});
        for (uint32_t map = 0; map < sizeof(maps) / sizeof(maps[0]); map += 1) {
            TEST_CHECK(vim_world_command(&world, maps[map]) == BLK_OK);
        }
        TEST_CHECK(vim_world_keys(&world, "yl:s/o/o/<CR>``ma") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "ix<Esc>ix<Esc>u`a") == BLK_OK);
        TEST_CHECK(blk_vim_register_set(world.vim, 'a', vim_piece("aa"), BLK_VIM_CHARS) == BLK_OK);
        TEST_CHECK(blk_vim_register_set(world.vim, 'b', vim_piece("ddj"), BLK_VIM_CHARS) == BLK_OK);
        static char before[TEXT_MAX];
        (void)vim_world_text(&world, before, sizeof(before));
        closed_set(world.editor, true);
        const uint64_t place = vim_world_state(&world).cursor;
        const blk_result done = vim_world_keys(&world, keys[index]);
        const blk_vim_state state = vim_world_state(&world);
        const bool is_same = closed_text_is(&world, before);
        const bool is_yank = strncmp(keys[index], "yiw", 3) == 0;
        const bool are_kept = is_yank || (closed_register_is(&world, '"', "o") &&
                                             closed_register_is(&world, '-', ""));
        const bool has_said = closed_says_e21(&world);
        const bool is_right = done == BLK_OK && is_same && are_kept && has_said &&
                              state.mode == BLK_VIM_NORMAL && state.keys.text_bytes == 0 &&
                              closed_register_is(&world, 'a', "aa");
        // It can be written again, and then nothing of it waits.
        closed_set(world.editor, false);
        TEST_CHECK(vim_world_keys(&world, "ggix<Esc>") == BLK_OK);
        const bool is_open = vim_world_state(&world).mode == BLK_VIM_NORMAL &&
                             !closed_text_is(&world, before);
        if (!is_right || !is_open) {
            wrong += 1;
            (void)fprintf(stderr,
                "%s: result %d, text %d, registers %d, E21 %d, mode %u, from %u to %u, open %d\n",
                keys[index], (int)done, is_same, are_kept, has_said, state.mode, (uint32_t)place,
                (uint32_t)state.cursor, is_open);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// What a command leaves over ROWS, from the first `o` of `foo`.
typedef struct closed_row {
    const char *keys;
    uint64_t cursor;
    uint32_t mode;
    bool is_refused;
} closed_row;

/// A command that was refused is one that failed: it ends a macro, a mapping, a line and a `:g`,
/// and what a person types after it goes on. What only reads is as always.
static void what_comes_after_it_is_as_in_vim(void) {
    static const closed_row rows[] = {
        {"@b", 9, BLK_VIM_NORMAL, true},
        {"2@b", 9, BLK_VIM_NORMAL, true},
        {"Q", 9, BLK_VIM_NORMAL, true},
        {":normal Q<CR>", 9, BLK_VIM_NORMAL, true},
        {":normal ddj<CR>", 9, BLK_VIM_NORMAL, true},
        {":d|3<CR>", 9, BLK_VIM_NORMAL, true},
        {":3|d|4<CR>", 17, BLK_VIM_NORMAL, true},
        {":s/o/0/|3<CR>", 9, BLK_VIM_NORMAL, true},
        {":s/zz/0/<CR>", 9, BLK_VIM_NORMAL, true},
        {":silent! d|3<CR>", 17, BLK_VIM_NORMAL, true},
        {":silent! normal ddj<CR>", 17, BLK_VIM_NORMAL, true},
        {"ddj", 17, BLK_VIM_NORMAL, true},
        {"iab<Esc>", 8, BLK_VIM_NORMAL, false},
        {"qcddjq", 17, BLK_VIM_NORMAL, false},
        {"yyj", 17, BLK_VIM_NORMAL, false},
        {"\"cyy", 9, BLK_VIM_NORMAL, false},
        {":y c<CR>", 9, BLK_VIM_NORMAL, false},
        {":g/o/y C<CR>", 16, BLK_VIM_NORMAL, false},
        {"vey", 9, BLK_VIM_NORMAL, false},
        {"v", 9, BLK_VIM_VISUAL, false},
        {"<C-v>j", 17, BLK_VIM_VISUAL_BLOCK, false},
        {"/end<CR>", 20, BLK_VIM_NORMAL, false},
        {":s/o/0/n<CR>", 8, BLK_VIM_NORMAL, false},
        {":3<CR>", 17, BLK_VIM_NORMAL, false},
        {":set sw=3<CR>", 9, BLK_VIM_NORMAL, false},
        {":noh<CR>", 9, BLK_VIM_NORMAL, false},
        {"ma", 9, BLK_VIM_NORMAL, false},
        {"ga", 9, BLK_VIM_NORMAL, false},
        {"d<Esc>", 9, BLK_VIM_NORMAL, false},
    };
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const closed_row *row = &rows[index];
        vim_world world;
        vim_world_open(&world, vim_piece(ROWS), 9, (vim_world_size){.columns = 80, .rows = 22});
        TEST_CHECK(vim_world_command(&world, "nnoremap Q ddj") == BLK_OK);
        TEST_CHECK(blk_vim_register_set(world.vim, 'b', vim_piece("ddj"), BLK_VIM_CHARS) == BLK_OK);
        closed_set(world.editor, true);
        const blk_result done = vim_world_keys(&world, row->keys);
        const blk_vim_state state = vim_world_state(&world);
        const bool is_right = done == BLK_OK && closed_text_is(&world, ROWS) &&
                              state.cursor == row->cursor && state.mode == row->mode &&
                              closed_says_e21(&world) == row->is_refused;
        if (!is_right) {
            wrong += 1;
            (void)fprintf(stderr, "%s: result %d, cursor %u, mode %u, message %.*s\n", row->keys,
                (int)done, (uint32_t)state.cursor, state.mode, (int)state.message.text_bytes,
                (const char *)state.message.text);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// An app that types a line of `:` hears that it failed.
static void a_line_of_the_app_fails(void) {
    vim_world world;
    vim_world_open(&world, vim_piece(ROWS), 9, (vim_world_size){0});
    closed_set(world.editor, true);
    TEST_CHECK(vim_world_command(&world, "d") == BLK_UNSUPPORTED);
    TEST_CHECK(closed_says_e21(&world));
    TEST_CHECK(vim_world_command(&world, "y") == BLK_OK);
    vim_world_check(&world, ROWS, 9);
    vim_world_close(&world);
}

/// An insert that was open stays so, and nothing more is written. CTRL-O goes back to it.
static void an_insert_that_was_open_writes_no_more(void) {
    static const char *const keys[] = {"x", "<CR>", "<BS>", "<C-w>", "<C-u>", "<Del>", "<Tab>",
        "<C-r>b", "<C-t>", "<C-y>", "<C-o>x", "<C-o>:d<CR>"};
    vim_world world;
    vim_world_open(&world, vim_piece(ROWS), 9, (vim_world_size){.columns = 80, .rows = 22});
    TEST_CHECK(blk_vim_register_set(world.vim, 'b', vim_piece("bb"), BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "2iab") == BLK_OK);
    closed_set(world.editor, true);
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        TEST_CHECK(
            vim_world_keys(&world, "<C-o>:noh<CR>") == BLK_OK); // The last message goes away.
        TEST_CHECK(!closed_says_e21(&world));
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        if (!closed_says_e21(&world)) (void)fprintf(stderr, "%s\n", keys[index]);
        TEST_CHECK(closed_says_e21(&world));
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT);
        TEST_CHECK(closed_text_is(&world, "one two\nfaboo bar\none\nend"));
    }
    TEST_CHECK(vim_world_keys(&world, "<C-o>j") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT);
    TEST_CHECK(vim_world_keys(&world, "<Esc>") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    closed_set(world.editor, false);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    TEST_CHECK(closed_text_is(&world, ROWS));
    vim_world_close(&world);
}

/// The places of a snippet are written by the editor, and that one says nothing.
static void in_a_snippet_it_says_so_too(void) {
    static const char *const keys[] = {"x", "<CR>", "<BS>", "<Del>", "<C-w>"};
    vim_world world;
    vim_world_open(&world, vim_piece("one two"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    const blk_snippet snippet = {
        .size = sizeof(snippet), .text = vim_piece("foo(${1:ab}, ${2:b})$0")};
    TEST_CHECK(blk_editor_snippet(world.editor, &snippet, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
    closed_set(world.editor, true);
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        if (!closed_says_e21(&world)) (void)fprintf(stderr, "%s\n", keys[index]);
        TEST_CHECK(closed_says_e21(&world));
        TEST_CHECK(closed_text_is(&world, "foo(ab, b)one two"));
    }
    TEST_CHECK(vim_world_keys(&world, "<Tab>") == BLK_OK); // It only moves.
    TEST_CHECK(vim_world_state(&world).cursor == 9);
    TEST_CHECK(vim_world_keys(&world, "<Esc>i") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    TEST_CHECK(closed_says_e21(&world));
    vim_world_close(&world);
}

/// It is of an editor, and not of the text.
static void another_window_of_the_text_writes(void) {
    vim_world world;
    vim_world_open(&world, vim_piece(ROWS), 9, (vim_world_size){0});
    vim_world_split(&world);
    closed_set(world.editor, true);
    TEST_CHECK(vim_world_keys(&world, "dd") == BLK_OK);
    TEST_CHECK(closed_says_e21(&world));
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "ggdd") == BLK_OK);
    TEST_CHECK(closed_text_is(&world, "foo bar\none\nend"));
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    TEST_CHECK(closed_says_e21(&world));
    vim_world_check(&world, "foo bar\none\nend", 1);
    vim_world_close(&world);
}

/// The app is not asked to format what it may not write.
static void nobody_is_asked_to_format(void) {
    vim_world world;
    vim_world_open(&world, vim_piece(ROWS), 9, (vim_world_size){0});
    closed_set(world.editor, true);
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) TEST_CHECK(event.size > 0);
    TEST_CHECK(vim_world_keys(&world, "gqq") == BLK_OK);
    TEST_CHECK(closed_says_e21(&world));
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
        TEST_CHECK(event.kind != BLK_VIM_EVENT_REQUEST);
    }
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(what_writes_fails),
        TEST_CASE(what_comes_after_it_is_as_in_vim), TEST_CASE(a_line_of_the_app_fails),
        TEST_CASE(an_insert_that_was_open_writes_no_more), TEST_CASE(in_a_snippet_it_says_so_too),
        TEST_CASE(another_window_of_the_text_writes), TEST_CASE(nobody_is_asked_to_format)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
