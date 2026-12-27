#include "view/row_order_model.h"

#include "base/arena.h"
#include "base/bidi.h"
#include "base/bidi_model.h"
#include "base/result.h"
#include "base/utf8.h"
#include "language/given_tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/decorations.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NARROW 10U
#define SPACE 30U // At the right of a row, where somebody may click.
#define TEXT_MAX 700U
#define LINE_MAX 1000U // With its hints.
#define HINTS_MAX 6U
#define MARKS_MAX 6U
#define TOKENS_MAX 64U
#define LETTERS_MAX (LINE_MAX + HINTS_MAX)
#define NONE UINT32_MAX
#define AGAIN_MAX 5U // Rows that are looked at after a change.

typedef struct model_mark {
    uint32_t start;
    uint32_t end;
    bool is_from_right;
} model_mark;

typedef struct model {
    const uint8_t *actions;
    uint32_t action_count;
    uint32_t at;
    char text[TEXT_MAX + 1U];
    uint32_t text_bytes;
    uint32_t cuts[TOKENS_MAX];
    uint32_t cuts_count;
    model_mark marks[MARKS_MAX];
    uint32_t marks_count;
    app_memory memory;
    bk_document *document;
    bk_line_rules rules;
    bk_projection projection;
    bk_decorations decorations;
    bk_given given;
    bk_row_order order;
    bk_row_order_rules how;
    uint32_t bytes_max;
    uint32_t change; // What happens between two questions.
} model;

// What a row should be: each letter, and the order in which they are on the screen.
typedef struct model_row {
    bk_view_row row;
    uint32_t bytes;
    uint32_t base;
    uint8_t text[LINE_MAX];
    uint32_t levels[LINE_MAX];
    bool cuts[LINE_MAX + 1U];
    bk_row_letter letters[LETTERS_MAX]; // As they are in the text.
    bk_row_letter places[LETTERS_MAX];  // On the screen.
    uint32_t letter_levels[LETTERS_MAX];
    uint32_t seen[LETTERS_MAX];
    uint32_t count;
    uint64_t left;
    uint64_t right;
} model_row;

#define WORDS 0x110000U // From here on, the ones of `words`.

static const uint32_t letters[] = {'a', 'b', ' ', ' ', '1', '(', ')', '-', '\t', 0x05D0, 0x05D1,
    0x0639, 0x0661, 0x0301, 0x6F22, 0x1F600, 0x202E, 0x2067, 0x2069, 0x200B, 0x01, '\n', WORDS,
    WORDS + 1U, WORDS + 2U};
static const char *const words[] = {
    "word ", "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d ", "\xd7\xa9\xd7\xb8"};
#define LETTERS ((uint32_t)(sizeof(letters) / sizeof(letters[0])))

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[4U << 20U];

static uint32_t next(model *self, uint32_t count) {
    if (self->at == self->action_count) return 0;
    self->at += 1;
    return self->actions[self->at - 1U] % count;
}

// The text, and where its tokens start.
static void text_read(model *self) {
    const uint32_t kinds = LETTERS + 2U;
    while (self->at < self->action_count) {
        const uint32_t kind = next(self, kinds);
        if (kind < LETTERS) {
            const uint32_t point = letters[kind];
            uint8_t letter[BK_UTF8_LETTER_BYTES_MAX];
            const bool is_word = point >= WORDS;
            const uint32_t bytes = is_word ? (uint32_t)strlen(words[point - WORDS])
                                           : bk_utf8_write(point, letter);
            if (self->text_bytes + bytes > TEXT_MAX) return;
            const void *from = is_word ? (const void *)words[point - WORDS] : letter;
            (void)memcpy(&self->text[self->text_bytes], from, bytes);
            self->text_bytes += bytes;
        } else if (self->cuts_count < TOKENS_MAX) {
            const uint32_t count = self->cuts_count;
            if (count > 0 && self->cuts[count - 1U] == self->text_bytes) continue;
            self->cuts[count] = self->text_bytes;
            self->cuts_count += 1;
        }
    }
}

static uint32_t place_next(model *self) {
    uint32_t at = (next(self, 256) * 256U + next(self, 256)) % (self->text_bytes + 1U);
    while (at > 0 && bk_utf8_is_tail((uint8_t)self->text[at])) at -= 1;
    return at;
}

static void hints_add(model *self, uint32_t count) {
    static const char *const hints[] = {"", "x: ", "\xd7\x90\xd7\x91", "int \xd7\x90 "};
    for (uint32_t index = 0; index < count; index += 1) {
        const char *text = hints[next(self, 4)];
        const uint32_t at = place_next(self);
        const bool has_width = text[0] == '\0' || next(self, 2) == 1;
        const bk_hint_options options = {.mark = {.range = {.start = at, .end = at}},
            .is_after = next(self, 2) == 1,
            .text = (const uint8_t *)text,
            .text_bytes = (uint32_t)strlen(text),
            .width = has_width ? 7U + next(self, 40) : 0};
        bk_mark added;
        TEST_CHECK(bk_projection_hint_add(&self->projection, &options, &added) == BK_OK);
    }
}

static void marks_add(model *self, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t a = place_next(self);
        const uint32_t b = next(self, 2) == 0 ? a : place_next(self);
        const model_mark mark = {
            .start = a < b ? a : b, .end = a < b ? b : a, .is_from_right = next(self, 3) != 0};
        const bk_decoration_options options = {.range = {.start = mark.start, .end = mark.end},
            .decoration = {
                .flags = mark.is_from_right ? BK_DECORATION_FROM_RIGHT : BK_DECORATION_FROM_LEFT}};
        bk_mark added;
        TEST_CHECK(bk_decorations_add(&self->decorations, &options, &added) == BK_OK);
        self->marks[self->marks_count] = mark;
        self->marks_count += 1;
    }
}

static void given_add(model *self) {
    static bk_given_token tokens[TOKENS_MAX];
    uint32_t count = 0;
    for (uint32_t index = 0; index + 1U < self->cuts_count; index += 1) {
        tokens[count] = (bk_given_token){
            .start = self->cuts[index], .end = self->cuts[index + 1U], .value = index};
        count += 1;
    }
    const bk_given_answer answer = {.version = self->document->version,
        .range = {.end = self->text_bytes},
        .tokens = tokens,
        .count = count};
    uint32_t left_out = 0;
    TEST_CHECK(bk_given_set(&self->given, &answer, &left_out) == BK_OK);
    TEST_CHECK(left_out == 0);
}

static void model_open(model *self) {
    static const uint32_t columns[] = {0, 0, 3, 7, 12, 40};
    static const uint32_t memories[] = {LINE_MAX, LINE_MAX, 80, 40};
    const uint32_t direction = next(self, 3);
    const uint32_t width = next(self, 3) * 20U * NARROW;
    const uint32_t row_width = columns[next(self, 6)] * NARROW;
    const uint32_t indent = next(self, 3);
    const bool is_shown = next(self, 4) == 0;
    self->bytes_max = memories[next(self, 4)];
    const uint32_t rows_max = next(self, 3) == 0 ? 30U : self->bytes_max;
    const uint32_t hints = next(self, HINTS_MAX + 1U);
    const uint32_t marks = next(self, 3) == 0 ? next(self, MARKS_MAX + 1U) : 0;
    self->change = next(self, 6);
    const uint32_t places = self->at;
    // What says where they are is before the text.
    self->at += 6U * (hints + marks);
    if (self->at > self->action_count) self->at = self->action_count;
    text_read(self);
    self->document = app_document(&self->memory, self->text, 1U << 16U);
    self->rules = (bk_line_rules){
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .indent = (bk_wrapping_indent)indent,
        .row_width = row_width};
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {.spans_max = 512,
        .zones_max = 1,
        .tall_max = 1,
        .hints_max = HINTS_MAX + 1U,
        .hint_text_max = 512,
        .long_lines = {.parts_max = 16,
            .part_bytes = 128,
            .line_bytes = 256,
            .exact_bytes = 1U << 20U,
            .step_rows = 8}};
    self->projection = bk_projection_create(&arena, &limits);
    self->decorations = bk_decorations_create(&arena, MARKS_MAX);
    self->given = bk_given_create(&arena, 1024, true);
    self->order = bk_row_order_create(&arena, self->bytes_max);
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &self->rules) == BK_OK);
    TEST_CHECK(bk_decorations_attach(&self->decorations, self->document) == BK_OK);
    TEST_CHECK(bk_given_attach(&self->given, self->document) == BK_OK);
    self->at = places;
    hints_add(self, hints);
    marks_add(self, marks);
    given_add(self);
    self->how = (bk_row_order_rules){.decorations = &self->decorations,
        .given = {&self->given},
        .direction = (bk_row_direction)direction,
        .row_bytes_max = rows_max,
        .width = width,
        .is_control_shown = is_shown};
}

static void model_close(model *self) {
    bk_given_detach(&self->given);
    bk_decorations_detach(&self->decorations, self->document);
    bk_projection_detach(&self->projection);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// What a row should be ----------------------------------------------------------------------------

static bool is_isolate(bk_bidi_class kind) {
    return kind == BK_BIDI_LRI || kind == BK_BIDI_RLI || kind == BK_BIDI_FSI;
}

static uint32_t base_of(const model *self) {
    const bk_projection_line *line = &self->projection.line;
    int32_t sum = 0;
    for (uint32_t index = 0; index < self->marks_count; index += 1) {
        const model_mark *mark = &self->marks[index];
        if (mark->start > line->end || mark->end < line->start) continue;
        sum += mark->is_from_right ? 1 : -1;
    }
    if (sum != 0) return sum > 0 ? 1U : 0U;
    if (self->how.direction != BK_ROW_BY_TEXT) return (uint32_t)self->how.direction;
    uint32_t depth = 0;
    uint32_t at = line->start;
    while (at < line->end) {
        const uint8_t *letter = (const uint8_t *)&self->text[at];
        at += bk_utf8_letter_bytes(letter, line->end - at);
        if (at - line->start > self->bytes_max) return 0;
        const bk_bidi_class kind = bk_bidi_classify(bk_utf8_point(letter));
        if (is_isolate(kind)) depth += 1;
        if (kind == BK_BIDI_PDI && depth > 0) depth -= 1;
        if (depth > 0) continue;
        if (kind == BK_BIDI_L) return 0;
        if (kind == BK_BIDI_R || kind == BK_BIDI_AL) return 1;
    }
    return 0;
}

// Which bytes of the line with its hints start a part, and which ones are of a box.
static void parts_mark(const model *self, bool *cuts, bool *boxes) {
    const bk_projection_line *line = &self->projection.line;
    const bk_line_rows *rows = &line->rows;
    for (uint32_t index = 0; index + 1U < self->cuts_count; index += 1) {
        for (uint32_t end = 0; end < 2; end += 1) {
            const uint32_t place = self->cuts[index + end];
            if (place <= line->start || place >= line->end) continue;
            uint32_t at = place - line->start;
            for (uint32_t hint = 0; hint < rows->hints_count; hint += 1) {
                if (rows->hints[hint].at <= place - line->start) at += rows->hints[hint].bytes;
            }
            cuts[at] = true;
        }
    }
    for (uint32_t index = 0; index < rows->hints_count; index += 1) {
        const bk_row_hint *hint = &rows->hints[index];
        const uint32_t start = hint->at + hint->before;
        if (hint->bytes == 0) continue;
        cuts[start] = true;
        cuts[start + hint->bytes] = true;
        if (bk_hints_entry(&self->projection.hints, hint->index)->width == 0) continue;
        for (uint32_t at = 0; at < hint->bytes; at += 1) boxes[start + at] = true;
    }
}

// The levels of some bytes of the line, as if they were all of it.
static void levels_find(
    const model *self, model_row *to, uint32_t start, uint32_t bytes, uint32_t *levels) {
    static uint8_t text[LINE_MAX];
    static uint32_t points[LINE_MAX];
    static uint32_t found[LINE_MAX];
    static bool cuts[LINE_MAX];
    bool line_cuts[LINE_MAX + 1U] = {false};
    bool boxes[LINE_MAX + 1U] = {false};
    const bk_view_row part = {.line = to->row.line, .joined = start, .bytes = bytes};
    TEST_CHECK(bk_row_text_copy(&self->projection, &part, text, LINE_MAX) == bytes);
    parts_mark(self, line_cuts, boxes);
    uint32_t count = 0;
    for (uint32_t at = 0; at < bytes; at += 1) {
        const bool is_box = boxes[start + at];
        if (!is_box && bk_utf8_is_tail(text[at])) continue;
        points[count] = is_box ? '|' : bk_utf8_point(&text[at]);
        cuts[count] = at > 0 && line_cuts[start + at];
        count += 1;
    }
    const bidi_model_line line = {.points = points,
        .cuts = cuts,
        .count = count,
        .base = to->base,
        .is_control_shown = self->how.is_control_shown};
    bidi_model_levels(&line, found);
    count = 0;
    for (uint32_t at = 0; at < bytes; at += 1) {
        const bool is_letter = boxes[start + at] || !bk_utf8_is_tail(text[at]);
        if (is_letter) count += 1;
        TEST_CHECK(count > 0 && count <= LINE_MAX);
        levels[at] = found[count - 1U];
    }
    for (uint32_t at = 0; at <= to->bytes; at += 1) {
        to->cuts[at] = line_cuts[to->row.joined + at];
    }
    // L1, for the blanks at the end of the row. A box is not one.
    const uint32_t first = to->row.joined - start;
    uint32_t blanks = to->bytes;
    for (uint32_t at = to->bytes; at > 0; at -= 1) {
        const uint32_t byte = first + at - 1U;
        if (boxes[start + byte]) break;
        if (bk_utf8_is_tail(text[byte])) continue;
        const uint32_t point = bk_utf8_point(&text[byte]);
        const bk_bidi_class kind = bk_bidi_classify(point);
        const bool is_moving = is_isolate(kind) || kind == BK_BIDI_PDI;
        const bool is_blank = kind == BK_BIDI_WS || (is_moving && !self->how.is_control_shown);
        const bool is_control = point < ' ' && self->how.is_control_shown;
        const bool is_removed = (kind == BK_BIDI_BN && !is_control) ||
                                (kind == BK_BIDI_RLO && !self->how.is_control_shown);
        if (is_blank) blanks = at - 1U;
        if (!is_blank && !is_removed) break;
    }
    for (uint32_t at = blanks; at < to->bytes; at += 1) levels[first + at] = to->base;
}

static bk_row_letters letters_of(const model *self, const model_row *row) {
    return (bk_row_letters){
        .projection = &self->projection, .row = &row->row, .text = row->text, .bytes = row->bytes};
}

// L2, letter by letter.
static void letters_turn(model_row *to) {
    uint32_t deepest = 0;
    for (uint32_t index = 0; index < to->count; index += 1) {
        to->seen[index] = index;
        if (to->letter_levels[index] > deepest) deepest = to->letter_levels[index];
    }
    for (uint32_t level = deepest; level > 0; level -= 1) {
        for (uint32_t start = 0; start < to->count; start += 1) {
            uint32_t end = start;
            while (end < to->count && to->letter_levels[to->seen[end]] >= level) end += 1;
            for (uint32_t low = start, high = end; low + 1U < high; low += 1) {
                high -= 1;
                const uint32_t kept = to->seen[low];
                to->seen[low] = to->seen[high];
                to->seen[high] = kept;
            }
            start = end;
        }
    }
}

static void row_make(const model *self, const bk_view_row *row, model_row *to, bool *is_part) {
    static uint32_t levels[LINE_MAX];
    const bk_projection_line *line = &self->projection.line;
    uint32_t whole = line->end - line->start;
    for (uint32_t at = 0; at < line->rows.hints_count; at += 1) {
        whole += line->rows.hints[at].bytes;
    }
    to->row = *row;
    to->bytes = bk_row_text_fit(&self->projection, row, self->how.row_bytes_max);
    to->base = base_of(self);
    TEST_CHECK(bk_row_text_copy(&self->projection, row, to->text, to->bytes) == to->bytes);
    *is_part = whole > self->bytes_max;
    const uint32_t start = *is_part ? row->joined : 0;
    levels_find(self, to, start, *is_part ? to->bytes : whole, levels);
    (void)memcpy(to->levels, &levels[row->joined - start], to->bytes * sizeof(levels[0]));
    const bk_row_letters own = letters_of(self, to);
    bool is_rough = false;
    to->count = bk_row_letters_copy(&own, 0, to->letters, LETTERS_MAX, &is_rough);
    TEST_CHECK(to->count <= LETTERS_MAX);
    uint32_t last = to->base;
    for (uint32_t index = to->count; index > 0; index -= 1) {
        const uint32_t first = to->letters[index - 1U].range.start;
        // A hint without letters goes with what is after it, or with the last letter.
        if (first < to->bytes) {
            last = to->levels[first];
        } else if (to->bytes > 0) {
            uint32_t letter = index - 1U;
            while (to->letters[letter].range.start == to->bytes) letter -= 1;
            last = to->levels[to->letters[letter].range.start];
        }
        to->letter_levels[index - 1U] = last;
    }
    letters_turn(to);
    const uint64_t end = bk_row_width(&own, &is_rough);
    TEST_CHECK(!is_rough);
    to->left = row->start_width;
    if (to->base == 1U) to->left = self->how.width > end ? self->how.width - end : 0;
    uint64_t left = to->left;
    for (uint32_t index = 0; index < to->count; index += 1) {
        const bk_row_letter *letter = &to->letters[to->seen[index]];
        bk_row_letter *place = &to->places[to->seen[index]];
        *place = (bk_row_letter){.range = letter->range, .left = left};
        left += letter->right - letter->left;
        place->right = left;
    }
    to->right = left;
}

// What is asked ----------------------------------------------------------------------------------

static bool letter_is_from_right(const model_row *row, uint32_t letter) {
    TEST_CHECK(letter < LETTERS_MAX);
    return row->letter_levels[letter] % 2U == 1U;
}

static void cursors_check(const model *self, const model_row *row) {
    bool is_rough = false;
    bk_row_near near = {.is_there = false};
    for (uint32_t index = 0; index <= row->count; index += 1) {
        const uint32_t at = index < row->count ? row->letters[index].range.start : row->bytes;
        // The first thing that starts there, and the last letter that ends there.
        uint32_t after = index;
        while (after > 0 && row->letters[after - 1U].range.start == at) after -= 1;
        uint32_t before = after;
        uint64_t x = row->left;
        if (row->count == 0) {
            if (row->base == 1U) x = row->right;
        } else if (at == row->bytes && row->bytes > 0) {
            before -= 1;
            x = letter_is_from_right(row, before) ? row->places[before].left
                                                  : row->places[before].right;
        } else {
            x = letter_is_from_right(row, after) ? row->places[after].right
                                                 : row->places[after].left;
            if (before > 0 && !row->cuts[at]) {
                before -= 1;
                const uint64_t other = letter_is_from_right(row, before)
                                           ? row->places[before].left
                                           : row->places[before].right;
                if (other < x) x = other;
            }
        }
        TEST_CHECK(bk_row_order_x(&self->order, at, &is_rough) == x);
        TEST_CHECK(bk_row_order_x_near(&self->order, at, &near, &is_rough) == x);
        uint32_t letter = at < row->bytes ? after : row->count - 1U;
        while (letter < row->count &&
               row->letters[letter].range.start == row->letters[letter].range.end &&
               (at < row->bytes ? letter + 1U < row->count : letter > 0)) {
            letter = at < row->bytes ? letter + 1U : letter - 1U;
        }
        const bool is_from_right = row->bytes == 0 ? row->base == 1U
                                                   : letter_is_from_right(row, letter);
        TEST_CHECK(bk_row_order_letter_is_from_right(&self->order, at) == is_from_right);
        const bk_row_order_box none = bk_row_order_around(&self->order, at, at, &is_rough);
        TEST_CHECK(none.left == x && none.right == x);
    }
    TEST_CHECK(!is_rough);
}

static void letters_check(const model *self, const model_row *row) {
    static bk_row_letter found[LETTERS_MAX];
    (void)memcpy(found, row->letters, row->count * sizeof(found[0]));
    const uint32_t half = row->count / 2U;
    bk_row_order_letters(&self->order, found, half);
    bk_row_order_letters(&self->order, &found[half], row->count - half);
    for (uint32_t index = 0; index < row->count; index += 1) {
        TEST_CHECK(found[index].left == row->places[index].left);
        TEST_CHECK(found[index].right == row->places[index].right);
    }
}

static void runs_check(const model *self, const model_row *row) {
    uint64_t left = row->left;
    uint32_t bytes = 0;
    uint32_t seen = 0;
    for (uint32_t index = 0; index < self->order.runs_count; index += 1) {
        const bk_row_order_seen run = bk_row_order_run_seen(&self->order, index);
        TEST_CHECK(run.left == left);
        TEST_CHECK(run.left <= run.right);
        left = run.right;
        bytes += run.range.end - run.range.start;
        while (seen < row->count && row->places[row->seen[seen]].right <= run.right &&
               row->letter_levels[row->seen[seen]] == run.level) {
            const bk_row_range range = row->places[row->seen[seen]].range;
            const bool is_empty = range.start == range.end;
            if (!is_empty && (range.start < run.range.start || range.end > run.range.end)) break;
            seen += 1;
        }
    }
    TEST_CHECK(left == row->right);
    TEST_CHECK(bytes == row->bytes);
    TEST_CHECK(seen == row->count);
}

static void clicks_check(const model *self, const model_row *row) {
    const bk_row_letters own = letters_of(self, row);
    const uint64_t most = row->right + SPACE;
    bool is_rough = false;
    for (uint64_t x = 0; x <= most; x += 1) {
        const bk_row_order_hit hit = bk_row_order_at(&self->order, x, &is_rough);
        TEST_CHECK(hit.at <= row->bytes);
        if (x < row->left || x > row->right) {
            const bool is_before = (x < row->left) == (row->base == 0);
            TEST_CHECK(hit.at == (is_before ? 0 : row->bytes));
            TEST_CHECK(hit.is_past == !is_before);
            continue;
        }
        TEST_CHECK(!hit.is_past);
        // The last thing with a width that starts at it or before.
        uint32_t under = NONE;
        for (uint32_t index = 0; index < row->count; index += 1) {
            const bk_row_letter *place = &row->places[row->seen[index]];
            if (place->left < place->right && place->left <= x) under = row->seen[index];
        }
        if (under == NONE) continue;
        const bk_row_letter *letter = &row->letters[under];
        const bk_row_letter *place = &row->places[under];
        const uint64_t inside = letter_is_from_right(row, under) ? place->right - x
                                                                 : x - place->left;
        TEST_CHECK(hit.width == letter->left + inside);
        const bool is_start = inside < place->right - place->left - inside;
        const uint32_t expected = is_start ? letter->range.start : letter->range.end;
        // What has no width may be on both sides of the same place.
        TEST_CHECK(hit.at == expected || bk_row_width_before(&own, hit.at, &is_rough) ==
                                             bk_row_width_before(&own, expected, &is_rough));
    }
    TEST_CHECK(!is_rough);
}

static void boxes_check(const model *self, const model_row *row, uint32_t start, uint32_t end) {
    bool is_rough = false;
    bk_row_order_boxes walk = bk_row_order_boxes_of(&self->order, start, end, &is_rough);
    bk_row_order_box found;
    uint64_t left = 0;
    uint64_t right = 0;
    bool has_box = false;
    bk_row_order_box all = {.left = 0};
    bool has_all = false;
    for (uint32_t index = 0; index <= row->count; index += 1) {
        bool is_in = false;
        const bk_row_letter *place = NULL;
        if (index < row->count) {
            place = &row->places[row->seen[index]];
            const bk_row_range range = place->range;
            const bool is_empty = range.start == range.end;
            // A hint without letters is in the middle of what is around it.
            is_in = is_empty ? range.start >= start &&
                                   (range.start < end || (end == row->bytes && start < end))
                             : range.start < end && range.end > start;
            if (place->left == place->right) continue;
        }
        if (is_in && has_box && place->left == right) {
            right = place->right;
            continue;
        }
        if (is_in || (index == row->count && has_box)) {
            if (has_box) {
                TEST_CHECK(bk_row_order_boxes_next(&self->order, &walk, &found));
                TEST_CHECK(found.left == left && found.right == right);
                if (!has_all) all.left = left;
                all.right = right;
                has_all = true;
            }
            has_box = is_in;
            if (is_in) left = place->left;
            if (is_in) right = place->right;
        }
    }
    TEST_CHECK(!bk_row_order_boxes_next(&self->order, &walk, &found));
    if (!has_all) return;
    const bk_row_order_box around = bk_row_order_around(&self->order, start, end, &is_rough);
    TEST_CHECK(around.left == all.left && around.right == all.right);
}

// What is measured from the last question is the same, whether it is before or after it.
static void near_check(const model *self, bk_row_range range, bk_row_near *near) {
    bool is_rough = false;
    bk_row_order_boxes walk = bk_row_order_boxes_of(
        &self->order, range.start, range.end, &is_rough);
    bk_row_order_boxes other = bk_row_order_boxes_near(&self->order, range, near, &is_rough);
    bk_row_order_box box;
    bk_row_order_box found;
    while (bk_row_order_boxes_next(&self->order, &walk, &box)) {
        TEST_CHECK(bk_row_order_boxes_next(&self->order, &other, &found));
        TEST_CHECK(found.left == box.left && found.right == box.right);
    }
    TEST_CHECK(!bk_row_order_boxes_next(&self->order, &other, &found));
    TEST_CHECK(!is_rough);
}

static void selections_check(const model *self, const model_row *row) {
    if (row->count == 0) return;
    const uint32_t step = 1U + (row->count / 12U);
    bk_row_near near = {.is_there = false};
    for (uint32_t first = 0; first < row->count; first += step) {
        for (uint32_t last = first; last < row->count; last += step) {
            const bk_row_range range = {
                .start = row->letters[first].range.start, .end = row->letters[last].range.end};
            boxes_check(self, row, range.start, range.end);
            near_check(self, range, &near);
        }
    }
    near_check(self, (bk_row_range){.end = row->bytes}, &near);
    boxes_check(self, row, 0, row->bytes);
}

static void row_check(model *self, uint32_t number, row_order_counts *counts) {
    static model_row expected;
    const bk_view_row row = bk_projection_row(&self->projection, number);
    bool is_part = false;
    row_make(self, &row, &expected, &is_part);
    bool is_ordered = expected.base == 1U;
    for (uint32_t index = 0; index < expected.count; index += 1) {
        is_ordered = is_ordered || letter_is_from_right(&expected, index);
    }
    bool is_rough = false;
    static uint8_t text[LINE_MAX];
    const uint32_t bytes = bk_row_text_copy(&self->projection, &row, text, LINE_MAX);
    TEST_CHECK(bytes == row.bytes);
    TEST_CHECK(!bk_row_order_is_plain(&self->order, &row, text) || !is_ordered);
    TEST_CHECK(bk_row_order_open(&self->order, &row, &is_rough) == is_ordered);
    TEST_CHECK(!bk_row_order_is_plain(&self->order, &row, text) || !is_ordered);
    TEST_CHECK(bk_row_order_open(&self->order, &row, &is_rough) == is_ordered);
    TEST_CHECK(!is_rough);
    counts->rows += 1;
    if (!is_ordered) return;
    counts->ordered += 1;
    counts->from_right += expected.base;
    counts->in_parts += is_part ? 1U : 0U;
    TEST_CHECK(bk_row_order_is_from_right(&self->order) == (expected.base == 1U));
    TEST_CHECK(self->order.left == expected.left);
    TEST_CHECK(self->order.right == expected.right);
    TEST_CHECK(bk_row_order_number(&self->order) != 0);
    letters_check(self, &expected);
    runs_check(self, &expected);
    cursors_check(self, &expected);
    clicks_check(self, &expected);
    selections_check(self, &expected);
}

// Something that the order depends on, or nothing.
static void something_changes(model *self) {
    uint32_t at = self->text_bytes / 2U;
    while (at > 0 && bk_utf8_is_tail((uint8_t)self->text[at])) at -= 1;
    if (self->change == 1) {
        self->how.direction = (bk_row_direction)(((uint32_t)self->how.direction + 1U) % 3U);
    }
    if (self->change == 2) self->how.is_control_shown = !self->how.is_control_shown;
    if (self->change == 3 && self->marks_count < MARKS_MAX) {
        const model_mark mark = {.start = at, .end = at, .is_from_right = at % 2U == 0};
        const bk_decoration_options options = {.range = {.start = at, .end = at},
            .decoration = {
                .flags = mark.is_from_right ? BK_DECORATION_FROM_RIGHT : BK_DECORATION_FROM_LEFT}};
        bk_mark added;
        TEST_CHECK(bk_decorations_add(&self->decorations, &options, &added) == BK_OK);
        self->marks[self->marks_count] = mark;
        self->marks_count += 1;
    }
    if (self->change == 4) {
        bk_given_clear(&self->given);
        self->cuts_count = 0;
    }
    if (self->change == 5) {
        const bk_hint_options options = {.mark = {.range = {.start = at, .end = at}},
            .text = (const uint8_t *)"\xd7\x90",
            .text_bytes = 2};
        bk_mark added;
        TEST_CHECK(bk_projection_hint_add(&self->projection, &options, &added) == BK_OK);
    }
    bk_row_order_start(&self->order, &self->projection, &self->how);
}

// Once all is measured, the line at hand stays.
static void nothing_changes(model *self, row_order_counts *counts) {
    while (bk_projection_step(&self->projection)) TEST_CHECK(self->text_bytes > 0);
    const uint32_t row = bk_projection_rows(&self->projection) - 1U;
    bk_row_order_start(&self->order, &self->projection, &self->how);
    row_check(self, row, counts);
    const uint32_t line = self->order.line;
    bk_row_order_start(&self->order, &self->projection, &self->how);
    TEST_CHECK(self->order.line == line);
    row_check(self, row, counts);
}

void row_order_model_run(const uint8_t *actions, uint32_t action_count, row_order_counts *counts) {
    static model self;
    (void)memset(&self, 0, sizeof(self));
    self.actions = actions;
    self.action_count = action_count;
    model_open(&self);
    bk_row_order_start(&self.order, &self.projection, &self.how);
    for (uint32_t row = 0; row < bk_projection_rows(&self.projection); row += 1) {
        row_check(&self, row, counts);
    }
    nothing_changes(&self, counts);
    something_changes(&self);
    // The line at hand is the last one, and how many rows there are is known.
    while (bk_projection_step(&self.projection)) TEST_CHECK(self.text_bytes > 0);
    const uint32_t rows = bk_projection_rows(&self.projection);
    for (uint32_t back = 1; back <= rows && back <= AGAIN_MAX; back += 1) {
        row_check(&self, rows - back, counts);
    }
    model_close(&self);
}
