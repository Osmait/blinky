#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky_grammars.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/indent.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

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
        // So many bytes before the end of the first line, where nothing is indentation.
        const size_t first = strcspn(text, "\n");
        const size_t lead = strspn(text, " \t");
        const size_t left = lead > first ? 0 : test_random_next(&random) % (first - lead + 1U);
        const bk_reader before = bk_document_reader(self.document);
        const bool is_place = bk_reader_is_place(&before, first - left);
        const bk_spot other = {.line = {0}, .column = (uint32_t)(first - (is_place ? left : 0U))};
        const bk_selection selections[2] = {
            {.anchor = place, .place = place}, {.anchor = other, .place = other}};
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
        // The second cursor goes with its text, and not only the main one as in Monaco (#839).
        bk_selection after[CURSORS_MAX];
        const uint32_t kept = bk_editor_selections(&self.editor, after, CURSORS_MAX);
        const size_t wide = strcspn(wanted, "\n") - (is_place ? left : 0U);
        // At the end of a line of blanks it stays before the ones that are added, as the main one.
        const bool is_before = lead == first && first < wide;
        const bk_spot moved = {.line = {0}, .column = (uint32_t)(is_before ? first : wide)};
        TEST_CHECK(lines == 1U || (kept == 2U && bk_spot_is_same(after[1].place, moved)));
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

// The same in the first of some languages.
static void ruby_open_in(
    ruby *self, const char *text, const blk_grammar *const *grammars, uint32_t count) {
    world_open(&self->world, text, LINES_MAX, TEXT_MAX, 4);
    const blk_allocator allocator = app_allocator(&self->world.memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, count, &self->languages) == BK_OK);
    const uint32_t language = 0;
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

static void ruby_open(ruby *self, const char *text) {
    const blk_grammar *grammars[] = {blk_grammar_ruby()};
    ruby_open_in(self, text, grammars, 1);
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
    const uint64_t content = self.world.document->content;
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

static void processed_is(ruby *self, uint32_t line, const char *expected) {
    bk_editor *editor = &self->world.editor;
    const bk_reader reader = bk_document_reader(self->world.document);
    const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    const uint32_t end = bk_line_end(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    TEST_CHECK(end - start <= 64U);
    (void)bk_reader_copy(&reader, (bk_byte){start}, editor->lines, end - start);
    bk_name text = {.text = editor->lines, .size = end - start};
    editor->ask = (bk_tokens_ask){
        .tokens = &editor->tokens, .document = self->world.document, .lines = 50};
    TEST_CHECK(bk_indent_process(editor, (bk_line){line}, 0, &text));
    TEST_CHECK(text.size == strlen(expected));
    TEST_CHECK(memcmp(text.text, expected, text.size) == 0);
}

// `[` is a bracket of JavaScript and not of HTML (#340): in a comment of a script, it goes.
static void brackets_of_a_language_inside_of_another(void) {
    static const char text[] = "<p>[</p>\n<script>\nlet a = [ // [ {\n// [\n// a\n</script>\n";
    const blk_grammar *grammars[] = {blk_grammar_html(), blk_grammar_javascript()};
    ruby self;
    ruby_open_in(&self, text, grammars, 2);
    processed_is(&self, 0, "<p>[</p>");
    processed_is(&self, 2, "let a = [ //  ");
    processed_is(&self, 3, "// ");
    processed_is(&self, 4, "// a");
    // The app gives the tokens: any line may be of any language.
    bk_token tokens[6];
    static const uint32_t first[] = {0, 1, 2, 3, 4, 5, 6};
    for (uint32_t line = 0; line < 6U; line += 1) {
        tokens[line] = (bk_token){.language = line == 3U ? 1U : 0U, .kind = BK_CODE_COMMENT};
    }
    self.world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = self.world.document->version,
        .tokens = tokens,
        .line_first = first,
        .lines_count = 6};
    processed_is(&self, 2, "let a = [ // [ ");
    processed_is(&self, 3, "// ");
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
    const uint64_t content = self.world.document->content;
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

// 100 lines that the colours of a command do not reach, then `tail`. Answers the bytes before it.
static uint32_t far_text(char *text, const char *tail) {
    static const char line[] = "x = 1\n";
    uint32_t at = 0;
    for (uint32_t index = 0; index < 100U; index += 1) {
        for (uint32_t letter = 0; letter < 6U; letter += 1) text[at + letter] = line[letter];
        at += 6;
    }
    const size_t bytes = strlen(tail);
    TEST_CHECK(at + bytes < TEXT_MAX);
    (void)memcpy(&text[at], tail, bytes + 1U);
    return at;
}

static void sequence_check(ruby *self, const char *tail) {
    static char wanted[TEXT_MAX];
    (void)far_text(wanted, tail);
    const bk_reader reader = bk_document_reader(self->world.document);
    app_text_check(&reader, wanted);
}

// A paste from the keyboard after `def a`, with `autoIndentOnPaste`.
static bk_done sequence_paste(ruby *self) {
    self->world.editor.settings.is_indenting_pastes = true;
    const bk_selection end = {.anchor = {{101}, 0}, .place = {{101}, 0}};
    TEST_CHECK(bk_editor_select(&self->world.editor, &end, 1).result == BK_OK);
    const char pasted[] = "b\n  end";
    const bk_do paste = {.kind = BK_DO_PASTE,
        .text = (const uint8_t *)pasted,
        .text_bytes = sizeof(pasted) - 1U,
        .is_keyboard = true};
    const bk_done done = bk_editor_do(&self->world.editor, &paste);
    // An open sequence has the paste, without its indentation.
    if (done.is_open) sequence_check(self, "def a\nb\n  end");
    return done;
}

// The paste goes in, and its indentation waits for the tokens of the text with it: until then
// the editor and its document refuse anything else.
static void a_paste_stays_open_until_its_tokens(void) {
    static char text[TEXT_MAX];
    (void)far_text(text, "def a\n");
    ruby self;
    ruby_open(&self, text);
    const bk_done done = sequence_paste(&self);
    TEST_CHECK(done.result == BK_NEEDS_TOKENS);
    TEST_CHECK(done.is_open);
    TEST_CHECK(done.need.line == 101U);
    const bk_do typed = {.kind = BK_DO_TYPE, .text = (const uint8_t *)"x", .text_bytes = 1};
    TEST_CHECK(bk_editor_do(&self.world.editor, &typed).result == BK_BUSY);
    const bk_selection start = {.anchor = {{0}, 0}, .place = {{0}, 0}};
    TEST_CHECK(bk_editor_select(&self.world.editor, &start, 1).result == BK_BUSY);
    bk_answer answer;
    TEST_CHECK(bk_document_undo(self.world.document, &answer) == BK_BUSY);
    uint32_t lines = 1000;
    TEST_CHECK(bk_colours_run(&self.colours, &lines));
    const bk_do go = {.kind = BK_DO_SEQUENCE_CONTINUE};
    const bk_done continued = bk_editor_do(&self.world.editor, &go);
    TEST_CHECK(continued.result == BK_OK);
    TEST_CHECK(!continued.is_open);
    sequence_check(&self, "def a\n    b\nend");
    // The indentation and the paste are two groups of undo.
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.world.editor, &undo).result == BK_OK);
    sequence_check(&self, "def a\nb\n  end");
    TEST_CHECK(bk_editor_do(&self.world.editor, &undo).result == BK_OK);
    sequence_check(&self, "def a\n");
    TEST_CHECK(bk_editor_do(&self.world.editor, &go).result == BK_NOTHING_TO_DO);
    ruby_close(&self);
}

// Cancelling takes the paste back, and the editor goes on as before it.
static void cancelling_undoes_the_whole_paste(void) {
    static char text[TEXT_MAX];
    (void)far_text(text, "def a\n");
    ruby self;
    ruby_open(&self, text);
    TEST_CHECK(sequence_paste(&self).is_open);
    const bk_do cancel = {.kind = BK_DO_SEQUENCE_CANCEL};
    TEST_CHECK(bk_editor_do(&self.world.editor, &cancel).result == BK_OK);
    sequence_check(&self, "def a\n");
    TEST_CHECK(!self.world.document->is_locked);
    bk_selection selection;
    TEST_CHECK(bk_editor_selections(&self.world.editor, &selection, 1) == 1U);
    TEST_CHECK(selection.place.line.at == 101U);
    TEST_CHECK(selection.place.column == 0);
    // Without tokens it ends at once, and the paste stays as it is.
    TEST_CHECK(sequence_paste(&self).is_open);
    const bk_do without = {.kind = BK_DO_SEQUENCE_CONTINUE, .is_without_tokens = true};
    TEST_CHECK(bk_editor_do(&self.world.editor, &without).result == BK_OK);
    sequence_check(&self, "def a\nb\n  end");
    ruby_close(&self);
}

// G2.5: a sequence that waited writes the same text, and leaves the same cursor, as one whose
// tokens were ready.
static void waiting_writes_the_same_text(void) {
    static char text[TEXT_MAX];
    (void)far_text(text, "def a\n");
    ruby ready;
    ruby_open(&ready, text);
    uint32_t lines = 1000;
    TEST_CHECK(bk_colours_run(&ready.colours, &lines));
    const bk_done done = sequence_paste(&ready);
    TEST_CHECK(done.result == BK_OK);
    TEST_CHECK(!done.is_open);
    sequence_check(&ready, "def a\n    b\nend");
    ruby waited;
    ruby_open(&waited, text);
    TEST_CHECK(sequence_paste(&waited).is_open);
    lines = 1000;
    TEST_CHECK(bk_colours_run(&waited.colours, &lines));
    const bk_do go = {.kind = BK_DO_SEQUENCE_CONTINUE};
    TEST_CHECK(bk_editor_do(&waited.world.editor, &go).result == BK_OK);
    sequence_check(&waited, "def a\n    b\nend");
    bk_selection one;
    bk_selection two;
    TEST_CHECK(bk_editor_selections(&ready.world.editor, &one, 1) == 1U);
    TEST_CHECK(bk_editor_selections(&waited.world.editor, &two, 1) == 1U);
    TEST_CHECK(bk_spot_is_same(one.anchor, two.anchor));
    TEST_CHECK(bk_spot_is_same(one.place, two.place));
    ruby_close(&waited);
    ruby_close(&ready);
}

// Reindents `text` with these selections and looks at what is left.
static void reindented_check(
    const char *text, const bk_selection *selections, uint32_t count, const char *wanted) {
    ruby self;
    ruby_open(&self, text);
    bk_editor *editor = &self.world.editor;
    TEST_CHECK(bk_editor_select(editor, selections, count).result == BK_OK);
    const bk_do command = {.kind = BK_DO_REINDENT_SELECTED, .is_without_tokens = true};
    TEST_CHECK(bk_editor_do(editor, &command).result == BK_OK);
    const bk_reader reader = bk_document_reader(self.world.document);
    app_text_check(&reader, wanted);
    ruby_close(&self);
}

static bk_selection reindent_of(uint32_t first, uint32_t start, uint32_t last, uint32_t end) {
    return (bk_selection){
        .anchor = {.line = {first}, .column = start}, .place = {.line = {last}, .column = end}};
}

// A line is indented once, however many selections have it, and in any order.
static void a_line_is_reindented_once(void) {
    static const char bare[] = "def a\nx = 1\ny = 2\nend\n";
    static const char blanks[] = "def a\n  x = 1\ny = 2\nend\n";
    static const char one[] = "def a\n    x = 1\ny = 2\nend\n";
    static const char both[] = "def a\n    x = 1\n    y = 2\nend\n";
    const bk_selection cursors[] = {
        reindent_of(1, 0, 1, 0), reindent_of(1, 2, 1, 2), reindent_of(1, 0, 1, 0)};
    reindented_check(bare, cursors, 1, one);
    reindented_check(blanks, cursors, 1, one);
    // In the order of the text, and in the other one.
    reindented_check(bare, cursors, 2, one);
    reindented_check(blanks, cursors, 2, one);
    reindented_check(bare, &cursors[1], 2, one);
    reindented_check(blanks, &cursors[1], 2, one);
    // Two selections that share the second line, and two that only touch.
    const bk_selection shared[] = {reindent_of(1, 3, 2, 2), reindent_of(0, 2, 1, 2)};
    reindented_check(bare, shared, 2, both);
    reindented_check(blanks, shared, 2, both);
    const bk_selection touching[] = {reindent_of(1, 0, 2, 0), reindent_of(2, 0, 2, 3)};
    reindented_check(bare, touching, 1, one);
    // The second one follows the line above as it was.
    reindented_check(bare, touching, 2, one);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_text_is_the_model),
        TEST_CASE(too_many_lines_are_a_limit),
        TEST_CASE(reindent_waits_for_the_colours),
        TEST_CASE(a_line_is_reindented_once),
        TEST_CASE(brackets_of_a_language_inside_of_another),
        TEST_CASE(a_paste_waits_for_the_colours),
        TEST_CASE(a_paste_stays_open_until_its_tokens),
        TEST_CASE(cancelling_undoes_the_whole_paste),
        TEST_CASE(waiting_writes_the_same_text),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
