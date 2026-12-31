#include "growth.h"

#include "blinky.h"
#include "blinky_grammars.h"
#include "blinky_vim.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_BYTES_MAX 64U
#define CURSORS_MAX 10000U
#define COLUMN_PIXELS 8U
#define ROW_PIXELS 16U
#define COLUMNS 120U
#define ROWS 50U
#define LATER_LINES 1000U
#define KEYS_MAX 128U
#define FIFTHS 5U

// The text ----------------------------------------------------------------------------------------

typedef struct written {
    char *text;
    uint64_t bytes;
    uint64_t *lines; // Where each one starts.
} written;

static void write_line(written *self, const char *line) {
    const size_t bytes = strlen(line);
    TEST_CHECK(bytes < LINE_BYTES_MAX);
    memcpy(&self->text[self->bytes], line, bytes);
    self->bytes += bytes;
}

static void write_code(written *self, uint32_t line) {
    char text[LINE_BYTES_MAX];
    const uint32_t kind = line % 10U;
    int bytes = 0;
    if (kind == 0) {
        bytes = snprintf(text, sizeof(text), "function name%u(left, right) {\n", line);
    } else if (kind == 4U) {
        bytes = snprintf(text, sizeof(text), "    if (left) return [right, %u];  \n", line);
    } else if (kind == 9U) {
        bytes = snprintf(text, sizeof(text), "}\n");
    } else {
        bytes = snprintf(
            text, sizeof(text), "    const value%u = other(%u, \"text\");\n", line, line);
    }
    TEST_CHECK(bytes > 0 && (uint32_t)bytes < sizeof(text));
    write_line(self, text);
}

static void write_one(written *self, growth_text kind, uint32_t line, uint32_t size) {
    const bool is_last = line + 1U == size;
    if (kind == GROWTH_CODE) write_code(self, line);
    if (kind == GROWTH_SAME) write_line(self, "    same(value);\n");
    if (kind == GROWTH_BLANK) write_line(self, "\n");
    if (kind == GROWTH_BLANKS) write_line(self, "    \n");
    if (kind == GROWTH_COMMENT) {
        write_line(self, line == 0 ? "/* first\n" : (is_last ? "last */\n" : "a comment\n"));
    }
    if (kind == GROWTH_NEST) write_line(self, line < size / 2U ? "x({\n" : "})\n");
    if (kind == GROWTH_LONG) write_line(self, "word(1) ");
    if (kind == GROWTH_LETTERS) write_line(self, "a");
    if (kind == GROWTH_SPACES) write_line(self, " ");
    if (kind == GROWTH_FLAGS) {
        // With one, only the large text is over the size where a long line is looked at in pieces.
        write_line(self, "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8\xF0\x9F\x87\xAB\xF0\x9F\x87\xB7");
    }
    if (kind == GROWTH_SIGNS) write_line(self, "+ ");
    if (kind == GROWTH_PAIRS) write_line(self, "()");
    if (kind == GROWTH_APART) write_line(self, line % 2U == 0 ? "()" : "+ ");
    if (kind == GROWTH_TAGS) write_line(self, "<p>one<br>two</p>\n");
    if (kind == GROWTH_QUOTES) write_line(self, "=\"<a \"\n");
    const uint32_t fifth = size / FIFTHS;
    TEST_CHECK(fifth > 0);
    if (kind == GROWTH_BLOCKS) write_line(self, (line + 1U) % fifth == 0 ? "\n" : "a\n");
    if (kind == GROWTH_ENDS) write_line(self, line % fifth == 0 ? "x" : " ");
}

static written text_write(const growth_row *row, uint32_t size) {
    written self = {.text = malloc((size_t)size * LINE_BYTES_MAX),
        .lines = malloc(((size_t)size + 1U) * sizeof(uint64_t))};
    TEST_CHECK(self.text != NULL && self.lines != NULL);
    for (uint32_t line = 0; line < size; line += 1) {
        self.lines[line] = self.bytes;
        write_one(&self, row->text, line, size);
        const uint32_t next = line + 1U;
        if (row->has_fifths && next < size && next % (size / FIFTHS) == 0) write_line(&self, "\n");
    }
    self.lines[size] = self.bytes;
    return self;
}

// The objects -------------------------------------------------------------------------------------

static void readers_open(growth_world *self, blk_allocator allocator) {
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .allocator = allocator,
        .document = self->document,
        .languages = self->languages,
        .language = 0};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = allocator,
        .document = self->document,
        .colours = self->colours};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .allocator = allocator,
        .document = self->document,
        .languages = self->languages,
        .language = 0};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->editor, self->indents) == BLK_OK);
    const blk_folds_options folds = {
        .size = sizeof(folds), .allocator = allocator, .editor = self->editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
    TEST_CHECK(blk_growing_create(&allocator, CURSORS_MAX, &self->growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(self->editor, self->growing, 0) == BLK_OK);
}

static void view_open(growth_world *self, const growth_row *row, blk_allocator allocator) {
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.width = COLUMNS * COLUMN_PIXELS;
    settings.height = ROWS * ROW_PIXELS;
    settings.row_height = ROW_PIXELS;
    settings.units = 1;
    settings.narrow = COLUMN_PIXELS;
    settings.wide = 2U * COLUMN_PIXELS;
    settings.control = COLUMN_PIXELS;
    settings.wrap = BLK_WRAP_ON;
    const blk_view_options options = {.size = sizeof(options),
        .allocator = allocator,
        .editor = self->editor,
        .row_bytes_max = row->bidi,
        .zones_max = CURSORS_MAX,
        .settings = &settings,
        .bidi_bytes_max = row->bidi};
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
    const blk_bracket_looks looks = {.size = sizeof(looks),
        .shows = BLK_BRACKETS_SHOW_ALWAYS,
        .match = {.look = 1, .paint = BLK_PAINT_BACK},
        .look_first = 2,
        .looks_count = 6,
        .look_unexpected = 8};
    TEST_CHECK(blk_view_brackets_set(self->view, &looks) == BLK_OK);
    TEST_CHECK(
        blk_decorations_create(&allocator, self->document, 20000, &self->decorations) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(self->view, self->decorations) == BLK_OK);
}

static void vim_open(growth_world *self, blk_allocator allocator) {
    const blk_vim_options options = {.size = sizeof(options), .allocator = allocator};
    TEST_CHECK(blk_vim_create(&options, &self->vim) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(
                   self->vim, self->document, self->editor, self->view, &self->window) == BLK_OK);
}

/// Which cursor comes at some turn.
static uint32_t cursor_at(growth_order order, uint32_t turn, uint32_t size) {
    TEST_CHECK(turn < size && size % FIFTHS == 0);
    if (order == GROWTH_BACKWARDS) return size - 1U - turn;
    if (order == GROWTH_DEALT) return (turn % FIFTHS * (size / FIFTHS)) + (turn / FIFTHS);
    return turn;
}

static void cursors_put(growth_world *self, const growth_row *row, const written *text) {
    static blk_selection places[CURSORS_MAX];
    uint32_t count = 1;
    uint64_t place = text->lines[self->size / 2U];
    if (row->cursors == GROWTH_START) place = 0;
    if (row->cursors == GROWTH_END) place = text->bytes;
    places[0] = (blk_selection){.anchor = place, .cursor = place};
    if (row->cursors == GROWTH_ALL) places[0] = (blk_selection){.anchor = 0, .cursor = text->bytes};
    if (row->cursors >= GROWTH_LINES) {
        TEST_CHECK(self->size <= CURSORS_MAX);
        for (count = 0; count < self->size; count += 1) {
            const bool is_back = row->cursors == GROWTH_BACK;
            const growth_order order = is_back ? GROWTH_BACKWARDS : row->order;
            const uint32_t line = cursor_at(order, count, self->size);
            const uint64_t bytes = text->lines[line + 1U] - text->lines[line];
            place = text->lines[line] + (bytes > 5U ? 4U : bytes - 1U);
            places[count] = (blk_selection){.anchor = place, .cursor = place};
        }
    }
    TEST_CHECK(blk_editor_select(self->editor, places, count, NULL) == BLK_OK);
    place = places[0].cursor;
    TEST_CHECK(blk_view_reveal(self->view, place, place, BLK_REVEAL_CENTER, 0) == BLK_OK);
}

void growth_world_open(growth_world *self, const growth_row *row, uint32_t size) {
    *self = (growth_world){.size = size};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_grammar *grammar = row->is_ruby ? blk_grammar_ruby() : blk_grammar_typescript();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    written text = text_write(row, size);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text.text,
        .text_bytes = text.bytes,
        .text_bytes_max = text.bytes + (UINT64_C(1) << 25U)};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = allocator,
        .document = self->document,
        .text_bytes_max = 1U << 23U,
        .undo_groups_max = CURSORS_MAX};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
    readers_open(self, allocator);
    view_open(self, row, allocator);
    vim_open(self, allocator);
    cursors_put(self, row, &text);
    free(text.text);
    free(text.lines);
    growth_frame(self);
    (void)growth_rest(self);
    growth_frame(self);
}

void growth_world_close(growth_world *self) {
    blk_vim_destroy(self->vim);
    if (self->finding != NULL) {
        blk_view_finding_set(self->view, NULL);
        blk_finding_destroy(self->finding);
    }
    blk_view_destroy(self->view);
    blk_decorations_destroy(self->decorations);
    blk_folds_destroy(self->folds);
    blk_editor_destroy(self->editor);
    blk_growing_destroy(self->growing);
    blk_document_indents_destroy(self->indents);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    blk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

// Each step ---------------------------------------------------------------------------------------

void growth_frame(growth_world *self) {
    for (uint32_t turn = 0;; turn += 1) {
        TEST_CHECK(turn < 1000U);
        blk_frame frame = {.size = sizeof(frame)};
        TEST_CHECK(blk_view_frame(self->view, &frame) == BLK_OK);
        TEST_CHECK(frame.rows_count > 0);
        if (frame.is_late == 0) return;
    }
}

// Counts a call that began with `before`, and answers where the next one begins.
static uint64_t longest_look(uint64_t *longest, uint64_t before) {
    const uint64_t now = growth_work();
    TEST_CHECK(now >= before);
    if (now - before > *longest) *longest = now - before;
    return now;
}

static bool rest_step(growth_world *self, uint64_t *longest) {
    uint64_t before = growth_work();
    bool is_over = blk_document_colours_run(self->colours, LATER_LINES) == 1;
    before = longest_look(longest, before);
    is_over = blk_document_brackets_run(self->brackets, LATER_LINES) == 1 && is_over;
    before = longest_look(longest, before);
    const bool has_indents = blk_document_indents_run(self->indents, LATER_LINES) == 1;
    (void)longest_look(longest, before);
    if (!has_indents) return false;
    uint32_t state = BLK_FOLDS_MORE;
    TEST_CHECK(blk_folds_step(self->folds, &state) == BLK_OK);
    if (self->finding != NULL)
        is_over = blk_finding_step(self->finding, LATER_LINES) == 1 && is_over;
    is_over = blk_view_step(self->view) == 1 && is_over;
    return is_over && state == BLK_FOLDS_DONE;
}

uint64_t growth_rest(growth_world *self) {
    uint64_t longest = 0;
    for (uint32_t turn = 0; !rest_step(self, &longest); turn += 1) {
        TEST_CHECK(turn < 100000U);
    }
    return longest;
}

void growth_keys(growth_world *self, const char *form) {
    char keys[KEYS_MAX] = "";
    char size[16];
    TEST_CHECK(snprintf(size, sizeof(size), "%u", self->size) > 0);
    for (const char *from = form; *from != 0; from += 1) {
        const char letter[2] = {*from, 0};
        test_text_add(keys, sizeof(keys), *from == '#' ? size : letter);
    }
    const blk_piece piece = {.text = (const uint8_t *)keys, .text_bytes = strlen(keys)};
    TEST_CHECK(blk_vim_keys(self->vim, self->window, piece, BLK_VIM_KEYS_MAP, 0) == BLK_OK);
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(self->vim, &event) == BLK_OK) {
        // What a command says is not looked at. Only room is waited for here.
        if ((event.flags & BLK_VIM_EVENT_WAITS) == 0) continue;
        TEST_CHECK(event.request == BLK_VIM_REQUEST_ROOM);
        TEST_CHECK(blk_document_reserve(self->document, event.missing_bytes) == BLK_OK);
        const blk_vim_reply reply = {.size = sizeof(reply)};
        TEST_CHECK(blk_vim_answer(self->vim, event.request_number, &reply, 0) == BLK_OK);
    }
}
