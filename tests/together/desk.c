#include "together/desk.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

void desk_open(desk *self, const char *text, uint64_t person) {
    desk_open_with(self, text, person, 1U << 20U);
}

void desk_open_with(desk *self, const char *text, uint64_t person, uint64_t text_bytes_max) {
    *self = (desk){.document = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = allocator,
                                       .text = (const uint8_t *)text,
                                       .text_bytes = strlen(text),
                                       .text_bytes_max = text_bytes_max},
                   &self->document) == BLK_OK);
    if (person > 0) {
        const blk_together_options options = {.size = sizeof(options),
            .flags = text[0] == 0 ? 0 : BLK_TOGETHER_STARTS,
            .allocator = allocator,
            .document = self->document,
            .person = person};
        TEST_CHECK(blk_together_create(&options, &self->together) == BLK_OK);
    }
    TEST_CHECK(blk_editor_create(&(blk_editor_options){.size = sizeof(blk_editor_options),
                                     .cursors_max = DESK_SELECTIONS_MAX,
                                     .allocator = allocator,
                                     .document = self->document},
                   &self->editor) == BLK_OK);
    blk_editor_focus_set(self->editor, 1);
}

void desk_close(desk *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_together_destroy(self->together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

uint32_t desk_text(const desk *self, uint8_t *text) {
    uint64_t size = 0;
    TEST_CHECK(
        blk_text_read(blk_document_text(self->document), 0, text, DESK_TEXT_MAX, &size) == BLK_OK);
    TEST_CHECK(size < DESK_TEXT_MAX);
    return (uint32_t)size;
}

void desk_text_is(const desk *self, const char *expected) {
    static uint8_t text[DESK_TEXT_MAX];
    TEST_CHECK(desk_text(self, text) == strlen(expected));
    TEST_CHECK(memcmp(text, expected, strlen(expected)) == 0);
}

blk_document_info desk_info(const desk *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info;
}

uint32_t desk_letter_start(const uint8_t *text, uint32_t size, uint32_t at) {
    while (at > 0 && at < size && (text[at] & 0xC0U) == 0x80U) at -= 1;
    return at;
}

// Commands ---------------------------------------------------------------------------------------

static const uint32_t commands[] = {BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE,
    BLK_DO_TYPE, BLK_DO_DELETE_LEFT, BLK_DO_DELETE_LEFT, BLK_DO_DELETE_RIGHT, BLK_DO_PASTE,
    BLK_DO_CUT, BLK_DO_TAB, BLK_DO_OUTDENT, BLK_DO_LEFT, BLK_DO_RIGHT, BLK_DO_UP, BLK_DO_DOWN,
    BLK_DO_WORD_LEFT, BLK_DO_WORD_DELETE_LEFT, BLK_DO_DELETE_LINES, BLK_DO_LINE_AFTER,
    BLK_DO_JOIN_LINES, BLK_DO_TRANSPOSE_LETTERS, BLK_DO_CASE, BLK_DO_LINE_COMMENT, BLK_DO_ADD_DOWN,
    BLK_DO_ONE_CURSOR, BLK_DO_MOVE_TO, BLK_DO_UNDO, BLK_DO_UNDO, BLK_DO_REDO, BLK_DO_UNDO,
    BLK_DO_REDO, BLK_DO_ADD_NEXT_MATCH, BLK_DO_SELECT_ALL, BLK_DO_CURSOR_UNDO};

#define COMMANDS_COUNT (sizeof(commands) / sizeof(commands[0]))

blk_editor_command desk_command(const desk *self, const uint32_t numbers[DESK_NUMBERS]) {
    static const char *const words[] = {"a", "b", " ", "\n", "(", "\"", "\xC3\xA9", "word"};
    static uint8_t text[DESK_TEXT_MAX];
    const uint32_t size = desk_text(self, text);
    const char *word = words[numbers[0] % 8U];
    const uint32_t kind = commands[numbers[1] % COMMANDS_COUNT];
    const uint32_t place = desk_letter_start(text, size, numbers[2] % (size + 1U));
    blk_editor_command command = {
        .size = sizeof(command), .kind = kind, .text = (const uint8_t *)word};
    const bool writes = kind == BLK_DO_TYPE || kind == BLK_DO_PASTE;
    if (writes) command.text_bytes = strlen(word);
    if (kind == BLK_DO_TYPE) command.flags = BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS;
    if (kind == BLK_DO_MOVE_TO) command.place = place;
    if (kind >= BLK_DO_LEFT && kind <= BLK_DO_DOWN && numbers[3] % 3U == 0) {
        command.flags = BLK_HOW_SELECTING;
    }
    // All the text goes away less often, and with it what there is to look at.
    if (kind == BLK_DO_SELECT_ALL && numbers[4] % 4U != 0) command.kind = BLK_DO_ONE_CURSOR;
    return command;
}

blk_result desk_does(const desk *self, uint32_t kind) {
    const blk_editor_command command = {.size = sizeof(command), .kind = kind};
    return blk_editor_do(self->editor, &command, NULL);
}

void desk_types(const desk *self, const char *text) {
    for (uint32_t at = 0; text[at] != 0; at += 1) {
        const blk_editor_command key = {.size = sizeof(key),
            .kind = BLK_DO_TYPE,
            .flags = BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS,
            .text = (const uint8_t *)&text[at],
            .text_bytes = 1};
        TEST_CHECK(blk_editor_do(self->editor, &key, NULL) == BLK_OK);
    }
}

// Others -----------------------------------------------------------------------------------------

bool desk_steps(const desk *self, uint32_t work) {
    blk_together_answer answer = {.size = sizeof(answer), .is_more = 1};
    blk_result result = BLK_OK;
    for (uint32_t turn = 0; result == BLK_OK && answer.is_more != 0; turn += 1) {
        TEST_CHECK(turn < 100000);
        result = blk_together_step(self->together, work, &answer);
    }
    TEST_CHECK(result == BLK_OK || result == BLK_BUSY);
    return result == BLK_OK;
}

void desk_shows(const desk *from, const desk *to) {
    uint8_t message[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    blk_selection selections[DESK_SELECTIONS_MAX];
    uint64_t size = 0;
    const uint32_t count = blk_editor_selections(from->editor, selections, DESK_SELECTIONS_MAX);
    TEST_CHECK(count > 0 && count <= DESK_SELECTIONS_MAX);
    const blk_together_cursors cursors = {
        .size = sizeof(cursors), .count = count, .selections = selections};
    TEST_CHECK(blk_together_cursors_write(
                   from->together, &cursors, message, sizeof(message), &size) == BLK_OK);
    TEST_CHECK(blk_together_receive(to->together, message, size, 0) == BLK_OK);
}

blk_selection desk_sees(const desk *self) {
    blk_selection selection = {.anchor = 0};
    TEST_CHECK(blk_together_selections(self->together, 0, &selection, 1) > 0);
    return selection;
}

bool desk_gets(const desk *to, const desk *from) {
    uint8_t message[4096];
    uint64_t size = 0;
    while (blk_together_send(from->together, message, sizeof(message), &size) == BLK_OK) {
        const blk_result result = blk_together_receive(to->together, message, size, 0);
        // Edits are always new here. How the text is saved may be of who changed it later.
        const bool is_old = result == BLK_NOTHING_TO_DO &&
                            blk_together_message_kind(to->together, message, size) ==
                                BLK_TOGETHER_MESSAGE_SAVING;
        TEST_CHECK(result == BLK_OK || is_old);
    }
    return desk_steps(to, 0);
}
