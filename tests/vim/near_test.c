// The reader of a line by pieces against the functions that have the whole line.
#define BLK_UNSTABLE
#include "vim/near.h"

#include "blinky.h"

#include "test.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define RUNS 24U
#define EDITS 30U
#define TAB_SIZE 8U

/// Letters of each size, marks over others, flags, families, tabs and letters of control.
static const char *const parts[] = {"a", "one two ", "   ", "\t", "\t\t", "\x01", "\x7F",
    "\xC3\xA9", "e\xCC\x81", "\xCC\x81", "\xCC\x81\xCC\x81\xCC\x81\xCC\x81\xCC\x81\xCC\x81",
    "\xE4\xB8\x80", "\xF0\x9F\x98\x80", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7",
    "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8", "\xF0\x9F\x87\xAA", "\xE2\x80\x8D",
    "\xE1\x84\x80\xE1\x85\xA1", "0123456789012345678901234567890123456789"};

/// The line as it is read at once.
static bk_vim_text near_whole(vim_world *world) {
    static char text[WORLD_DOCUMENT_BYTES];
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    TEST_CHECK(size > 5U);
    TEST_CHECK(memcmp(text, "one\n", 4) == 0);
    return (bk_vim_text){.bytes = (const uint8_t *)text + 4U, .size = size - 5U};
}

/// The letter that a person sees and that has a place, from the start of the line.
static uint32_t near_model_grapheme(bk_vim_text line, uint32_t at) {
    uint32_t start = 0;
    for (uint32_t next = 0; next <= at && next < line.size; next = bk_vim_step_after(line, next)) {
        start = next;
    }
    return start;
}

static void near_check_place(bk_vim_near *near, bk_vim_text line, uint32_t at) {
    TEST_CHECK(bk_vim_near_is_blank(near, at) == bk_vim_is_blank_at(line, at));
    TEST_CHECK(bk_vim_near_before(near, at) == bk_vim_step_before(line, at));
    TEST_CHECK(bk_vim_near_after(near, at) == bk_vim_step_after(line, at));
    const uint32_t columns = bk_vim_columns_before(line, at, TAB_SIZE);
    TEST_CHECK(bk_vim_near_columns(near, at, TAB_SIZE) == columns);
    if (at == line.size) return;
    TEST_CHECK(bk_vim_near_byte(near, at) == line.bytes[at]);
    TEST_CHECK(bk_vim_near_letter(near, at) == bk_vim_letter_in(line, at));
    TEST_CHECK(bk_vim_near_grapheme(near, at) == near_model_grapheme(line, at));
    TEST_CHECK(bk_vim_near_width(near, at, columns, TAB_SIZE) ==
               bk_vim_letter_columns(line, at, bk_vim_step_after(line, at), columns, TAB_SIZE));
}

/// Places that go on, go back and jump, each one with the same reader.
static void near_check(const bk_vim_window *window, vim_world *world, test_random *random) {
    const bk_vim_text line = near_whole(world);
    bk_vim_near near = bk_vim_near_open(window, 1);
    TEST_CHECK(near.size == line.size);
    TEST_CHECK(bk_vim_near_blanks(&near) == bk_vim_blanks(line));
    uint32_t at = 0;
    for (; at < line.size; at = bk_vim_near_after(&near, at)) near_check_place(&near, line, at);
    near_check_place(&near, line, at);
    while (at > 0) {
        at = bk_vim_near_before(&near, at);
        near_check_place(&near, line, at);
    }
    for (uint32_t turn = 0; turn < 50U; turn += 1) {
        const uint32_t place = test_random_next(random) % (line.size + 1U);
        const uint32_t start = bk_vim_near_start(&near, place);
        TEST_CHECK(start == line.size || (line.bytes[start] & 0xC0U) != 0x80U);
        TEST_CHECK(place - start < 4U);
        near_check_place(&near, line, start);
        for (uint32_t past = 0; past < 2U; past += 1) {
            TEST_CHECK(bk_vim_near_at_column(&near, place, TAB_SIZE, past == 1U) ==
                       bk_vim_byte_at_column(line, place, TAB_SIZE, past == 1U));
        }
    }
}

/// A line that grows in any place, so that it has many pieces.
static void it_reads_as_the_whole_line(void) {
    test_random random = {.state = 256};
    for (uint32_t run = 0; run < RUNS; run += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("one\n\n"), 0, (vim_world_size){0});
        bk_vim_buffer buffer = {.document = world.document};
        const bk_vim_window window = {.buffer = &buffer};
        for (uint32_t edit = 0; edit < EDITS; edit += 1) {
            bk_vim_near near = bk_vim_near_open(&window, 1);
            const uint32_t at = near.start + bk_vim_near_start(&near,
                                                 test_random_next(&random) % (near.size + 1U));
            char text[256] = {0};
            for (uint32_t part = 0; part < 1U + (run % 5U); part += 1) {
                const uint32_t kind = test_random_next(&random) %
                                      (sizeof(parts) / sizeof(parts[0]));
                (void)strncat(text, parts[kind], sizeof(text) - strlen(text) - 1U);
            }
            const blk_edit added = {
                .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
            const blk_command command = {.size = sizeof(command), .edits = &added, .count = 1};
            blk_answer answer = {.size = sizeof(answer)};
            TEST_CHECK(blk_document_edit(world.document, &command, &answer) == BLK_OK);
            if (edit % 6U == 5U) near_check(&window, &world, &random);
        }
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(it_reads_as_the_whole_line)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
