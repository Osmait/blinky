// The columns and the units of long lines, asked in any order with something that remembers how far
// each line was counted. They have to be the ones that a slow count from the start gives.
#include "edit/counted.h"

#include "base/grapheme.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/columns.h"
#include "edit/cursor.h"
#include "edit/moves.h"
#include "edit/rows.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES 4U
#define LETTERS 700U
#define LINE_BYTES (LETTERS * BK_UTF8_LETTER_BYTES_MAX)
#define TAB 4U
#define BLANKS 3U // Before the rows that are not the first one.

// Letters of one and of two columns, and others that join the one before or the one after.
static const char *const letters_of[] = {"a", "z", " ", "\t", "\xE6\xBC\xA2", "\xC3\xA9",
    "\xCC\x81", "\xF0\x9F\x98\x80", "\xE2\x80\x8D", "\xF0\x9F\x87\xA6", "\xF0\x9F\x8F\xBD",
    "\xD8\x80", "\xF0\x9D\x92\xB3"};

// A line, and what is before each one of its letters, and at its end.
typedef struct model_line {
    char text[LINE_BYTES + 1U];
    uint32_t bytes;
    uint32_t places; // How many letters there are, and one more.
    uint32_t byte[LETTERS + 1U];
    uint32_t visible[LETTERS + 1U];
    uint32_t units[LETTERS + 1U];
    bool is_start[LETTERS + 1U]; // Of a grapheme, or the end.
} model_line;

static model_line lines[LINES];
static uint32_t letters_read;

static uint32_t width_of(uint32_t point, uint32_t visible) {
    if (point == '\t') return bk_columns_tab_after(visible, TAB) - visible;
    return bk_columns_is_wide(point) ? 2U : 1U;
}

static void model_count(model_line *self, uint32_t blanks) {
    bk_grapheme state = {.has_last = false};
    if (blanks > 0) (void)bk_grapheme_next(&state, ' ');
    uint32_t visible = blanks;
    uint32_t units = 0;
    uint32_t place = 0;
    for (uint32_t byte = 0; byte < self->bytes; place += 1) {
        const uint8_t *text = (const uint8_t *)&self->text[byte];
        const uint32_t point = bk_utf8_point(text);
        const bool is_start = bk_grapheme_next(&state, point) || place == 0;
        self->byte[place] = byte;
        self->visible[place] = visible;
        self->units[place] = units;
        self->is_start[place] = is_start;
        if (is_start) visible += width_of(point, visible);
        units += point >= 0x10000U ? 2U : 1U;
        byte += bk_utf8_letter_bytes(text, self->bytes - byte);
    }
    self->byte[place] = self->bytes;
    self->visible[place] = visible;
    self->units[place] = units;
    self->is_start[place] = true;
    self->places = place + 1U;
}

static void lines_make(test_random *random, uint32_t blanks) {
    for (uint32_t line = 0; line < LINES; line += 1) {
        model_line *self = &lines[line];
        self->bytes = 1;
        self->text[0] = 'a';
        // Some lines have nearly only ASCII, and the last one is short.
        const uint32_t kinds = test_random_next(random) % 2U == 0 ? 60U : 13U;
        const uint32_t count = line + 1U == LINES ? 20U : LETTERS;
        for (uint32_t letter = 1; letter < count; letter += 1) {
            const uint32_t kind = test_random_next(random) % kinds;
            const char *text = letters_of[kind < 13U ? kind : kind % 4U];
            const size_t size = strlen(text);
            (void)memcpy(&self->text[self->bytes], text, size);
            self->bytes += (uint32_t)size;
        }
        self->text[self->bytes] = '\0';
        model_count(self, line == 0 ? 0 : blanks);
    }
}

// The start of the grapheme that is closest, and the one before if two of them are.
static uint32_t model_find(const model_line *self, uint32_t visible) {
    uint32_t before = 0;
    for (uint32_t place = 0; place < self->places; place += 1) {
        if (!self->is_start[place]) continue;
        if (self->visible[place] < visible) {
            before = place;
            continue;
        }
        if (place == 0) return 0;
        const bool is_after = self->visible[place] - visible < visible - self->visible[before];
        return self->byte[is_after ? place : before];
    }
    return self->bytes;
}

static uint32_t model_column_of_units(const model_line *self, uint32_t units) {
    uint32_t place = 0;
    while (place + 1U < self->places && self->units[place + 1U] <= units) place += 1;
    return self->byte[place];
}

// The lines as the rows of a view, which gives its letters one at a time.
static bk_chunk rows_chunk(void *context, uint32_t text, uint32_t at, bool is_after) {
    TEST_CHECK(context == lines && text < LINES);
    TEST_CHECK(is_after);
    const model_line *self = &lines[text];
    if (at >= self->bytes) return (bk_chunk){.text = NULL, .size_bytes = 0};
    const uint8_t *letter = (const uint8_t *)&self->text[at];
    letters_read += 1;
    if (bk_utf8_is_tail(letter[0])) return (bk_chunk){.text = letter, .size_bytes = 1};
    const uint32_t size = bk_utf8_letter_bytes(letter, self->bytes - at);
    return (bk_chunk){.text = letter, .size_bytes = size};
}

static uint32_t rows_count(void *context) {
    TEST_CHECK(context == lines);
    return LINES;
}

static bk_row rows_row(void *context, uint32_t row) {
    TEST_CHECK(context == lines && row < LINES);
    return (bk_row){.line = 0,
        .bytes = lines[row].bytes,
        .blanks = row == 0 ? 0 : BLANKS,
        .is_first = row == 0};
}

static const bk_rows rows = {.context = lines,
    .text = {.context = lines, .chunk = rows_chunk},
    .count = rows_count,
    .row = rows_row};

static void ask(const bk_moves *moves, uint32_t line, uint32_t place, uint32_t kind) {
    const model_line *self = &lines[line];
    const bk_spot spot = {.line = {line}, .column = self->byte[place]};
    const uint32_t visible = self->visible[place];
    const uint32_t units = self->units[place];
    if (kind == 0) TEST_CHECK(bk_moves_visible(moves, spot) == visible);
    if (kind == 1)
        TEST_CHECK(bk_moves_find(moves, spot.line, visible) == model_find(self, visible));
    if (kind == 2) TEST_CHECK(bk_moves_units(moves, spot) == units);
    if (kind == 3) {
        const uint32_t column = bk_moves_column_of_units(moves, spot.line, units);
        TEST_CHECK(column == model_column_of_units(self, units));
    }
}

// Mostly to the right, as the cursors of a person, and sometimes to anywhere.
static void ask_many(const bk_moves *moves, test_random *random) {
    uint32_t line = 0;
    uint32_t place = 0;
    for (uint32_t step = 0; step < 600; step += 1) {
        const uint32_t chance = test_random_next(random) % 16U;
        if (chance < 3) line = test_random_next(random) % LINES;
        place += test_random_next(random) % 12U;
        if (chance == 0 || place >= lines[line].places) {
            place = test_random_next(random) % lines[line].places;
        }
        ask(moves, line, place, test_random_next(random) % 4U);
    }
}

static void a_count_that_goes_on_is_the_same(void) {
    test_random random = {.state = 363};
    for (uint32_t round = 0; round < 60; round += 1) {
        const bool has_rows = round % 2U == 0;
        lines_make(&random, has_rows ? BLANKS : 0);
        static char text[LINES * (LINE_BYTES + 1U)];
        size_t size = 0;
        for (uint32_t line = 0; line < LINES; line += 1) {
            (void)memcpy(&text[size], lines[line].text, lines[line].bytes);
            size += lines[line].bytes;
            text[size] = line + 1U == LINES ? '\0' : '\n';
            size += 1U;
        }
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, text, 65536);
        const bk_reader reader = bk_document_reader(document);
        bk_reader_seen seen = {.has_line = false};
        bk_counted_lines counted = {.last = {0}};
        const bk_moves moves = {.reader = &reader,
            .rows = has_rows ? &rows : NULL,
            .tab_size = TAB,
            .seen = round % 4U == 1U ? &seen : NULL,
            .counted = &counted};
        ask_many(&moves, &random);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// Two lines at once and from left to right: each letter is read a few times, and not once for each
// cursor (#363).
static void cursors_in_a_long_line_read_it_once(void) {
    test_random random = {.state = 1};
    lines_make(&random, BLANKS);
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a", 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_counted_lines counted = {.last = {0}};
    const bk_moves moves = {.reader = &reader, .rows = &rows, .tab_size = TAB, .counted = &counted};
    letters_read = 0;
    uint32_t asked = 0;
    for (uint32_t place = 0; place < LETTERS; place += 2) {
        for (uint32_t kind = 0; kind < 4; kind += 1) {
            ask(&moves, 0, place, kind);
            ask(&moves, 1, place, kind);
            // Down in the last line goes to its end, and back for the next cursor (#517).
            if (kind == 0) ask(&moves, 1, lines[1].places - 1U, kind);
            asked += 2;
        }
    }
    // What is before the first bytes that are remembered is read each time.
    TEST_CHECK(letters_read < asked * BK_COUNTED_BYTES_MIN / 3U);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Two lines are remembered, the last ones that took long to read, and each question apart.
static void where_the_text_is(void) {
    bk_counted_lines counted = {.last = {0}};
    uint32_t column = 7;
    TEST_CHECK(!bk_counted_text_get(NULL, BK_COUNTED_FIRST_TEXT, (bk_line){0}, &column));
    TEST_CHECK(!bk_counted_text_get(&counted, BK_COUNTED_FIRST_TEXT, (bk_line){0}, &column));
    bk_counted_text_put(NULL, BK_COUNTED_FIRST_TEXT, (bk_line){0}, 300, 300);
    bk_counted_text_put(
        &counted, BK_COUNTED_FIRST_TEXT, (bk_line){0}, 9, BK_COUNTED_BYTES_MIN - 1U);
    TEST_CHECK(!bk_counted_text_get(&counted, BK_COUNTED_FIRST_TEXT, (bk_line){0}, &column));
    for (uint32_t line = 0; line < 3; line += 1) {
        const uint32_t first = line == 1 ? UINT32_MAX : 300U + line;
        bk_counted_text_put(&counted, BK_COUNTED_FIRST_TEXT, (bk_line){line}, first, 300);
    }
    TEST_CHECK(!bk_counted_text_get(&counted, BK_COUNTED_FIRST_TEXT, (bk_line){0}, &column));
    TEST_CHECK(column == 7);
    TEST_CHECK(bk_counted_text_get(&counted, BK_COUNTED_FIRST_TEXT, (bk_line){1}, &column));
    TEST_CHECK(column == UINT32_MAX);
    TEST_CHECK(bk_counted_text_get(&counted, BK_COUNTED_FIRST_TEXT, (bk_line){2}, &column));
    TEST_CHECK(column == 302);
    TEST_CHECK(!bk_counted_text_get(&counted, BK_COUNTED_LAST_TEXT, (bk_line){2}, &column));
    TEST_CHECK(!bk_counted_text_get(&counted, BK_COUNTED_INDENTATION, (bk_line){2}, &column));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_count_that_goes_on_is_the_same),
        TEST_CASE(cursors_in_a_long_line_read_it_once),
        TEST_CASE(where_the_text_is),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
