// What the app and the other windows do between two keys: texts, clicks, edits and answers.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void open_text(vim_world *world, const char *text) {
    vim_world_open(world, vim_piece(text), 0, (vim_world_size){0});
}

static void write_text(vim_world *world, const char *text) {
    TEST_CHECK(blk_vim_text(world->vim, world->window, vim_piece(text), world->time) == BLK_OK);
}

/// The next request. Ends the test if there is none.
static blk_vim_event next_request(vim_world *world) {
    blk_vim_event event = {.size = sizeof(event)};
    do {
        TEST_CHECK(blk_vim_event_next(world->vim, &event) == BLK_OK);
    } while (event.kind != BLK_VIM_EVENT_REQUEST);
    return event;
}

/// A line end of Windows is one line break, and the cursor goes after what was written.
static void a_text_of_windows_has_one_break_for_each_line(void) {
    vim_world world;
    open_text(&world, "");
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    write_text(&world, "a\r\n");
    vim_world_check(&world, "a\n", 2);
    vim_world_close(&world);
    open_text(&world, "one two");
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    write_text(&world, "a\r\nb");
    TEST_CHECK(vim_world_keys(&world, "Z<Esc>") == BLK_OK);
    vim_world_check(&world, "a\nbZone two", 3);
    TEST_CHECK(vim_world_keys(&world, "$.") == BLK_OK);
    vim_world_check(&world, "a\nbZone twa\nbZo", 13);
    vim_world_close(&world);
    // Over other letters, and what was there comes back.
    open_text(&world, "one two");
    TEST_CHECK(vim_world_keys(&world, "R") == BLK_OK);
    write_text(&world, "a\r\nb");
    vim_world_check(&world, "a\nbe two", 3);
    TEST_CHECK(vim_world_keys(&world, "<BS><BS><BS>") == BLK_OK);
    vim_world_check(&world, "one two", 0);
    vim_world_close(&world);
    // In each row of a block.
    open_text(&world, "abc\nabc");
    TEST_CHECK(vim_world_keys(&world, "l<C-v>jI") == BLK_OK);
    write_text(&world, "x\r\ny");
    TEST_CHECK(vim_world_keys(&world, "Z") == BLK_OK);
    vim_world_check(&world, "ax\nyZbc\nax\nyZbc", 5);
    vim_world_close(&world);
}

// The document drops a `\r` that is written before the end of a line, and the module writes none.
static void a_document_of_windows_takes_a_literal_enter(void) {
    vim_world world;
    open_text(&world, "one\ntwo");
    TEST_CHECK(blk_document_newline_set(world.document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "A<C-v><CR>Z<Esc>") == BLK_OK);
    vim_world_check(&world, "one\nZ\ntwo", 4);
    TEST_CHECK(vim_world_keys(&world, "Go<C-v><CR>") == BLK_OK);
    vim_world_check(&world, "one\nZ\ntwo\n\n", 11);
    vim_world_close(&world);
}

static void a_clipboard_of_windows_has_one_break_for_each_line(void) {
    vim_world world;
    open_text(&world, "one");
    TEST_CHECK(vim_world_keys(&world, "i<C-r>+") == BLK_OK);
    const blk_vim_event event = next_request(&world);
    TEST_CHECK(event.request == BLK_VIM_REQUEST_CLIPBOARD_READ);
    const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece("a\r\nb\r\n")};
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, world.time) == BLK_OK);
    vim_world_check(&world, "a\nb\none", 4);
    // The register that the app sets is the same, but for the ones that may be a macro.
    const blk_piece written = vim_piece("x\r\ny\r");
    blk_piece text = {0};
    uint32_t kind = 0;
    TEST_CHECK(blk_vim_register_set(world.vim, '*', written, BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(blk_vim_register_get(world.vim, '*', &text, &kind) == BLK_OK);
    TEST_CHECK(text.text_bytes == 4 && memcmp(text.text, "x\ny\r", 4) == 0);
    TEST_CHECK(blk_vim_register_set(world.vim, 'a', written, BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(blk_vim_register_get(world.vim, 'a', &text, &kind) == BLK_OK);
    TEST_CHECK(text.text_bytes == 5 && memcmp(text.text, "x\r\ny\r", 5) == 0);
    // As a text it has the same lines.
    TEST_CHECK(vim_world_keys(&world, "<Esc>gg\"agP") == BLK_OK);
    vim_world_check(&world, "x\ny\na\nb\none", 4);
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_text_of_windows_has_one_break_for_each_line),
        TEST_CASE(a_document_of_windows_takes_a_literal_enter),
        TEST_CASE(a_clipboard_of_windows_has_one_break_for_each_line)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
