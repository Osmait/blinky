// Suggestions inside of the text, as an app sees them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct suggestions_world {
    view_world world;
    blk_suggestions *suggestions;
} suggestions_world;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_suggestions_options suggestions_options(suggestions_world *self) {
    return (blk_suggestions_options){.size = sizeof(blk_suggestions_options),
        .mode = BLK_SUGGESTIONS_SUBWORD_SMART,
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
}

static void suggestions_open(suggestions_world *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_suggestions_options options = suggestions_options(self);
    TEST_CHECK(blk_suggestions_create(&options, &self->suggestions) == BLK_OK);
    view_world_cursor(&self->world, strlen(text));
}

static void suggestions_close(suggestions_world *self) {
    blk_suggestions_destroy(self->suggestions);
    view_world_close(&self->world);
}

static blk_suggestions_state state_of(const suggestions_world *self, uint32_t cursor) {
    blk_suggestions_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_suggestions_state_get(self->suggestions, cursor, &state) == BLK_OK);
    return state;
}

static void type(suggestions_world *self, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .count = 1,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(self->world.editor, &command, NULL) == BLK_OK);
}

static void command(suggestions_world *self, uint32_t kind) {
    const blk_editor_command one = {.size = sizeof(one), .kind = kind, .count = 1};
    TEST_CHECK(blk_editor_do(self->world.editor, &one, NULL) == BLK_OK);
}

static void text_is(const suggestions_world *self, const char *expected) {
    char text[256];
    uint64_t size = 0;
    const blk_text *shown = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(shown, 0, (uint8_t *)text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(text, expected, strlen(expected)) == 0);
}

static void paints(
    const suggestions_world *self, uint32_t cursor, uint64_t place, const char *text) {
    const blk_suggestions_state state = state_of(self, cursor);
    TEST_CHECK(state.parts_count == 1);
    TEST_CHECK(state.parts[0].place == place);
    TEST_CHECK(state.parts[0].text.text_bytes == strlen(text));
    TEST_CHECK(memcmp(state.parts[0].text.text, text, strlen(text)) == 0);
}

static void what_an_app_does(void) {
    static suggestions_world self;
    suggestions_open(&self, "foo");
    TEST_CHECK(state_of(&self, 0).count == 0);
    TEST_CHECK(state_of(&self, 0).id == UINT32_MAX);
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL) == BLK_NOTHING_TO_DO);
    const blk_suggestion list[] = {{.start = 0, .end = 3, .text = piece("foobar baz"), .id = 1},
        {.start = 0, .end = 3, .text = piece("foobiz"), .id = 2},
        {.start = 0, .end = 3, .text = piece("other"), .id = 3}};
    TEST_CHECK(blk_suggestions_set(self.suggestions, list, 3, 0) == BLK_OK);
    TEST_CHECK(state_of(&self, 0).count == 2);
    paints(&self, 0, 3, "bar baz");
    blk_suggestions_select(self.suggestions, 1);
    TEST_CHECK(state_of(&self, 0).id == 2);
    TEST_CHECK(state_of(&self, 0).index == 1);
    paints(&self, 0, 3, "biz");
    blk_suggestions_select(self.suggestions, 0);
    type(&self, "b");
    paints(&self, 0, 4, "ar baz");
    TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_WORD, NULL) == BLK_OK);
    text_is(&self, "foobar");
    paints(&self, 0, 6, " baz");
    TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL) == BLK_OK);
    text_is(&self, "foobar baz");
    TEST_CHECK(state_of(&self, 0).count == 0);
    // Each one that is accepted is a group of undo of its own.
    command(&self, BLK_DO_UNDO);
    text_is(&self, "foobar");
    command(&self, BLK_DO_UNDO);
    text_is(&self, "foob");
    suggestions_close(&self);
}

static void several_cursors(void) {
    static suggestions_world self;
    suggestions_open(&self, "foo\nfoo\nbar");
    const blk_selection cursors[] = {{3, 3}, {7, 7}, {11, 11}};
    TEST_CHECK(blk_editor_select(self.world.editor, cursors, 3, NULL) == BLK_OK);
    const blk_suggestion one = {.start = 0, .end = 3, .text = piece("foo {\n}"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
    paints(&self, 0, 3, " {\n}");
    paints(&self, 1, 7, " {\n}");
    paints(&self, 2, 11, " {\n}");
    blk_suggestions_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_suggestions_state_get(self.suggestions, 3, &state) == BLK_INVALID);
    TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL) == BLK_OK);
    text_is(&self, "foo {\n}\nfoo {\n}\nbar {\n}");
    blk_selection after[3];
    TEST_CHECK(blk_editor_selections(self.world.editor, after, 3) == 3);
    TEST_CHECK(after[0].cursor == 7);
    TEST_CHECK(after[1].cursor == 15);
    TEST_CHECK(after[2].cursor == 23);
    suggestions_close(&self);
}

static void what_is_refused(void) {
    static suggestions_world self;
    suggestions_open(&self, "f\xC3\xA9");
    blk_suggestions_options options = suggestions_options(&self);
    blk_suggestions *other = NULL;
    options.mode = 3;
    TEST_CHECK(blk_suggestions_create(&options, &other) == BLK_INVALID);
    options.mode = 0;
    options.count_max = UINT32_MAX;
    TEST_CHECK(blk_suggestions_create(&options, &other) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_suggestions_accept(self.suggestions, 3, NULL) == BLK_INVALID);
    TEST_CHECK(blk_suggestions_set(self.suggestions, NULL, 1, 0) == BLK_INVALID);
    TEST_CHECK(blk_suggestions_set(self.suggestions, NULL, 0, 2) == BLK_INVALID);
    const blk_suggestion good = {.start = 0, .end = 3, .text = piece("f\xC3\xA9x"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &good, 1, 0) == BLK_OK);
    // Inside of a letter, past the end, not UTF-8, and a number that means none.
    const blk_suggestion wrong[] = {{.start = 0, .end = 2, .text = piece("x"), .id = 1},
        {.start = 0, .end = 4, .text = piece("x"), .id = 1},
        {.start = 0, .end = 3, .text = piece("\xC3"), .id = 1},
        {.start = 0, .end = 3, .text = piece("x"), .id = UINT32_MAX}};
    for (uint32_t index = 0; index < 4; index += 1) {
        TEST_CHECK(blk_suggestions_set(self.suggestions, &wrong[index], 1, 0) == BLK_INVALID);
        paints(&self, 0, 3, "x");
    }
    suggestions_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does),
        TEST_CASE(several_cursors),
        TEST_CASE(what_is_refused),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
