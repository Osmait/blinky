#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 512U
#define LINES_MAX 6U
#define ROUNDS 2000U

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

// The languages of every test, made once: making them takes longer than a test.
static app_memory languages_memory;
static bk_languages *languages;

static bk_languages *languages_of_tests(void) {
    if (languages != NULL) return languages;
    const blk_grammar *grammars[] = {blk_grammar_c(), blk_grammar_html()};
    const blk_allocator allocator = app_allocator(&languages_memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 2, &languages) == BK_OK);
    return languages;
}

// An editor of C, which has marks of lines and of blocks, or of HTML, which only has blocks, or of
// no language with `language` NULL.
static void world_open(world *self, const char *text, const char *language, uint32_t line_max) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 32,
        .text_bytes_max = 64,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = line_max,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .is_comment_spaced = true,
            .is_comment_skipping_blank = true}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    if (language == NULL) return;
    const bk_name name = {.text = (const uint8_t *)language, .size = (uint32_t)strlen(language)};
    bk_languages *all = languages_of_tests();
    bk_editor_language(&self->editor, all, bk_languages_find(all, name));
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_selection between(uint32_t anchor_line, uint32_t anchor, uint32_t line, uint32_t place) {
    return (bk_selection){.anchor = {.line = {anchor_line}, .column = anchor},
        .place = {.line = {line}, .column = place}};
}

static bk_result world_do(world *self, bk_selection selection, bk_do_kind kind) {
    (void)bk_editor_select(&self->editor, &selection, 1);
    const bk_do command = {.kind = kind, .comment_way = BK_COMMENT_TOGGLE};
    return bk_editor_do(&self->editor, &command).result;
}

static void selection_check(const world *self, bk_selection wanted) {
    const bk_selection have = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(bk_spot_is_same(have.anchor, wanted.anchor));
    TEST_CHECK(bk_spot_is_same(have.place, wanted.place));
}

// The marks go at the column of the least indented line, and the same action takes them away.
static void line_comments_come_and_go(void) {
    world wide;
    world_open(&wide, "int a;\n\n  int b;", "c", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 2, 8), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "// int a;\n\n//   int b;");
    TEST_CHECK(world_do(&wide, between(0, 0, 2, 11), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "int a;\n\n  int b;");
    world_close(&wide);
}

// Marks of blocks go around a selection and stay out of it, and go again.
static void block_comments_come_and_go(void) {
    world wide;
    world_open(&wide, "abc", "c", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 1, 0, 2), BK_DO_BLOCK_COMMENT) == BK_OK);
    app_text_check(&reader, "a/* b */c");
    selection_check(&wide, between(0, 4, 0, 5));
    TEST_CHECK(world_do(&wide, between(0, 4, 0, 5), BK_DO_BLOCK_COMMENT) == BK_OK);
    app_text_check(&reader, "abc");
    selection_check(&wide, between(0, 1, 0, 2));
    // An empty selection gets both marks, and the cursor goes between them.
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_BLOCK_COMMENT) == BK_OK);
    app_text_check(&reader, "abc/*  */");
    selection_check(&wide, between(0, 6, 0, 6));
    world_close(&wide);
}

// A language without line comments takes the line in a block, and without a language nothing
// changes.
static void without_marks_of_lines(void) {
    world wide;
    world_open(&wide, "  x", "html", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "  <!-- x -->");
    world_close(&wide);
    world_open(&wide, "  x", NULL, 64);
    const bk_reader plain = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_LINE_COMMENT) == BK_NOTHING_TO_DO);
    TEST_CHECK(world_do(&wide, between(0, 3, 0, 3), BK_DO_BLOCK_COMMENT) == BK_NOTHING_TO_DO);
    app_text_check(&plain, "  x");
    world_close(&wide);
}

// Marks of blocks are looked for in whole lines, so a line longer than `line_bytes_max` changes
// nothing.
static void a_long_line_is_a_limit(void) {
    world wide;
    world_open(&wide, "0123456789 0123456789", "html", 16);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 0, 3), BK_DO_LINE_COMMENT) == BK_LIMIT_REACHED);
    TEST_CHECK(world_do(&wide, between(0, 0, 0, 3), BK_DO_BLOCK_COMMENT) == BK_LIMIT_REACHED);
    app_text_check(&reader, "0123456789 0123456789");
    world_close(&wide);
}

// Random lines without marks: a comment of all of them, and another, leave them as they were, and
// so does undo.
static void two_toggles_change_nothing(void) {
    static const char *const pieces[] = {"a", "b c", " ", "\t", "  ", "x;"};
    uint32_t state = 7;
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[TEXT_MAX] = "";
        size_t size = 0;
        state = (state * 1103515245U) + 12345U;
        const uint32_t lines = 1U + ((state >> 8U) % LINES_MAX);
        for (uint32_t line = 0; line < lines; line += 1) {
            if (line > 0) text[size++] = '\n';
            state = (state * 1103515245U) + 12345U;
            for (uint32_t count = (state >> 8U) % 4U; count > 0; count -= 1) {
                state = (state * 1103515245U) + 12345U;
                const char *piece = pieces[(state >> 8U) % 6U];
                const size_t bytes = strlen(piece);
                if (size + bytes + 2U > TEXT_MAX) abort();
                (void)memcpy(&text[size], piece, bytes);
                size += bytes;
            }
        }
        text[size] = '\0';
        world wide;
        world_open(&wide, text, "c", 64);
        const bk_reader reader = bk_document_reader(wide.document);
        const char *last = strrchr(text, '\n');
        const size_t last_bytes = last == NULL ? size : size - (size_t)(last - text) - 1U;
        const bk_selection all = between(0, 0, lines - 1U, (uint32_t)last_bytes);
        TEST_CHECK(world_do(&wide, all, BK_DO_LINE_COMMENT) == BK_OK);
        TEST_CHECK(world_do(&wide, all, BK_DO_LINE_COMMENT) == BK_OK);
        app_text_check(&reader, text);
        const bk_do undo = {.kind = BK_DO_UNDO};
        (void)bk_editor_do(&wide.editor, &undo);
        (void)bk_editor_do(&wide.editor, &undo);
        app_text_check(&reader, text);
        world_close(&wide);
    }
}

// `_normalizeInsertionPoint`: the column of the mark in each line, which starts at the first text
// of it, or at its end if it is blank, and goes back to the least visible column of all of them.
static void the_marks_of_lines_are_aligned(void) {
    static const struct {
        const char *text;
        uint32_t tab_size;
        uint32_t columns[5];
    } rows[] = {
        {"  XX\n    YY\n", 4, {0, 0}},
        {"\t\t\tXX\n    \tYY\n        ZZ\n\t\tTT\n", 4, {2, 5, 8, 2}},
        {"\t\t\t   XX\n    \t\t\t\tYY\n        ZZ\n\t\t    TT\n", 4, {2, 5, 8, 2}},
        {"\t\t\n\t\t\t\n\t\t\t\t\n\t\t\t\n", 4, {2, 2, 2, 2}},
        {"\t\t\n\t\t\t\n\t\t\t\t\n\t\t\t\n    \n", 2, {2, 2, 2, 2, 4}},
        {"\t\t\n\t\t\t\n\t\t\t\t\n\t\t\t\n    \n", 4, {1, 1, 1, 1, 4}},
        {" \t\n  \t\n   \t\n    \n\t\n", 4, {2, 3, 4, 4, 1}},
        {" \t\t\n  \t\t\n   \t\t\n    \t\n\t\n", 4, {2, 3, 4, 4, 1}},
        {"\t\n    \n", 4, {1, 4}},
        {"\t\n   \n", 4, {0, 0}},
        {"\t\n  \n", 4, {0, 0}},
        {"\t\n \n", 4, {0, 0}},
        {"\t\n\n", 4, {0, 0}},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        world wide;
        world_open(&wide, rows[row].text, "c", 64);
        wide.editor.settings.tab_size = rows[row].tab_size;
        wide.editor.settings.indent_size = rows[row].tab_size;
        wide.editor.settings.is_comment_spaced = false;
        wide.editor.settings.is_comment_skipping_blank = false;
        char wanted[TEXT_MAX];
        uint32_t size = 0;
        uint32_t line = 0;
        uint32_t column = 0;
        for (const char *at = rows[row].text; *at != '\0'; at += 1) {
            if (column == rows[row].columns[line]) {
                wanted[size] = '/';
                wanted[size + 1U] = '/';
                size += 2U;
            }
            wanted[size] = *at;
            size += 1U;
            column += 1U;
            if (*at == '\n') {
                line += 1U;
                column = 0;
            }
            if (*at == '\n' && at[1] == '\0') break;
        }
        wanted[size] = '\0';
        TEST_CHECK(world_do(&wide, between(0, 0, line, 0), BK_DO_LINE_COMMENT) == BK_OK);
        const bk_reader reader = bk_document_reader(wide.document);
        app_text_check(&reader, wanted);
        world_close(&wide);
    }
}

// `_analyzeLines`: blank lines say nothing, and the marks go only if every other line has one.
static void lines_with_marks_and_without(void) {
    world wide;
    world_open(&wide, "\t\t\n    \n    c\n\t\td", "c", 64);
    const bk_reader reader = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 3, 3), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&reader, "\t\t\n    \n    // c\n\t// \td");
    world_close(&wide);
    world_open(&wide, "\t\t\n    // \n    // c\n\t\t//d", "c", 64);
    const bk_reader marked = bk_document_reader(wide.document);
    TEST_CHECK(world_do(&wide, between(0, 0, 3, 5), BK_DO_LINE_COMMENT) == BK_OK);
    app_text_check(&marked, "\t\t\n    \n    c\n\t\td");
    world_close(&wide);
}

// Between the marks of `/* */`, Monaco counts the one space for both, and one unit more goes at
// each side. Here it is a whole letter, or none when half of it would go at the end.
static void a_space_of_both_marks(void) {
    static const struct {
        const char *text;
        uint32_t place;
        const char *left;
    } rows[] = {
        {"a/* */b", 3, " "},
        {"\xC3\xA9/* */\xC3\xB1", 4, " "},
        {"x\xF0\x9F\x98\x80/* */\xF0\x9F\x98\x80y", 7, "x \xF0\x9F\x98\x80y"},
        {"/* */", 2, " "},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        world wide;
        world_open(&wide, rows[row].text, "c", 64);
        const bk_selection place = between(0, rows[row].place, 0, rows[row].place);
        TEST_CHECK(world_do(&wide, place, BK_DO_BLOCK_COMMENT) == BK_OK);
        const bk_reader reader = bk_document_reader(wide.document);
        app_text_check(&reader, rows[row].left);
        world_close(&wide);
    }
}

// The model: `BlockCommentCommand` for each selection alone, as Monaco writes it, with every search
// from the start of its line ----------------------------------------------------------------------

#define PIECES_MAX 14U
#define SELECTIONS_MAX 4U

typedef struct change {
    uint32_t from; // Bytes of the text.
    uint32_t to;
    const char *text;
    uint32_t cursor;
} change;

typedef struct model {
    char text[TEXT_MAX];
    uint32_t places[PIECES_MAX + 1U]; // Where each piece starts, and the end.
    uint32_t count;
    change changes[2U * SELECTIONS_MAX];
    uint32_t changes_count;
} model;

static uint32_t model_line(const model *self, uint32_t place) {
    uint32_t start = place;
    while (start > 0 && self->text[start - 1U] != '\n') start -= 1U;
    return start;
}

static uint32_t model_units(const model *self, uint32_t from, uint32_t to) {
    uint32_t units = 0;
    for (uint32_t at = from; at < to; at += 1) {
        const uint8_t byte = (uint8_t)self->text[at];
        if ((byte & 0xC0U) != 0x80U) units += byte >= 0xF0U ? 2U : 1U;
    }
    return units;
}

static bool model_is(const model *self, uint32_t at, const char *mark) {
    return strncmp(&self->text[at], mark, strlen(mark)) == 0;
}

static bool model_has_close(const model *self, uint32_t a, uint32_t b) {
    const uint32_t low = a < b ? a : b;
    const uint32_t high = a < b ? b : a;
    for (uint32_t at = low; at + 2U <= high; at += 1) {
        if (model_is(self, at, "*/")) return true;
    }
    return false;
}

static void model_change(
    model *self, uint32_t cursor, uint32_t from, uint32_t to, const char *text) {
    self->changes[self->changes_count++] = (change){from, to, text, cursor};
}

static void model_comment(model *self, uint32_t cursor, uint32_t first, uint32_t last) {
    const uint32_t first_line = model_line(self, first);
    const uint32_t last_line = model_line(self, last);
    const uint32_t none = UINT32_MAX;
    const uint32_t first_end = first_line + (uint32_t)strcspn(&self->text[first_line], "\n");
    const uint32_t last_end = last_line + (uint32_t)strcspn(&self->text[last_line], "\n");
    uint32_t open = none;
    for (uint32_t at = first_line; at < first_end; at += 1) {
        const bool is_up_to = model_units(self, first_line, at) <=
                              model_units(self, first_line, first) + 2U;
        if (is_up_to && model_is(self, at, "/*")) open = at;
    }
    uint32_t close = none;
    for (uint32_t at = last_end; at > last_line; at -= 1) {
        const bool is_from = model_units(self, last_line, at - 1U) + 2U >=
                             model_units(self, last_line, last);
        if (is_from && model_is(self, at - 1U, "*/")) close = at - 1U;
    }
    bool has_both = open != none && close != none;
    if (has_both && first_line == last_line) has_both = !model_has_close(self, open + 2U, close);
    if (has_both && first_line != last_line) {
        has_both = !model_has_close(self, open + 2U, first_end) &&
                   !model_has_close(self, last_line, close);
    }
    if (!has_both && first == last) model_change(self, cursor, first, first, "/*  */");
    if (!has_both && first != last) {
        model_change(self, cursor, first, first, "/* ");
        model_change(self, cursor, last, last, " */");
    }
    if (!has_both) return;
    const uint32_t inside = open + (self->text[open + 2U] == ' ' ? 3U : 2U);
    const bool is_spaced = close > last_line && self->text[close - 1U] == ' ';
    model_change(self, cursor, open, inside, "");
    model_change(self, cursor, is_spaced ? close - 1U : close, close + 2U, "");
}

// Whether no change is over another one, which would make one of them lose. Leaves them in order.
static bool model_is_plain(model *self) {
    for (uint32_t at = 1; at < self->changes_count; at += 1) {
        for (uint32_t back = at; back > 0; back -= 1) {
            const change after = self->changes[back];
            if (self->changes[back - 1U].from <= after.from) break;
            self->changes[back] = self->changes[back - 1U];
            self->changes[back - 1U] = after;
        }
    }
    for (uint32_t at = 1; at < self->changes_count; at += 1) {
        if (self->changes[at - 1U].to >= self->changes[at].from) return false;
    }
    return true;
}

static void model_random(model *self, uint32_t *state) {
    static const char *const pieces[] = {
        "a", "/*", "*/", " ", "\xC3\xA9", "\xF0\x9F\x98\x80", "\n", "/", "*", "bc"};
    *self = (model){.count = 0};
    uint32_t size = 0;
    for (uint32_t index = 0; index < PIECES_MAX; index += 1) {
        *state = (*state * 1103515245U) + 12345U;
        const char *piece = pieces[(*state >> 8U) % 10U];
        self->places[self->count++] = size;
        (void)memcpy(&self->text[size], piece, strlen(piece) + 1U);
        size += (uint32_t)strlen(piece);
    }
    self->places[self->count++] = size;
}

static bk_spot model_spot(const model *self, uint32_t place) {
    bk_spot spot = {.line = {0}, .column = place - model_line(self, place)};
    for (uint32_t at = 0; at < place; at += 1) spot.line.at += self->text[at] == '\n' ? 1U : 0U;
    return spot;
}

static uint32_t model_add(char *to, uint32_t size, const char *text, uint32_t bytes) {
    TEST_CHECK(size + bytes < 2U * TEXT_MAX);
    (void)memcpy(&to[size], text, bytes);
    to[size + bytes] = '\0';
    return size + bytes;
}

static void model_check(const model *self, const world *wide) {
    char expected[2U * TEXT_MAX] = "";
    uint32_t size = 0;
    uint32_t from = 0;
    for (uint32_t at = 0; at < self->changes_count; at += 1) {
        const change *next = &self->changes[at];
        size = model_add(expected, size, &self->text[from], next->from - from);
        size = model_add(expected, size, next->text, (uint32_t)strlen(next->text));
        from = next->to;
    }
    (void)model_add(expected, size, &self->text[from], (uint32_t)strlen(&self->text[from]));
    const bk_reader reader = bk_document_reader(wide->document);
    app_text_check(&reader, expected);
}

// Selections in one line or in several, in any order: what one finds in a line serves the others,
// and each one does what it does alone.
static void selections_that_share_a_line(void) {
    uint32_t state = 11;
    uint32_t checked = 0;
    for (uint32_t round = 0; round < 3000U; round += 1) {
        model self;
        model_random(&self, &state);
        bk_selection selections[SELECTIONS_MAX];
        uint32_t at = 0;
        uint32_t count = 0;
        while (count < SELECTIONS_MAX && at < self.count) {
            state = (state * 1103515245U) + 12345U;
            const uint32_t first = at + ((state >> 8U) % 3U);
            const uint32_t last = first + ((state >> 12U) % 3U);
            if (last >= self.count) break;
            model_comment(&self, count, self.places[first], self.places[last]);
            const bk_selection selection = {.anchor = model_spot(&self, self.places[first]),
                .place = model_spot(&self, self.places[last])};
            // The last one goes first in half of the rounds, and in the others the text says it.
            for (uint32_t to = count; to > 0 && round % 2U == 0; to -= 1)
                selections[to] = selections[to - 1U];
            selections[round % 2U == 0 ? 0 : count] = selection;
            count += 1;
            at = last + 1U;
        }
        if (count == 0 || !model_is_plain(&self)) continue;
        world wide;
        world_open(&wide, self.text, "c", 64);
        (void)bk_editor_select(&wide.editor, selections, count);
        const bk_do command = {.kind = BK_DO_BLOCK_COMMENT};
        TEST_CHECK(bk_editor_do(&wide.editor, &command).result == BK_OK);
        model_check(&self, &wide);
        world_close(&wide);
        checked += count > 1U ? 1U : 0U;
    }
    TEST_CHECK(checked > 500U);
}

// Line comments of several selections -------------------------------------------------------------

// Lines of letters and blanks, and up to four selections from the first one to the last. With
// `is_over` one may start inside of the one before.
static uint32_t shared_random(
    test_random *random, bool is_over, char *text, uint32_t places[4][2]) {
    const uint32_t size = test_random_next(random) % 20U;
    for (uint32_t at = 0; at < size; at += 1) text[at] = "ab \n\n"[test_random_next(random) % 5U];
    text[size] = '\0';
    uint32_t count = 0;
    uint32_t at = test_random_next(random) % 3U;
    while (count == 0 || (at <= size && count < SELECTIONS_MAX)) {
        if (at > size) at = size;
        uint32_t end = at;
        if (test_random_next(random) % 2U == 0) end += 1U + (test_random_next(random) % 7U);
        if (end > size) end = size;
        places[count][0] = at;
        places[count][1] = end;
        count += 1U;
        at = (is_over ? at : end) + 1U + (test_random_next(random) % 4U);
    }
    return count;
}

// Whether some selection takes the line. The one where a selection only ends,
// before its first letter, is not of it.
static bool shared_is_taken(
    const char *text, uint32_t start, const uint32_t places[4][2], uint32_t count) {
    const uint32_t end = start + (uint32_t)strcspn(&text[start], "\n");
    for (uint32_t at = 0; at < count; at += 1) {
        const bool is_empty = places[at][0] == places[at][1];
        const bool is_on_it = places[at][0] <= end && places[at][1] >= start;
        const bool is_only_end = !is_empty && places[at][1] == start;
        if (is_on_it && !is_only_end) return true;
    }
    return false;
}

static uint32_t shared_marks(const char *line) {
    uint32_t marks = 0;
    for (; *line != '\0' && *line != '\n'; line += 1) marks += *line == '/' ? 1U : 0U;
    TEST_CHECK(marks % 2U == 0);
    return marks / 2U;
}

// Each line that is taken has one mark, and the others have none. A blank line may have none.
static void shared_check(
    const char *before, const char *after, const uint32_t places[4][2], uint32_t count) {
    uint32_t start = 0;
    const char *line = after;
    while (true) {
        const uint32_t bytes = (uint32_t)strcspn(&before[start], "\n");
        const bool is_blank = strspn(&before[start], " ") >= bytes;
        const uint32_t marks = shared_marks(line);
        const bool is_taken = shared_is_taken(before, start, places, count);
        TEST_CHECK(marks <= (is_taken ? 1U : 0U));
        TEST_CHECK(marks == 1U || !is_taken || is_blank);
        line += strcspn(line, "\n");
        if (before[start + bytes] == '\0') break;
        TEST_CHECK(*line == '\n');
        line += 1;
        start += bytes + 1U;
    }
    TEST_CHECK(*line == '\0');
}

static void shared_text(const world *wide, char *text) {
    const bk_reader reader = bk_document_reader(wide->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(size < 2U * TEXT_MAX);
    (void)bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)text, size);
    text[size] = '\0';
}

// The one that was reported: two cursors in a line, and another one above them (#642).
static void two_cursors_below_another_one(void) {
    world wide;
    world_open(&wide, "one\ntwo three\nfour", "c", 64);
    const bk_selection selections[3] = {
        between(0, 0, 0, 0), between(1, 0, 1, 0), between(1, 4, 1, 4)};
    (void)bk_editor_select(&wide.editor, selections, 3);
    const bk_do command = {.kind = BK_DO_LINE_COMMENT, .comment_way = BK_COMMENT_TOGGLE};
    TEST_CHECK(bk_editor_do(&wide.editor, &command).result == BK_OK);
    const bk_reader commented = bk_document_reader(wide.document);
    app_text_check(&commented, "// one\n// two three\nfour");
    TEST_CHECK(bk_editor_do(&wide.editor, &command).result == BK_OK);
    const bk_reader reader = bk_document_reader(wide.document);
    app_text_check(&reader, "one\ntwo three\nfour");
    world_close(&wide);
}

// Whatever the selections are, and in any order, a line has one mark.
static void a_line_has_one_mark(void) {
    test_random random = {.state = 642};
    for (uint32_t round = 0; round < 6000U; round += 1) {
        const bool is_over = round % 4U == 0;
        char text[TEXT_MAX];
        uint32_t places[4][2];
        const uint32_t count = shared_random(&random, is_over, text, places);
        world wide;
        world_open(&wide, text, "c", 64);
        wide.editor.settings.is_merging_overlaps = !is_over;
        const bk_reader reader = bk_document_reader(wide.document);
        bk_selection selections[SELECTIONS_MAX];
        for (uint32_t at = 0; at < count; at += 1) {
            const uint32_t to = test_random_next(&random) % (at + 1U);
            selections[at] = selections[to];
            selections[to] = (bk_selection){.anchor = bk_spot_at(&reader, places[at][0]),
                .place = bk_spot_at(&reader, places[at][1])};
        }
        (void)bk_editor_select(&wide.editor, selections, count);
        const bk_do command = {.kind = BK_DO_LINE_COMMENT,
            .comment_way = round % 2U == 0 ? BK_COMMENT_TOGGLE : BK_COMMENT_ADD};
        const bk_result result = bk_editor_do(&wide.editor, &command).result;
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        char after[2U * TEXT_MAX];
        shared_text(&wide, after);
        shared_check(text, after, (const uint32_t (*)[2])places, count);
        world_close(&wide);
    }
}

// Three cursors in a line lost one: each one but the first wrote the same line break again.
static void every_cursor_of_a_line_stays(void) {
    static const char text[] = "one two\n  three four\nfive six";
    test_random random = {.state = 1227};
    for (uint32_t round = 0; round < 3000U; round += 1) {
        uint32_t places[4];
        uint32_t count = 0;
        for (uint32_t at = test_random_next(&random) % 6U; count < 4U && at < sizeof(text) - 1U;) {
            if (text[at] != ' ' && text[at] != '\n') places[count++] = at;
            at += 1U + (test_random_next(&random) % (round % 2U == 0 ? 3U : 9U));
        }
        if (count == 0) continue;
        world wide;
        world_open(&wide, text, "c", 64);
        const bk_reader reader = bk_document_reader(wide.document);
        bk_selection selections[4];
        for (uint32_t at = 0; at < count; at += 1) {
            const uint32_t to = test_random_next(&random) % (at + 1U);
            const bk_spot spot = bk_spot_at(&reader, places[at]);
            selections[at] = selections[to];
            selections[to] = (bk_selection){.anchor = spot, .place = spot};
        }
        (void)bk_editor_select(&wide.editor, selections, count);
        const bk_do command = {.kind = round % 3U == 0 ? BK_DO_LINE_COMMENT : BK_DO_COPY_LINES,
            .is_down = round % 3U == 1U};
        TEST_CHECK(bk_editor_do(&wide.editor, &command).result == BK_OK);
        TEST_CHECK(wide.editor.cursors.count == count);
        // Each one is before its letter, or before the same one of the copy. The cursors may be in
        // any order, so the letters are summed.
        const bk_reader now = bk_document_reader(wide.document);
        uint32_t before = 0;
        uint32_t after = 0;
        for (uint32_t at = 0; at < count; at += 1) {
            uint8_t letter = 0;
            const bk_selection one = bk_cursor_selection(&wide.editor.cursors.cursors[at]);
            const bk_byte place = {(uint32_t)bk_spot_byte(&now, one.place)};
            TEST_CHECK(bk_reader_copy(&now, place, &letter, 1) == 1);
            before += (uint8_t)text[places[at]];
            after += letter;
        }
        TEST_CHECK(before == after);
        world_close(&wide);
    }
}

// A cursor in a line that gets nothing stays there, whichever was given first (#839). Each row has
// the bytes of a cursor, in the order of the text, before and after.
static void a_cursor_without_a_change_stays(void) {
    static const struct {
        const char *text;
        const char *expected;
        bk_comment_way way;
        uint32_t before[3];
        uint32_t after[3];
    } rows[] = {
        {"\n\none two\n\nb", "\n\n// one two\n\n// b", BK_COMMENT_ADD, {0, 6, 11}, {0, 9, 17}},
        {"one\n\n// two\n\n// b", "one\n\ntwo\n\nb", BK_COMMENT_REMOVE, {3, 11, 14}, {3, 8, 10}},
        {"one\n\ntwo\n\nb", "one\n\ntwo\n\nb", BK_COMMENT_REMOVE, {3, 8, 10}, {3, 8, 10}},
    };
    static const uint32_t orders[][3] = {
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    for (size_t at = 0; at < 6U * sizeof(rows) / sizeof(rows[0]); at += 1) {
        const uint32_t *order = orders[at % 6U];
        world wide;
        world_open(&wide, rows[at / 6U].text, "c", 64);
        const bk_reader reader = bk_document_reader(wide.document);
        bk_selection selections[3];
        for (uint32_t index = 0; index < 3U; index += 1) {
            const bk_spot spot = bk_spot_at(&reader, rows[at / 6U].before[order[index]]);
            selections[index] = (bk_selection){.anchor = spot, .place = spot};
        }
        (void)bk_editor_select(&wide.editor, selections, 3);
        const bk_do command = {.kind = BK_DO_LINE_COMMENT, .comment_way = rows[at / 6U].way};
        (void)bk_editor_do(&wide.editor, &command);
        const bk_reader now = bk_document_reader(wide.document);
        app_text_check(&now, rows[at / 6U].expected);
        TEST_CHECK(wide.editor.cursors.count == 3U);
        // They are in the order of the text, as in Monaco, or in their own if nothing was done.
        uint32_t found = 0;
        for (uint32_t index = 0; index < 9U; index += 1) {
            const bk_selection one = bk_cursor_selection(&wide.editor.cursors.cursors[index % 3U]);
            found += bk_spot_byte(&now, one.place) == rows[at / 6U].after[index / 3U] ? 1U : 0U;
        }
        TEST_CHECK(found == 3U);
        world_close(&wide);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(line_comments_come_and_go),
        TEST_CASE(block_comments_come_and_go),
        TEST_CASE(without_marks_of_lines),
        TEST_CASE(a_long_line_is_a_limit),
        TEST_CASE(two_toggles_change_nothing),
        TEST_CASE(the_marks_of_lines_are_aligned),
        TEST_CASE(lines_with_marks_and_without),
        TEST_CASE(a_space_of_both_marks),
        TEST_CASE(selections_that_share_a_line),
        TEST_CASE(two_cursors_below_another_one),
        TEST_CASE(a_line_has_one_mark),
        TEST_CASE(every_cursor_of_a_line_stays),
        TEST_CASE(a_cursor_without_a_change_stays),
    };
    const int code = test_run(cases, sizeof(cases) / sizeof(cases[0]));
    if (languages != NULL) bk_languages_destroy(languages);
    return code;
}
