// The signatures of a function, as an app sees them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct signatures_world {
    view_world world;
    blk_signatures *signatures;
} signatures_world;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_signatures_options signatures_options(signatures_world *self) {
    return (blk_signatures_options){.size = sizeof(blk_signatures_options),
        .flags = BLK_SIGNATURES_AUTOMATIC | BLK_SIGNATURES_CYCLE,
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
}

static void signatures_open(signatures_world *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_signatures_options options = signatures_options(self);
    TEST_CHECK(blk_signatures_create(&options, &self->signatures) == BLK_OK);
    TEST_CHECK(blk_signatures_letters_set(self->signatures, piece("("), piece(",")) == BLK_OK);
    view_world_cursor(&self->world, strlen(text));
}

static void signatures_close(signatures_world *self) {
    blk_signatures_destroy(self->signatures);
    view_world_close(&self->world);
}

static blk_signatures_state state_of(const signatures_world *self) {
    blk_signatures_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_signatures_state_get(self->signatures, &state) == BLK_OK);
    return state;
}

static void run(signatures_world *self, uint32_t kind, uint32_t flags, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = flags,
        .count = 1,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(self->world.editor, &command, NULL) == BLK_OK);
}

static void what_an_app_does(void) {
    static signatures_world self;
    signatures_open(&self, "é go");
    TEST_CHECK(state_of(&self).is_waiting == 0);
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "(");
    blk_signatures_state state = state_of(&self);
    TEST_CHECK(state.is_waiting == 1);
    TEST_CHECK(state.request == 0);
    blk_signatures_tick(self.signatures);
    state = state_of(&self);
    TEST_CHECK(state.request == 1);
    TEST_CHECK(state.cause == BLK_SIGNATURES_LETTER);
    TEST_CHECK(state.letter == '(');
    TEST_CHECK(state.is_again == 0);
    TEST_CHECK(state.line == 0);
    TEST_CHECK(state.unit == 5);
    TEST_CHECK(blk_signatures_answer(self.signatures, 1, 2, 0) == BLK_OK);
    TEST_CHECK(blk_signatures_answer(self.signatures, 1, 2, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_signatures_answer(self.signatures, 0, 2, 0) == BLK_INVALID);
    state = state_of(&self);
    TEST_CHECK(state.seen == 1);
    TEST_CHECK(state.count == 2);
    blk_signatures_select(self.signatures, 2); // Any number but zero is yes.
    TEST_CHECK(state_of(&self).active == 1);
    blk_signatures_select(self.signatures, 0);
    TEST_CHECK(state_of(&self).active == 0);
    // An argument, and then the next one.
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "a,");
    blk_signatures_tick(self.signatures);
    state = state_of(&self);
    TEST_CHECK(state.request == 2);
    TEST_CHECK(state.letter == ',');
    TEST_CHECK(state.is_again == 1);
    TEST_CHECK(state.seen == 1);
    TEST_CHECK(blk_signatures_answer(self.signatures, 2, 0, 0) == BLK_OK);
    TEST_CHECK(state_of(&self).seen == 0);
    signatures_close(&self);
}

static void what_the_editor_does(void) {
    static signatures_world self;
    signatures_open(&self, "go(a)");
    blk_signatures_ask(self.signatures);
    TEST_CHECK(state_of(&self).cause == BLK_SIGNATURES_INVOKED);
    TEST_CHECK(blk_signatures_answer(self.signatures, 1, 1, 0) == BLK_OK);
    // With the keys they are asked again, and a click closes them.
    run(&self, BLK_DO_LEFT, 0, "");
    TEST_CHECK(state_of(&self).is_waiting == 1);
    blk_signatures_tick(self.signatures);
    TEST_CHECK(state_of(&self).cause == BLK_SIGNATURES_CHANGE);
    TEST_CHECK(state_of(&self).unit == 4);
    TEST_CHECK(blk_signatures_answer(self.signatures, 2, 1, 0) == BLK_OK);
    run(&self, BLK_DO_MOVE_TO, 0, "");
    TEST_CHECK(state_of(&self).seen == 0);
    TEST_CHECK(state_of(&self).is_waiting == 0);
    // What is pasted is not typed.
    run(&self, BLK_DO_PASTE, 0, "(");
    run(&self, BLK_DO_TYPE, 0, "(");
    TEST_CHECK(state_of(&self).is_waiting == 0);
    blk_signatures_ask(self.signatures);
    blk_signatures_cancel(self.signatures);
    TEST_CHECK(state_of(&self).request == 0);
    // Another editor, or the app.
    blk_signatures_ask(self.signatures);
    TEST_CHECK(blk_signatures_answer(self.signatures, 4, 1, 0) == BLK_OK);
    blk_signatures_follow(self.signatures);
    TEST_CHECK(state_of(&self).is_waiting == 0);
    const blk_edit edit = {.start = 0, .end = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    blk_signatures_follow(self.signatures);
    TEST_CHECK(state_of(&self).is_waiting == 1);
    signatures_close(&self);
}

// A server may say that the best one is one that it did not give. For LSP that is the first one.
static void one_that_is_not_there(void) {
    static signatures_world self;
    signatures_open(&self, "go(a)");
    blk_signatures_ask(self.signatures);
    TEST_CHECK(blk_signatures_answer(self.signatures, 1, 3, 7) == BLK_OK);
    TEST_CHECK(state_of(&self).count == 3 && state_of(&self).active == 0);
    blk_signatures_select(self.signatures, 0);
    TEST_CHECK(state_of(&self).active == 2);
    blk_signatures_select(self.signatures, 1);
    TEST_CHECK(state_of(&self).active == 0);
    signatures_close(&self);
}

static void what_is_wrong(void) {
    static signatures_world self;
    signatures_open(&self, "");
    blk_signatures_options options = signatures_options(&self);
    blk_signatures *other = NULL;
    TEST_CHECK(blk_signatures_create(&options, &other) == BLK_BUSY);
    options.flags = 4;
    TEST_CHECK(blk_signatures_create(&options, &other) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_signatures_flags_set(self.signatures, 4) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_signatures_flags_set(self.signatures, BLK_SIGNATURES_CYCLE) == BLK_OK);
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "(");
    TEST_CHECK(state_of(&self).is_waiting == 0);
    static char many[66];
    for (uint32_t index = 0; index < 65U; index += 1) many[index] = (char)('!' + (char)index);
    const blk_piece none = {.text = NULL};
    TEST_CHECK(blk_signatures_letters_set(self.signatures, piece(many), none) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_signatures_letters_set(self.signatures, piece("\xff"), none) == BLK_INVALID);
    blk_signatures_state state = {.size = 1};
    TEST_CHECK(blk_signatures_state_get(self.signatures, &state) == BLK_INVALID);
    TEST_CHECK(other == NULL);
    signatures_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does),
        TEST_CASE(what_the_editor_does),
        TEST_CASE(one_that_is_not_there),
        TEST_CASE(what_is_wrong),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
