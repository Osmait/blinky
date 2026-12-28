// Suggestions inside of the text, as an app sees them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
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
    TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL, 0, NULL) ==
               BLK_NOTHING_TO_DO);
    const blk_suggestion list[] = {{.start = 0, .end = 3, .text = piece("foobar baz"), .id = 1},
        {.start = 0, .end = 3, .text = piece("foobiz"), .id = 2},
        {.start = 0, .end = 3, .text = piece("other"), .id = 3}};
    TEST_CHECK(blk_suggestions_set(self.suggestions, list, 3, 0) == BLK_OK);
    TEST_CHECK(state_of(&self, 0).count == 2);
    paints(&self, 0, 3, "bar baz");
    blk_suggestions_select(self.suggestions, 2); // Any number but zero is yes.
    TEST_CHECK(state_of(&self, 0).id == 2);
    TEST_CHECK(state_of(&self, 0).index == 1);
    paints(&self, 0, 3, "biz");
    blk_suggestions_select(self.suggestions, 0);
    type(&self, "b");
    paints(&self, 0, 4, "ar baz");
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_WORD, NULL, 0, NULL) == BLK_OK);
    text_is(&self, "foobar");
    paints(&self, 0, 6, " baz");
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL, 0, NULL) == BLK_OK);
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
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL, 0, NULL) == BLK_OK);
    text_is(&self, "foo {\n}\nfoo {\n}\nbar {\n}");
    blk_selection after[3];
    TEST_CHECK(blk_editor_selections(self.world.editor, after, 3) == 3);
    TEST_CHECK(after[0].cursor == 7);
    TEST_CHECK(after[1].cursor == 15);
    TEST_CHECK(after[2].cursor == 23);
    suggestions_close(&self);
}

// A part of it is only written where all of it is painted.
static void a_line_without_its_text(void) {
    static const char *const after[] = {"hello ab world\nzz", "helloab\nzz", "hello ab\nzz"};
    static const char *const shared[] = {
        "hello ab world\nhello ab world", "helloab\nhelloab", "hello ab\nhello ab"};
    for (uint32_t row = 0; row < 6; row += 1) {
        static suggestions_world self;
        const uint32_t part = row % 3U;
        const bool is_shared = row >= 3U;
        const char *text = is_shared ? "ab\nab" : "ab\nzz";
        suggestions_open(&self, text);
        const blk_selection cursors[] = {{0, 0}, {3, 3}};
        TEST_CHECK(blk_editor_select(self.world.editor, cursors, 2, NULL) == BLK_OK);
        const blk_suggestion one = {.start = 0, .end = 2, .text = piece("hello ab world"), .id = 1};
        TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
        TEST_CHECK(state_of(&self, 0).parts_count == 2);
        TEST_CHECK(state_of(&self, 1).parts_count == (is_shared ? 2U : 0));
        TEST_CHECK(blk_suggestions_accept(self.suggestions, part, NULL, 0, NULL) == BLK_OK);
        text_is(&self, is_shared ? shared[part] : after[part]);
        blk_selection left[2];
        TEST_CHECK(blk_editor_selections(self.world.editor, left, 2) == (is_shared ? 2U : 1U));
        command(&self, BLK_DO_UNDO);
        text_is(&self, text);
        suggestions_close(&self);
    }
}

static void what_is_refused(void) {
    static suggestions_world self;
    suggestions_open(&self, "f\xC3\xA9");
    blk_suggestions_options options = suggestions_options(&self);
    blk_suggestions *other = NULL;
    options.mode = 3;
    TEST_CHECK(blk_suggestions_create(&options, &other) == BLK_UNSUPPORTED);
    options.mode = 0;
    options.count_max = UINT32_MAX;
    TEST_CHECK(blk_suggestions_create(&options, &other) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_suggestions_accept(self.suggestions, 3, NULL, 0, NULL) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_suggestions_set(self.suggestions, NULL, 1, 0) == BLK_INVALID);
    TEST_CHECK(blk_suggestions_set(self.suggestions, NULL, 0, 2) == BLK_UNSUPPORTED);
    const blk_suggestion good = {.start = 0, .end = 3, .text = piece("f\xC3\xA9x"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &good, 1, 0) == BLK_OK);
    // Inside of a letter, past the end, not UTF-8, and a number that means none.
    const blk_suggestion wrong[] = {{.start = 0, .end = 2, .text = piece("x"), .id = 1},
        {.start = 0, .end = 4, .text = piece("x"), .id = 1},
        {.start = 0, .end = 3, .text = piece("\xC3"), .id = 1},
        {.start = 0, .end = 3, .text = piece("x"), .id = UINT32_MAX},
        {.start = 0, .end = 3, .text = piece("x\r\n"), .id = 1}};
    for (uint32_t index = 0; index < 5; index += 1) {
        TEST_CHECK(blk_suggestions_set(self.suggestions, &wrong[index], 1, 0) == BLK_INVALID);
        paints(&self, 0, 3, "x");
    }
    suggestions_close(&self);
}

static blk_edit replace(uint64_t start, uint64_t end, const char *text) {
    return (blk_edit){
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_result behind(suggestions_world *self, const blk_edit *proposal, uint32_t is_preview) {
    return blk_suggestions_behind(
        self->suggestions, proposal, BLK_SUGGESTIONS_SUBWORD_SMART, is_preview);
}

// `suggestWidgetModel.test.ts`.
static void a_proposal_alone(void) {
    static suggestions_world self;
    suggestions_open(&self, "h");
    const blk_edit hello = replace(0, 1, "hello");
    TEST_CHECK(behind(&self, &hello, 1) == BLK_OK);
    paints(&self, 0, 1, "ello");
    TEST_CHECK(state_of(&self, 0).id == UINT32_MAX);
    // Its list accepts it.
    TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL, 0, NULL) ==
               BLK_NOTHING_TO_DO);
    type(&self, "ello.");
    TEST_CHECK(state_of(&self, 0).parts_count == 0);
    const blk_edit next = replace(6, 6, "hello");
    TEST_CHECK(behind(&self, &next, 2) == BLK_OK); // Any number but zero is yes.
    paints(&self, 0, 6, "hello");
    TEST_CHECK(behind(&self, &next, 0) == BLK_OK);
    TEST_CHECK(state_of(&self, 0).parts_count == 0);
    TEST_CHECK(behind(&self, NULL, 0) == BLK_OK);
    TEST_CHECK(state_of(&self, 0).parts_count == 0);
    suggestions_close(&self);
}

static void one_that_does_not_agree(void) {
    static suggestions_world self;
    suggestions_open(&self, "h");
    const blk_suggestion there = {.start = 0, .end = 1, .text = piece("hi there"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &there, 1, 0) == BLK_OK);
    paints(&self, 0, 1, "i there");
    const blk_edit hello = replace(0, 1, "hello");
    TEST_CHECK(behind(&self, &hello, 0) == BLK_OK);
    TEST_CHECK(state_of(&self, 0).parts_count == 0);
    TEST_CHECK(state_of(&self, 0).id == UINT32_MAX);
    // The list closes.
    TEST_CHECK(behind(&self, NULL, 0) == BLK_OK);
    paints(&self, 0, 1, "i there");
    suggestions_close(&self);
}

static void one_that_goes_on(void) {
    static suggestions_world self;
    suggestions_open(&self, "h");
    const blk_suggestion list[] = {{.start = 0, .end = 1, .text = piece("hi there"), .id = 1},
        {.start = 0, .end = 1, .text = piece("hello(world)"), .id = 2},
        {.start = 0, .end = 1, .text = piece("hello, you"), .id = 3}};
    TEST_CHECK(blk_suggestions_set(self.suggestions, list, 3, 0) == BLK_OK);
    const blk_edit hello = replace(0, 1, "hello");
    TEST_CHECK(behind(&self, &hello, 0) == BLK_OK);
    const blk_suggestions_state state = state_of(&self, 0);
    TEST_CHECK(state.id == 2 && state.count == 1 && state.index == 0);
    TEST_CHECK(state.parts_count == 2);
    TEST_CHECK(state.parts[0].place == 1 && state.parts[0].is_further == 0);
    TEST_CHECK(state.parts[0].text.text_bytes == 4);
    TEST_CHECK(memcmp(state.parts[0].text.text, "ello", 4) == 0);
    TEST_CHECK(state.parts[1].place == 1 && state.parts[1].is_further == 1);
    TEST_CHECK(state.parts[1].text.text_bytes == 7);
    TEST_CHECK(memcmp(state.parts[1].text.text, "(world)", 7) == 0);
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL, 0, NULL) == BLK_OK);
    text_is(&self, "hello(world)");
    TEST_CHECK(state_of(&self, 0).count == 0);
    suggestions_close(&self);
}

static void part_is(const blk_ghost_part *part, uint64_t place, const char *text, uint32_t more) {
    TEST_CHECK(part->place == place);
    TEST_CHECK(part->is_further == more);
    TEST_CHECK(part->text.text_bytes == strlen(text));
    TEST_CHECK(memcmp(part->text.text, text, strlen(text)) == 0);
}

// What the proposal writes ends at the same letter at every cursor, also after a bracket that the
// other cursors have already.
static void what_goes_on_at_each_cursor(void) {
    static suggestions_world self;
    suggestions_open(&self, "x)\nx)");
    const blk_selection cursors[] = {{1, 1}, {4, 4}};
    TEST_CHECK(blk_editor_select(self.world.editor, cursors, 2, NULL) == BLK_OK);
    const blk_suggestion one = {.start = 0, .end = 2, .text = piece("xab\xC3\xA9z)"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
    const char *const proposals[] = {"xab\xC3\xA9", "xa", "xab\xC3\xA9z"};
    const char *const plain[] = {"ab\xC3\xA9", "a", "ab\xC3\xA9z"};
    const char *const further[] = {"z", "b\xC3\xA9z", NULL};
    for (uint32_t row = 0; row < 3; row += 1) {
        const blk_edit proposal = replace(0, 1, proposals[row]);
        TEST_CHECK(behind(&self, &proposal, 1) == BLK_OK);
        for (uint32_t cursor = 0; cursor < 2; cursor += 1) {
            const blk_suggestions_state state = state_of(&self, cursor);
            TEST_CHECK(state.parts_count == (further[row] == NULL ? 1U : 2U));
            part_is(&state.parts[0], cursors[cursor].cursor, plain[row], 0);
            if (further[row] == NULL) continue;
            part_is(&state.parts[1], cursors[cursor].cursor, further[row], 1);
        }
    }
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, NULL, 0, NULL) == BLK_OK);
    text_is(&self, "xab\xC3\xA9z)\nxab\xC3\xA9z)");
    suggestions_close(&self);
}

// The proposal and what goes on from it are two parts, and without room for both nothing is painted
// nor written. A word and a line are the same with two looks.
static void without_room_for_two_looks(void) {
    static const char *const after[] = {"hello world", "hello", "hello world"};
    for (uint32_t row = 0; row < 6; row += 1) {
        static suggestions_world self;
        const uint32_t part = row % 3U;
        const bool has_room = row >= 3U;
        view_world_open(&self.world, "h", NULL);
        blk_suggestions_options options = suggestions_options(&self);
        options.parts_max = has_room ? 2 : 1;
        TEST_CHECK(blk_suggestions_create(&options, &self.suggestions) == BLK_OK);
        view_world_cursor(&self.world, 1);
        const blk_suggestion one = {.start = 0, .end = 1, .text = piece("hello world"), .id = 1};
        TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
        const blk_edit hello = replace(0, 1, "hello");
        TEST_CHECK(behind(&self, &hello, 1) == BLK_OK);
        TEST_CHECK(state_of(&self, 0).parts_count == (has_room ? 2U : 0));
        const blk_edit import = replace(0, 0, "use ");
        const blk_result done = blk_suggestions_accept(
            self.suggestions, part, has_room ? NULL : &import, has_room ? 0 : 1, NULL);
        TEST_CHECK(done == (has_room ? BLK_OK : BLK_NOTHING_TO_DO));
        text_is(&self, has_room ? after[part] : "h");
        const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO, .count = 1};
        TEST_CHECK(blk_editor_do(self.world.editor, &undo, NULL) ==
                   (has_room ? BLK_OK : BLK_NOTHING_TO_DO));
        text_is(&self, "h");
        blk_selection cursor;
        TEST_CHECK(blk_editor_selections(self.world.editor, &cursor, 1) == 1);
        TEST_CHECK(cursor.cursor == 1);
        suggestions_close(&self);
    }
}

// `inlineCompletions.test.ts`, "Additional Text Edits", and where the cursors go.
static void other_edits(void) {
    static suggestions_world self;
    suggestions_open(&self, "a\nfoo\nfoo b");
    const blk_selection cursors[] = {{5, 5}, {9, 9}};
    TEST_CHECK(blk_editor_select(self.world.editor, cursors, 2, NULL) == BLK_OK);
    const blk_suggestion bar = {.start = 2, .end = 5, .text = piece("foobar"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &bar, 1, 0) == BLK_OK);
    const blk_edit wrong = replace(3, 4, "x");
    TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, &wrong, 1, NULL) ==
               BLK_INVALID);
    text_is(&self, "a\nfoo\nfoo b");
    paints(&self, 0, 5, "bar");
    const blk_edit others[] = {replace(10, 11, "c"), replace(0, 1, "use x\nuse y\nz")};
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, others, 2, NULL) == BLK_OK);
    text_is(&self, "use x\nuse y\nz\nfoobar\nfoobar c");
    blk_selection after[3];
    TEST_CHECK(blk_editor_selections(self.world.editor, after, 3) == 2);
    TEST_CHECK(after[0].cursor == 20 && after[0].anchor == 20);
    TEST_CHECK(after[1].cursor == 27 && after[1].anchor == 27);
    command(&self, BLK_DO_UNDO);
    text_is(&self, "a\nfoo\nfoo b");
    suggestions_close(&self);
}

// A word of it writes nothing else, but the last word does.
static void other_edits_at_the_end(void) {
    static suggestions_world self;
    suggestions_open(&self, "x\nfoo");
    const blk_suggestion bar = {.start = 2, .end = 5, .text = piece("foo bar"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &bar, 1, 0) == BLK_OK);
    const blk_edit import = replace(0, 0, "use ");
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_WORD, &import, 1, NULL) == BLK_OK);
    // The blanks before a word are accepted first.
    text_is(&self, "x\nfoo ");
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_WORD, &import, 1, NULL) == BLK_OK);
    text_is(&self, "use x\nfoo bar");
    suggestions_close(&self);
}

// "when accepting undo": what was accepted comes back as it was.
static void undo_of_a_word(void) {
    static suggestions_world self;
    suggestions_open(&self, "foo");
    const blk_suggestion all = {.start = 0, .end = 3, .text = piece("foo bar baz"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &all, 1, 0) == BLK_OK);
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_WORD, NULL, 0, NULL) == BLK_OK);
    paints(&self, 0, 4, "bar baz");
    command(&self, BLK_DO_UNDO);
    text_is(&self, "foo");
    paints(&self, 0, 3, " bar baz");
    // The app asks again, and the one that was seen stays.
    const blk_suggestion again = {.start = 0, .end = 3, .text = piece("foo other"), .id = 2};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &again, 1, BLK_SUGGESTIONS_KEEP) == BLK_OK);
    paints(&self, 0, 3, " bar baz");
    command(&self, BLK_DO_REDO);
    text_is(&self, "foo ");
    paints(&self, 0, 4, "bar baz");
    suggestions_close(&self);
}

// The words are the ones of the language of the editor, as for the cursor: in C a bracket ends one.
static void words_of_the_language(void) {
    static suggestions_world self;
    suggestions_open(&self, "foo");
    const blk_allocator allocator = app_allocator(&self.world.memory);
    const blk_grammar *const grammar = blk_grammar_c();
    blk_languages *languages = NULL;
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self.world.editor, languages, 0) == BLK_OK);
    const blk_suggestion call = {.start = 0, .end = 3, .text = piece("foobar(baz.x, 1);"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &call, 1, 0) == BLK_OK);
    static const char *const steps[] = {"foobar", "foobar(", "foobar(baz", "foobar(baz."};
    for (uint32_t step = 0; step < sizeof(steps) / sizeof(steps[0]); step += 1) {
        TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_WORD, NULL, 0, NULL) ==
                   BLK_OK);
        text_is(&self, steps[step]);
    }
    TEST_CHECK(blk_editor_language_set(self.world.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(languages);
    suggestions_close(&self);
}

// What comes after the cursor starts with blanks, which are not of the suggestion.
static void lines_before_a_blank(void) {
    static const struct {
        const char *text;
        uint64_t cursor;
        const char *suggestion;
        const char *lines[4]; // After each line that is accepted.
    } rows[] = {
        {"f(() => {})", 9, "\n    g();\n    h();\n",
            {"f(() => {\n})", "f(() => {\n    g();\n})", "f(() => {\n    g();\n    h();\n})"}},
        {"f(() => { })", 9, "\n    g();\n    h();\n",
            {"f(() => {\n })", "f(() => {\n    g();\n })", "f(() => {\n    g();\n    h();\n })"}},
        {"def f(): # why", 8, "\n    a = 1\n    b = 2",
            {"def f():\n # why", "def f():\n    a = 1\n # why",
                "def f():\n    a = 1\n    b = 2 # why"}},
        {"if (a) {  \n", 8, "\n  b();\n  c();\n}",
            {"if (a) {\n  \n", "if (a) {\n  b();\n  \n", "if (a) {\n  b();\n  c();\n  \n",
                "if (a) {\n  b();\n  c();\n}  \n"}}};
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        static suggestions_world self;
        suggestions_open(&self, rows[row].text);
        view_world_cursor(&self.world, rows[row].cursor);
        const blk_suggestion one = {.start = rows[row].cursor,
            .end = rows[row].cursor,
            .text = piece(rows[row].suggestion),
            .id = 1};
        TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
        for (uint32_t line = 0; line < 4U && rows[row].lines[line] != NULL; line += 1) {
            TEST_CHECK(blk_suggestions_accept(
                           self.suggestions, BLK_SUGGESTIONS_LINE, NULL, 0, NULL) == BLK_OK);
            text_is(&self, rows[row].lines[line]);
        }
        TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_LINE, NULL, 0, NULL) ==
                   BLK_NOTHING_TO_DO);
        // Typed letter by letter, its next line is there until the last one.
        suggestions_close(&self);
        suggestions_open(&self, rows[row].text);
        view_world_cursor(&self.world, rows[row].cursor);
        TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
        TEST_CHECK(blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_LINE, NULL, 0, NULL) ==
                   BLK_OK);
        for (uint32_t at = 1; rows[row].suggestion[at] != '\n'; at += 1) {
            TEST_CHECK(state_of(&self, 0).parts_count == 1);
            const char letter[2] = {rows[row].suggestion[at], '\0'};
            type(&self, letter);
        }
        TEST_CHECK(state_of(&self, 0).parts_count == 1);
        suggestions_close(&self);
    }
}

// What is painted at two cursors is accepted at both, also if the edit goes over both.
static void two_cursors_in_one_range(void) {
    for (uint32_t part = 0; part < 2; part += 1) {
        static suggestions_world self;
        suggestions_open(&self, "add(, )");
        const blk_selection cursors[] = {{4, 4}, {6, 6}};
        TEST_CHECK(blk_editor_select(self.world.editor, cursors, 2, NULL) == BLK_OK);
        const blk_suggestion one = {.start = 0, .end = 7, .text = piece("add(name, )"), .id = 1};
        TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
        paints(&self, 0, 4, "name");
        paints(&self, 1, 6, "name");
        const uint32_t asked = part == 0 ? BLK_SUGGESTIONS_ALL : BLK_SUGGESTIONS_WORD;
        TEST_CHECK(blk_suggestions_accept(self.suggestions, asked, NULL, 0, NULL) == BLK_OK);
        text_is(&self, "add(name, name)");
        blk_selection after[2];
        TEST_CHECK(blk_editor_selections(self.world.editor, after, 2) == 2);
        TEST_CHECK(after[0].cursor == 8);
        TEST_CHECK(after[1].cursor == 14);
        suggestions_close(&self);
    }
}

// Two that are written at the same place: the one of the suggestion goes first.
static void an_import_at_the_cursor(void) {
    static suggestions_world self;
    suggestions_open(&self, "");
    const blk_suggestion one = {.start = 0, .end = 0, .text = piece("foo"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &one, 1, 0) == BLK_OK);
    const blk_edit import = replace(0, 0, "\nuse x");
    TEST_CHECK(
        blk_suggestions_accept(self.suggestions, BLK_SUGGESTIONS_ALL, &import, 1, NULL) == BLK_OK);
    text_is(&self, "foo\nuse x");
    blk_selection after;
    TEST_CHECK(blk_editor_selections(self.world.editor, &after, 1) == 1);
    TEST_CHECK(after.cursor == 3);
    suggestions_close(&self);
}

// As `blk_document_edit` writes them: a `\r` before the end of a line is half of its `\r\n`.
static void other_edits_of_windows(void) {
    static const char *const imports[] = {
        "use x\r\nuse y\r\n", "use x\ruse y\r", "use x\r\nuse y\r"};
    for (uint32_t index = 0; index < 3; index += 1) {
        static suggestions_world self;
        suggestions_open(&self, index == 2 ? "\nfoo" : "foo");
        const uint64_t start = index == 2 ? 1 : 0;
        TEST_CHECK(
            blk_document_newline_set(self.world.document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
        view_world_cursor(&self.world, start + 3U);
        const blk_suggestion bar = {
            .start = start, .end = start + 3U, .text = piece("foobar"), .id = 1};
        TEST_CHECK(blk_suggestions_set(self.suggestions, &bar, 1, 0) == BLK_OK);
        const blk_edit import = replace(0, 0, imports[index]);
        TEST_CHECK(blk_suggestions_accept(
                       self.suggestions, BLK_SUGGESTIONS_ALL, &import, 1, NULL) == BLK_OK);
        text_is(&self, "use x\nuse y\nfoobar");
        blk_selection after;
        TEST_CHECK(blk_editor_selections(self.world.editor, &after, 1) == 1);
        TEST_CHECK(after.cursor == 18);
        suggestions_close(&self);
    }
}

// What is painted is what is accepted ------------------------------------------------------------

#define LINES 3U
#define LINE_BYTES 96U

// Lines without blanks at their start, with a cursor in each one, and one suggestion.
typedef struct random_lines {
    test_random random;
    char lines[LINES][LINE_BYTES];
    uint64_t starts[LINES];
    blk_selection cursors[LINES]; // The first one is in the line `main`, and the others after it.
    uint32_t main;
    char text[LINE_BYTES];
    uint32_t parts_max;
} random_lines;

// What is seen at the cursor of a line, before anything is written.
typedef struct seen_line {
    bool is_painted;
    char all[LINE_BYTES * 2U];
    uint64_t place; // Of the first letters, in the line.
    char first[LINE_BYTES];
} seen_line;

static uint32_t choose(random_lines *self, uint32_t count) {
    return (test_random_next(&self->random) >> 8U) % count;
}

static void letters_add(random_lines *self, char *text, uint32_t most) {
    static const char *const letters[] = {"a", "b", "(", ")", "\xC3\xA9", "\xF0\x9F\x98\x80", " "};
    for (uint32_t left = choose(self, most + 1U); left > 0; left -= 1) {
        // No line starts with a blank: a suggestion that only moves its line hides them.
        const uint32_t kinds = text[0] == 0 ? 6U : 7U;
        test_text_add(text, LINE_BYTES, letters[choose(self, kinds)]);
    }
}

static bool is_tail(char byte) {
    return ((uint8_t)byte & 0xC0U) == 0x80U;
}

static uint64_t place_in(random_lines *self, const char *line) {
    uint32_t at = choose(self, (uint32_t)strlen(line) + 1U);
    while (is_tail(line[at])) at -= 1;
    return at;
}

static void lines_choose(random_lines *self) {
    uint64_t start = 0;
    self->main = choose(self, LINES);
    self->parts_max = 1U + choose(self, 4);
    memset(self->lines, 0, sizeof(self->lines));
    letters_add(self, self->lines[self->main], 5);
    const char *main = self->lines[self->main];
    const uint64_t column = place_in(self, main);
    for (uint32_t line = 0; line < LINES; line += 1) {
        const bool is_same = line == self->main || choose(self, 2) == 0;
        if (is_same) memmove(self->lines[line], main, LINE_BYTES);
        if (!is_same) letters_add(self, self->lines[line], 5);
        const uint64_t place = start + (is_same ? column : place_in(self, self->lines[line]));
        self->starts[line] = start;
        self->cursors[(line + LINES - self->main) % LINES] = (blk_selection){place, place};
        start += strlen(self->lines[line]) + 1U;
    }
}

// The letters that it replaces, with others between them.
static blk_suggestion suggestion_choose(random_lines *self) {
    const char *line = self->lines[self->main];
    uint64_t start = choose(self, 2) * place_in(self, line);
    uint64_t end = choose(self, 2) == 0 ? strlen(line) : place_in(self, line);
    if (start > end) start = end;
    self->text[0] = 0;
    for (uint64_t at = start; at < end; at += 1) {
        if (!is_tail(line[at])) letters_add(self, self->text, 3);
        const char letter[2] = {line[at], 0};
        test_text_add(self->text, LINE_BYTES, letter);
    }
    letters_add(self, self->text, 4);
    const uint64_t from = self->starts[self->main];
    return (blk_suggestion){
        .start = from + start, .end = from + end, .text = piece(self->text), .id = 1};
}

static void whole_letters(blk_piece text) {
    TEST_CHECK(text.text_bytes > 0);
    uint64_t at = 0;
    while (at < text.text_bytes) {
        const uint8_t letter = text.text[at];
        TEST_CHECK(!is_tail((char)letter));
        at += letter < 0x80U ? 1U : (letter < 0xE0U ? 2U : (letter < 0xF0U ? 3U : 4U));
    }
    TEST_CHECK(at == text.text_bytes);
}

static seen_line line_see(const suggestions_world *world, const random_lines *self, uint32_t line) {
    seen_line seen = {.is_painted = false};
    const blk_suggestions_state state = state_of(world, (line + LINES - self->main) % LINES);
    const char *text = self->lines[line];
    uint64_t done = 0;
    for (uint32_t index = 0; index < state.parts_count; index += 1) {
        const blk_ghost_part *part = &state.parts[index];
        char piece_text[LINE_BYTES * 2U];
        whole_letters(part->text);
        TEST_CHECK(part->place >= self->starts[line] + done);
        const uint64_t place = part->place - self->starts[line];
        TEST_CHECK(place <= strlen(text));
        if (index == 0) seen.place = place;
        (void)snprintf(piece_text, sizeof(piece_text), "%.*s%.*s", (int)(place - done), &text[done],
            (int)part->text.text_bytes, (const char *)part->text.text);
        test_text_add(seen.all, sizeof(seen.all), piece_text);
        if (place == seen.place) {
            test_text_add(seen.first, sizeof(seen.first), &piece_text[place - done]);
        }
        done = place;
    }
    test_text_add(seen.all, sizeof(seen.all), &text[done]);
    seen.is_painted = state.parts_count > 0 && state.count > 0;
    return seen;
}

// All of what was painted, or the start of the first letters.
static bool line_is_accepted(
    const char *before, const char *after, size_t size, const seen_line *seen, uint32_t part) {
    const size_t before_bytes = strlen(before);
    const size_t place = (size_t)seen->place;
    if (size == strlen(seen->all) && memcmp(after, seen->all, size) == 0) return true;
    if (part == BLK_SUGGESTIONS_ALL || size <= before_bytes) return false;
    const size_t more = size - before_bytes;
    if (more > strlen(seen->first) || memcmp(after, before, place) != 0) return false;
    if (memcmp(&after[place], seen->first, more) != 0) return false;
    return memcmp(&after[place + more], &before[place], before_bytes - place) == 0;
}

static void lines_open(suggestions_world *world, const random_lines *self) {
    char text[LINES * LINE_BYTES];
    (void)snprintf(
        text, sizeof(text), "%s\n%s\n%s", self->lines[0], self->lines[1], self->lines[2]);
    view_world_open(&world->world, text, NULL);
    blk_suggestions_options options = suggestions_options(world);
    options.parts_max = self->parts_max;
    options.count_max = 1;
    options.text_bytes_max = LINE_BYTES;
    TEST_CHECK(blk_suggestions_create(&options, &world->suggestions) == BLK_OK);
    TEST_CHECK(blk_editor_select(world->world.editor, self->cursors, LINES, NULL) == BLK_OK);
}

static uint32_t painted_is_accepted(random_lines *self) {
    static suggestions_world world;
    lines_choose(self);
    lines_open(&world, self);
    const blk_suggestion one = suggestion_choose(self);
    TEST_CHECK(blk_suggestions_set(world.suggestions, &one, 1, 0) == BLK_OK);
    if (choose(self, 2) == 0) {
        const blk_edit proposal = {.start = one.start,
            .end = one.end,
            .text = one.text.text,
            .text_bytes = place_in(self, self->text)};
        TEST_CHECK(behind(&world, &proposal, choose(self, 2)) == BLK_OK);
    }
    seen_line seen[LINES];
    uint32_t painted = 0;
    for (uint32_t line = 0; line < LINES; line += 1) {
        seen[line] = line_see(&world, self, line);
        painted += seen[line].is_painted ? 1U : 0U;
    }
    const uint32_t part = choose(self, 3);
    const blk_result done = blk_suggestions_accept(world.suggestions, part, NULL, 0, NULL);
    TEST_CHECK(done == (seen[self->main].is_painted ? BLK_OK : BLK_NOTHING_TO_DO));
    TEST_CHECK(
        blk_editor_selections(world.world.editor, NULL, 0) == (done == BLK_OK ? painted : LINES));
    const blk_text *text = blk_document_text(world.world.document);
    for (uint32_t line = 0; line < LINES; line += 1) {
        char after[LINE_BYTES * 2U];
        uint64_t start = 0;
        uint64_t end = 0;
        uint64_t size = 0;
        TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
        TEST_CHECK(end - start < sizeof(after));
        TEST_CHECK(
            blk_text_read(text, start, (uint8_t *)after, (size_t)(end - start), &size) == BLK_OK);
        const char *before = self->lines[line];
        const size_t bytes = (size_t)size;
        const bool is_as_before = bytes == strlen(before) && memcmp(after, before, bytes) == 0;
        TEST_CHECK(seen[line].is_painted ? line_is_accepted(before, after, bytes, &seen[line], part)
                                         : is_as_before);
    }
    suggestions_close(&world);
    return painted;
}

static void painted_are_accepted(uint32_t seed) {
    static random_lines self;
    self.random.state = seed;
    uint32_t painted[LINES + 1U] = {0};
    for (uint32_t turn = 0; turn < 1000; turn += 1) painted[painted_is_accepted(&self)] += 1;
    for (uint32_t count = 0; count <= LINES; count += 1) TEST_CHECK(painted[count] > 33);
}

// Three cases, so that they go in parts: with a sanitizer each one takes some ten seconds.
static void what_is_painted_is_accepted(void) {
    painted_are_accepted(486);
}

static void what_else_is_painted_is_accepted(void) {
    painted_are_accepted(487);
}

static void what_is_painted_is_accepted_again(void) {
    painted_are_accepted(488);
}

// Whether two objects with the same suggestion paint the same at a cursor.
static bool paint_the_same(
    const suggestions_world *one, const suggestions_world *other, uint32_t cursor) {
    const blk_suggestions_state left = state_of(one, cursor);
    const blk_suggestions_state right = state_of(other, cursor);
    if (left.count != right.count || left.parts_count != right.parts_count) return false;
    for (uint32_t index = 0; index < left.parts_count; index += 1) {
        const blk_ghost_part *a = &left.parts[index];
        const blk_ghost_part *b = &right.parts[index];
        if (a->place != b->place || a->text.text_bytes != b->text.text_bytes) return false;
        if (memcmp(a->text.text, b->text.text, (size_t)a->text.text_bytes) != 0) return false;
    }
    return true;
}

// What is known of the blanks of a line is of the text of now, and of that line. One object is
// there all the time, and the other one knows nothing.
static void blanks_that_change(void) {
    enum { ROW = 8, ROWS = 4, SIZE = ROW * ROWS };
    static suggestions_world kept;
    char text[SIZE + 1] = "    one\n  two  \n       \na      ";
    suggestions_open(&kept, text);
    const uint64_t size = strlen(text);
    test_random random = {.state = 536};
    uint32_t painted = 0;
    for (uint32_t turn = 0; turn < 4000; turn += 1) {
        // The lines start where they did.
        const uint32_t place = test_random_next(&random) % (uint32_t)size;
        if (turn % 3U > 0 && text[place] != '\n') {
            text[place] = "  \ta"[test_random_next(&random) % 4U];
            const blk_edit edit = {.start = place,
                .end = place + 1U,
                .text = (const uint8_t *)&text[place],
                .text_bytes = 1};
            const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
            TEST_CHECK(blk_document_edit(kept.world.document, &command, NULL) == BLK_OK);
        }
        blk_selection cursors[ROWS];
        for (uint32_t index = 0; index < ROWS; index += 1) {
            const uint64_t at = (index * ROW) + (test_random_next(&random) % ROW);
            cursors[(index + turn) % ROWS] = (blk_selection){.anchor = at, .cursor = at};
        }
        TEST_CHECK(blk_editor_select(kept.world.editor, cursors, ROWS, NULL) == BLK_OK);
        const uint64_t main = cursors[0].cursor;
        const uint64_t start = main - (test_random_next(&random) % ((main % ROW) + 1U));
        char written[ROW + 4];
        (void)snprintf(written, sizeof(written), "%.*sfoo", (int)(main - start), "  \t    ");
        const blk_suggestion one = {.start = start, .end = main, .text = piece(written), .id = 1};
        suggestions_world other = {.world = kept.world};
        const blk_suggestions_options options = suggestions_options(&other);
        TEST_CHECK(blk_suggestions_create(&options, &other.suggestions) == BLK_OK);
        TEST_CHECK(blk_suggestions_set(kept.suggestions, &one, 1, 0) == BLK_OK);
        TEST_CHECK(blk_suggestions_set(other.suggestions, &one, 1, 0) == BLK_OK);
        for (uint32_t cursor = 0; cursor < ROWS; cursor += 1) {
            TEST_CHECK(paint_the_same(&kept, &other, cursor));
            painted += state_of(&kept, cursor).parts_count;
        }
        blk_suggestions_destroy(other.suggestions);
    }
    TEST_CHECK(painted > 4000);
    suggestions_close(&kept);
}

// What is painted is of the memory where the next ones are copied.
static void with_what_is_painted(void) {
    static suggestions_world self;
    suggestions_open(&self, "foo");
    const blk_suggestion first = {.start = 0, .end = 3, .text = piece("foobar baz"), .id = 1};
    TEST_CHECK(blk_suggestions_set(self.suggestions, &first, 1, 0) == BLK_OK);
    const blk_suggestion lent[] = {{.start = 0, .end = 3, .text = piece("foobiz"), .id = 2},
        {.start = 3, .end = 3, .text = state_of(&self, 0).parts[0].text, .id = 3}};
    TEST_CHECK(blk_suggestions_set(self.suggestions, lent, 2, 0) == BLK_INVALID);
    TEST_CHECK(blk_suggestions_set(self.suggestions, lent, 2, BLK_SUGGESTIONS_KEEP) == BLK_INVALID);
    paints(&self, 0, 3, "bar baz");
    // The one of a list is in another memory.
    blk_edit proposal = {
        .start = 3, .end = 3, .text = lent[1].text.text, .text_bytes = lent[1].text.text_bytes};
    TEST_CHECK(blk_suggestions_behind(self.suggestions, &proposal, 0, 1) == BLK_OK);
    TEST_CHECK(blk_suggestions_set(self.suggestions, NULL, 0, 0) == BLK_OK);
    paints(&self, 0, 3, "bar baz");
    proposal.text = state_of(&self, 0).parts[0].text.text + 1;
    proposal.text_bytes = 3;
    TEST_CHECK(blk_suggestions_behind(self.suggestions, &proposal, 0, 1) == BLK_INVALID);
    // A place that is not of the text, and a line break that no text has inside.
    const uint64_t after = blk_text_end(blk_document_text(self.world.document)).byte + 1U;
    const blk_edit odd[] = {
        {.start = after, .end = after}, {.text = (const uint8_t *)"a\r\n", .text_bytes = 3}};
    TEST_CHECK(blk_suggestions_behind(self.suggestions, &odd[0], 0, 1) == BLK_INVALID);
    TEST_CHECK(blk_suggestions_behind(self.suggestions, &odd[1], 0, 1) == BLK_INVALID);
    paints(&self, 0, 3, "bar baz");
    suggestions_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does),
        TEST_CASE(several_cursors),
        TEST_CASE(with_what_is_painted),
        TEST_CASE(a_line_without_its_text),
        TEST_CASE(what_is_refused),
        TEST_CASE(a_proposal_alone),
        TEST_CASE(one_that_does_not_agree),
        TEST_CASE(one_that_goes_on),
        TEST_CASE(what_goes_on_at_each_cursor),
        TEST_CASE(without_room_for_two_looks),
        TEST_CASE(other_edits),
        TEST_CASE(other_edits_at_the_end),
        TEST_CASE(undo_of_a_word),
        TEST_CASE(words_of_the_language),
        TEST_CASE(lines_before_a_blank),
        TEST_CASE(two_cursors_in_one_range),
        TEST_CASE(other_edits_of_windows),
        TEST_CASE(an_import_at_the_cursor),
        TEST_CASE(what_is_painted_is_accepted),
        TEST_CASE(what_else_is_painted_is_accepted),
        TEST_CASE(what_is_painted_is_accepted_again),
        TEST_CASE(blanks_that_change),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
