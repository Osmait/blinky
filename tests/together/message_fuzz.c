// Anything as a message: bytes at random, and good messages that are changed a little. Nothing
// breaks, nothing takes more memory, and each step ends.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define INPUT_BYTES_MAX 65536U
#define MESSAGE_BYTES 4096U
#define STEPS_MAX 4096U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

typedef struct input {
    const uint8_t *data;
    size_t size;
    size_t at;
} input;

typedef struct side {
    app_memory memory;
    blk_document *document;
    blk_together *together;
} side;

static uint32_t input_next(input *from, uint32_t below) {
    if (from->at >= from->size) return 0;
    from->at += 1;
    return from->data[from->at - 1U] % below;
}

static void side_open(side *self, uint64_t person, const char *text) {
    static const blk_together_limits limits = {.size = sizeof(limits),
        .runs_max = 64,
        .edits_max = 64,
        .kept_bytes_max = 256,
        .inbox_bytes_max = 2048,
        .messages_max = 8,
        .writes_max = 16,
        .people_max = 4,
        .present_max = 2,
        .selections_max = 4};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = allocator,
                                       .text = (const uint8_t *)text,
                                       .text_bytes = strlen(text),
                                       .text_bytes_max = 4096},
                   &self->document) == BLK_OK);
    TEST_CHECK(blk_together_create(&(blk_together_options){.size = sizeof(blk_together_options),
                                       .flags = text[0] == 0 ? 0 : BLK_TOGETHER_STARTS,
                                       .allocator = allocator,
                                       .document = self->document,
                                       .limits = &limits,
                                       .person = person},
                   &self->together) == BLK_OK);
}

static void side_close(side *self) {
    TEST_CHECK(blk_together_destroy(self->together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static uint64_t side_text_bytes(const side *self) {
    return blk_text_end(blk_document_text(self->document)).byte;
}

static void side_edits(side *self, input *from) {
    static const char *const words[] = {"", "a", "some \xC3\xA9", "\n"};
    const uint64_t size = side_text_bytes(self);
    const uint64_t start = input_next(from, 255) % (size + 1U);
    uint64_t end = start + input_next(from, 8);
    if (end > size) end = size;
    const char *word = words[input_next(from, 4)];
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)word, .text_bytes = strlen(word)};
    // In the middle of a letter it is refused, and with no room too.
    (void)blk_document_edit(self->document,
        &(blk_command){
            .size = sizeof(blk_command), .flags = input_next(from, 2), .edits = &edit, .count = 1},
        NULL);
    if (input_next(from, 4) == 0) (void)blk_document_undo(self->document, NULL);
    if (input_next(from, 4) == 0) (void)blk_document_redo(self->document, NULL);
}

// All that one side says to the other, and to itself, with some bytes changed.
static void side_gets(side *self, input *from, uint8_t *message, uint64_t size) {
    const uint32_t changes = input_next(from, 4);
    for (uint32_t index = 0; index < changes && size > 0; index += 1) {
        const uint64_t at = input_next(from, 255) % size;
        message[at] = (uint8_t)input_next(from, 256);
    }
    if (input_next(from, 8) == 0) size = input_next(from, 255) % (size + 1U);
    (void)blk_together_receive(self->together, message, size, 0);
    uint8_t answer[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t at = 0;
    uint64_t answer_bytes = 0;
    const blk_piece seen = {.text = message, .text_bytes = size};
    if (blk_together_missing(self->together, seen, &at, answer, sizeof(answer), &answer_bytes) ==
        BLK_OK) {
        TEST_CHECK(answer_bytes <= sizeof(answer));
    }
}

static void side_steps(side *self) {
    blk_together_answer answer = {.is_more = 1};
    for (uint32_t step = 0; answer.is_more != 0; step += 1) {
        TEST_CHECK(step < STEPS_MAX);
        answer = (blk_together_answer){.size = sizeof(answer)};
        const blk_result result = blk_together_step(self->together, 7, &answer);
        TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED || result == BLK_INVALID);
        if (result == BLK_LIMIT_REACHED) return;
    }
    blk_selection selections[4];
    for (uint32_t index = 0; index < 2; index += 1) {
        const uint32_t count = blk_together_selections(self->together, index, selections, 4);
        for (uint32_t at = 0; at < count; at += 1) {
            TEST_CHECK(selections[at].cursor <= side_text_bytes(self));
        }
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > INPUT_BYTES_MAX) return -1;
    static uint8_t message[MESSAGE_BYTES];
    input from = {.data = data, .size = size_bytes};
    side sides[2] = {{.document = NULL}, {.document = NULL}};
    side_open(&sides[0], 7, "the text\n");
    side_open(&sides[1], 9, "");
    while (from.at < from.size) {
        const uint32_t index = input_next(&from, 2);
        side *self = &sides[index];
        uint64_t size = 0;
        uint64_t at = 0;
        const uint32_t action = input_next(&from, 8);
        const blk_selection selection = {.anchor = 0, .cursor = side_text_bytes(self)};
        const blk_together_cursors cursors = {.size = sizeof(cursors),
            .count = 1,
            .selections = &selection,
            .name = (const uint8_t *)"\xC3\xA9",
            .name_bytes = 2};
        if (action < 2) side_edits(self, &from);
        if (action == 2) (void)blk_together_send(self->together, message, MESSAGE_BYTES, &size);
        if (action == 3) {
            (void)blk_together_missing(
                self->together, (blk_piece){.text = NULL}, &at, message, MESSAGE_BYTES, &size);
        }
        if (action == 4) (void)blk_together_seen(self->together, message, MESSAGE_BYTES, &size);
        if (action == 5) {
            (void)blk_together_cursors_write(
                self->together, &cursors, message, MESSAGE_BYTES, &size);
        }
        if (action == 6) {
            // A good head, and then anything.
            message[0] = 1;
            memset(&message[2], 0, 8);
            message[1] = (uint8_t)input_next(&from, 4);
            size = 10;
            const uint32_t more = input_next(&from, 128);
            for (uint32_t byte = 0; byte < more; byte += 1) {
                message[size] = (uint8_t)input_next(&from, 256);
                size += 1;
            }
        }
        if (action == 7) blk_together_forget_waiting(self->together);
        if (size > 0) side_gets(&sides[input_next(&from, 2)], &from, message, size);
        side_steps(&sides[0]);
        side_steps(&sides[1]);
    }
    side_close(&sides[0]);
    side_close(&sides[1]);
    return 0;
}
