// What needs much text: a command that fills its room, and the usual limits. Apart from
// `module_test.c`, as it is slow. With the number of a part it does only that one, so that they run
// at the same time, and without it all of them.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "text/app.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PARTS 4U // The first ones share the sizes of the commands, and the last one has the limits.

static uint32_t part = PARTS; // All of them.

/// The places of the matches may fill the room of a command. Then it changes nothing and fails, or
/// it does all of it and says so.
static void a_command_that_fills_its_room_says_what_it_did(void) {
    static char text[8192];
    static char after[WORLD_DOCUMENT_BYTES];
    static const char *const commands[] = {"%s/x/y/", "%s/x/yy/g", "g/x/s//y/", "g/x/d", "%>"};
    uint32_t done[] = {0, 0};
    for (uint32_t run = 0; run < 5U * 160U; run += 1) {
        if (part != PARTS && run / 5U % (PARTS - 1U) != part) continue;
        const uint32_t lines = 1500U + (run / 5U * 15U);
        for (uint32_t at = 0; at < 2U * lines; at += 1) text[at] = "x\n"[at % 2U];
        text[(size_t)2 * lines] = 0;
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0,
            (vim_world_size){.document_bytes = 1U << 21U, .work_bytes = 1U << 16U});
        const blk_result result = vim_world_command(&world, commands[run % 5U]);
        TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
        const uint32_t size = vim_world_text(&world, after, sizeof(after));
        const bool is_same = size == 2U * lines && memcmp(after, text, size) == 0;
        TEST_CHECK(is_same == (result == BLK_LIMIT_REACHED));
        done[is_same ? 0 : 1] += 1;
        vim_world_close(&world);
    }
    TEST_CHECK(done[0] > 0);
    TEST_CHECK(done[1] > 0);
}

/// An app that gives no limits: a file of 5 MB has room for what changes all of it.
static void the_usual_limits_are_enough_for_a_large_file(void) {
    enum { LINES = 12000, LINE_BYTES = 400 };
    static char text[(LINES * LINE_BYTES) + 1];
    (void)memset(text, 'a', sizeof(text) - 1U);
    for (uint32_t line = 1; line <= LINES; line += 1) text[(line * LINE_BYTES) - 1U] = '\n';
    static const char *const keys[] = {"ggdG", ":%><CR>", "gg<C-v>G$Ax<Esc>"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0,
            (vim_world_size){.document_bytes = 1U << 24U, .undo_steps = 4U * LINES});
        blk_vim_destroy(world.vim);
        const blk_vim_options usual = {
            .size = sizeof(usual), .allocator = app_allocator(&world.memory)};
        TEST_CHECK(blk_vim_create(&usual, &world.vim) == BLK_OK);
        TEST_CHECK(blk_vim_window_open(world.vim, world.document, world.editor, world.view,
                       &world.window) == BLK_OK);
        world.gives_room = true;
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).message.text_bytes == 0 || keys[index][0] == ':');
        vim_world_close(&world);
    }
}

int main(int argc, char **argv) {
    static const test_case cases[] = {TEST_CASE(a_command_that_fills_its_room_says_what_it_did),
        TEST_CASE(the_usual_limits_are_enough_for_a_large_file)};
    if (argc < 2) return test_run(cases, 2);
    part = (uint32_t)strtoul(argv[1], NULL, 10);
    TEST_CHECK(part < PARTS);
    return test_run(&cases[part == PARTS - 1U ? 1 : 0], 1);
}
