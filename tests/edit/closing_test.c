#include "edit/closing.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/anchors.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 256U

typedef struct world {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open_in(world *self, const blk_grammar *grammar, const char *chars,
    uint32_t closed_max, uint32_t line_bytes_max) {
    self->memory = (app_memory){.allocations = 0};
    const blk_grammar *grammars[] = {grammar};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    self->document = app_document(&self->memory, chars, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 16,
        .text_bytes_max = 64,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = line_bytes_max,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = closed_max,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .auto_indent = BK_LEVEL_FULL}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    bk_editor_language(&self->editor, self->languages, 0);
}

// An editor of plain text: its brackets close, and quotes surround a selection.
static void world_open_with(
    world *self, const char *chars, uint32_t closed_max, uint32_t line_bytes_max) {
    world_open_in(self, blk_grammar_plaintext(), chars, closed_max, line_bytes_max);
}

static void world_open(world *self, const char *chars, uint32_t closed_max) {
    world_open_with(self, chars, closed_max, 64);
}

static void world_close(world *self) {
    bk_closed_clear(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

static void world_select(world *self, uint32_t anchor, uint32_t place) {
    const bk_selection selection = {
        .anchor = {.line = {0}, .column = anchor}, .place = {.line = {0}, .column = place}};
    (void)bk_editor_select(&self->editor, &selection, 1);
}

static void world_type(world *self, const char *chars) {
    const bk_do command = {.kind = BK_DO_TYPE,
        .text = (const uint8_t *)chars,
        .text_bytes = (uint32_t)strlen(chars),
        .is_keyboard = true};
    (void)bk_editor_do(&self->editor, &command);
}

static void world_do(world *self, bk_do_kind kind) {
    const bk_do command = {.kind = kind};
    (void)bk_editor_do(&self->editor, &command);
}

static void world_check(world *self, const char *expected, uint32_t column) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
    const bk_selection selection = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(selection.place.column == column);
}

// An editor that goes gives back the anchors of its cursors and of the pairs that it closed.
static void leaving_gives_back_the_anchors(void) {
    world self;
    world_open(&self, "", 8);
    TEST_CHECK(self.document->anchors.count_used == 2);
    world_type(&self, "(");
    TEST_CHECK(self.editor.closed.count == 1);
    TEST_CHECK(self.document->anchors.count_used > 2);
    bk_editor_leave(&self.editor);
    TEST_CHECK(self.document->anchors.count_used == 0);
    TEST_CHECK(self.editor.closed.count == 0);
    TEST_CHECK(self.editor.anchors_count == 0);
    world_close(&self);
}

// A bracket closes, its close is typed over, and Backspace between the two takes both.
static void brackets_close_and_open(void) {
    world self;
    world_open(&self, "", 8);
    world_type(&self, "(");
    world_check(&self, "()", 1);
    TEST_CHECK(self.editor.closed.count == 1);
    world_type(&self, ")");
    world_check(&self, "()", 2);
    TEST_CHECK(self.editor.closed.count == 0);
    world_do(&self, BK_DO_LEFT);
    world_type(&self, ")");
    world_check(&self, "())", 2);
    world_select(&self, 0, 0);
    world_type(&self, "[");
    world_check(&self, "[())", 1);
    world_select(&self, 4, 4);
    world_type(&self, "[");
    world_check(&self, "[())[]", 5);
    world_do(&self, BK_DO_DELETE_LEFT);
    world_check(&self, "[())", 4);
    world_close(&self);
}

// What the editor did not close is not typed over nor deleted with its pair, unless the settings
// say always.
static void only_what_the_editor_closed(void) {
    world self;
    world_open(&self, "()", 8);
    world_select(&self, 1, 1);
    world_type(&self, ")");
    world_check(&self, "())", 2);
    world_select(&self, 1, 1);
    world_do(&self, BK_DO_DELETE_LEFT);
    world_check(&self, "))", 0);
    world_close(&self);
    world_open(&self, "()", 8);
    self.editor.settings.overtype_closed = BK_CLOSED_ALWAYS;
    self.editor.settings.delete_closed = BK_CLOSED_ALWAYS;
    world_select(&self, 1, 1);
    world_type(&self, ")");
    world_check(&self, "()", 2);
    world_select(&self, 1, 1);
    world_do(&self, BK_DO_DELETE_LEFT);
    world_check(&self, "", 0);
    world_close(&self);
}

// With room for two, the oldest group goes: its close is no longer typed over.
static void the_oldest_goes_first(void) {
    world self;
    world_open(&self, "", 2);
    world_type(&self, "(((");
    world_check(&self, "((()))", 3);
    TEST_CHECK(self.editor.closed.count == 2);
    world_type(&self, ")))");
    world_check(&self, "((())))", 6);
    world_close(&self);
}

// Typed over a selection, an open bracket or a quote surrounds it.
static void selections_get_surrounded(void) {
    world self;
    world_open(&self, "ab", 8);
    world_select(&self, 0, 2);
    world_type(&self, "\"");
    world_check(&self, "\"ab\"", 3);
    const bk_selection selection = bk_cursor_selection(&self.editor.cursors.cursors[0]);
    TEST_CHECK(selection.anchor.column == 1);
    self.editor.settings.surround = BK_SURROUND_NEVER;
    world_select(&self, 1, 3);
    world_type(&self, "(");
    world_check(&self, "\"(\"", 2);
    world_close(&self);
}

// On a line longer than the copy that the editor keeps, a bracket is a plain letter.
static void long_lines_close_nothing(void) {
    world self;
    world_open_with(&self, "abcdefghij", 8, 8);
    world_select(&self, 10, 10);
    world_type(&self, "(");
    world_check(&self, "abcdefghij(", 11);
    world_close(&self);
    world_open_with(&self, "abcdefgh", 8, 16);
    world_select(&self, 8, 8);
    world_type(&self, "(");
    world_check(&self, "abcdefgh()", 9);
    world_close(&self);
}

// A quote at the end of a line of JavaScript without tokens, so that all of it is plain code.
static void quote_check(const char *before, const char *separators, const char *expected) {
    world self;
    world_open_in(&self, blk_grammar_javascript(), before, 8, 128);
    self.editor.settings.word_separators = (bk_name){
        .text = (const uint8_t *)separators, .size = (uint32_t)strlen(separators)};
    const uint32_t place = (uint32_t)strlen(before);
    world_select(&self, place, place);
    world_type(&self, "\"");
    world_check(&self, expected, place + 1U);
    world_close(&self);
}

// `beforeText` of a pair, which no grammar of here has: a comment only closes at the start of a
// line. The pattern is of the first rule of Enter.
static void all_that_is_before_can_say_no(void) {
    static const char *const cases[][2] = {{"  /*", "  /** */"}, {"ab /*", "ab /**"}};
    for (uint32_t index = 0; index < 2U; index += 1) {
        world self;
        world_open_in(&self, blk_grammar_javascript(), cases[index][0], 8, 128);
        const bk_language *language = &self.languages->languages[0];
        for (uint32_t pair = 0; pair < language->pairs_count; pair += 1) {
            language->pairs[pair].before = language->enters[0].before;
        }
        const uint32_t place = (uint32_t)strlen(cases[index][0]);
        world_select(&self, place, place);
        world_type(&self, "*");
        world_check(&self, cases[index][1], place + 1U);
        world_close(&self);
    }
}

// The whole letter before a quote says if it is of a word.
static void a_quote_after_a_word_does_not_close(void) {
    quote_check("a", "=", "a\"");
    quote_check("=", "=", "=\"\"");
    quote_check("ab \xC3\xB1", "=", "ab \xC3\xB1\"");
    quote_check("ab \xC2\xAB", "=\xC2\xAB", "ab \xC2\xAB\"\"");
    quote_check("ab \xE4\xBD\xA0", "=\xC2\xAB", "ab \xE4\xBD\xA0\"");
    quote_check("ab \xF0\x9F\x98\x80", "=\xC2\xAB", "ab \xF0\x9F\x98\x80\"");
}

// Each remembered character is a closing letter of the text, after its pair, and the groups are
// within their room.
static void closed_check(const world *self) {
    const bk_closed *closed = &self->editor.closed;
    TEST_CHECK(closed->count <= closed->count_max);
    const bk_reader reader = bk_document_reader(self->document);
    for (uint32_t index = 0; index < closed->count; index += 1) {
        const bk_closed_one *one = &closed->ones[index];
        const bk_byte enclosing = bk_anchor_place(self->document, one->enclosing);
        const bk_byte character = bk_anchor_place(self->document, one->character);
        TEST_CHECK(enclosing.at < character.at);
        uint8_t letter = 0;
        TEST_CHECK(bk_reader_copy(&reader, character, &letter, 1) == 1);
        TEST_CHECK(strchr(")]}", letter) != NULL);
        if (index > 0) TEST_CHECK(closed->ones[index - 1U].group <= one->group);
    }
}

// Random keys: whatever they do, what the editor remembers stays true of the text.
static void what_is_closed_stays_true(void) {
    static const char *const keys[] = {"(", ")", "[", "]", "{", "}", "\"", "x", " "};
    test_random random = {.state = 5};
    for (uint32_t round = 0; round < 200U; round += 1) {
        world self;
        world_open(&self, "", 1U + test_random_next(&random) % 4U);
        for (uint32_t step = 0; step < 60U; step += 1) {
            const uint32_t pick = test_random_next(&random) % 13U;
            if (pick < 9U) {
                world_type(&self, keys[pick]);
            } else if (pick == 9U) {
                world_do(&self, BK_DO_DELETE_LEFT);
            } else if (pick == 10U) {
                world_do(&self, BK_DO_LEFT);
            } else if (pick == 11U) {
                world_do(&self, BK_DO_RIGHT);
            } else {
                world_do(&self, BK_DO_UNDO);
            }
            closed_check(&self);
        }
        world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(brackets_close_and_open),
        TEST_CASE(only_what_the_editor_closed),
        TEST_CASE(the_oldest_goes_first),
        TEST_CASE(selections_get_surrounded),
        TEST_CASE(long_lines_close_nothing),
        TEST_CASE(all_that_is_before_can_say_no),
        TEST_CASE(a_quote_after_a_word_does_not_close),
        TEST_CASE(what_is_closed_stays_true),
        TEST_CASE(leaving_gives_back_the_anchors),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
