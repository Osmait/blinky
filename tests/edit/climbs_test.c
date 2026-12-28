// What the cursors of a command remember of the lines above them, for the rules of indentation.
#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky_grammars.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/indent.h"
#include "edit/moves.h"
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

#define CURSORS_MAX 2000U
#define TEXT_MAX 16384U
#define LINES_MAX 24U
#define ROUNDS 200U

static app_memory languages_memory;

static bk_languages *languages_open(const blk_grammar *grammar) {
    const blk_allocator allocator = app_allocator(&languages_memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, &grammar, 1, &languages) == BK_OK);
    return languages;
}

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(
    world *self, const char *text, const bk_languages *languages, uint32_t cursors_max) {
    self->memory = (app_memory){.allocations = 0};
    const bk_document_options with = {.allocator = app_allocator(&self->memory),
        .limits = {.text_bytes_max = 1U << 20U,
            .undo_records_max = 2U * cursors_max,
            .edits_max = cursors_max,
            .anchors_max = 256},
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(bk_document_create(&with, &self->document) == BK_OK);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = cursors_max,
        .edits_max = cursors_max,
        .text_bytes_max = TEXT_MAX,
        .undo_groups_max = 8,
        .undo_selections_max = 2U * cursors_max,
        .line_bytes_max = 65536,
        .pattern_ways_max = 4096,
        .pattern_marks_words = 4096,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = cursors_max,
            .page_size = 2,
            .auto_indent = BK_LEVEL_FULL,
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
    bk_editor_language(&self->editor, languages, 0);
    self->editor.ask = (bk_tokens_ask){
        .tokens = &self->editor.tokens, .document = self->document, .is_without_tokens = true};
}

static void world_close(world *self) {
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bool names_are_same(bk_name one, bk_name other) {
    return one.size == other.size && (one.size == 0 || memcmp(one.text, other.text, one.size) == 0);
}

// Every rule that goes up, asked on one line with what is known of the lines above and without.
static void line_check(world *self, const bk_moves *with, uint32_t line) {
    bk_moves without = *with;
    without.climbs = NULL;
    bk_editor *editor = &self->editor;
    uint32_t widths[2] = {0, 0};
    bk_name rests[2];
    const bool is_good = bk_indent_good(editor, with, (bk_line){line}, &widths[0], &rests[0]);
    TEST_CHECK(bk_indent_good(editor, &without, (bk_line){line}, &widths[1], &rests[1]) == is_good);
    TEST_CHECK(widths[0] == widths[1]);
    TEST_CHECK(names_are_same(rests[0], rests[1]));

    const uint32_t bytes = bk_moves_line_bytes(with, (bk_line){line});
    for (uint32_t column = 0; column <= bytes; column += bytes == 0 ? 1U : bytes) {
        const bk_spot spot = {.line = {line}, .column = column};
        const bk_selection at = {.anchor = spot, .place = spot};
        const bk_indent_plan one = bk_indent_enter(editor, with, at, false);
        const bk_indent_plan other = bk_indent_enter(editor, &without, at, false);
        TEST_CHECK(one.width == other.width);
        TEST_CHECK(one.second == other.second);
        TEST_CHECK(one.bytes == other.bytes);
        TEST_CHECK(bk_spot_is_same(one.range.place, other.range.place));
        TEST_CHECK(names_are_same(one.rest, other.rest));
        static const char *const letters[] = {"d", "}", "{"};
        for (uint32_t letter = 0; letter < 3; letter += 1) {
            const bk_name typed = {.text = (const uint8_t *)letters[letter], .size = 1};
            bk_indent_typing typing[2] = {{.width = 0}, {.width = 0}};
            const bool is_new = bk_indent_typed(editor, with, at, typed, true, &typing[0]);
            TEST_CHECK(bk_indent_typed(editor, &without, at, typed, true, &typing[1]) == is_new);
            TEST_CHECK(typing[0].width == typing[1].width);
        }
    }
}

// What moving some lines asks, where only the lines above the ones that move are as in the text: a
// line up over the one before it, a line down, or what follows a line that went down.
static void moved_check(world *self, const bk_moves *with, uint32_t line, uint32_t last) {
    bk_moves without = *with;
    without.climbs = NULL;
    static const char *const texts[] = {"", "  ", "def d", "  end"};
    const char *own = texts[last % 4U];
    const bk_name text = {.text = (const uint8_t *)own, .size = (uint32_t)strlen(own)};
    const bk_indent_view views[] = {
        {.line = line, .source = last, .shifted_first = 1, .shifted_last = 0},
        {.line = line,
            .source = last,
            .text = text,
            .has_text = true,
            .shifted_first = line + 1U,
            .shifted_last = last},
    };
    for (uint32_t index = 0; index < 2U; index += 1) {
        for (uint32_t asked = line; asked <= last; asked += 1) {
            uint32_t counts[2] = {0, 0};
            const bk_indent_view *view = &views[index];
            const bool is_good = bk_indent_good_moved(
                &self->editor, with, view, self->editor.language, asked, &counts[0]);
            TEST_CHECK(bk_indent_good_moved(&self->editor, &without, view, self->editor.language,
                           asked, &counts[1]) == is_good);
            TEST_CHECK(counts[0] == counts[1]);
        }
    }
    TEST_CHECK(bk_indent_text_above(&self->editor, with, line) ==
               bk_indent_text_above(&self->editor, &without, line));
}

static void text_of_lines(
    char *text, const char *const *lines, uint32_t count, test_random *random, uint32_t size) {
    size_t at = 0;
    // Some texts have nearly nothing but the first lines, which say nothing.
    const uint32_t kinds = test_random_next(random) % 2U == 0 ? count : count / 2U;
    for (uint32_t line = 0; line < size; line += 1) {
        const char *chosen = lines[test_random_next(random) % kinds];
        const size_t bytes = strlen(chosen);
        if (line > 0) text[at++] = '\n';
        (void)memcpy(&text[at], chosen, bytes);
        at += bytes;
    }
    text[at] = '\0';
}

// In any text, and with the cursors in any order.
static void what_is_known_changes_no_answer(void) {
    static const char *const ruby[] = {"", "x = 1", "  ", "# a", "    y", "  en", "def a", "  end",
        "  if b", "else", "  def c", "end"};
    static const char *const script[] = {"", "a();", "  ", "// b", "  if (a)", "    for (;;)",
        "* c", "  else", "{", "  }", "if (a) {", "  b(["};
    bk_languages *of_ruby = languages_open(blk_grammar_ruby());
    bk_languages *of_script = languages_open(blk_grammar_typescript());
    test_random random = {.state = 364};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[LINES_MAX * 16U];
        const bool is_ruby = round % 2U == 0;
        const uint32_t size = 1U + (test_random_next(&random) % LINES_MAX);
        text_of_lines(text, is_ruby ? ruby : script, 12, &random, size);
        world self;
        world_open(&self, text, is_ruby ? of_ruby : of_script, 1);
        const bk_reader reader = bk_document_reader(self.document);
        bk_moves_climbs climbs = {.of = {{.from = 0}}};
        const bk_moves moves = {.reader = &reader, .tab_size = 4, .climbs = &climbs};
        const bool is_down = test_random_next(&random) % 2U == 0;
        for (uint32_t line = 0; line < size; line += 1) {
            const uint32_t first = is_down ? line : test_random_next(&random) % size;
            const uint32_t left = size - first;
            // The one that is asked first is not always the same: each leaves what the other reads.
            if (line % 2U == 0) line_check(&self, &moves, first);
            moved_check(&self, &moves, first, first + (test_random_next(&random) % left));
            if (line % 2U != 0) line_check(&self, &moves, first);
        }
        world_close(&self);
    }
    bk_languages_destroy(of_ruby);
    bk_languages_destroy(of_script);
}

// Nobody reads again a line that another cursor passed over. Here what is known is not true, and
// so it shows: the line of `def` in the middle would decide.
static void a_line_that_is_known_is_not_read_again(void) {
    bk_languages *of_ruby = languages_open(blk_grammar_ruby());
    world self;
    world_open(&self, "        x\ny = 1\ndef a\ny = 1\ny = 1\n\n", of_ruby, 1);
    const bk_reader reader = bk_document_reader(self.document);
    bk_moves_climbs climbs = {.of = {{.from = 0}}};
    const bk_moves moves = {.reader = &reader, .tab_size = 4, .climbs = &climbs};
    uint32_t width = 0;
    bk_name rest;
    TEST_CHECK(bk_indent_good(&self.editor, &moves, (bk_line){5}, &width, &rest));
    TEST_CHECK(width == 4);
    for (uint32_t index = 0; index < BK_MOVES_CLIMBS; index += 1) {
        climbs.of[index] = (bk_moves_climb){.from = 5, .stop = 1};
    }
    TEST_CHECK(bk_indent_good(&self.editor, &moves, (bk_line){5}, &width, &rest));
    TEST_CHECK(width == 8);
    world_close(&self);
    bk_languages_destroy(of_ruby);
}

// Tab on the blank lines of a file where nothing is indented. Each cursor read all the lines above
// it, and with some thousands that was minutes with the checks of this build (#364).
static void thousands_of_cursors_ask_the_same_lines_once(void) {
    bk_languages *of_ruby = languages_open(blk_grammar_ruby());
    static char text[(CURSORS_MAX * 7U) + 1U];
    static char after[(CURSORS_MAX * 11U) + 1U];
    static bk_selection selections[CURSORS_MAX];
    for (uint32_t index = 0; index < CURSORS_MAX; index += 1) {
        (void)memcpy(&text[(size_t)index * 7U], "x = 1\n\n", 8);
        (void)memcpy(&after[(size_t)index * 11U], "x = 1\n    \n", 12);
        const bk_spot spot = {.line = {(2U * index) + 1U}, .column = 0};
        selections[index] = (bk_selection){.anchor = spot, .place = spot};
    }
    static world self;
    world_open(&self, text, of_ruby, CURSORS_MAX);
    TEST_CHECK(bk_editor_select(&self.editor, selections, CURSORS_MAX).result == BK_OK);
    const bk_do command = {.kind = BK_DO_TAB};
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_OK);
    const bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, after);
    world_close(&self);
    bk_languages_destroy(of_ruby);
}

// A line below, and one above, with a cursor every 32 letters of a long line. Each cursor asked
// what Enter does at the end of the same line, and read all of it (#452).
static void thousands_of_cursors_ask_the_same_enter_once(void) {
    bk_languages *of_ruby = languages_open(blk_grammar_ruby());
    enum { LINE = CURSORS_MAX * 32 };
    static char text[(2 * LINE) + 8];
    static char after[(2 * LINE) + 8 + (CURSORS_MAX * 5)];
    static bk_selection selections[CURSORS_MAX];
    // The new lines have the blanks of the long one.
    (void)memset(text, 'x', sizeof(text) - 1U);
    (void)memset(text, ' ', 4);
    text[LINE] = '\n';
    for (uint32_t before = 0; before < 2; before += 1) {
        for (uint32_t index = 0; index < CURSORS_MAX; index += 1) {
            const bk_spot spot = {.line = {before}, .column = index * 32U};
            selections[index] = (bk_selection){.anchor = spot, .place = spot};
        }
        static world self;
        world_open(&self, text, of_ruby, CURSORS_MAX);
        TEST_CHECK(bk_editor_select(&self.editor, selections, CURSORS_MAX).result == BK_OK);
        const bk_do command = {.kind = before == 0 ? BK_DO_LINE_AFTER : BK_DO_LINE_BEFORE};
        TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_OK);
        size_t size = LINE;
        (void)memcpy(after, text, size);
        for (uint32_t index = 0; index < CURSORS_MAX; index += 1) {
            after[size] = '\n';
            (void)memset(&after[size + 1U], ' ', 4);
            size += 5;
        }
        (void)memcpy(&after[size], &text[LINE], sizeof(text) - LINE);
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, after);
        world_close(&self);
    }
    bk_languages_destroy(of_ruby);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_known_changes_no_answer),
        TEST_CASE(a_line_that_is_known_is_not_read_again),
        TEST_CASE(thousands_of_cursors_ask_the_same_lines_once),
        TEST_CASE(thousands_of_cursors_ask_the_same_enter_once),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
