// Each command in a line that does not fit in the room of its key, with the room ending a little
// later each time. A line that did not fit has no letters, and nobody may look for the cursor in
// it: the command says that it had no room, and the text is as it was.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WORK_BYTES (1U << 16U)
#define LINE_MIN 18000U
#define LINE_STEP 2900U
#define LINES 17U // The last one alone is more than the room.
#define TEXT_MAX (1U << 18U)

static const char *const commands[] = {"\"ap", "\"aP", "\"agp", "\"a]p", "\"a[p", "\"a2]p", "\"bp",
    "\"b]p", "\"b2]P", "\"cp", "\"c2P", "yyp", "dd", "D", "cc", "cwone<Esc>", "x", "dw", "db", "de",
    "d$", "d0", "d%", "dib", "daB", "di\"", "dit", "dis", "dip", "ciw(<Esc>", "rx", "~", "g~~",
    "g~iw", "gUU", "g??", ">>", "lt<lt>", "==", "J", "gJ", "<C-a>", "3<C-x>", "ione(<Esc>",
    "Aone<CR>two<Esc>", "Oone<Esc>", "oone<Esc>", "i<C-w><C-u><Esc>", "i<C-r>a<Esc>",
    "i<C-r><C-p>b<Esc>", "Rone two<BS><BS><Esc>", "<C-v>jjd", "<C-v>jjAx<Esc>", "<C-v>jj\"ap",
    "vjd", "Vjp", "viw\"b]p", "ve~", "gcc", "gcj", "ysiw)", "yss\"", "ds(", "cs({", "veS]", "gqq",
    "gww", ":set tw=9<CR>gwG", "f(x", "t)x", "*x", "nx", ":s/one/a b/g<CR>", ":s/o/\\r/<CR>",
    ":2,3j<CR>", ":2t.<CR>", ":2m$<CR>", ":2><CR>", ":2normal! Ax<CR>", ":sort<CR>", "."};

#define COMMANDS (uint32_t)(sizeof(commands) / sizeof(commands[0]))

static const char *const maps[] = {"nmap gcc <Plug>(comment-line)", "nmap gc <Plug>(comment)",
    "nmap ys <Plug>(surround-add)", "nmap yss <Plug>(surround-line)",
    "nmap ds <Plug>(surround-delete)", "nmap cs <Plug>(surround-change)",
    "xmap S <Plug>(surround-visual)", "set commentstring=/*\\ %s\\ */"};

/// A short line, a long one of these letters, and two more.
static blk_piece text_make(uint32_t line_bytes) {
    static char text[TEXT_MAX];
    static const char part[] = "one (a {b}) \"c d\" 12 <p>o</p>. ";
    static const char last[] = "\n  {x} one\nend\n";
    uint32_t size = 0;
    text[size++] = 'a';
    text[size++] = '\n';
    TEST_CHECK(line_bytes + sizeof(part) + sizeof(last) < sizeof(text));
    for (uint32_t at = 0; at < line_bytes; at += 1) {
        text[size++] = at < 4 ? ' ' : part[at % (sizeof(part) - 1U)];
    }
    (void)memcpy(text + size, last, sizeof(last));
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = size + sizeof(last) - 1U};
}

static void registers_set(vim_world *world) {
    static char letters[9000];
    for (uint32_t at = 0; at < sizeof(letters); at += 1) letters[at] = "  one two "[at % 10U];
    letters[4000] = '\n';
    const blk_piece many = {.text = (const uint8_t *)letters, .text_bytes = sizeof(letters)};
    TEST_CHECK(blk_vim_register_set(world->vim, 'a', many, BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(
        blk_vim_register_set(world->vim, 'b', vim_piece("one\n  two"), BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(
        blk_vim_register_set(world->vim, 'c', vim_piece("one\ntwo"), BLK_VIM_BLOCK) == BLK_OK);
}

/// Answers whether the command had room.
static bool command_run(const char *keys, uint32_t line_bytes) {
    static char after[TEXT_MAX];
    const blk_piece text = text_make(line_bytes);
    vim_world world;
    vim_world_open(&world, text, 2U + (line_bytes / 2U),
        (vim_world_size){.document_bytes = TEXT_MAX, .work_bytes = WORK_BYTES});
    world.gives_room = true;
    for (uint32_t at = 0; at < sizeof(maps) / sizeof(maps[0]); at += 1) {
        TEST_CHECK(vim_world_command(&world, maps[at]) == BLK_OK);
    }
    registers_set(&world);
    const blk_result result = vim_world_keys(&world, keys);
    TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
    const blk_vim_state state = vim_world_state(&world);
    const uint32_t size = vim_world_text(&world, after, sizeof(after));
    TEST_CHECK(state.cursor <= size);
    if (result == BLK_LIMIT_REACHED) {
        // One key of several may have done something before, and an undo takes it away.
        TEST_CHECK(state.message.text_bytes > 0);
    }
    (void)vim_world_keys(&world, "<Esc><Esc>");
    for (uint32_t step = 0; step < 64U; step += 1) {
        blk_document_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_document_info_get(world.document, &info) == BLK_OK);
        if (info.can_undo == 0) break;
        TEST_CHECK(blk_document_undo(world.document, NULL) == BLK_OK);
    }
    TEST_CHECK(vim_world_text(&world, after, sizeof(after)) == text.text_bytes);
    TEST_CHECK(memcmp(after, text.text, (size_t)text.text_bytes) == 0);
    vim_world_close(&world);
    return result == BLK_OK;
}

static void commands_run(uint32_t first) {
    uint32_t refused = 0;
    for (uint32_t index = first; index < COMMANDS; index += 4U) {
        for (uint32_t step = 0; step < LINES; step += 1) {
            if (!command_run(commands[index], LINE_MIN + (step * LINE_STEP))) refused += 1;
        }
    }
    TEST_CHECK(refused > 0);
}

static void a_line_that_is_cut_ends_the_command_0(void) {
    commands_run(0);
}

static void a_line_that_is_cut_ends_the_command_1(void) {
    commands_run(1);
}

static void a_line_that_is_cut_ends_the_command_2(void) {
    commands_run(2);
}

static void a_line_that_is_cut_ends_the_command_3(void) {
    commands_run(3);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_line_that_is_cut_ends_the_command_0),
        TEST_CASE(a_line_that_is_cut_ends_the_command_1),
        TEST_CASE(a_line_that_is_cut_ends_the_command_2),
        TEST_CASE(a_line_that_is_cut_ends_the_command_3)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
