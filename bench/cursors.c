// How long a key takes with many cursors, and until the colours are right again.
//
// Usage: cursors_bench LINES CURSORS [LANGUAGE]
//
// First, a letter with the cursors over a text of LINES lines: 1,000 of them, one more, and
// CURSORS. Then the keys that look at the line of each cursor, with a quarter, a half and all of
// CURSORS in one line, `[0, 1, 2]`. And Tab on the blank lines of a Ruby file where nothing is
// indented, with a quarter, a half and all of CURSORS. The time of each one is the least of five.
// LANGUAGE is `ts` or `json`. One process is one run. Five are needed, pinned to one core, while
// the computer does nothing else.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "report.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINES_MAX (1U << 22U)
#define CURSORS_MAX 10000U
#define NUMBER_BYTES_MAX 8U
#define TIMES 5U

static const char line_text[] = "const value = [1, 2];\n";

typedef struct world {
    app_memory memory;
    blk_languages *languages;
    blk_document *document;
    blk_document_colours *colours;
    blk_editor *editor;
} world;

static blk_selection selections[CURSORS_MAX];

static void world_open(
    world *self, const blk_grammar *grammar, const char *text, uint64_t text_bytes) {
    *self = (world){.languages = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .text_bytes_max = text_bytes + (UINT64_C(1) << 24U)};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = allocator, .document = self->document};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
}

static void world_close(world *self) {
    blk_editor_destroy(self->editor);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    blk_languages_destroy(self->languages);
}

static double least_of(double least, uint64_t nanoseconds) {
    const double milliseconds = (double)nanoseconds / 1000000.0;
    return least < 0 || milliseconds < least ? milliseconds : least;
}

// A command, and how long it took. The text is as before at the end.
static uint64_t command_time(world *self, uint32_t kind, const char *letter) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)letter,
        .text_bytes = letter == NULL ? 0 : strlen(letter)};
    const uint64_t start = report_now();
    const blk_result result = blk_editor_do(self->editor, &command, NULL);
    const uint64_t time = report_now() - start;
    TEST_CHECK(result == BLK_OK);
    return time;
}

static void command_undo(world *self) {
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(self->editor, &undo, NULL) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
}

static void bench_letter(world *self, const report_about *about, uint32_t lines, uint32_t cursors) {
    TEST_CHECK(cursors <= lines);
    for (uint32_t index = 0; index < cursors; index += 1) {
        const uint64_t line = (uint64_t)index * lines / cursors;
        const uint64_t at = (line * (sizeof(line_text) - 1U)) + sizeof(line_text) - 2U;
        selections[index] = (blk_selection){.anchor = at, .cursor = at};
    }
    double key = -1;
    double colours = -1;
    for (uint32_t time = 0; time < TIMES; time += 1) {
        TEST_CHECK(blk_editor_select(self->editor, selections, cursors, NULL) == BLK_OK);
        key = least_of(key, command_time(self, BLK_DO_TYPE, "x"));
        const uint64_t start = report_now();
        TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
        colours = least_of(colours, report_now() - start);
        command_undo(self);
    }
    char what[96];
    (void)snprintf(what, sizeof(what), "milliseconds of a letter with %u cursors", cursors);
    report_value(about, what, key);
    (void)snprintf(what, sizeof(what), "milliseconds of its colours with %u cursors", cursors);
    report_value(about, what, colours);
}

static void bench_letters(
    const blk_grammar *grammar, const report_about *about, uint32_t lines, uint32_t cursors) {
    const size_t line_bytes = sizeof(line_text) - 1U;
    char *text = malloc(lines * line_bytes);
    TEST_CHECK(text != NULL);
    for (uint32_t line = 0; line < lines; line += 1) {
        memcpy(&text[line * line_bytes], line_text, line_bytes);
    }
    world self;
    world_open(&self, grammar, text, lines * line_bytes);
    if (lines > 1000 && cursors > 1000) {
        bench_letter(&self, about, lines, 1000);
        bench_letter(&self, about, lines, 1001);
    }
    bench_letter(&self, about, lines, cursors);
    world_close(&self);
    free(text);
}

typedef struct key {
    const char *name;
    const char *letter;
    uint32_t kind;
    bool only_moves; // There is nothing to undo.
} key;

static const key keys[] = {{"Enter", "\n", BLK_DO_TYPE, false},
    {"a bracket", "(", BLK_DO_TYPE, false}, {"a quote", "\"", BLK_DO_TYPE, false},
    {"a line comment", NULL, BLK_DO_LINE_COMMENT, false},
    {"a block comment", NULL, BLK_DO_BLOCK_COMMENT, false}, {"Tab", NULL, BLK_DO_TAB, false},
    {"a line below", NULL, BLK_DO_LINE_AFTER, false},
    {"a line above", NULL, BLK_DO_LINE_BEFORE, false}, {"Down", NULL, BLK_DO_DOWN, true},
    {"a cursor below", NULL, BLK_DO_ADD_DOWN, true}};

static blk_view *view_open(world *self) {
    const blk_view_settings settings = {.size = sizeof(settings),
        .width = 800,
        .height = 600,
        .row_height = 20,
        .units = 64,
        .narrow = 640,
        .wide = 1280,
        .control = 640,
        .wrap_column = 80,
        .columns_after = 4};
    const blk_view_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->memory),
        .editor = self->editor,
        .settings = &settings};
    blk_view *view = NULL;
    TEST_CHECK(blk_view_create(&options, &view) == BLK_OK);
    return view;
}

// A list of numbers in one line, with a cursor after each comma, and maybe with a view that does
// not wrap it.
static void bench_line(
    const blk_grammar *grammar, const report_about *about, uint32_t cursors, bool has_view) {
    char *text = malloc(((size_t)cursors + 2U) * NUMBER_BYTES_MAX);
    TEST_CHECK(text != NULL);
    TEST_CHECK(cursors <= CURSORS_MAX);
    uint64_t size = 1;
    text[0] = '[';
    for (uint32_t index = 0; index < cursors; index += 1) {
        size += (uint64_t)snprintf(&text[size], NUMBER_BYTES_MAX, "%u,", index);
        selections[index] = (blk_selection){.anchor = size, .cursor = size};
        text[size] = ' ';
        size += 1;
    }
    text[size] = '0';
    text[size + 1U] = ']';
    size += 2;
    world self;
    world_open(&self, grammar, text, size);
    blk_view *view = has_view ? view_open(&self) : NULL;
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        double least = -1;
        for (uint32_t time = 0; time < TIMES; time += 1) {
            TEST_CHECK(blk_editor_select(self.editor, selections, cursors, NULL) == BLK_OK);
            const uint64_t took = command_time(&self, keys[index].kind, keys[index].letter);
            least = least_of(least, took);
            if (!keys[index].only_moves) command_undo(&self);
            if (took > UINT64_C(1000000000)) break; // Nobody needs it five times.
        }
        char what[96];
        (void)snprintf(what, sizeof(what), "milliseconds of %s with %u cursors in one line%s",
            keys[index].name, cursors, has_view ? " of a view" : "");
        report_value(about, what, least);
    }
    if (view != NULL) blk_view_destroy(view);
    world_close(&self);
    free(text);
}

// Each cursor looks up for a line that says how to indent, and there is none.
static void bench_blank_lines(uint32_t cursors) {
    static const char line[] = "x = 1\n\n";
    const size_t line_bytes = sizeof(line) - 1U;
    char *text = malloc(cursors * line_bytes);
    TEST_CHECK(text != NULL);
    TEST_CHECK(cursors <= CURSORS_MAX);
    for (uint32_t index = 0; index < cursors; index += 1) {
        memcpy(&text[index * line_bytes], line, line_bytes);
        const uint64_t at = ((index + UINT64_C(1)) * line_bytes) - 1U;
        selections[index] = (blk_selection){.anchor = at, .cursor = at};
    }
    world self;
    world_open(&self, blk_grammar_ruby(), text, cursors * line_bytes);
    double least = -1;
    for (uint32_t time = 0; time < TIMES; time += 1) {
        TEST_CHECK(blk_editor_select(self.editor, selections, cursors, NULL) == BLK_OK);
        least = least_of(least, command_time(&self, BLK_DO_TAB, NULL));
        command_undo(&self);
    }
    char what[96];
    (void)snprintf(
        what, sizeof(what), "milliseconds of Tab with %u cursors on blank lines", cursors);
    const report_about about = {.kind = "ruby", .state = "new"};
    report_value(&about, what, least);
    world_close(&self);
    free(text);
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 3 || argc == 4);
    const uint32_t lines = (uint32_t)strtoul(argv[1], NULL, 10);
    const uint32_t cursors = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(lines > 0 && lines <= LINES_MAX);
    TEST_CHECK(cursors >= 4 && cursors <= CURSORS_MAX);
    TEST_CHECK(cursors <= lines);
    const bool is_json = argc == 4 && strcmp(argv[3], "json") == 0;
    const blk_grammar *grammar = is_json ? blk_grammar_json() : blk_grammar_typescript();
    const report_about about = {.kind = is_json ? "json" : "ts", .state = "new"};
    bench_letters(grammar, &about, lines, cursors);
    for (uint32_t part = 4; part > 0; part /= 2U) {
        bench_line(grammar, &about, cursors / part, false);
        bench_line(grammar, &about, cursors / part, true);
    }
    for (uint32_t part = 4; part > 0; part /= 2U) bench_blank_lines(cursors / part);
    return 0;
}
