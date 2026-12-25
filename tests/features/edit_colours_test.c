// The colours of the new lines, compared with writing the edit and colouring all the text.
#include "features/edit_colours.h"

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "features/edit_lines.h"
#include "features/edit_piece.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define COLOURS_MAX 64U

typedef struct world {
    app_memory app;
    bk_languages *languages;
    bk_document *document;
    void *memory;
    bk_colours colours;
    bk_edit_lines lines;
    bk_edit_colours found;
} world;

static void world_layout(world *self, bk_arena *arena) {
    const bk_colours_limits limits = bk_colours_limits_usual(4096);
    const bk_edit_lines_limits lines = {.pieces = 1, .lines = 8, .text_bytes = 512};
    self->colours = bk_colours_create(arena, self->languages, &limits);
    self->lines = bk_edit_lines_create(arena, &lines);
    self->found = bk_edit_colours_create(arena, COLOURS_MAX, 8);
}

static void world_open(world *self, const char *text) {
    *self = (world){.document = NULL};
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    const blk_allocator allocator = app_allocator(&self->app);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    self->document = app_document(&self->app, text, 4096);
    bk_arena arena = bk_arena_measure();
    world_layout(self, &arena);
    self->memory = aligned_alloc(64, (size_t)((arena.used_bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->memory != NULL);
    arena = bk_arena_open(self->memory, arena.used_bytes);
    world_layout(self, &arena);
    bk_colours_open(&self->colours, self->document, 0);
}

static void world_close(world *self) {
    free(self->memory);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

static uint32_t type_at(const world *self, uint32_t at) {
    const bk_edit_span span = bk_edit_colours_get(&self->found, &self->lines, at, at + 1U);
    TEST_CHECK(span.end == span.start + 1U);
    TEST_CHECK(self->found.colours[span.start].end > at);
    return self->found.colours[span.start].type;
}

static void lines_check(const char *text, uint32_t start, uint32_t end, const char *with) {
    world self;
    world_open(&self, text);
    const bk_reader reader = bk_document_reader(self.document);
    const bk_edit_piece piece = {.edit = {.start = {start},
                                     .end = {end},
                                     .text = {(const uint8_t *)with, (uint32_t)strlen(with)}}};
    TEST_CHECK(bk_edit_lines_set(&self.lines, &reader, &piece, 1));
    const uint32_t first = self.lines.first;
    static uint8_t room[256];
    const bk_edit_before before = {.colours = &self.colours,
        .reader = &reader,
        .line = first,
        .room = room,
        .room_bytes = sizeof(room)};
    uint32_t state = 0;
    // Nobody coloured the lines before it. Without any, its state is the first one.
    const uint32_t last = bk_reader_end(&reader).of[BK_SUM_BREAKS];
    if ((first <= last ? first : last) > 0) {
        TEST_CHECK(!bk_edit_colours_before(&before, &state));
        const bk_edit_span none = bk_edit_colours_get(&self.found, &self.lines, 0, 1);
        TEST_CHECK(none.start == none.end);
    }
    uint32_t steps = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self.colours, &steps));
    TEST_CHECK(bk_edit_colours_before(&before, &state));
    TEST_CHECK(bk_edit_colours_set(&self.found, &self.colours, &self.lines, state));
    static uint32_t types[8][256];
    for (uint32_t line = 0; line < self.lines.new_count; line += 1) {
        const uint32_t size = bk_edit_lines_get(&self.lines, line).size;
        for (uint32_t at = 0; at < size; at += 1) {
            types[line][at] = type_at(&self, self.lines.starts[line] + at);
        }
    }
    // The document did not change, nor what it has.
    TEST_CHECK(bk_colours_is_complete(&self.colours));
    app_edit(self.document, start, end, with);
    for (uint32_t line = 0; line < self.lines.new_count; line += 1) {
        const bk_token *tokens = NULL;
        uint32_t count = 0;
        steps = UINT32_MAX;
        TEST_CHECK(bk_colours_line(&self.colours, first + line, &steps, &tokens, &count));
        const uint32_t size = bk_edit_lines_get(&self.lines, line).size;
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t next = index + 1U < count ? tokens[index + 1U].start : size;
            for (uint32_t at = tokens[index].start; at < next; at += 1) {
                TEST_CHECK(types[line][at] == tokens[index].type);
            }
        }
    }
    world_close(&self);
}

static void as_if_they_were_written(void) {
    lines_check("let a = 1;\nlet b = 2;\n", 15, 16, "total");
    lines_check("let a = 1;\nlet b = 2;\n", 10, 10, " /* one\ntwo */ let c = 'x';");
    lines_check("/* a\nlet b = 2;\n*/ let c;", 9, 10, "x */ let y");
    lines_check("let a = `x\ny`;\n", 11, 12, "${1 + 2}\nz");
    // After the last line, with the state that it leaves.
    lines_check("let a;", 6, 6, "\nlet b = 2;");
    lines_check("let a; /* b", 11, 11, "\nc */ let d;\nlet e;");
}

static void more_than_there_is_room_for(void) {
    world self;
    world_open(&self, "x");
    self.found.max = 9;
    const bk_reader reader = bk_document_reader(self.document);
    static const uint8_t with[] = "1 'a' 1 'b' 1 'c' 1 'd' 1 'e' 1 'f'";
    const bk_edit_piece piece = {
        .edit = {.start = {0}, .end = {1}, .text = {with, sizeof(with) - 1U}}};
    TEST_CHECK(bk_edit_lines_set(&self.lines, &reader, &piece, 1));
    uint32_t state = 0;
    TEST_CHECK(bk_colours_state(&self.colours, 0, &state) != BK_COLOURS_UNKNOWN);
    TEST_CHECK(bk_edit_colours_set(&self.found, &self.colours, &self.lines, state));
    // The last one goes on.
    const bk_edit_span span = bk_edit_colours_get(
        &self.found, &self.lines, 0, (uint32_t)sizeof(with) - 1U);
    TEST_CHECK(span.start == 0 && span.end == 9);
    TEST_CHECK(self.found.colours[8].end == sizeof(with) - 1U);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(as_if_they_were_written),
        TEST_CASE(more_than_there_is_room_for),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
