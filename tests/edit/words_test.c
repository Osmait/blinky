#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/words.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES_MAX 3U
#define LINE_MAX 10U

// The model: `WordOperations` of Monaco as it is written, by indexes into lines of ASCII ---------

static const char usual[] = "`~!@#$%^&*()-=+[{]}\\|;:'\",.<>/?";

enum { REGULAR, BLANK, SEPARATOR };
enum { NONE, WORD, SIGNS };

typedef struct found {
    int32_t start;
    int32_t end;
    int32_t kind;
    int32_t next;
} found;

typedef struct model {
    char lines[LINES_MAX][LINE_MAX + 1U];
    int32_t count;
} model;

static int32_t class_of(char letter) {
    if (letter == ' ' || letter == '\t') return BLANK;
    return strchr(usual, letter) != NULL ? SEPARATOR : REGULAR;
}

static bool is_outside(int32_t kind, int32_t sort) {
    return sort == BLANK || (kind == WORD && sort == SEPARATOR) ||
           (kind == SIGNS && sort == REGULAR);
}

static int32_t end_of(const char *line, int32_t kind, int32_t from) {
    const int32_t size = (int32_t)strlen(line);
    for (int32_t at = from; at < size; at += 1) {
        if (is_outside(kind, class_of(line[at]))) return at;
    }
    return size;
}

static int32_t start_of(const char *line, int32_t kind, int32_t from) {
    for (int32_t at = from; at >= 0; at -= 1) {
        if (is_outside(kind, class_of(line[at]))) return at + 1;
    }
    return 0;
}

static bool ends(int32_t kind, int32_t sort) {
    if (sort == REGULAR) return kind == SIGNS;
    if (sort == SEPARATOR) return kind == WORD;
    return kind != NONE;
}

static int32_t kind_after(int32_t kind, int32_t sort) {
    if (sort == BLANK) return kind;
    return sort == REGULAR ? WORD : SIGNS;
}

// `_doFindPreviousWordOnLine`, with `column` from zero.
static bool before(const char *line, int32_t column, found *word) {
    int32_t kind = NONE;
    for (int32_t at = column - 1; at >= 0; at -= 1) {
        const int32_t sort = class_of(line[at]);
        if (ends(kind, sort)) {
            *word = (found){at + 1, end_of(line, kind, at + 1), kind, sort};
            return true;
        }
        kind = kind_after(kind, sort);
    }
    if (kind == NONE) return false;
    *word = (found){0, end_of(line, kind, 0), kind, BLANK};
    return true;
}

// `_doFindNextWordOnLine`.
static bool after(const char *line, int32_t column, found *word) {
    const int32_t size = (int32_t)strlen(line);
    int32_t kind = NONE;
    for (int32_t at = column; at < size; at += 1) {
        const int32_t sort = class_of(line[at]);
        if (ends(kind, sort)) {
            *word = (found){start_of(line, kind, at - 1), at, kind, sort};
            return true;
        }
        kind = kind_after(kind, sort);
    }
    if (kind == NONE) return false;
    *word = (found){start_of(line, kind, size - 1), size, kind, BLANK};
    return true;
}

static bool is_lone(const found *word) {
    return word->kind == SIGNS && word->end - word->start == 1 && word->next == REGULAR;
}

// `moveWordLeft`.
static bk_spot model_left(const model *self, bk_spot spot, bk_word_way way, bool has_many) {
    int32_t line = (int32_t)spot.line.at;
    int32_t column = (int32_t)spot.column;
    if (column == 0 && line > 0) {
        line -= 1;
        column = (int32_t)strlen(self->lines[line]);
    }
    const char *text = self->lines[line];
    found word;
    bool has = before(text, column, &word);
    if (way == BK_WORD_START_FAST && !has_many && has && is_lone(&word)) {
        has = before(text, word.start, &word);
    }
    while (way == BK_WORD_ACCESSIBLE && has && word.kind == SIGNS) {
        has = before(text, word.start, &word);
    }
    if (way == BK_WORD_END && has && column <= word.end) has = before(text, word.start, &word);
    const int32_t to = has ? (way == BK_WORD_END ? word.end : word.start) : 0;
    return (bk_spot){.line = {(uint32_t)line}, .column = (uint32_t)to};
}

// `moveWordRight`.
static bk_spot model_right(const model *self, bk_spot spot, bk_word_way way) {
    int32_t line = (int32_t)spot.line.at;
    int32_t column = (int32_t)spot.column;
    bool is_down = false;
    if (column == (int32_t)strlen(self->lines[line]) && line + 1 < self->count) {
        is_down = true;
        line += 1;
        column = 0;
    }
    const char *text = self->lines[line];
    const int32_t size = (int32_t)strlen(text);
    found word;
    bool has = after(text, column, &word);
    if (way == BK_WORD_END) {
        if (has && is_lone(&word)) has = after(text, word.end, &word);
        column = has ? word.end : size;
    } else if (way == BK_WORD_ACCESSIBLE) {
        const int32_t from = is_down ? -1 : column;
        while (has && (word.kind == SIGNS || word.start <= from))
            has = after(text, word.end, &word);
        column = has ? word.start : size;
    } else {
        if (has && !is_down && column >= word.start) has = after(text, word.end, &word);
        column = has ? word.start : size;
    }
    return (bk_spot){.line = {(uint32_t)line}, .column = (uint32_t)column};
}

static bool lower(char letter) {
    return letter >= 'a' && letter <= 'z';
}

static bool upper(char letter) {
    return letter >= 'A' && letter <= 'Z';
}

static bool digit(char letter) {
    return letter >= '0' && letter <= '9';
}

static bool part_at(const char *text, int32_t column, bool is_left) {
    const int32_t size = (int32_t)strlen(text);
    const char left = text[column - 1];
    const char right = text[column];
    const char mark = is_left ? left : right;
    const char other = is_left ? right : left;
    if (mark == '_' && other != '_') return true;
    if (mark == '-' && other != '-') return true;
    if ((lower(left) || digit(left)) && upper(right)) return true;
    return upper(left) && upper(right) && column + 1 < size &&
           (lower(text[column + 1]) || digit(text[column + 1]));
}

// `_moveWordPartLeft` and `_moveWordPartRight`.
static bk_spot model_part(const model *self, bk_spot spot, bool is_left) {
    const int32_t line = (int32_t)spot.line.at;
    const char *text = self->lines[line];
    const int32_t size = (int32_t)strlen(text);
    const int32_t column = (int32_t)spot.column;
    if (is_left && column == 0) {
        if (line == 0) return spot;
        return (bk_spot){
            .line = {(uint32_t)line - 1U}, .column = (uint32_t)strlen(self->lines[line - 1])};
    }
    if (!is_left && column == size) {
        if (line + 1 >= self->count) return spot;
        return (bk_spot){.line = {(uint32_t)line + 1U}, .column = 0};
    }
    const int32_t step = is_left ? -1 : 1;
    for (int32_t at = column + step; at > 0 && at < size; at += step) {
        if (part_at(text, at, is_left)) return (bk_spot){.line = spot.line, .column = (uint32_t)at};
    }
    return (bk_spot){.line = spot.line, .column = is_left ? 0 : (uint32_t)size};
}

static bk_spot nearest(bk_spot a, bk_spot b, bool is_left) {
    const int32_t order = bk_spot_compare(a, b);
    return (is_left ? order >= 0 : order <= 0) ? a : b;
}

static bk_spot model_move(const model *self, bk_spot spot, bk_word_way way, bool is_left) {
    if (way != BK_WORD_PART) {
        return is_left ? model_left(self, spot, way, false) : model_right(self, spot, way);
    }
    const bk_spot start = is_left ? model_left(self, spot, BK_WORD_START, false)
                                  : model_right(self, spot, BK_WORD_START);
    const bk_spot end = is_left ? model_left(self, spot, BK_WORD_END, false)
                                : model_right(self, spot, BK_WORD_END);
    return nearest(nearest(start, end, is_left), model_part(self, spot, is_left), is_left);
}

// The world: the same lines in a document -----------------------------------------------------

typedef struct world {
    app_memory memory;
    bk_document *document;
    bk_reader reader;
    bk_moves moves;
    bk_word_classes words;
} world;

static void world_open(world *self, const model *lines) {
    char text[LINES_MAX * (LINE_MAX + 1U) + 1U] = "";
    for (int32_t line = 0; line < lines->count; line += 1) {
        if (line > 0) (void)memcpy(&text[strlen(text)], "\n", 2);
        (void)memcpy(&text[strlen(text)], lines->lines[line], strlen(lines->lines[line]) + 1U);
    }
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 4096);
    self->reader = bk_document_reader(self->document);
    self->moves = (bk_moves){.reader = &self->reader, .tab_size = 4};
    self->words = bk_words_of(&self->moves, (bk_name){.text = NULL, .size = 0});
}

static void world_close(world *self) {
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static void model_random(model *self, test_random *random) {
    static const char letters[] = "ab_-AZ9 .(\t";
    *self = (model){.count = 0};
    self->count = 1 + (int32_t)(test_random_next(random) % LINES_MAX);
    for (int32_t line = 0; line < self->count; line += 1) {
        const uint32_t size = test_random_next(random) % (LINE_MAX + 1U);
        for (uint32_t at = 0; at < size; at += 1) {
            self->lines[line][at] = letters[test_random_next(random) % (sizeof(letters) - 1U)];
        }
        self->lines[line][size] = '\0';
    }
}

static void check_spot(bk_spot got, bk_spot expected) {
    TEST_CHECK(got.line.at == expected.line.at);
    TEST_CHECK(got.column == expected.column);
}

// Every place of the lines, given to `check`.
static void each_place(const model *self, const world *wide,
    void (*check)(const model *self, const world *wide, bk_spot spot)) {
    for (int32_t line = 0; line < self->count; line += 1) {
        for (uint32_t column = 0; column <= strlen(self->lines[line]); column += 1) {
            check(self, wide, (bk_spot){.line = {(uint32_t)line}, .column = column});
        }
    }
}

// Random lines of letters, separators and blanks, and `check` at each place of them.
static void each_random(
    uint64_t seed, void (*check)(const model *self, const world *wide, bk_spot spot)) {
    test_random random = {.state = seed};
    for (uint32_t round = 0; round < 400U; round += 1) {
        model self;
        model_random(&self, &random);
        world wide;
        world_open(&wide, &self);
        each_place(&self, &wide, check);
        world_close(&wide);
    }
}

static void moves_at(const model *self, const world *wide, bk_spot spot) {
    static const bk_word_way ways[] = {
        BK_WORD_START, BK_WORD_START_FAST, BK_WORD_END, BK_WORD_ACCESSIBLE, BK_WORD_PART};
    for (uint32_t index = 0; index < sizeof(ways) / sizeof(ways[0]); index += 1) {
        const bk_word_way way = ways[index];
        check_spot(
            bk_words_left(&wide->words, spot, way, false), model_move(self, spot, way, true));
        check_spot(bk_words_right(&wide->words, spot, way), model_move(self, spot, way, false));
    }
    check_spot(bk_words_left(&wide->words, spot, BK_WORD_START_FAST, true),
        model_left(self, spot, BK_WORD_START_FAST, true));
}

// From every place, every way of moving goes where Monaco's code, as it is written, goes.
static void moves_go_as_the_model_says(void) {
    each_random(3, moves_at);
}

// `deleteWordLeft` and `deleteWordRight`, as Monaco writes them.
static bool model_delete(
    const model *self, bk_spot spot, bk_word_way way, bool is_spacing, bool is_left, bk_spot *to) {
    const int32_t line = (int32_t)spot.line.at;
    const int32_t column = (int32_t)spot.column;
    const char *text = self->lines[line];
    const int32_t size = (int32_t)strlen(text);
    if (is_left && line == 0 && column == 0) return false;
    if (!is_left && line + 1 == self->count && column == size) return false;
    int32_t blank = column;
    while (is_spacing && is_left && blank > 0 && class_of(text[blank - 1]) == BLANK) blank -= 1;
    while (is_spacing && !is_left && blank < size && class_of(text[blank]) == BLANK) blank += 1;
    if (is_spacing && (is_left ? blank + 2 <= column : blank > column)) {
        *to = (bk_spot){.line = spot.line, .column = (uint32_t)blank};
        return true;
    }
    found word;
    bool has = is_left ? before(text, column, &word) : after(text, column, &word);
    if (is_left && way == BK_WORD_END && has && column <= word.end) {
        has = before(text, word.start, &word);
    }
    if (!is_left && way == BK_WORD_START && has && column >= word.start) {
        has = after(text, word.end, &word);
    }
    if (has) {
        *to = (bk_spot){
            .line = spot.line, .column = (uint32_t)(way == BK_WORD_START ? word.start : word.end)};
    } else if (is_left) {
        *to = column > 0 ? (bk_spot){.line = spot.line, .column = 0}
                         : (bk_spot){.line = {(uint32_t)line - 1U},
                               .column = (uint32_t)strlen(self->lines[line - 1])};
    } else if (column < size || line + 1 == self->count) {
        *to = (bk_spot){.line = spot.line, .column = (uint32_t)size};
    } else {
        const char *below = self->lines[line + 1];
        const bool has_below = after(below, 0, &word);
        *to = (bk_spot){.line = {(uint32_t)line + 1U},
            .column = has_below ? (uint32_t)word.start : (uint32_t)strlen(below)};
    }
    return true;
}

static void deletes_at(const model *self, const world *wide, bk_spot spot) {
    for (uint32_t index = 0; index < 8U; index += 1) {
        const bk_word_way way = (index & 1U) != 0 ? BK_WORD_END : BK_WORD_START;
        const bool is_spacing = (index & 2U) != 0;
        const bool is_left = (index & 4U) != 0;
        bk_selection range = {0};
        bk_spot to = {0};
        const bool has = is_left
                             ? bk_words_delete_left(&wide->words, spot, way, is_spacing, &range)
                             : bk_words_delete_right(&wide->words, spot, way, is_spacing, &range);
        TEST_CHECK(has == model_delete(self, spot, way, is_spacing, is_left, &to));
        if (!has) continue;
        check_spot(is_left ? range.place : range.anchor, spot);
        check_spot(is_left ? range.anchor : range.place, to);
    }
}

// From every place, the deletes take what Monaco's code takes.
static void deletes_take_what_the_model_says(void) {
    each_random(4, deletes_at);
}

static bk_spot place_random(const model *self, test_random *random) {
    const uint32_t line = test_random_next(random) % (uint32_t)self->count;
    const uint32_t size = (uint32_t)strlen(self->lines[line]);
    return (bk_spot){.line = {line}, .column = test_random_next(random) % (size + 1U)};
}

// The cursors of a command, in any order: what the first ones read changes nothing for the others.
static void cursors_share_what_they_read(void) {
    test_random random = {.state = 5};
    for (uint32_t round = 0; round < 6000U; round += 1) {
        model self;
        model_random(&self, &random);
        world wide;
        world_open(&wide, &self);
        bk_word_seen seen = {.next = {0}};
        bk_word_classes words = wide.words;
        words.seen = &seen;
        const bk_word_way way = (bk_word_way)(round % 5U);
        const bk_word_way delete_way = way == BK_WORD_END ? BK_WORD_END : BK_WORD_START;
        const bool is_left = round % 2U == 0;
        for (uint32_t cursor = 0; cursor < 16U; cursor += 1) {
            const bk_spot spot = place_random(&self, &random);
            check_spot(is_left ? bk_words_left(&words, spot, way, false)
                               : bk_words_right(&words, spot, way),
                model_move(&self, spot, way, is_left));
            bk_selection range = {0};
            bk_spot to = {0};
            const bool has = is_left
                                 ? bk_words_delete_left(&words, spot, delete_way, true, &range)
                                 : bk_words_delete_right(&words, spot, delete_way, true, &range);
            TEST_CHECK(has == model_delete(&self, spot, delete_way, true, is_left, &to));
            if (has) check_spot(is_left ? range.anchor : range.place, to);
            range = bk_words_delete_inside(&words, spot, false);
            const bk_selection alone = bk_words_delete_inside(&wide.words, spot, false);
            check_spot(range.anchor, alone.anchor);
            check_spot(range.place, alone.place);
        }
        world_close(&wide);
    }
}

// Letters of two, three and four bytes, and a separator of them.
static void letters_of_many_bytes(void) {
    static const char text[] = "\xC3\xA9\xE2\x82\xAC  \xF0\x9F\x98\x80z\xC2\xA7\xC2\xA7\xC3\xA9";
    static const uint32_t places[] = {0, 2, 5, 6, 7, 11, 12, 14, 16, 18};
    static const uint32_t starts[] = {0, 0, 0, 0, 0, 7, 7, 12, 12, 16};
    static const uint32_t ends[] = {5, 5, 12, 12, 12, 12, 16, 16, 18, 18};
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    static const uint8_t separator[] = "\xC2\xA7";
    bk_word_classes words = bk_words_of(&moves, (bk_name){.text = separator, .size = 2});
    const uint32_t count = sizeof(places) / sizeof(places[0]);
    for (uint32_t round = 0; round < 4U; round += 1) {
        bk_word_seen seen = {.next = {0}};
        words.seen = round < 2U ? NULL : &seen;
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t at = round % 2U == 0 ? index : count - 1U - index;
            const bk_spot spot = {.column = places[at]};
            check_spot(
                bk_words_left(&words, spot, BK_WORD_START, true), (bk_spot){.column = starts[at]});
            check_spot(bk_words_right(&words, spot, BK_WORD_END), (bk_spot){.column = ends[at]});
        }
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// A few by hand: delete inside a word, and a double click.
static void inside_and_double_click(void) {
    model self = {.lines = {"  a", " b  c ", "foo.bar"}, .count = 3};
    world wide;
    world_open(&wide, &self);
    bk_selection range = bk_words_delete_inside(&wide.words, (bk_spot){{0}, 1}, false);
    check_spot(range.anchor, (bk_spot){{0}, 0});
    check_spot(range.place, (bk_spot){{0}, 2});
    range = bk_words_delete_inside(&wide.words, (bk_spot){{1}, 1}, false);
    check_spot(range.anchor, (bk_spot){{1}, 1});
    check_spot(range.place, (bk_spot){{1}, 4});
    range = bk_words_delete_inside(&wide.words, (bk_spot){{1}, 1}, true);
    check_spot(range.place, (bk_spot){{1}, 2});
    const bk_cursor none = bk_cursor_of((bk_selection){0});
    // On a word, the word; on a separator, only it; between words, the blanks.
    bk_cursor cursor = bk_words_select(&wide.words, &none, false, (bk_spot){{2}, 5});
    check_spot(cursor.start_first, (bk_spot){{2}, 4});
    check_spot(cursor.start_last, (bk_spot){{2}, 7});
    cursor = bk_words_select(&wide.words, &none, false, (bk_spot){{2}, 3});
    check_spot(cursor.start_first, (bk_spot){{2}, 0});
    // Right after a separator, the word after it: separators touch only from inside.
    cursor = bk_words_select(&wide.words, &none, false, (bk_spot){{2}, 4});
    check_spot(cursor.start_first, (bk_spot){{2}, 4});
    check_spot(cursor.start_last, (bk_spot){{2}, 7});
    cursor = bk_words_select(&wide.words, &none, false, (bk_spot){{1}, 3});
    check_spot(cursor.start_first, (bk_spot){{1}, 2});
    check_spot(cursor.start_last, (bk_spot){{1}, 4});
    // Dragging back grows to the start of the word under the mouse, and keeps the first one.
    cursor = bk_words_select(&wide.words, &none, false, (bk_spot){{2}, 6});
    cursor = bk_words_select(&wide.words, &cursor, true, (bk_spot){{2}, 1});
    const bk_selection selection = bk_cursor_selection(&cursor);
    check_spot(selection.anchor, (bk_spot){{2}, 7});
    check_spot(selection.place, (bk_spot){{2}, 0});
    world_close(&wide);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(moves_go_as_the_model_says),
        TEST_CASE(deletes_take_what_the_model_says),
        TEST_CASE(cursors_share_what_they_read),
        TEST_CASE(letters_of_many_bytes),
        TEST_CASE(inside_and_double_click),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
