#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 512U
#define LINES_MAX 8U
#define CURSORS_MAX 5U
#define ROUNDS 3000U

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(world *self, const char *text, uint32_t edits_max) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = edits_max,
        .text_bytes_max = 64,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 64,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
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

// The model: lines of plain text, which lose their spaces and tabs at the end, but not the ones
// before the last cursor of a line when the cursors count. A cursor at the end keeps them all.
typedef struct model {
    char lines[LINES_MAX][TEXT_MAX];
    uint32_t count;
} model;

static void model_split(model *self, const char *text) {
    self->count = 0;
    uint32_t size = 0;
    for (const char *at = text;; at += 1) {
        if (*at == '\n' || *at == '\0') {
            self->lines[self->count][size] = '\0';
            self->count += 1;
            size = 0;
            if (*at == '\0') return;
            continue;
        }
        self->lines[self->count][size] = *at;
        size += 1;
    }
}

static void model_trim(model *self, const bk_spot *places, uint32_t count, bool is_auto_save) {
    for (uint32_t line = 0; line < self->count; line += 1) {
        char *text = self->lines[line];
        const uint32_t size = (uint32_t)strlen(text);
        bool has_cursor = false;
        uint32_t from = 0;
        for (uint32_t index = 0; is_auto_save && index < count; index += 1) {
            if (places[index].line.at != line) continue;
            if (!has_cursor || places[index].column > from) from = places[index].column;
            has_cursor = true;
        }
        if (has_cursor && from == size) continue;
        uint32_t kept = size;
        while (kept > 0 && (text[kept - 1U] == ' ' || text[kept - 1U] == '\t')) kept -= 1;
        if (kept == size) continue;
        text[kept > from ? kept : from] = '\0';
    }
}

// `piece` after `text`, which has room for TEXT_MAX bytes and its end.
static void text_append(char *text, const char *piece) {
    const size_t size = strlen(text);
    const size_t more = strlen(piece);
    TEST_CHECK(size + more < TEXT_MAX);
    (void)memcpy(&text[size], piece, more + 1U);
}

static void model_text(const model *self, char *text) {
    text[0] = '\0';
    for (uint32_t line = 0; line < self->count; line += 1) {
        if (line > 0) text_append(text, "\n");
        text_append(text, self->lines[line]);
    }
}

// Lines with blanks, letters of two bytes and blanks that are not spaces nor tabs, and cursors
// on them, often at their ends.
static void the_text_is_the_model(void) {
    static const char *const pieces[] = {
        "a", " ", "  ", "\t", " \t", "\xC3\xA9", "\xC2\xA0", "b c"};
    test_random random = {.state = 5};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        static model expected;
        static char text[TEXT_MAX];
        text[0] = '\0';
        const uint32_t lines = 1U + test_random_next(&random) % LINES_MAX;
        for (uint32_t line = 0; line < lines; line += 1) {
            if (line > 0) text_append(text, "\n");
            for (uint32_t size = test_random_next(&random) % 5U; size > 0; size -= 1) {
                text_append(text, pieces[test_random_next(&random) % 8U]);
            }
        }
        model_split(&expected, text);
        world self;
        world_open(&self, text, LINES_MAX);
        bk_selection selections[CURSORS_MAX];
        bk_spot places[CURSORS_MAX];
        const uint32_t count = 1U + test_random_next(&random) % CURSORS_MAX;
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t line = test_random_next(&random) % lines;
            const uint32_t size = (uint32_t)strlen(expected.lines[line]);
            uint32_t column = test_random_next(&random) % 2U == 0
                                  ? size
                                  : test_random_next(&random) % (size + 1U);
            // Between letters.
            while (column > 0 && ((uint8_t)expected.lines[line][column] & 0xC0U) == 0x80U)
                column -= 1;
            places[index] = (bk_spot){.line = {line}, .column = column};
            selections[index] = (bk_selection){.anchor = places[index], .place = places[index]};
        }
        (void)bk_editor_select(&self.editor, selections, count);
        const uint32_t kept = bk_editor_selections(&self.editor, selections, CURSORS_MAX);
        for (uint32_t index = 0; index < kept; index += 1) places[index] = selections[index].place;
        const bool is_auto_save = test_random_next(&random) % 2U == 0;
        const bk_do command = {.kind = BK_DO_TRIM_WHITESPACE, .is_auto_save = is_auto_save};
        const bk_result result = bk_editor_do(&self.editor, &command).result;
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        model_trim(&expected, places, kept, is_auto_save);
        static char wanted[TEXT_MAX];
        model_text(&expected, wanted);
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, wanted);
        TEST_CHECK((result == BK_OK) == (strcmp(text, wanted) != 0));
        world_close(&self);
    }
}

// `remove trailing whitespace`: the columns of the cursors are of Monaco, from one.
static void the_lines_of_monaco(void) {
    static const char lines[] =
        "some text\t\nsome more text\n\t  \neven more text  \nand some mixed\t   \t";
    static const struct {
        const char *text;
        const char *expected;
        uint32_t cursors[CURSORS_MAX][2];
        uint32_t count; // Zero for a trim that is not of a save.
    } rows[] = {
        {.text = "", .expected = ""},
        {.text = "text", .expected = "text"},
        {.text = "text   ", .expected = "text"},
        {.text = "text\t   ", .expected = "text"},
        {.text = "\t   ", .expected = ""},
        {.text = "text\t", .expected = "text"},
        {.text = lines, .expected = "some text\nsome more text\n\neven more text\nand some mixed"},
        {.text = "text   ", .expected = "text", .cursors = {{1, 1}, {1, 2}, {1, 3}}, .count = 3},
        {.text = "text   ", .expected = "text", .cursors = {{1, 1}, {1, 5}}, .count = 2},
        {.text = "text   ", .expected = "text ", .cursors = {{1, 1}, {1, 5}, {1, 6}}, .count = 3},
        {.text = lines,
            .expected = "some text\t\nsome more text\n\t\neven more text\nand some mixed",
            .cursors = {{1, 11}, {3, 2}, {5, 1}, {4, 1}, {5, 10}},
            .count = 5},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        world self;
        world_open(&self, rows[row].text, LINES_MAX);
        bk_selection selections[CURSORS_MAX];
        for (uint32_t index = 0; index < rows[row].count; index += 1) {
            const bk_spot place = {.line = {rows[row].cursors[index][0] - 1U},
                .column = rows[row].cursors[index][1] - 1U};
            selections[index] = (bk_selection){.anchor = place, .place = place};
        }
        if (rows[row].count > 0) {
            (void)bk_editor_select(&self.editor, selections, rows[row].count);
        }
        const bk_do command = {.kind = BK_DO_TRIM_WHITESPACE, .is_auto_save = rows[row].count > 0};
        (void)bk_editor_do(&self.editor, &command);
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, rows[row].expected);
        world_close(&self);
    }
}

// Tokens that the app gives: the line L has the ones from `first[L]`.
typedef struct colours {
    bk_token tokens[LINES_MAX * 2U];
    uint32_t first[LINES_MAX + 1U];
    uint32_t lines;
} colours;

static void colours_line(colours *self) {
    TEST_CHECK(self->lines < LINES_MAX);
    self->first[self->lines + 1U] = self->first[self->lines];
    self->lines += 1;
}

// A token of the last line.
static void colours_token(colours *self, uint32_t start, bk_code_kind kind) {
    const uint32_t at = self->first[self->lines];
    TEST_CHECK(at < LINES_MAX * 2U);
    self->tokens[at] = (bk_token){.start = start, .language = BK_INDEX_NONE, .kind = kind};
    self->first[self->lines] = at + 1U;
}

static void colours_give(const colours *self, world *to) {
    to->editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = to->document->version,
        .tokens = self->tokens,
        .line_first = self->first,
        .lines_count = self->lines};
}

// `skips strings and regex if configured`.
static void strings_keep_their_blanks(void) {
    static const char text[] = "const a = `  \n  a string  \n`;  ";
    world self;
    world_open(&self, text, LINES_MAX);
    colours all = {.lines = 0};
    colours_line(&all);
    colours_token(&all, 0, BK_CODE_PLAIN);
    colours_token(&all, 10, BK_CODE_STRING);
    colours_line(&all);
    colours_token(&all, 0, BK_CODE_STRING);
    colours_line(&all);
    colours_token(&all, 0, BK_CODE_STRING);
    colours_token(&all, 1, BK_CODE_PLAIN);
    colours_give(&all, &self);
    const bk_do command = {.kind = BK_DO_TRIM_WHITESPACE, .is_keeping_strings = true};
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_OK);
    const bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, "const a = `  \n  a string  \n`;");
    world_close(&self);
}

// Lines with tokens by chance, some of them not coloured yet: the command asks for the first one
// that it needs and changes nothing, or goes without it and leaves its blanks.
static void strings_are_the_ones_of_the_tokens(void) {
    static const char *const pieces[] = {"a", " ", "  ", "\t", " \t", "\xC3\xA9", "b", "c "};
    test_random random = {.state = 11};
    uint32_t needs = 0;
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        colours all = {.lines = 0};
        char text[TEXT_MAX] = "";
        char wanted[TEXT_MAX] = "";
        uint32_t need = BK_INDEX_NONE;
        const uint32_t lines = 1U + test_random_next(&random) % LINES_MAX;
        for (uint32_t line = 0; line < lines; line += 1) {
            char one[TEXT_MAX] = "";
            for (uint32_t size = test_random_next(&random) % 5U; size > 0; size -= 1) {
                text_append(one, pieces[test_random_next(&random) % 8U]);
            }
            const uint32_t size = (uint32_t)strlen(one);
            uint32_t kept = size;
            while (kept > 0 && (one[kept - 1U] == ' ' || one[kept - 1U] == '\t')) kept -= 1;
            const bool is_ready = test_random_next(&random) % 6U != 0;
            const bk_code_kind kinds[2] = {(bk_code_kind)(test_random_next(&random) % 4U),
                (bk_code_kind)(test_random_next(&random) % 4U)};
            const uint32_t second = 1U + test_random_next(&random) % 8U;
            colours_line(&all);
            if (is_ready) colours_token(&all, 0, kinds[0]);
            if (is_ready) colours_token(&all, second, kinds[1]);
            // Monaco looks one letter past the first blank.
            const bk_code_kind kind = kept + 1U < second ? kinds[0] : kinds[1];
            const bool is_kept = !is_ready || kind == BK_CODE_STRING || kind == BK_CODE_REGEX;
            if (kept < size && !is_ready && need == BK_INDEX_NONE) need = line;
            if (line > 0) text_append(text, "\n");
            text_append(text, one);
            if (!is_kept) one[kept] = '\0';
            if (line > 0) text_append(wanted, "\n");
            text_append(wanted, one);
        }
        world self;
        world_open(&self, text, LINES_MAX);
        colours_give(&all, &self);
        bk_do command = {.kind = BK_DO_TRIM_WHITESPACE, .is_keeping_strings = true};
        bk_done done = bk_editor_do(&self.editor, &command);
        if (need != BK_INDEX_NONE) {
            needs += 1;
            TEST_CHECK(done.result == BK_NEEDS_TOKENS);
            TEST_CHECK(done.need.line == need);
            const bk_reader reader = bk_document_reader(self.document);
            app_text_check(&reader, text);
            command.is_without_tokens = true;
            done = bk_editor_do(&self.editor, &command);
        }
        TEST_CHECK(done.result == (strcmp(text, wanted) == 0 ? BK_NOTHING_TO_DO : BK_OK));
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, wanted);
        world_close(&self);
    }
    TEST_CHECK(needs > ROUNDS / 10U);
}

// More lines to trim than edits of one command: nothing changes.
static void too_many_lines_are_a_limit(void) {
    world self;
    world_open(&self, "a \nb \nc \nd", 2);
    const bk_do command = {.kind = BK_DO_TRIM_WHITESPACE};
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_LIMIT_REACHED);
    const bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, "a \nb \nc \nd");
    world_close(&self);
}

// Separators of lines and paragraphs go, also where chunks of the text meet, and the letters that
// start as they do stay.
static void unusual_breaks_go(void) {
    static const char *const pieces[] = {
        "a", "\n", "\xE2\x80\xA8", "\xE2\x80\xA9", "\xE2\x80\xA7", "\xE2\x82\xA8", "\xC3\xA9"};
    test_random random = {.state = 9};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[TEXT_MAX] = "";
        char wanted[TEXT_MAX] = "";
        uint32_t breaks = 0;
        for (uint32_t count = test_random_next(&random) % 40U; count > 0; count -= 1) {
            const uint32_t kind = test_random_next(&random) % 7U;
            text_append(text, pieces[kind]);
            const bool is_unusual = kind == 2 || kind == 3;
            if (is_unusual) breaks += 1;
            if (!is_unusual) text_append(wanted, pieces[kind]);
        }
        world self;
        world_open(&self, text, 8);
        const bk_do command = {.kind = BK_DO_UNUSUAL_BREAKS};
        const bk_result result = bk_editor_do(&self.editor, &command).result;
        const bk_reader reader = bk_document_reader(self.document);
        if (breaks > 8U) {
            TEST_CHECK(result == BK_LIMIT_REACHED);
            app_text_check(&reader, text);
        } else {
            TEST_CHECK(result == (breaks == 0 ? BK_NOTHING_TO_DO : BK_OK));
            app_text_check(&reader, wanted);
        }
        world_close(&self);
    }
}

static void a_final_break_keeps_the_selection(void) {
    world self;
    world_open(&self, "a\nbc", 8);
    // At the end of the text, an empty selection stays before the line break.
    const bk_selection end = {.anchor = {{1}, 2}, .place = {{1}, 2}};
    (void)bk_editor_select(&self.editor, &end, 1);
    const bk_do command = {.kind = BK_DO_FINAL_BREAK};
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_OK);
    bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, "a\nbc\n");
    bk_selection after = {0};
    TEST_CHECK(bk_editor_selections(&self.editor, &after, 1) == 1);
    TEST_CHECK(bk_spot_is_same(after.place, end.place));
    // Another one, although there is one: Monaco does not look.
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_OK);
    reader = bk_document_reader(self.document);
    app_text_check(&reader, "a\nbc\n\n");
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_text_is_the_model),
        TEST_CASE(the_lines_of_monaco),
        TEST_CASE(strings_keep_their_blanks),
        TEST_CASE(strings_are_the_ones_of_the_tokens),
        TEST_CASE(too_many_lines_are_a_limit),
        TEST_CASE(unusual_breaks_go),
        TEST_CASE(a_final_break_keeps_the_selection),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
