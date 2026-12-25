// What the answer of a command says besides its result: whether the text is another one.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <string.h>

#define CURSORS_MAX 4U
#define ANSWER_FIRST_BYTES 48U // Before it said so.

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
} world;

static const uint8_t *letters(const char *text) {
    return (const uint8_t *)text;
}

static void world_open(world *self, const char *text, uint64_t text_bytes_max) {
    self->memory = (app_memory){.allocations = 0};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = letters(text),
        .text_bytes = strlen(text),
        .text_bytes_max = text_bytes_max};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = CURSORS_MAX,
        .allocator = app_allocator(&self->memory),
        .document = self->document};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
}

static void world_close(world *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// Runs one, and says if it edited. An app did it with `content`, before and after.
static uint32_t edited(world *self, const blk_editor_command *command, blk_result expected) {
    blk_document_info before = {.size = sizeof(before)};
    blk_document_info after = before;
    TEST_CHECK(blk_document_info_get(self->document, &before) == BLK_OK);
    blk_editor_answer answer = {.size = sizeof(answer), .is_edited = 7};
    TEST_CHECK(blk_editor_do(self->editor, command, &answer) == expected);
    TEST_CHECK(blk_document_info_get(self->document, &after) == BLK_OK);
    TEST_CHECK(answer.is_edited == (before.content != after.content ? 1U : 0U));
    return answer.is_edited;
}

static uint32_t edits(world *self, uint32_t kind, const char *text) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = kind, .text = letters(text), .text_bytes = strlen(text)};
    return edited(self, &command, BLK_OK);
}

static void only_what_edits_says_so(void) {
    world self;
    world_open(&self, "one\n", 65536);
    TEST_CHECK(edits(&self, BLK_DO_RIGHT, "") == 0);
    TEST_CHECK(edits(&self, BLK_DO_TYPE, "a") == 1);
    TEST_CHECK(edits(&self, BLK_DO_SELECT_ALL, "") == 0);
    // Going back is another text too, although an app saw it before.
    TEST_CHECK(edits(&self, BLK_DO_UNDO, "") == 1);
    TEST_CHECK(edits(&self, BLK_DO_REDO, "") == 1);
    const blk_editor_command redo = {.size = sizeof(redo), .kind = BLK_DO_REDO};
    TEST_CHECK(edited(&self, &redo, BLK_NOTHING_TO_DO) == 0);
    const blk_selection all = {.anchor = 0, .cursor = 5};
    blk_editor_answer answer = {.size = sizeof(answer), .is_edited = 7};
    TEST_CHECK(blk_editor_select(self.editor, &all, 1, &answer) == BLK_OK);
    TEST_CHECK(answer.is_edited == 0);
    const blk_snippet snippet = {
        .size = sizeof(snippet), .text = {.text = letters("$1b"), .text_bytes = 3}};
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, &answer) == BLK_OK);
    TEST_CHECK(answer.is_edited == 1);
    world_close(&self);
}

static void also_what_was_refused_in_part(void) {
    world self;
    world_open(&self, "", 4);
    blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = letters("abcdef"),
        .text_bytes = 6};
    TEST_CHECK(edited(&self, &type, BLK_LIMIT_REACHED) == 1);
    TEST_CHECK(edited(&self, &type, BLK_LIMIT_REACHED) == 0);
    world_close(&self);
}

static void a_formatter_says_so_too(void) {
    world self;
    world_open(&self, "a  b", 65536);
    blk_formatting *formatting = NULL;
    const blk_formatting_options options = {
        .size = sizeof(options), .allocator = app_allocator(&self.memory), .editor = self.editor};
    TEST_CHECK(blk_formatting_create(&options, &formatting) == BLK_OK);
    TEST_CHECK(blk_formatting_ask(formatting, NULL) == BLK_OK);
    blk_formatting_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_formatting_state_get(formatting, &state) == BLK_OK);
    const blk_edit edit = {.start = 1, .end = 2};
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_formatting_answer(formatting, state.request, &edit, 1, &answer) == BLK_OK);
    TEST_CHECK(answer.is_edited == 1);
    blk_formatting_destroy(formatting);
    world_close(&self);
}

// An app of before gives a shorter one, and what is after it is of the app.
static void an_app_of_before(void) {
    world self;
    world_open(&self, "", 65536);
    blk_editor_answer answer = {.size = ANSWER_FIRST_BYTES, .is_edited = 7, .reserved_last = 7};
    const blk_editor_command type = {
        .size = sizeof(type), .kind = BLK_DO_TYPE, .text = letters("a"), .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self.editor, &type, &answer) == BLK_OK);
    TEST_CHECK(answer.size == ANSWER_FIRST_BYTES);
    TEST_CHECK(answer.is_edited == 7 && answer.reserved_last == 7);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(only_what_edits_says_so),
        TEST_CASE(also_what_was_refused_in_part), TEST_CASE(a_formatter_says_so_too),
        TEST_CASE(an_app_of_before)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
