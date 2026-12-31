#include "features/edit_boxes_model.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "features/edit_boxes.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_measure.h"
#include "features/edit_piece.h"
#include "features/far_boxes.h"
#include "features/suggestions.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/line_walk.h"
#include "view/model_fonts.h"
#include "view/projection.h"
#include "view/vertical.h"
#include "view/widths.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NARROW 4U // The spaces of Monaco are whole letters of it.
#define HEIGHT 10U
#define TAB 4U
#define TEXT_MAX 128U
#define PIECES_MAX 4U
#define PIECE_MAX 16U
#define ROWS 256U
#define COLUMNS 1024U
#define BOXES_MAX 512U
#define ROW_BYTES 256U
#define FAR_BYTES 16U // Of a small window that reads less than a line.
#define MEMORY_BYTES (1U << 21U)

#define FONTS 7U // Any number: it says how wide each letter is.
#define LETTERS_MAX 128U
#define TURNS_MAX 16U

typedef struct bytes_left {
    const uint8_t *data;
    uint32_t left;
} bytes_left;

static uint32_t take(bytes_left *self, uint32_t below) {
    TEST_CHECK(below > 0);
    if (self->left == 0) return 0;
    self->left -= 1U;
    const uint32_t value = self->data[0];
    self->data = &self->data[1];
    return value % below;
}

static void take_text(bytes_left *self, char *text, uint32_t size) {
    static const char letters[] = "ab \n\n\t(  ";
    for (uint32_t at = 0; at < size; at += 1) {
        text[at] = letters[take(self, (uint32_t)sizeof(letters) - 1U)];
    }
    text[size] = '\0';
}

// Code points that join with the one before, or not. So an edit may start inside of a letter.
static void take_points(bytes_left *self, char *text, uint32_t size) {
    static const char *const points[] = {"a", "b", " ", "\n", "\t", "a", "\xF0\x9F\x91\x8D",
        "\xF0\x9F\x8F\xBD", "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", "\xF0\x9F\x87\xAA",
        "\xF0\x9F\x87\xB8", "e", "\xCC\x81", "\xE2\x80\x8D", "\xE4\xBD\xA0", "\xE4\xBD\xA0"};
    uint32_t bytes = 0;
    for (uint32_t count = 0; count < size; count += 1) {
        const char *point = points[take(self, sizeof(points) / sizeof(points[0]))];
        const uint32_t own = (uint32_t)strlen(point);
        if (own > size - bytes) break;
        memcpy(&text[bytes], point, own);
        bytes += own;
    }
    text[bytes] = '\0';
}

static uint32_t point_start(const char *text, uint32_t at) {
    uint32_t start = at;
    while (start > 0 && ((uint8_t)text[start] & 0xC0U) == 0x80U) start -= 1U;
    return start;
}

// Zero where there is nothing.
typedef struct grid {
    char cells[ROWS][COLUMNS];
} grid;

typedef struct world {
    char text[TEXT_MAX];
    char written[PIECES_MAX][PIECE_MAX];
    bk_edit_piece pieces[PIECES_MAX];
    uint32_t count;
    bool is_folded[TEXT_MAX];
    bool is_measured; // The app says how wide each letter is, and some have several code points.
    bk_widths widths;
    bk_reader reader;
    bk_edit_lines lines;
    bk_edit_boxes boxes;
    bk_edit_measure measure;
    bk_edit_screen screen;
    bk_projection projection;
} world;

static uint32_t cell_width(char letter, uint32_t column) {
    return letter == '\t' ? TAB - (column % TAB) : 1U;
}

static bool is_painted(const world *self, uint32_t row) {
    const uint64_t top = (uint64_t)row * HEIGHT;
    return top + HEIGHT > self->screen.top && top < self->screen.top + self->screen.height;
}

static uint32_t row_of_line(const world *self, uint32_t line) {
    uint32_t row = 0;
    for (uint32_t index = 0; index < line; index += 1) row += self->is_folded[index] ? 0 : 1U;
    return row;
}

// The letters that go out, one by one.
static void model_old(const world *self, grid *cells) {
    uint32_t line = 0;
    uint32_t column = 0;
    for (uint32_t at = 0; self->text[at] != '\0'; at += 1) {
        if (self->text[at] == '\n') {
            line += 1U;
            column = 0;
            continue;
        }
        bool goes_out = false;
        for (uint32_t index = 0; index < self->count; index += 1) {
            const bk_suggestion_edit *edit = &self->pieces[index].edit;
            goes_out = goes_out || (at >= edit->start.at && at < edit->end.at);
        }
        const uint32_t row = row_of_line(self, line);
        const uint32_t width = cell_width(self->text[at], column);
        for (uint32_t cell = 0; cell < width; cell += 1) {
            if (goes_out && !self->is_folded[line] && is_painted(self, row)) {
                cells->cells[row][column + cell] = 'x';
            }
        }
        column += width;
    }
}

// Each box covers whole letters.
static void boxes_paint(const world *self, uint32_t kind, grid *cells) {
    for (uint32_t index = 0; index < self->boxes.count; index += 1) {
        const bk_edit_box *box = &self->boxes.boxes[index];
        if (box->kind != kind) continue;
        TEST_CHECK(box->top % HEIGHT == 0 && box->left % NARROW == 0);
        TEST_CHECK(box->width % NARROW == 0 && box->height == HEIGHT && box->width > 0);
        const uint32_t row = (uint32_t)(box->top / HEIGHT);
        const uint32_t column = box->left / NARROW;
        TEST_CHECK(row < ROWS && column + (box->width / NARROW) <= COLUMNS);
        TEST_CHECK(is_painted(self, row));
        for (uint32_t cell = 0; cell < box->width / NARROW; cell += 1) {
            char letter = 'x';
            if (kind == BK_EDIT_BOX_TEXT) {
                TEST_CHECK(box->text_bytes == box->width / NARROW);
                TEST_CHECK(box->text + box->text_bytes <= self->lines.text_bytes);
                letter = (char)self->lines.text[box->text + cell];
                TEST_CHECK(letter != '\t' && letter != '\n');
            }
            TEST_CHECK(cells->cells[row][column + cell] == 0);
            cells->cells[row][column + cell] = letter;
        }
    }
}

static const bk_edit_box *box_find(const world *self, uint32_t kind) {
    for (uint32_t index = 0; index < self->boxes.count; index += 1) {
        if (self->boxes.boxes[index].kind == kind) return &self->boxes.boxes[index];
    }
    return NULL;
}

// The new lines from a row on, each one without its first letters, which are blanks.
typedef struct model_new {
    uint32_t row;
    uint32_t column; // Of what is after the ones that are cut.
    uint32_t from;   // The first one of them.
} model_new;

static void model_lines(
    const world *self, const model_new *place, const uint32_t *skips, grid *letters, grid *behind) {
    for (uint32_t index = place->from; index < self->lines.new_count; index += 1) {
        const uint32_t row = place->row + index - place->from;
        const bk_name line = bk_edit_lines_get(&self->lines, index);
        uint32_t column = 0;
        uint32_t cut = 0;
        for (uint32_t at = 0; at < line.size; at += 1) {
            const char letter = (char)line.text[at];
            const uint32_t width = cell_width(letter, column);
            const uint32_t place_in = self->lines.starts[index] + at;
            bool comes_in = false;
            for (uint32_t change = 0; change < self->count; change += 1) {
                const bk_edit_span span = self->lines.changes[change];
                comes_in = comes_in || (place_in >= span.start && place_in < span.end);
            }
            if (at < skips[index]) {
                TEST_CHECK(letter == ' ' || letter == '\t');
                cut += width;
            }
            for (uint32_t cell = 0; at >= skips[index] && cell < width; cell += 1) {
                if (!is_painted(self, row)) continue;
                const uint32_t to = place->column + column - cut + cell;
                if (letter != '\t') letters->cells[row][to] = letter;
                if (comes_in) behind->cells[row][to] = 'x';
            }
            column += width;
        }
    }
}

static uint32_t blanks_of_text(const char *text, uint32_t size) {
    uint32_t blanks = 0;
    while (blanks < size && (text[blanks] == ' ' || text[blanks] == '\t')) blanks += 1U;
    return blanks;
}

// `getPrefixTrim`, over the text.
static uint32_t model_prefix(const world *self) {
    uint32_t prefix = UINT32_MAX;
    for (uint32_t line = 0; line < self->lines.old_count; line += 1) {
        const bk_line_bytes bytes = bk_reader_line(
            &self->reader, (bk_line){self->lines.first + line});
        const uint32_t own = blanks_of_text(&self->text[bytes.start], bytes.end - bytes.start);
        if (own < prefix) prefix = own;
    }
    for (uint32_t line = 0; line < self->lines.new_count; line += 1) {
        const bk_name text = bk_edit_lines_get(&self->lines, line);
        const uint32_t own = blanks_of_text((const char *)text.text, text.size);
        if (text.size > 0 && own < prefix) prefix = own;
    }
    for (uint32_t index = 0; index < self->count; index += 1) {
        const bk_suggestion_edit *edit = &self->pieces[index].edit;
        uint32_t start = edit->start.at;
        while (start > 0 && self->text[start - 1U] != '\n') start -= 1U;
        uint32_t own = edit->start.at - start;
        for (uint32_t at = edit->start.at; at < edit->end.at; at += 1) {
            if (self->text[at] == '\n') own = 0;
        }
        if (own < prefix) prefix = own;
    }
    return prefix;
}

// `createReindentEdit`: how many letters of each line it takes out.
static void model_reindent(const world *self, uint32_t *skips) {
    uint32_t least = UINT32_MAX;
    for (uint32_t pass = 0; pass < 2U; pass += 1) {
        for (uint32_t index = 0; index < self->lines.new_count; index += 1) {
            const bk_name line = bk_edit_lines_get(&self->lines, index);
            uint32_t columns = 0;
            uint32_t at = 0;
            for (; at < line.size && (pass == 0 || columns < least); at += 1) {
                if (line.text[at] != ' ' && line.text[at] != '\t') break;
                columns += line.text[at] == '\t' ? TAB : 1U;
            }
            columns -= columns % TAB;
            if (pass == 0 && columns < least) least = columns;
            skips[index] = at;
        }
    }
}

// The first line that goes out and is seen, and the last one. False if there is none.
static bool model_seen(const world *self, uint32_t *first, uint32_t *last) {
    bool is_there = false;
    uint32_t from = self->lines.first;
    uint32_t end = from + self->lines.old_count;
    if (self->lines.old_count == 0) {
        from = from > 0 ? from - 1U : 0;
        end = from + 1U;
    }
    for (uint32_t line = from; line < end; line += 1) {
        if (self->is_folded[line]) continue;
        if (!is_there) *first = line;
        *last = line;
        is_there = true;
    }
    return is_there;
}

// The row of new lines beside the text that go under a line, which is the one before `row`. If they
// start where the screen ends they go up, until all of them are seen or as far as there is screen.
// Not if that line is not seen either.
static uint32_t model_row_up(const world *self, uint32_t row) {
    const uint32_t first = (uint32_t)(self->screen.top / HEIGHT);
    const uint32_t end = first + (self->screen.height / HEIGHT);
    TEST_CHECK(row > 0);
    if (row < end || row - 1U < first || row > end) return row;
    return self->lines.new_count < end - first ? end - self->lines.new_count : first;
}

static uint32_t model_column(const world *self, uint32_t line, uint32_t bytes) {
    const uint32_t start = bk_reader_line(&self->reader, (bk_line){line}).start;
    uint32_t column = 0;
    for (uint32_t at = 0; at < bytes; at += 1) {
        column += cell_width(self->text[start + at], column);
    }
    return column;
}

static void grids_compare(const world *self, const grid *letters, const grid *behind) {
    static grid painted;
    painted = (grid){.cells = {{0}}};
    boxes_paint(self, BK_EDIT_BOX_TEXT, &painted);
    TEST_CHECK(memcmp(&painted, letters, sizeof(painted)) == 0);
    painted = (grid){.cells = {{0}}};
    boxes_paint(self, BK_EDIT_BOX_NEW_LETTERS, &painted);
    TEST_CHECK(memcmp(&painted, behind, sizeof(painted)) == 0);
}

static void check_under(const world *self, bk_edit_look look) {
    static grid letters;
    static grid behind;
    uint32_t skips[PIECES_MAX * PIECE_MAX] = {0};
    uint32_t first = 0;
    uint32_t last = 0;
    if (!model_seen(self, &first, &last)) {
        TEST_CHECK(self->boxes.count == 0);
        return;
    }
    letters = (grid){.cells = {{0}}};
    behind = (grid){.cells = {{0}}};
    model_new place = {.row = row_of_line(self, last) + 1U};
    if (look == BK_EDIT_LOOK_LINES) {
        const uint32_t prefix = model_prefix(self);
        place.column = model_column(self, first, prefix);
        for (uint32_t index = 0; index < self->lines.new_count; index += 1) {
            const uint32_t size = bk_edit_lines_get(&self->lines, index).size;
            skips[index] = size < prefix ? size : prefix;
        }
    } else {
        model_reindent(self, skips);
        place.row = row_of_line(self, first);
        const bool is_after = self->lines.old_count == 0 && self->lines.first > 0;
        if (is_after) place.row = model_row_up(self, place.row + 1U);
        const bk_edit_box *preview = box_find(self, BK_EDIT_BOX_NEW);
        // It is only left out when it is out of the screen.
        if (preview == NULL) {
            TEST_CHECK(self->boxes.count == 0 || self->lines.new_count == 0 ||
                       !is_painted(self, place.row));
            return;
        }
        TEST_CHECK(preview->top == (uint64_t)place.row * HEIGHT);
        if (preview->left % NARROW != 0) return; // Moved to be seen. The letters are the same.
        place.column = preview->left / NARROW;
    }
    model_lines(self, &place, skips, &letters, &behind);
    grids_compare(self, &letters, &behind);
}

static void check_old(const world *self) {
    static grid expected;
    static grid painted;
    expected = (grid){.cells = {{0}}};
    painted = (grid){.cells = {{0}}};
    uint32_t first = 0;
    uint32_t last = 0;
    if (!model_seen(self, &first, &last)) return;
    model_old(self, &expected);
    boxes_paint(self, BK_EDIT_BOX_OLD_LETTERS, &painted);
    TEST_CHECK(memcmp(&painted, &expected, sizeof(painted)) == 0);
}

// Whatever the way is, a box has the letters of one row, and tabs are only a space.
static void check_letters(const world *self) {
    for (uint32_t index = 0; index < self->boxes.count; index += 1) {
        const bk_edit_box *box = &self->boxes.boxes[index];
        if (box->kind != BK_EDIT_BOX_TEXT || box->text_bytes == 0) continue;
        TEST_CHECK(box->text + box->text_bytes <= self->lines.text_bytes);
        const uint8_t *letters = &self->lines.text[box->text];
        TEST_CHECK(memchr(letters, '\n', box->text_bytes) == NULL);
        TEST_CHECK(memchr(letters, '\t', box->text_bytes) == NULL);
    }
}

// The way that it had stays while it holds, so any of those may be painted.
static void check_every_way(world *self, bk_edit_boxes_question question) {
    for (uint32_t look = 0; look <= BK_EDIT_LOOK_BESIDE; look += 1) {
        question.look = (bk_edit_look)look;
        if (!bk_edit_look_holds(question.look, question.edit)) continue;
        bk_edit_boxes_clear(&self->boxes);
        bk_edit_boxes_make(&self->boxes, &self->measure, &question);
        TEST_CHECK(self->boxes.left_out == 0);
        check_letters(self);
    }
}

// The first letter that goes out is in the window, also in a line that is longer than what it
// reads.
static void check_far_letter(const world *self) {
    const uint32_t start = self->pieces[0].edit.start.at;
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (self->pieces[index].edit.text.size > 0) return; // It shows the new line.
    }
    if (strchr("\r\n\t", self->text[start]) != NULL) return; // They have no box.
    bool is_seen = false;
    for (uint32_t index = 1; index < self->boxes.count; index += 1) {
        const bk_edit_box *box = &self->boxes.boxes[index];
        if (box->kind != BK_EDIT_BOX_TEXT_OLD) continue;
        if (box->text <= start && start - box->text < box->text_bytes) is_seen = true;
    }
    TEST_CHECK(is_seen);
}

static void check_far(
    world *self, const bk_edit_boxes_question *question, uint32_t line, uint32_t bytes_max) {
    if (self->is_folded[line]) return;
    bk_edit_boxes_clear(&self->boxes);
    const bk_far_boxes_question far = {.edit = question, .line = line};
    self->measure.row_bytes_max = bytes_max;
    const bool is_made = bk_far_boxes_make(&self->boxes, &self->measure, &far);
    self->measure.row_bytes_max = ROW_BYTES;
    if (!is_made) return;
    const bk_edit_box *window = &self->boxes.boxes[0];
    TEST_CHECK(window->kind == BK_EDIT_BOX_FAR);
    for (uint32_t index = 1; index < self->boxes.count; index += 1) {
        const bk_edit_box *box = &self->boxes.boxes[index];
        TEST_CHECK(box->left > window->left && box->top > window->top);
        TEST_CHECK(box->left + box->width < window->left + window->width);
        TEST_CHECK(box->top + box->height < window->top + window->height);
        if (box->kind == BK_EDIT_BOX_TEXT_OLD) {
            TEST_CHECK(box->text + box->text_bytes <= strlen(self->text));
        }
    }
    check_far_letter(self);
}

static void world_text(world *self, bytes_left *bytes) {
    const uint32_t wanted = 1U + take(bytes, PIECES_MAX);
    const bool only_out = take(bytes, 4) == 0;
    void (*const take_letters)(bytes_left *, char *, uint32_t) = self->is_measured ? take_points
                                                                                   : take_text;
    take_letters(bytes, self->text, take(bytes, TEXT_MAX - 1U));
    const uint32_t size = (uint32_t)strlen(self->text);
    uint32_t from = 0;
    self->count = 0;
    while (self->count < wanted && from <= size) {
        const uint32_t start = point_start(self->text, from + take(bytes, size - from + 1U));
        const uint32_t end = point_start(self->text, start + (take(bytes, size - start + 1U) / 2U));
        char *written = self->written[self->count];
        take_letters(bytes, written, only_out ? 0U : take(bytes, PIECE_MAX));
        const uint32_t written_size = (uint32_t)strlen(written);
        from = end + 1U;
        while (from < size && point_start(self->text, from) != from) from += 1U;
        // A piece that changes nothing is not one.
        if (start == end && written_size == 0) continue;
        self->pieces[self->count] = (bk_edit_piece){
            .edit = {
                .start = {start}, .end = {end}, .text = {(const uint8_t *)written, written_size}}};
        self->count += 1U;
    }
}

static void world_folds(world *self, bytes_left *bytes) {
    const uint32_t lines = bk_reader_end(&self->reader).of[BK_SUM_BREAKS] + 1U;
    memset(self->is_folded, 0, sizeof(self->is_folded));
    const uint32_t folds = take(bytes, 4);
    for (uint32_t fold = 0; fold < folds; fold += 1) {
        const uint32_t line = take(bytes, lines);
        const uint32_t count = 1U + take(bytes, lines - line);
        // It says no if it would hide the last one that is seen.
        if (bk_projection_hide(&self->projection, (bk_line){line}, count, 1) != BK_OK) continue;
        for (uint32_t index = line; index < line + count; index += 1) {
            self->is_folded[index] = true;
        }
    }
}

// Whether some bytes are a whole letter of a line, or as much of it as counts for its width.
static bool line_has(bk_name line, const bk_letter_width *letter) {
    for (uint32_t at = 0; at < line.size;) {
        const uint32_t bytes = bk_line_letter_bytes(&line.text[at], line.size - at);
        const bool is_long = bytes > BK_WIDTH_TEXT_BYTES && letter->bytes <= BK_WIDTH_TEXT_BYTES;
        if ((bytes == letter->bytes || is_long) &&
            memcmp(&line.text[at], letter->text, letter->bytes) == 0) {
            return true;
        }
        at += bytes;
    }
    return false;
}

static bool text_has(const world *self, const bk_letter_width *letter) {
    const uint32_t lines = bk_reader_end(&self->reader).of[BK_SUM_BREAKS] + 1U;
    for (uint32_t line = 0; line < lines; line += 1) {
        const bk_line_bytes bytes = bk_reader_line(&self->reader, (bk_line){line});
        const bk_name own = {
            .text = (const uint8_t *)&self->text[bytes.start], .size = bytes.end - bytes.start};
        if (line_has(own, letter)) return true;
    }
    for (uint32_t line = 0; line < self->lines.new_count; line += 1) {
        if (line_has(bk_edit_lines_get(&self->lines, line), letter)) return true;
    }
    return false;
}

// What is behind the letters that change is behind some letters.
static void check_behind(const world *self, uint32_t from) {
    for (uint32_t index = from; index < self->boxes.count; index += 1) {
        const bk_edit_box *box = &self->boxes.boxes[index];
        if (box->kind != BK_EDIT_BOX_NEW_LETTERS && box->kind != BK_EDIT_BOX_OLD_LETTERS) continue;
        uint32_t right = 0;
        for (uint32_t other = from; other < self->boxes.count; other += 1) {
            const bk_edit_box *text = &self->boxes.boxes[other];
            if (text->kind != BK_EDIT_BOX_TEXT && text->kind != BK_EDIT_BOX_TEXT_OLD) continue;
            if (text->left + text->width > right) right = text->left + text->width;
        }
        // A tab at the end has no letters.
        const bk_edit_box *last = &self->boxes.boxes[self->boxes.count - 1U];
        const bool ends_in_tab = strchr(self->text, '\t') != NULL ||
                                 memchr(self->lines.text, '\t', self->lines.text_bytes) != NULL;
        TEST_CHECK(last->height > 0);
        TEST_CHECK(ends_in_tab || box->left + box->width <= right);
    }
}

// The app gives the widths that are missing until the answer needs no more. The first ones are of
// what is seen, so a letter of several code points may be known before a part of it.
static void check_measured(world *self, const bk_edit_boxes_question *question, uint32_t line) {
    const bk_far_boxes_question far = {.edit = question, .line = line};
    if (self->is_folded[line]) return;
    const uint32_t lines = bk_reader_end(&self->reader).of[BK_SUM_BREAKS] + 1U;
    for (uint32_t index = 0; index < lines; index += 1) {
        if (self->is_folded[index]) continue;
        (void)bk_edit_measure_line(&self->measure, index);
        (void)bk_edit_measure_widest(&self->measure, index, index + 1U);
    }
    uint32_t turns = 0;
    while (turns < TURNS_MAX && model_fonts_give(&self->projection, FONTS)) turns += 1U;
    TEST_CHECK(turns < TURNS_MAX);
    bool is_made = false;
    turns = 0;
    do {
        self->measure.is_rough = false;
        bk_edit_boxes_clear(&self->boxes);
        is_made = bk_far_boxes_make(&self->boxes, &self->measure, &far);
        for (uint32_t index = 0; index < self->widths.letters_count; index += 1) {
            TEST_CHECK(text_has(self, &self->widths.letters[index]));
        }
        turns += 1U;
        TEST_CHECK(turns < TURNS_MAX);
    } while (model_fonts_give(&self->projection, FONTS));
    TEST_CHECK(!self->measure.is_rough);
    if (is_made) check_behind(self, 1);
}

static void world_check(world *self, bytes_left *bytes) {
    const uint32_t size = (uint32_t)strlen(self->text);
    const uint32_t lines = bk_reader_end(&self->reader).of[BK_SUM_BREAKS] + 1U;
    if (!bk_edit_lines_set(&self->lines, &self->reader, self->pieces, self->count)) return;
    if (self->lines.old_count == 0 && self->lines.new_count == 0) return;
    const uint32_t width = 100U + (take(bytes, 200) * 8U);
    self->screen = (bk_edit_screen){.top = (uint64_t)take(bytes, lines) * HEIGHT,
        .height = HEIGHT * (1U + take(bytes, 40)),
        .width = width,
        .width_all = width + take(bytes, 20)};
    bk_edit_look_question edit = {.reader = &self->reader,
        .pieces = self->pieces,
        .lines = &self->lines,
        .count = self->count,
        .cursor = {point_start(self->text, take(bytes, size + 1U))}};
    const uint32_t shift = take(bytes, 3);
    edit.shift = (bk_edit_shift)shift;
    bk_edit_boxes_question question = {
        .edit = &edit, .screen = &self->screen, .narrow = NARROW, .tab = TAB};
    if (self->is_measured) check_measured(self, &question, take(bytes, lines));
    uint32_t turns = 0;
    do {
        self->measure.is_rough = false;
        edit.goes_beside = bk_edit_boxes_fit(&self->measure, &question);
        question.look = bk_edit_look_of(&edit);
        bk_edit_boxes_clear(&self->boxes);
        bk_edit_boxes_make(&self->boxes, &self->measure, &question);
        turns += 1U;
        TEST_CHECK(turns < TURNS_MAX);
    } while (self->is_measured && model_fonts_give(&self->projection, FONTS));
    TEST_CHECK(!self->measure.is_rough);
    TEST_CHECK(self->boxes.left_out == 0);
    check_letters(self);
    if (self->is_measured) return; // The rest is of letters that are as wide as a cell.
    if (question.look == BK_EDIT_LOOK_LINES || question.look == BK_EDIT_LOOK_BESIDE) {
        check_under(self, question.look);
        check_old(self);
    }
    if (question.look == BK_EDIT_LOOK_DELETION) check_old(self);
    check_every_way(self, question);
    const uint32_t line = take(bytes, lines);
    check_far(self, &question, line, ROW_BYTES);
    check_far(self, &question, line, FAR_BYTES);
}

void edit_boxes_model_play(const uint8_t *data, uint32_t size_bytes) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    static uint8_t row_text[ROW_BYTES];
    static world self;
    bytes_left bytes = {.data = data, .left = size_bytes};
    self = (world){.is_measured = take(&bytes, 4) == 0};
    world_text(&self, &bytes);
    if (self.count == 0) return;
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, self.text, 4096);
    self.reader = bk_document_reader(document);
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_projection_limits limits = {
        .spans_max = 512, .zones_max = 4, .tall_max = 4, .hints_max = 4, .hint_text_max = 64};
    self.projection = bk_projection_create(&arena, &limits);
    self.widths = bk_widths_create(&arena, LETTERS_MAX);
    const bk_line_rules rules = {.letter_widths = self.is_measured ? &self.widths : NULL,
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = TAB}};
    TEST_CHECK(bk_projection_attach(&self.projection, document, &rules) == BK_OK);
    bk_vertical_row_height_set(&self.projection, HEIGHT);
    const bk_edit_lines_limits lines = {.pieces = PIECES_MAX, .lines = 64, .text_bytes = 512};
    self.lines = bk_edit_lines_create(&arena, &lines);
    self.boxes = bk_edit_boxes_create(&arena, BOXES_MAX, PIECES_MAX);
    self.measure = (bk_edit_measure){.projection = &self.projection,
        .row_text = row_text,
        .row_bytes_max = ROW_BYTES,
        .units = 1};
    world_folds(&self, &bytes);
    world_check(&self, &bytes);
    bk_projection_detach(&self.projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}
