// When a formatter is asked, as an app sees it: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct formatting_world {
    view_world world;
    blk_formatting *formatting;
} formatting_world;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_formatting_options formatting_options(formatting_world *self) {
    return (blk_formatting_options){.size = sizeof(blk_formatting_options),
        .flags = BLK_FORMATTING_ON_TYPE | BLK_FORMATTING_ON_PASTE,
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
}

static void formatting_open(formatting_world *self, const char *text, uint64_t cursor) {
    view_world_open(&self->world, text, NULL);
    const blk_formatting_options options = formatting_options(self);
    TEST_CHECK(blk_formatting_create(&options, &self->formatting) == BLK_OK);
    TEST_CHECK(blk_formatting_letters_set(self->formatting, piece("}")) == BLK_OK);
    view_world_cursor(&self->world, cursor);
}

static void formatting_close(formatting_world *self) {
    blk_formatting_destroy(self->formatting);
    view_world_close(&self->world);
}

static blk_formatting_state state_of(const formatting_world *self) {
    blk_formatting_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_formatting_state_get(self->formatting, &state) == BLK_OK);
    return state;
}

static void run(formatting_world *self, uint32_t kind, uint32_t flags, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = flags,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(self->world.editor, &command, NULL) == BLK_OK);
}

static void text_is(const formatting_world *self, const char *expected) {
    char text[256];
    uint64_t size = 0;
    const blk_text *shown = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(shown, 0, (uint8_t *)text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(text, expected, strlen(expected)) == 0);
}

static uint32_t text_read(const formatting_world *self, char *text, uint32_t bytes_max) {
    uint64_t size = 0;
    const blk_text *shown = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(shown, 0, (uint8_t *)text, bytes_max, &size) == BLK_OK);
    TEST_CHECK(size < bytes_max);
    text[size] = 0;
    return (uint32_t)size;
}

static uint32_t below(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(random) % limit;
}

static uint64_t cursor_of(const formatting_world *self) {
    blk_selection one;
    TEST_CHECK(blk_editor_selections(self->world.editor, &one, 1) == 1);
    return one.cursor;
}

static void after_a_letter(void) {
    static formatting_world self;
    formatting_open(&self, "if (a){\nb;\n", 11);
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "x");
    TEST_CHECK(state_of(&self).request == 0);
    run(&self, BLK_DO_DELETE_LEFT, 0, "");
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "}");
    const blk_formatting_state state = state_of(&self);
    TEST_CHECK(state.request > 0);
    TEST_CHECK(state.cause == BLK_FORMATTING_TYPED);
    TEST_CHECK(state.letter == '}');
    TEST_CHECK(state.start == 12 && state.end == 12);
    const blk_edit edits[] = {{.start = 6, .end = 6, .text = (const uint8_t *)" ", .text_bytes = 1},
        {.start = 8, .end = 8, .text = (const uint8_t *)"    ", .text_bytes = 4}};
    TEST_CHECK(blk_formatting_answer(self.formatting, state.request, edits, 2, NULL) == BLK_OK);
    text_is(&self, "if (a) {\n    b;\n}");
    TEST_CHECK(cursor_of(&self) == 17);
    TEST_CHECK(state_of(&self).request == 0);
    const blk_result late = blk_formatting_answer(self.formatting, state.request, edits, 2, NULL);
    TEST_CHECK(late == BLK_NOTHING_TO_DO);
    // Undo takes out what the formatter did, and not the letter.
    TEST_CHECK(blk_document_undo(self.world.document, NULL) == BLK_OK);
    text_is(&self, "if (a){\nb;\n}");
    formatting_close(&self);
}

static void what_comes_late(void) {
    static formatting_world self;
    formatting_open(&self, "a\nb\nc", 3);
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "}");
    const uint32_t request = state_of(&self).request;
    // The app, after the line: it is still good. Up to the line, it is not.
    const blk_edit after = {.start = 6, .end = 6, .text = (const uint8_t *)"d", .text_bytes = 1};
    const blk_command below = {.size = sizeof(below), .edits = &after, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &below, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).request == request);
    const blk_edit before = {.start = 0, .end = 1};
    const blk_command above = {.size = sizeof(above), .edits = &before, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &above, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).request == 0);
    TEST_CHECK(
        blk_formatting_answer(self.formatting, request, &before, 1, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_formatting_ask(self.formatting, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).request > request);
    TEST_CHECK(state_of(&self).end == 6);
    view_world_cursor(&self.world, 0);
    run(&self, BLK_DO_RIGHT, 0, "");
    TEST_CHECK(state_of(&self).request == 0);
    formatting_close(&self);
}

static void after_a_paste(void) {
    static formatting_world self;
    formatting_open(&self, "a\nbc", 3);
    run(&self, BLK_DO_PASTE, 0, "x\ny");
    const blk_formatting_state state = state_of(&self);
    TEST_CHECK(state.cause == BLK_FORMATTING_PASTED);
    TEST_CHECK(state.start == 3 && state.end == 6);
    TEST_CHECK(state.letter == 0);
    TEST_CHECK(blk_formatting_answer(self.formatting, state.request, NULL, 0, NULL) == BLK_OK);
    TEST_CHECK(blk_formatting_flags_set(self.formatting, 0) == BLK_OK);
    run(&self, BLK_DO_PASTE, 0, "x");
    TEST_CHECK(state_of(&self).request == 0);
    formatting_close(&self);
}

// A whole line goes over the one of the cursor, and has a letter of two bytes in its column.
static void after_a_paste_of_a_line(void) {
    static formatting_world self;
    formatting_open(&self, "abc", 1);
    run(&self, BLK_DO_PASTE, BLK_HOW_WHOLE_LINE_TEXT, "é\n");
    text_is(&self, "é\nabc");
    const blk_formatting_state state = state_of(&self);
    TEST_CHECK(state.cause == BLK_FORMATTING_PASTED);
    TEST_CHECK(state.start == 0 && state.end == 4);
    formatting_close(&self);
}

// What another cursor takes out above may leave the text without the line where the main one was.
static void after_a_paste_of_several(void) {
    static formatting_world self;
    formatting_open(&self, "a\nb\nc\nd", 7);
    const blk_selection both[] = {{.anchor = 7, .cursor = 7}, {.anchor = 0, .cursor = 4}};
    TEST_CHECK(blk_editor_select(self.world.editor, both, 2, NULL) == BLK_OK);
    run(&self, BLK_DO_PASTE, 0, "x");
    text_is(&self, "xc\ndx");
    TEST_CHECK(state_of(&self).request == 0);
    // Without any text both are one cursor, which is before the place where the main one was.
    const blk_selection all[] = {{.anchor = 2, .cursor = 5}, {.anchor = 0, .cursor = 2}};
    TEST_CHECK(blk_editor_select(self.world.editor, all, 2, NULL) == BLK_OK);
    run(&self, BLK_DO_PASTE, 0, "");
    text_is(&self, "");
    const blk_formatting_state state = state_of(&self);
    TEST_CHECK(state.start == 0 && state.end == 0);
    formatting_close(&self);
}

// The range that changes together with the one of the paste moves it, if it goes before.
static void after_a_paste_that_others_copy(void) {
    static const struct {
        const char *text;
        const char *pasted;
        const char *after;
        blk_range ranges[2];
        blk_selection at;
    } cases[] = {
        {"foo foo", "x", "x x", {{0, 3}, {4, 7}}, {4, 7}},
        {"foo foo", "x", "x x", {{0, 3}, {4, 7}}, {7, 4}},
        {"foo foo", "bar", "foobar foobar", {{0, 3}, {4, 7}}, {7, 7}},
        {"foo foo", "\xC3\xA9t\xC3\xA9", "f\xC3\xA9t\xC3\xA9 f\xC3\xA9t\xC3\xA9", {{0, 3}, {4, 7}},
            {5, 7}},
        {"foo foo", "bar", "foobar foobar", {{0, 3}, {4, 7}}, {3, 3}},
        {"foo\nfoo", "bar", "foobar\nfoobar", {{0, 3}, {4, 7}}, {7, 7}},
        {"a\nb foo", "x", "x x", {{0, 3}, {4, 7}}, {4, 7}},
        {"a a a", "\xC3\xA9", "a\xC3\xA9 a a\xC3\xA9", {{0, 1}, {4, 5}}, {5, 5}},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        static formatting_world self;
        formatting_open(&self, cases[index].text, 0);
        TEST_CHECK(blk_editor_select(self.world.editor, &cases[index].at, 1, NULL) == BLK_OK);
        TEST_CHECK(
            blk_editor_link(self.world.editor, cases[index].ranges, 2, NULL, NULL) == BLK_OK);
        run(&self, BLK_DO_PASTE, BLK_HOW_KEYBOARD, cases[index].pasted);
        text_is(&self, cases[index].after);
        const blk_formatting_state state = state_of(&self);
        TEST_CHECK(state.cause == BLK_FORMATTING_PASTED);
        TEST_CHECK(state.end == cursor_of(&self));
        TEST_CHECK(state.end - state.start == strlen(cases[index].pasted));
        char now[64];
        (void)text_read(&self, now, sizeof(now));
        TEST_CHECK(
            memcmp(&now[state.start], cases[index].pasted, strlen(cases[index].pasted)) == 0);
        formatting_close(&self);
    }
}

// Any texts in the ranges, and a paste in any of them: what is formatted is what was pasted.
static void what_was_pasted_is_formatted(void) {
    static formatting_world self;
    static const char *const words[] = {"", "ab", "\xC3\xA9", "a\nb", "one", "\n"};
    static const char *const between[] = {" ", "\n", " \xC3\xA9 ", "\n\n "};
    static const char *const texts[] = {"x", "zeta", "\xC3\xA9\xC3\xA9"};
    uint32_t linked = 0;
    for (uint64_t seed = 1; seed <= 400; seed += 1) {
        test_random random = {.state = seed};
        char text[64] = {0};
        blk_range ranges[3];
        for (uint32_t index = 0; index < 3; index += 1) {
            test_text_add(text, sizeof(text), between[below(&random, 4)]);
            ranges[index].start = strlen(text);
            test_text_add(text, sizeof(text), words[below(&random, 6)]);
            ranges[index].end = strlen(text);
        }
        const blk_range own = ranges[below(&random, 3)];
        const blk_selection all = {.anchor = own.start, .cursor = own.end};
        const char *pasted = texts[below(&random, 3)];
        formatting_open(&self, text, 0);
        TEST_CHECK(blk_editor_select(self.world.editor, &all, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_editor_link(self.world.editor, ranges, 3, NULL, NULL) == BLK_OK);
        run(&self, BLK_DO_PASTE, BLK_HOW_KEYBOARD, pasted);
        linked += blk_editor_linked(self.world.editor, NULL, 0) == 3;
        const blk_formatting_state state = state_of(&self);
        char now[64];
        (void)text_read(&self, now, sizeof(now));
        TEST_CHECK(state.cause == BLK_FORMATTING_PASTED);
        TEST_CHECK(state.end - state.start == strlen(pasted));
        TEST_CHECK(memcmp(&now[state.start], pasted, strlen(pasted)) == 0);
        TEST_CHECK(state.end == cursor_of(&self));
        formatting_close(&self);
    }
    TEST_CHECK(linked > 300);
}

static void what_is_refused(void) {
    static formatting_world self;
    formatting_open(&self, "a", 0);
    blk_formatting *other = NULL;
    blk_formatting_options options = formatting_options(&self);
    TEST_CHECK(blk_formatting_create(&options, &other) == BLK_BUSY);
    options.flags = 4;
    TEST_CHECK(blk_formatting_create(&options, &other) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_formatting_flags_set(self.formatting, 4) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_formatting_letters_set(self.formatting, piece("\xFF")) == BLK_INVALID);
    const blk_range range = {.start = 0, .end = 2};
    TEST_CHECK(blk_formatting_ask(self.formatting, &range) == BLK_INVALID);
    TEST_CHECK(blk_formatting_answer(self.formatting, 0, NULL, 0, NULL) == BLK_INVALID);
    TEST_CHECK(blk_formatting_ask(self.formatting, NULL) == BLK_OK);
    const uint32_t request = state_of(&self).request;
    const blk_edit odd[] = {{.start = 0, .end = 1, .reserved = 1}, {.end = 1, .flags = 64}};
    TEST_CHECK(
        blk_formatting_answer(self.formatting, request, &odd[0], 1, NULL) == BLK_UNSUPPORTED);
    TEST_CHECK(
        blk_formatting_answer(self.formatting, request, &odd[1], 1, NULL) == BLK_UNSUPPORTED);
    // Also in an answer that nobody waits for: the app has to know it.
    TEST_CHECK(
        blk_formatting_answer(self.formatting, request + 1U, &odd[0], 1, NULL) == BLK_UNSUPPORTED);
    TEST_CHECK(state_of(&self).request == request);
    const blk_edit wrong = {.start = 0, .end = 9};
    TEST_CHECK(blk_formatting_answer(self.formatting, request, &wrong, 1, NULL) == BLK_INVALID);
    TEST_CHECK(state_of(&self).request == request);
    text_is(&self, "a");
    const blk_edit good = {.start = 1, .end = 1, .text = (const uint8_t *)"b", .text_bytes = 1};
    TEST_CHECK(blk_formatting_answer(self.formatting, request, &good, 1, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).request == 0);
    text_is(&self, "ab");
    formatting_close(&self);
}

// From the line of the letter to one below: the letter is not there any more.
static void a_change_that_starts_at_the_letter(void) {
    static formatting_world self;
    formatting_open(&self, "a {\nb;\nc;\nd", 6);
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "}");
    const uint32_t request = state_of(&self).request;
    TEST_CHECK(request > 0);
    // All below its line, it is still good.
    const blk_edit below = {.start = 8, .end = 12, .text = (const uint8_t *)"e", .text_bytes = 1};
    const blk_command after = {.size = sizeof(after), .edits = &below, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &after, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).request == request);
    const blk_selection over = {.anchor = 2, .cursor = 9};
    TEST_CHECK(blk_editor_select(self.world.editor, &over, 1, NULL) == BLK_OK);
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "x");
    text_is(&self, "a x");
    TEST_CHECK(state_of(&self).request == 0);
    const blk_edit late = {.start = 1, .end = 2};
    TEST_CHECK(
        blk_formatting_answer(self.formatting, request, &late, 1, NULL) == BLK_NOTHING_TO_DO);
    text_is(&self, "a x");
    formatting_close(&self);
}

static void below_edit(formatting_world *self, uint64_t start, uint64_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->world.document, &command, NULL) == BLK_OK);
}

// What was written below the line of the letter is not of the answer. All of it goes in, or
// nothing.
static void an_answer_over_what_changed(void) {
    static formatting_world self;
    const blk_edit edits[] = {{.start = 3, .end = 6},
        {.start = 1, .end = 1, .text = (const uint8_t *)" ", .text_bytes = 1}};
    for (uint32_t count = 1; count <= 2; count += 1) {
        formatting_open(&self, "a\n   b\nc", 1);
        TEST_CHECK(blk_formatting_letters_set(self.formatting, piece(";")) == BLK_OK);
        run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, ";");
        const uint32_t request = state_of(&self).request;
        below_edit(&self, 3, 6, "xyz");
        TEST_CHECK(state_of(&self).request == request);
        TEST_CHECK(blk_formatting_answer(self.formatting, request, edits, count, NULL) ==
                   BLK_NOTHING_TO_DO);
        text_is(&self, "a;\nxyzb\nc");
        TEST_CHECK(state_of(&self).request == 0);
        formatting_close(&self);
    }
    // What changed after all of them does not matter.
    formatting_open(&self, "a\n   b\nc", 1);
    TEST_CHECK(blk_formatting_letters_set(self.formatting, piece(";")) == BLK_OK);
    run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, ";");
    below_edit(&self, 8, 9, "xyz");
    const uint32_t request = state_of(&self).request;
    TEST_CHECK(blk_formatting_answer(self.formatting, request, edits, 2, NULL) == BLK_OK);
    text_is(&self, "a ;\nb\nxyz");
    formatting_close(&self);
}

static uint32_t capitals_of(const char *text) {
    uint32_t count = 0;
    for (uint32_t at = 0; text[at] != 0; at += 1) count += text[at] >= 'A' && text[at] <= 'Z';
    return count;
}

// Whoever writes while the formatter thinks does it with capitals, and a formatter never takes out
// a letter that it did not see, nor one of a place that is another one.
static void what_is_written_stays(void) {
    static formatting_world self;
    uint32_t done = 0;
    for (uint64_t seed = 1; seed <= 400; seed += 1) {
        test_random random = {seed};
        formatting_open(&self, "ab\ncdef\nghij\nklmn", 2);
        run(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "}");
        const uint32_t request = state_of(&self).request;
        char asked[64];
        char now[64];
        const uint32_t asked_bytes = text_read(&self, asked, sizeof(asked));
        for (uint32_t left = below(&random, 4); left > 0; left -= 1) {
            const uint32_t size = text_read(&self, now, sizeof(now));
            const uint32_t start = 4U + below(&random, size - 3U);
            const uint32_t end = start + below(&random, size - start + 1U) / 3U;
            below_edit(&self, start, end, below(&random, 2) == 0 ? "X" : "YZ\n");
        }
        (void)text_read(&self, now, sizeof(now));
        const uint32_t start = below(&random, asked_bytes);
        const uint32_t end = start + below(&random, asked_bytes - start + 1U) / 2U;
        const blk_edit edit = {
            .start = start, .end = end, .text = (const uint8_t *)" ", .text_bytes = 1};
        const blk_result result = blk_formatting_answer(self.formatting, request, &edit, 1, NULL);
        char after[64];
        (void)text_read(&self, after, sizeof(after));
        const bool is_same = memcmp(asked, now, end) == 0;
        if (result == BLK_OK) {
            TEST_CHECK(is_same);
            TEST_CHECK(capitals_of(after) == capitals_of(now));
            done += 1;
        } else {
            TEST_CHECK(result == BLK_NOTHING_TO_DO);
            TEST_CHECK(strcmp(after, now) == 0);
            TEST_CHECK(end > 3); // Up to the line of the letter, an answer is always good.
        }
        formatting_close(&self);
    }
    TEST_CHECK(done > 100 && done < 390);
}

// The app reserves what the answer says that is missing, and gives the same edits again.
static void what_does_not_fit_is_given_again(void) {
    static formatting_world self;
    formatting_open(&self, "a", 0);
    static uint8_t text[1U << 20U];
    (void)memset(text, 'b', sizeof(text));
    const blk_edit large = {.start = 0, .end = 1, .text = text, .text_bytes = sizeof(text)};
    TEST_CHECK(blk_formatting_ask(self.formatting, NULL) == BLK_OK);
    const uint32_t request = state_of(&self).request;
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(
        blk_formatting_answer(self.formatting, request, &large, 1, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes > 0);
    text_is(&self, "a");
    const blk_formatting_state state = state_of(&self);
    TEST_CHECK(state.request == request);
    TEST_CHECK(state.cause == BLK_FORMATTING_ASKED);
    TEST_CHECK(state.end == 1);
    TEST_CHECK(blk_document_reserve(self.world.document, answer.missing_bytes) == BLK_OK);
    TEST_CHECK(blk_formatting_answer(self.formatting, request, &large, 1, &answer) == BLK_OK);
    TEST_CHECK(blk_text_end(blk_document_text(self.world.document)).byte == sizeof(text));
    // It is not good twice.
    TEST_CHECK(
        blk_formatting_answer(self.formatting, request, &large, 1, NULL) == BLK_NOTHING_TO_DO);
    formatting_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(after_a_letter),
        TEST_CASE(what_comes_late),
        TEST_CASE(after_a_paste),
        TEST_CASE(after_a_paste_of_a_line),
        TEST_CASE(after_a_paste_of_several),
        TEST_CASE(after_a_paste_that_others_copy),
        TEST_CASE(what_was_pasted_is_formatted),
        TEST_CASE(what_is_refused),
        TEST_CASE(what_does_not_fit_is_given_again),
        TEST_CASE(a_change_that_starts_at_the_letter),
        TEST_CASE(an_answer_over_what_changed),
        TEST_CASE(what_is_written_stays),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
