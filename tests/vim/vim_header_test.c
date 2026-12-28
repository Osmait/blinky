// Every text and every struct with a `size` that an app gives to the module of Vim.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "api/header_rows.h"
#include "test.h"
#include "vim_world.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static vim_world world;

static void open(void) {
    vim_world_open(&world, vim_piece("one two"), 0, (vim_world_size){.columns = 0});
}

static void close(void) {
    vim_world_close(&world);
}

static const header_world module = {.header = "blinky_vim.h", .open = open, .close = close};

// Texts ------------------------------------------------------------------------------------------

static blk_result name_give(blk_piece piece) {
    return blk_vim_window_name(world.vim, world.window, piece);
}

static blk_result text_give(blk_piece piece) {
    return blk_vim_text(world.vim, world.window, piece, 1000);
}

static blk_result keys_give(blk_piece piece) {
    return blk_vim_keys(world.vim, world.window, piece, 0, 1000);
}

// Of what waits for the clipboard, which only a good one ends.
static blk_result reply_give(const blk_vim_reply *reply) {
    static const uint8_t keys[] = "\"+p";
    static uint32_t number;
    const blk_piece put = {.text = keys, .text_bytes = 3};
    if (blk_vim_wait_until(world.vim) == UINT64_MAX && world.rooms_given == 0) {
        TEST_CHECK(blk_vim_keys(world.vim, world.window, put, 0, 1000) == BLK_OK);
        world.rooms_given = 1;
        blk_vim_event event = {.size = sizeof(event)};
        while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
            if (event.request == BLK_VIM_REQUEST_CLIPBOARD_READ) number = event.request_number;
        }
    }
    TEST_CHECK(number > 0);
    return blk_vim_answer(world.vim, number, reply, 1000);
}

static blk_result reply_text(blk_piece piece) {
    return reply_give(&(blk_vim_reply){.size = sizeof(blk_vim_reply), .text = piece});
}

static blk_result reply_message(blk_piece piece) {
    return reply_give(&(blk_vim_reply){.size = sizeof(blk_vim_reply), .message = piece});
}

static blk_result command_give(blk_piece piece) {
    return blk_vim_command(world.vim, world.window, piece, 1000);
}

static blk_result map_from(blk_piece piece) {
    return blk_vim_map(world.vim, BLK_VIM_MAP_NORMAL, piece, vim_piece("x"));
}

static blk_result map_to(blk_piece piece) {
    return blk_vim_map(world.vim, BLK_VIM_MAP_NORMAL, vim_piece("Y"), piece);
}

static blk_result unmap_from(blk_piece piece) {
    TEST_CHECK(map_from(vim_piece("Y")) == BLK_OK);
    return blk_vim_unmap(world.vim, BLK_VIM_MAP_NORMAL, piece);
}

static blk_result action_name(blk_piece piece) {
    return blk_vim_action_define(world.vim, piece, BLK_VIM_ACTION_LETTER, vim_piece("which"));
}

static blk_result action_question(blk_piece piece) {
    return blk_vim_action_define(world.vim, vim_piece("one"), BLK_VIM_ACTION_LETTER, piece);
}

static blk_result command_name(blk_piece piece) {
    return blk_vim_command_define(world.vim, piece, 2, 0);
}

static blk_result register_give(blk_piece piece) {
    return blk_vim_register_set(world.vim, 'a', piece, BLK_VIM_CHARS);
}

static blk_result option_name(blk_piece piece) {
    blk_piece value;
    return blk_vim_option_get(world.vim, world.window, piece, &value);
}

static const header_piece pieces[] = {
    {"blk_vim_window_name", "name", "a.c", name_give, HEADER_LETTERS},
    {"blk_vim_text", "text", "a", text_give, HEADER_LETTERS},
    {"blk_vim_keys", "keys", "l", keys_give, HEADER_LETTERS},
    {"blk_vim_state", "line", NULL, NULL, HEADER_ANSWER},
    {"blk_vim_state", "question", NULL, NULL, HEADER_ANSWER},
    {"blk_vim_state", "keys", NULL, NULL, HEADER_ANSWER},
    {"blk_vim_state", "message", NULL, NULL, HEADER_ANSWER},
    {"blk_vim_event", "name", NULL, NULL, HEADER_ANSWER},
    {"blk_vim_event", "text", NULL, NULL, HEADER_ANSWER},
    {"blk_vim_reply", "text", "a", reply_text, HEADER_LETTERS},
    {"blk_vim_reply", "message", "a", reply_message, HEADER_LETTERS},
    {"blk_vim_command", "line", "set ignorecase", command_give, HEADER_LETTERS},
    {"blk_vim_map", "from", "Y", map_from, HEADER_LETTERS},
    {"blk_vim_map", "to", "y$", map_to, HEADER_LETTERS},
    {"blk_vim_unmap", "from", "Y", unmap_from, HEADER_LETTERS},
    {"blk_vim_action_define", "name", "one", action_name, HEADER_LETTERS},
    {"blk_vim_action_define", "question", "which", action_question, HEADER_LETTERS},
    {"blk_vim_command_define", "name", "Name", command_name, HEADER_LETTERS},
    {"blk_vim_register_get", "text", NULL, NULL, HEADER_ANSWER},
    {"blk_vim_register_set", "text", "a", register_give, HEADER_LETTERS},
    {"blk_vim_option_get", "name", "ignorecase", option_name, HEADER_LETTERS},
    {"blk_vim_option_get", "value", NULL, NULL, HEADER_ANSWER},
};

// Structs ----------------------------------------------------------------------------------------

static blk_result options_give(void *made) {
    blk_vim *vim = NULL;
    return blk_vim_create(made, &vim);
}

static blk_result state_give(void *made) {
    return blk_vim_state_get(world.vim, world.window, made);
}

static blk_result event_give(void *made) {
    return blk_vim_event_next(world.vim, made);
}

static blk_result answer_give(void *made) {
    return reply_give(made);
}

static const header_struct structs[] = {
    {"blk_vim_create", "options", "blk_vim_options", sizeof(blk_vim_options), options_give},
    {"blk_vim_state_get", "state", "blk_vim_state", sizeof(blk_vim_state), state_give},
    {"blk_vim_event_next", "event", "blk_vim_event", sizeof(blk_vim_event), event_give},
    {"blk_vim_answer", "reply", "blk_vim_reply", sizeof(blk_vim_reply), answer_give},
};

// Tests ------------------------------------------------------------------------------------------

static void a_wrong_text_is_refused_everywhere(void) {
    header_pieces_check(&module, pieces, sizeof(pieces) / sizeof(pieces[0]));
}

static void a_struct_of_another_version_is_refused_everywhere(void) {
    header_structs_check(&module, structs, sizeof(structs) / sizeof(structs[0]));
}

static void a_window_needs_a_document_and_an_editor(void) {
    open();
    uint32_t number = 0;
    TEST_CHECK(blk_vim_window_open(world.vim, NULL, world.editor, NULL, &number) == BLK_INVALID);
    TEST_CHECK(blk_vim_window_open(world.vim, world.document, NULL, NULL, &number) == BLK_INVALID);
    TEST_CHECK(number == 0);
    close();
}

// It showed one text and wrote in another one (#744).
static void a_window_is_of_one_document(void) {
    static vim_world there;
    open();
    vim_world_open(&there, vim_piece("AB\nCD"), 0, (vim_world_size){.columns = 20, .rows = 4});
    uint32_t number = 0;
    TEST_CHECK(
        blk_vim_window_open(world.vim, world.document, there.editor, NULL, &number) == BLK_INVALID);
    TEST_CHECK(blk_vim_window_open(world.vim, world.document, world.editor, there.view, &number) ==
               BLK_INVALID);
    TEST_CHECK(number == 0);
    TEST_CHECK(blk_vim_window_open(world.vim, there.document, there.editor, there.view, &number) ==
               BLK_OK);
    TEST_CHECK(blk_vim_window_close(world.vim, number) == BLK_OK);
    vim_world_close(&there);
    close();
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_wrong_text_is_refused_everywhere),
        TEST_CASE(a_struct_of_another_version_is_refused_everywhere),
        TEST_CASE(a_window_needs_a_document_and_an_editor), TEST_CASE(a_window_is_of_one_document)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
