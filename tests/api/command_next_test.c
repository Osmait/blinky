// `blk_editor_command_next`: what an app does after each answer, and the command that is left.
#include "api/command_next_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"

#include <stdint.h>

#define RUNS 60U
#define BYTES_MAX 49U

static const uint8_t text[] = "abcdef";

static blk_editor_command typing(void) {
    return (blk_editor_command){.size = sizeof(blk_editor_command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = text,
        .text_bytes = 6};
}

static void as_an_app_with_everything(void) {
    uint8_t data[BYTES_MAX];
    uint32_t state = 11;
    uint32_t seen = 0;
    for (uint32_t run = 0; run < RUNS; run += 1) {
        for (uint32_t at = 0; at < BYTES_MAX; at += 1) {
            state = (state * 1664525U) + 1013904223U;
            data[at] = (uint8_t)(state >> 16U);
        }
        seen |= command_next_model_run(data, BYTES_MAX);
    }
    TEST_CHECK(seen == ((1U << BLK_NEXT_END) | (1U << BLK_NEXT_WIDTHS) | (1U << BLK_NEXT_COLOURS) |
                           (1U << BLK_NEXT_ROOM)));
}

static void what_ends(void) {
    static const blk_result results[] = {BLK_OK, BLK_NOTHING_TO_DO, BLK_LIMIT_REACHED, BLK_INVALID,
        BLK_BUSY, BLK_UNSUPPORTED, BLK_OUT_OF_MEMORY};
    const blk_editor_answer answer = {.size = sizeof(answer)};
    for (uint32_t at = 0; at < sizeof(results) / sizeof(results[0]); at += 1) {
        blk_editor_command command = typing();
        TEST_CHECK(blk_editor_command_next(&command, results[at], &answer) == BLK_NEXT_END);
        TEST_CHECK(command.text == text && command.text_bytes == 6);
    }
}

static void what_is_left(void) {
    blk_editor_answer answer = {.size = sizeof(answer), .text_done = 2, .line_needed = 9};
    blk_editor_command command = typing();
    TEST_CHECK(blk_editor_command_next(&command, BLK_NEEDS_TOKENS, &answer) == BLK_NEXT_COLOURS);
    TEST_CHECK(command.text == &text[2] && command.text_bytes == 4);
    // Without the colours, an app that does not wait goes on. It is not asked again.
    command.flags |= BLK_HOW_WITHOUT_TOKENS;
    answer.text_done = 1;
    answer.missing_bytes = 100;
    TEST_CHECK(blk_editor_command_next(&command, BLK_LIMIT_REACHED, &answer) == BLK_NEXT_ROOM);
    TEST_CHECK(command.text == &text[3] && command.text_bytes == 3);
    TEST_CHECK(command.flags == (BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS));
    // It is another limit, and the command has what did not go in.
    answer.missing_bytes = 0;
    TEST_CHECK(blk_editor_command_next(&command, BLK_LIMIT_REACHED, &answer) == BLK_NEXT_END);
    TEST_CHECK(command.text == &text[4] && command.text_bytes == 2);
    // A snapshot has memory that the app does not wait for.
    answer.text_done = 0;
    answer.missing_bytes = 5;
    TEST_CHECK(
        blk_editor_command_next(&command, BLK_SNAPSHOT_HOLDS_MEMORY, &answer) == BLK_NEXT_ROOM);
}

static void what_stays_open(void) {
    const blk_editor_answer answer = {.size = sizeof(answer), .is_open = 1};
    blk_editor_command command = typing();
    command.kind = BLK_DO_PASTE;
    TEST_CHECK(blk_editor_command_next(&command, BLK_NEEDS_TOKENS, &answer) == BLK_NEXT_COLOURS);
    TEST_CHECK(command.kind == BLK_DO_SEQUENCE_CONTINUE && command.flags == 0);
    TEST_CHECK(command.text == NULL && command.text_bytes == 0);
    TEST_CHECK(command.size == sizeof(command));
}

// What no answer of `blk_editor_do` has: nothing goes next, and nothing is read out of the text.
static void what_is_wrong(void) {
    blk_editor_answer answer = {.size = sizeof(answer), .text_done = 7};
    blk_editor_command command = typing();
    TEST_CHECK(blk_editor_command_next(&command, BLK_NEEDS_TOKENS, &answer) == BLK_NEXT_END);
    TEST_CHECK(command.text == text && command.text_bytes == 6);
    answer.text_done = 0;
    command.size = 3;
    TEST_CHECK(blk_editor_command_next(&command, BLK_NEEDS_TOKENS, &answer) == BLK_NEXT_END);
    command = typing();
    answer.size = 3;
    TEST_CHECK(blk_editor_command_next(&command, BLK_NEEDS_TOKENS, &answer) == BLK_NEXT_END);
    TEST_CHECK(command.text_bytes == 6);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(as_an_app_with_everything), TEST_CASE(what_ends),
        TEST_CASE(what_is_left), TEST_CASE(what_stays_open), TEST_CASE(what_is_wrong)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
