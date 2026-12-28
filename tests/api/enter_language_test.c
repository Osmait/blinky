// Enter and comments where a text has a language inside of another one, as a script in HTML: the
// rules are the ones of the language of the cursor, and they see only what is of it.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_MAX 512U

typedef enum inside_language {
    IN_HTML,
    IN_MARKDOWN,
    IN_JAVASCRIPT,
    IN_PYTHON,
    IN_COUNT,
} inside_language;

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_languages *languages;
    blk_document_colours *colours;
} world;

/// A text of which all the lines have their colours.
static void world_open(world *self, inside_language language, const char *text) {
    *self = (world){.document = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 65536};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_settings settings = {.size = sizeof(settings), .tab_size = 4};
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = 4,
        .allocator = allocator,
        .document = self->document,
        .settings = &settings};
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    const blk_grammar *const grammars[IN_COUNT] = {
        blk_grammar_html(), blk_grammar_markdown(), blk_grammar_javascript(), blk_grammar_python()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, IN_COUNT, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, language) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .language = language,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    (void)blk_document_colours_run(self->colours, 1000);
}

static void world_close(world *self) {
    TEST_CHECK(blk_editor_colours_set(self->editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_editor_language_set(self->editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self->languages);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

typedef struct enter_case {
    inside_language language;
    const char *text;     // `@` is the cursor.
    const char *expected; // After Enter, the same.
} enter_case;

/// The text without its `@`, and where it was.
static uint64_t cursor_take(const char *marked, char text[TEXT_MAX]) {
    const char *at = strchr(marked, '@');
    TEST_CHECK(at != NULL && strlen(marked) < TEXT_MAX);
    const size_t place = (size_t)(at - marked);
    (void)snprintf(text, TEXT_MAX, "%.*s%s", (int)place, marked, at + 1);
    return place;
}

static void enter_check(const enter_case *one) {
    char before[TEXT_MAX];
    char expected[TEXT_MAX];
    const uint64_t place = cursor_take(one->text, before);
    const uint64_t place_after = cursor_take(one->expected, expected);
    world self;
    world_open(&self, one->language, before);
    uint32_t columns = 1000;
    const blk_result line = blk_editor_new_line_indent(self.editor, place, 0, 0, 0, &columns);
    blk_block_indent block = {.inside = 1000};
    const blk_result two = blk_editor_new_block_indent(self.editor, place, 0, 0, 0, &block);
    const blk_selection at = {.anchor = place, .cursor = place};
    TEST_CHECK(blk_editor_select(self.editor, &at, 1, NULL) == BLK_OK);
    const blk_editor_command enter = {.size = sizeof(enter),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)"\n",
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self.editor, &enter, NULL) == BLK_OK);
    char got[TEXT_MAX] = "";
    uint64_t bytes = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self.document), 0, (uint8_t *)got, TEXT_MAX - 1U,
                   &bytes) == BLK_OK);
    blk_selection now = {.cursor = 0};
    TEST_CHECK(blk_editor_selections(self.editor, &now, 1) == 1);
    const bool is_same = strcmp(got, expected) == 0 && now.cursor == place_after;
    if (!is_same) {
        (void)fprintf(stderr, "%s\n-- is, with the cursor at %u:\n%s\n-- and not:\n%s\n", one->text,
            (unsigned)now.cursor, got, one->expected);
    }
    TEST_CHECK(is_same);
    // The two calls for who writes the line break by itself say the blanks of the new lines.
    uint32_t blanks = 0;
    while (got[place + 1U + blanks] == ' ') blanks += 1;
    const bool is_block = strlen(expected) > strlen(before) && two == BLK_OK;
    if (is_block) TEST_CHECK(block.inside == blanks);
    TEST_CHECK(line == BLK_OK || line == BLK_NOTHING_TO_DO);
    if (line == BLK_OK && !is_block) TEST_CHECK(columns <= blanks);
    world_close(&self);
}

// What the editor of Monaco leaves in each one.
static void the_rules_are_of_the_language_inside(void) {
    static const enter_case cases[] = {
        {IN_MARKDOWN, "```python\ndef f():@\n```\n", "```python\ndef f():\n    @\n```\n"},
        {IN_MARKDOWN, "```js\n/**@\n```\n", "```js\n/**\n * @\n```\n"},
        {IN_HTML, "<script>\n/**@\n</script>\n", "<script>\n/**\n * @\n</script>\n"},
        {IN_HTML, "<script>\n/**@ */\n</script>\n", "<script>\n/**\n * @\n */\n</script>\n"},
        {IN_HTML, "<script>\n/** a\n * b@\n</script>\n",
            "<script>\n/** a\n * b\n * @\n</script>\n"},
        {IN_HTML, "<script><!--@\n</script>\n", "<script><!--\n@\n</script>\n"},
        // The outer language keeps its own.
        {IN_HTML, "<div>@</div>\n", "<div>\n    @\n</div>\n"},
        {IN_MARKDOWN, "def f():@\n", "def f():\n@\n"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        enter_check(&cases[index]);
    }
}

// The text before the cursor and the one after it end where another language starts.
static void the_rules_see_only_their_language(void) {
    static const enter_case cases[] = {
        // The tag that closes is of HTML, so it is not what goes after a bracket of the script.
        {IN_HTML, "<script>f({@})</script>\n", "<script>f({\n    @\n})</script>\n"},
        {IN_HTML, "<script>/**@ </script>\n", "<script>/**\n * @ </script>\n"},
        // The language is the one of what is after the cursor: here, the tag.
        {IN_HTML, "<script>/**@</script>\n", "<script>/**\n    @\n</script>\n"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        enter_check(&cases[index]);
    }
}

// A block of code of a language that is not loaded has no rules, and not the ones outside.
static void nobody_knows_the_language_inside(void) {
    static const char *const texts[] = {
        "```mermaid\ngraph @TD\n```\n", "```mermaid\n@\n```\n", "<style>\na (@b)\n</style>\n"};
    static const uint32_t kinds[] = {BLK_DO_LINE_COMMENT, BLK_DO_BLOCK_COMMENT};
    for (uint32_t index = 0; index < 3; index += 1) {
        for (uint32_t which = 0; which < 2; which += 1) {
            char before[TEXT_MAX];
            const uint64_t place = cursor_take(texts[index], before);
            world self;
            world_open(&self, index < 2 ? IN_MARKDOWN : IN_HTML, before);
            const blk_selection at = {.anchor = place, .cursor = place};
            TEST_CHECK(blk_editor_select(self.editor, &at, 1, NULL) == BLK_OK);
            const blk_editor_command comment = {.size = sizeof(comment), .kind = kinds[which]};
            TEST_CHECK(blk_editor_do(self.editor, &comment, NULL) == BLK_NOTHING_TO_DO);
            world_close(&self);
        }
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_rules_are_of_the_language_inside),
        TEST_CASE(the_rules_see_only_their_language), TEST_CASE(nobody_knows_the_language_inside)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
