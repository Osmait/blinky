#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky_grammars.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 4096U
#define LINES_MAX 8U
#define CURSORS_MAX 4U
#define ROUNDS 3000U
#define TAB_SIZE_MAX 5U

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(
    world *self, const char *text, uint32_t edits_max, uint32_t text_bytes_max, uint32_t tab_size) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = edits_max,
        .text_bytes_max = text_bytes_max,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 64,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = tab_size,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

// The model, as `getIndentationEditOperations` with the replaces of JavaScript: in the blanks at
// the start of each line, each tab becomes `tab_size` spaces, or each run of `tab_size` spaces from
// the left becomes a tab.
static void model_line(const char *line, uint32_t tab_size, bool to_spaces, char *out) {
    uint32_t indentation = 0;
    while (line[indentation] == ' ' || line[indentation] == '\t') indentation += 1;
    uint32_t written = 0;
    for (uint32_t at = 0; at < indentation;) {
        bool is_run = !to_spaces && at + tab_size <= indentation;
        for (uint32_t index = 0; is_run && index < tab_size; index += 1) {
            is_run = line[at + index] == ' ';
        }
        if (to_spaces && line[at] == '\t') {
            for (uint32_t index = 0; index < tab_size; index += 1) out[written + index] = ' ';
            written += tab_size;
            at += 1;
        } else if (is_run) {
            out[written] = '\t';
            written += 1;
            at += tab_size;
        } else {
            out[written] = line[at];
            written += 1;
            at += 1;
        }
    }
    const size_t rest = strlen(&line[indentation]);
    (void)memcpy(&out[written], &line[indentation], rest + 1U);
}

static void model_text(const char *text, uint32_t tab_size, bool to_spaces, char *out) {
    static char line[TEXT_MAX];
    static char changed[TEXT_MAX * TAB_SIZE_MAX];
    size_t written = 0;
    const char *at = text;
    for (;;) {
        const char *end = strchr(at, '\n');
        const size_t size = end == NULL ? strlen(at) : (size_t)(end - at);
        (void)memcpy(line, at, size);
        line[size] = '\0';
        model_line(line, tab_size, to_spaces, changed);
        const size_t length = strlen(changed);
        (void)memcpy(&out[written], changed, length);
        written += length;
        if (end == NULL) break;
        out[written] = '\n';
        written += 1;
        at = end + 1;
    }
    out[written] = '\0';
}

// Lines of blanks, letters and blanks after the letters, with each tab size, both ways.
static void the_text_is_the_model(void) {
    static const char *const pieces[] = {" ", "  ", "\t", " \t", "a", "\xC3\xA9", "\xC2\xA0"};
    test_random random = {.state = 11};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        static char text[TEXT_MAX];
        text[0] = '\0';
        const uint32_t lines = 1U + test_random_next(&random) % LINES_MAX;
        size_t size = 0;
        for (uint32_t line = 0; line < lines; line += 1) {
            if (line > 0) text[size++] = '\n';
            for (uint32_t count = test_random_next(&random) % 6U; count > 0; count -= 1) {
                const char *piece = pieces[test_random_next(&random) % 7U];
                (void)memcpy(&text[size], piece, strlen(piece));
                size += strlen(piece);
            }
        }
        text[size] = '\0';
        const uint32_t tab_size = 1U + test_random_next(&random) % (TAB_SIZE_MAX - 1U);
        const bool to_spaces = test_random_next(&random) % 2U == 0;
        world self;
        world_open(&self, text, LINES_MAX, TEXT_MAX * TAB_SIZE_MAX, tab_size);
        const bk_spot place = {.line = {lines - 1U}, .column = 0};
        const bk_selection selections[2] = {{.anchor = place, .place = place},
            {.anchor = {.line = {0}, .column = 0}, .place = {.line = {0}, .column = 0}}};
        (void)bk_editor_select(&self.editor, selections, lines > 1U ? 2U : 1U);
        const bk_do command = {
            .kind = to_spaces ? BK_DO_INDENTATION_TO_SPACES : BK_DO_INDENTATION_TO_TABS};
        const bk_result result = bk_editor_do(&self.editor, &command).result;
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        static char wanted[TEXT_MAX * TAB_SIZE_MAX];
        model_text(text, tab_size, to_spaces, wanted);
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, wanted);
        TEST_CHECK((result == BK_OK) == (strcmp(text, wanted) != 0));
        // The second cursor has no command, and keeps its selection, as in Monaco.
        bk_selection after[CURSORS_MAX];
        const uint32_t kept = bk_editor_selections(&self.editor, after, CURSORS_MAX);
        const bk_spot start = {.line = {0}, .column = 0};
        TEST_CHECK(lines == 1U || (kept == 2U && bk_spot_is_same(after[1].place, start)));
        world_close(&self);
    }
}

// More lines to change than edits of one command, or than room for text: nothing changes.
static void too_many_lines_are_a_limit(void) {
    world self;
    world_open(&self, "\ta\n\tb\n\tc", 2, 64, 4);
    const bk_do command = {.kind = BK_DO_INDENTATION_TO_SPACES};
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_LIMIT_REACHED);
    const bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, "\ta\n\tb\n\tc");
    world_close(&self);
    world_open(&self, "\t\t\ta", 8, 8, 4);
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_LIMIT_REACHED);
    const bk_reader same = bk_document_reader(self.document);
    app_text_check(&same, "\t\t\ta");
    world_close(&self);
}

// An editor of Ruby, whose rules indent after `def` and outdent at `end`, with line colours that
// colour 50 lines in a command.
typedef struct ruby {
    world world;
    bk_languages *languages;
    bk_colours colours;
    void *place;
    uint64_t bytes;
} ruby;

static void ruby_open(ruby *self, const char *text) {
    world_open(&self->world, text, LINES_MAX, TEXT_MAX, 4);
    const blk_grammar *grammars[] = {blk_grammar_ruby()};
    const blk_allocator allocator = app_allocator(&self->world.memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    const bk_name name = {.text = (const uint8_t *)"ruby", .size = 4};
    const uint32_t language = bk_languages_find(self->languages, name);
    TEST_CHECK(language != BK_INDEX_NONE);
    bk_editor_language(&self->world.editor, self->languages, language);
    self->world.editor.settings.auto_indent = BK_LEVEL_FULL;
    const bk_colours_limits limits = {.lines_max = 400, .tokens_max = 64, .command_lines = 50};
    bk_arena arena = bk_arena_measure();
    (void)bk_colours_create(&arena, self->languages, &limits);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->colours = bk_colours_create(&arena, self->languages, &limits);
    bk_arena_seal(&arena);
    bk_colours_open(&self->colours, self->world.document, language);
    self->world.editor.tokens = (bk_tokens){.source = BK_TOKENS_COLOURS, .colours = &self->colours};
}

static void ruby_close(ruby *self) {
    bk_editor_leave(&self->world.editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    world_close(&self->world);
    bk_languages_destroy(self->languages);
}

// Reindent reads the tokens of every line, to know whether it starts inside a string: lines too
// far to colour in one command make it wait, and then it indents the block.
static void reindent_waits_for_the_colours(void) {
    static char text[TEXT_MAX];
    static const char line[] = "x = 1\n";
    uint32_t at = 0;
    for (uint32_t index = 0; index < 100U; index += 1) {
        for (uint32_t letter = 0; letter < 6U; letter += 1) text[at + letter] = line[letter];
        at += 6;
    }
    static const char last[] = "def a\nb\n  end";
    for (uint32_t letter = 0; letter < sizeof(last); letter += 1) text[at + letter] = last[letter];
    ruby self;
    ruby_open(&self, text);
    const bk_do command = {.kind = BK_DO_REINDENT};
    const uint32_t content = self.world.document->content;
    TEST_CHECK(bk_editor_do(&self.world.editor, &command).result == BK_NEEDS_TOKENS);
    TEST_CHECK(self.world.document->content == content);
    uint32_t lines = 1000;
    TEST_CHECK(bk_colours_run(&self.colours, &lines));
    TEST_CHECK(bk_editor_do(&self.world.editor, &command).result == BK_OK);
    static char wanted[TEXT_MAX];
    (void)memcpy(wanted, text, at);
    static const char indented[] = "def a\n    b\nend";
    (void)memcpy(&wanted[at], indented, sizeof(indented));
    const bk_reader reader = bk_document_reader(self.world.document);
    app_text_check(&reader, wanted);
    // Undo takes it all back, as one group.
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.world.editor, &undo).result == BK_OK);
    const bk_reader undone = bk_document_reader(self.world.document);
    app_text_check(&undone, text);
    // Without tokens it goes on, as with lines that Monaco would not colour.
    const bk_do without = {.kind = BK_DO_REINDENT, .is_without_tokens = true};
    bk_colours_open(&self.colours, self.world.document, self.colours.language);
    TEST_CHECK(bk_editor_do(&self.world.editor, &without).result == BK_OK);
    const bk_reader again = bk_document_reader(self.world.document);
    app_text_check(&again, wanted);
    ruby_close(&self);
}

// A paste far from what the colours know waits for them, and changes nothing until then.
static void a_paste_waits_for_the_colours(void) {
    static char text[TEXT_MAX];
    static const char line[] = "x = 1\n";
    uint32_t at = 0;
    for (uint32_t index = 0; index < 100U; index += 1) {
        for (uint32_t letter = 0; letter < 6U; letter += 1) text[at + letter] = line[letter];
        at += 6;
    }
    static const char last[] = "def a\nb\n  end";
    for (uint32_t letter = 0; letter < sizeof(last); letter += 1) text[at + letter] = last[letter];
    ruby self;
    ruby_open(&self, text);
    const bk_selection pasted = {.anchor = {{101}, 0}, .place = {{102}, 5}};
    const bk_do command = {
        .kind = BK_DO_INDENT_PASTED, .selections = &pasted, .selections_count = 1};
    const uint32_t content = self.world.document->content;
    TEST_CHECK(bk_editor_do(&self.world.editor, &command).result == BK_NEEDS_TOKENS);
    TEST_CHECK(self.world.document->content == content);
    uint32_t lines = 1000;
    TEST_CHECK(bk_colours_run(&self.colours, &lines));
    TEST_CHECK(bk_editor_do(&self.world.editor, &command).result == BK_OK);
    static char wanted[TEXT_MAX];
    (void)memcpy(wanted, text, at);
    static const char indented[] = "def a\n    b\nend";
    (void)memcpy(&wanted[at], indented, sizeof(indented));
    const bk_reader reader = bk_document_reader(self.world.document);
    app_text_check(&reader, wanted);
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.world.editor, &undo).result == BK_OK);
    const bk_reader undone = bk_document_reader(self.world.document);
    app_text_check(&undone, text);
    // Without tokens, as on a line that Monaco would not colour, it does nothing.
    const bk_do without = {.kind = BK_DO_INDENT_PASTED,
        .selections = &pasted,
        .selections_count = 1,
        .is_without_tokens = true};
    TEST_CHECK(bk_editor_do(&self.world.editor, &without).result == BK_NOTHING_TO_DO);
    ruby_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_text_is_the_model),
        TEST_CASE(too_many_lines_are_a_limit),
        TEST_CASE(reindent_waits_for_the_colours),
        TEST_CASE(a_paste_waits_for_the_colours),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
