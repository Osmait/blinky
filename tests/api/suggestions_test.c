// Suggestions inside of the text, as an app sees them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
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

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does),
        TEST_CASE(several_cursors),
        TEST_CASE(what_is_refused),
        TEST_CASE(a_proposal_alone),
        TEST_CASE(one_that_does_not_agree),
        TEST_CASE(one_that_goes_on),
        TEST_CASE(other_edits),
        TEST_CASE(other_edits_at_the_end),
        TEST_CASE(undo_of_a_word),
        TEST_CASE(words_of_the_language),
        TEST_CASE(lines_before_a_blank),
        TEST_CASE(two_cursors_in_one_range),
        TEST_CASE(other_edits_of_windows),
        TEST_CASE(an_import_at_the_cursor),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
