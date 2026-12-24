// How long a command of the editor takes, with the colours of its document up to date, as an app
// that uses only `blinky.h`. The protocol is the one of section 10 of PLAN.md.
//
// Usage: edit_bench LANGUAGE MIB FILE PERCENT
//
// The file is repeated up to that size, and PERCENT of the samples are taken. One process is one
// run. Five are needed, pinned to one core, while the computer does nothing else.
// `docs/benchmarks/` has the results.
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

#define MIB (1U << 20U)
#define SAMPLES 5000U
#define SAMPLES_SOME 500U
#define SAMPLES_FEW 50U // Of what looks at the whole text, or has many cursors.
#define CURSORS_MANY 1000U
#define COLOUR_LINES 100U
#define LINES_FLAT 100000U
#define GRAMMARS_MAX 128U

typedef struct bench {
    report_about about;
    app_memory memory;
    uint8_t *text;
    uint64_t text_bytes;
    blk_document *document;
    blk_editor *editor;
    blk_languages *languages;
    blk_document_colours *colours;
    test_random random;
    uint32_t percent;
} bench;

static void text_read(bench *self, const char *path, uint32_t size_mib) {
    self->text_bytes = (uint64_t)size_mib * MIB;
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    self->text = malloc((size_t)self->text_bytes);
    TEST_CHECK(self->text != NULL);
    uint64_t size = fread(self->text, 1, (size_t)self->text_bytes, file);
    TEST_CHECK(size > 0);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(size <= self->text_bytes);
    // As the document keeps it: without `\r`, and without half a letter at the end.
    uint64_t kept = 0;
    for (uint64_t at = 0; at < size; at += 1) {
        self->text[kept] = self->text[at];
        kept += self->text[at] == '\r' ? 0U : 1U;
    }
    size = kept;
    for (uint64_t at = size; at < self->text_bytes; at += size) {
        const uint64_t left = self->text_bytes - at;
        (void)memcpy(&self->text[at], self->text, (size_t)(size < left ? size : left));
    }
    while ((self->text[self->text_bytes - 1U] & 0x80U) != 0) self->text_bytes -= 1;
}

static void bench_open(bench *self, const char *language) {
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = self->text,
        .text_bytes = self->text_bytes,
        .text_bytes_max = self->text_bytes + (16ULL * MIB)};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = allocator,
        .document = self->document,
        .settings = {.size = sizeof(blk_editor_settings)}};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    TEST_CHECK(count <= GRAMMARS_MAX);
    TEST_CHECK(blk_languages_create(&allocator, grammars, count, &self->languages) == BLK_OK);
    uint32_t found = BLK_LANGUAGE_UNKNOWN;
    TEST_CHECK(blk_language_find(
                   self->languages, (const uint8_t *)language, strlen(language), &found) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, found) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .language = found,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    blk_editor_focus_set(self->editor, 1);
}

static void colours_finish(bench *self) {
    while (blk_document_colours_run(self->colours, 1U << 20U) == 0) {
    }
}

// Cursors at places by chance, each before a letter. The text is always the one of the file here.
static void cursors_put(bench *self, uint32_t count) {
    static blk_selection places[CURSORS_MANY];
    TEST_CHECK(count <= CURSORS_MANY);
    for (uint32_t index = 0; index < count; index += 1) {
        uint64_t place = (((uint64_t)test_random_next(&self->random) << 20U) +
                             test_random_next(&self->random)) %
                         self->text_bytes;
        while (place > 0 && (self->text[place] & 0xC0U) == 0x80U) place -= 1;
        places[index] = (blk_selection){.anchor = place, .cursor = place};
    }
    TEST_CHECK(blk_editor_select(self->editor, places, count, NULL) == BLK_OK);
}

static uint64_t text_version(const bench *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

typedef struct scenario {
    const char *name;
    uint32_t kind;
    uint32_t flags;
    const char *text;
    uint32_t cursors;
    uint32_t samples;
    const char *name_after; // Of the colours after it, or NULL if nobody asks.
} scenario;

// The command at a place by chance, and then undo, so that the text does not change. The colours
// that it leaves late are brought up to date apart, as an app does between two frames.
static void bench_scenario(bench *self, const scenario *one) {
    const uint32_t samples = ((one->samples * self->percent) + 99U) / 100U;
    const blk_editor_command command = {.size = sizeof(command),
        .kind = one->kind,
        .flags = one->flags,
        .text = (const uint8_t *)one->text,
        .text_bytes = one->text == NULL ? 0 : strlen(one->text)};
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    const bool is_edit = one->kind != BLK_DO_WORD_RIGHT && one->kind != BLK_DO_DOWN;
    static uint64_t after[SAMPLES];
    uint32_t after_count = 0;
    uint32_t late = 0;
    uint32_t idle = 0; // As moving down the last line.
    for (uint32_t index = 0; index < samples; index += 1) {
        cursors_put(self, one->cursors);
        const uint64_t version = text_version(self);
        const uint64_t start = report_now();
        const blk_result result = blk_editor_do(self->editor, &command, NULL);
        report_add(report_now() - start);
        late += result == BLK_NEEDS_TOKENS ? 1U : 0U;
        const bool has_changed = text_version(self) != version;
        idle += is_edit && !has_changed ? 1U : 0U;
        if (has_changed) {
            TEST_CHECK(result == BLK_OK);
            if (one->name_after != NULL) {
                const uint64_t start_after = report_now();
                colours_finish(self);
                after[after_count] = report_now() - start_after;
                after_count += 1;
            }
            TEST_CHECK(blk_editor_do(self->editor, &undo, NULL) == BLK_OK);
        }
        colours_finish(self);
    }
    report_times(&self->about, one->name);
    for (uint32_t index = 0; index < after_count; index += 1) report_add(after[index]);
    if (after_count > 0) report_times(&self->about, one->name_after);
    if (idle > 0) report_value(&self->about, "commands that changed nothing", idle);
    if (late > 0) report_value(&self->about, "commands that waited for colours", late);
}

// A letter after a letter in one place, as a person types, with the colours after each.
static void bench_typing(bench *self) {
    static const char word[] = "value = other(1);\n";
    cursors_put(self, 1);
    for (uint32_t index = 0; index < SAMPLES * self->percent / 100U; index += 1) {
        const blk_editor_command command = {.size = sizeof(command),
            .kind = BLK_DO_TYPE,
            .flags = BLK_HOW_KEYBOARD,
            .text = (const uint8_t *)&word[index % (sizeof(word) - 1U)],
            .text_bytes = 1};
        const uint64_t start = report_now();
        TEST_CHECK(blk_editor_do(self->editor, &command, NULL) == BLK_OK);
        (void)blk_document_colours_run(self->colours, COLOUR_LINES);
        report_add(report_now() - start);
    }
    report_times(&self->about, "a key while typing, and the colours of 100 lines");
}

// `end` in the last line of a Ruby file where nothing is indented: its last letter looks for a line
// that says how to indent, up to the first one.
static void bench_indenting(bench *self) {
    static const char line[] = "x = 1\n";
    const uint32_t line_bytes = sizeof(line) - 1U;
    const uint32_t bytes = LINES_FLAT * line_bytes;
    uint8_t *text = malloc(bytes);
    TEST_CHECK(text != NULL);
    for (uint32_t at = 0; at < bytes; at += 1) text[at] = (uint8_t)line[at % line_bytes];
    const blk_allocator allocator = app_allocator(&self->memory);
    blk_document *document = NULL;
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = text,
        .text_bytes = bytes,
        .text_bytes_max = MIB};
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    free(text);
    const blk_editor_options with = {.size = sizeof(with),
        .allocator = allocator,
        .document = document,
        .settings = {.size = sizeof(blk_editor_settings)}};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&with, &editor) == BLK_OK);
    uint32_t ruby = BLK_LANGUAGE_UNKNOWN;
    TEST_CHECK(blk_language_find(self->languages, (const uint8_t *)"ruby", 4, &ruby) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(editor, self->languages, ruby) == BLK_OK);
    const blk_selection last = {.anchor = bytes, .cursor = bytes};
    const uint32_t samples = ((SAMPLES_FEW * self->percent) + 99U) / 100U;
    for (uint32_t index = 0; index < samples; index += 1) {
        TEST_CHECK(blk_editor_select(editor, &last, 1, NULL) == BLK_OK);
        for (uint32_t letter = 0; letter < 3; letter += 1) {
            const blk_editor_command command = {.size = sizeof(command),
                .kind = BLK_DO_TYPE,
                .flags = BLK_HOW_KEYBOARD,
                .text = (const uint8_t *)&"end"[letter],
                .text_bytes = 1};
            const uint64_t start = report_now();
            TEST_CHECK(blk_editor_do(editor, &command, NULL) == BLK_OK);
            if (letter == 2U) report_add(report_now() - start);
        }
        const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
        TEST_CHECK(blk_editor_do(editor, &undo, NULL) == BLK_OK);
    }
    report_times(&self->about, "a letter that indents, after 100,000 lines without indentation");
    TEST_CHECK(blk_editor_language_set(editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

int main(int argc, char **argv) {
    static const scenario scenarios[] = {
        {"a letter", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "a", 1, SAMPLES, NULL},
        {"a bracket that closes", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "(", 1, SAMPLES_FEW, NULL},
        {"an electric bracket", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "}", 1, SAMPLES_SOME, NULL},
        {"a quote", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\"", 1, SAMPLES, NULL},
        {"Enter", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\n", 1, SAMPLES, NULL},
        {"Backspace", BLK_DO_DELETE_LEFT, 0, NULL, 1, SAMPLES, NULL},
        {"Tab", BLK_DO_TAB, 0, NULL, 1, SAMPLES, NULL},
        {"a paste of ten lines", BLK_DO_PASTE, BLK_HOW_KEYBOARD, "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n",
            1, SAMPLES, NULL},
        {"a word to the right", BLK_DO_WORD_RIGHT, 0, NULL, 1, SAMPLES, NULL},
        {"a line down", BLK_DO_DOWN, 0, NULL, 1, SAMPLES, NULL},
        {"a comment of the line", BLK_DO_LINE_COMMENT, 0, NULL, 1, SAMPLES, NULL},
        {"a line that moves", BLK_DO_MOVE_LINES, BLK_HOW_DOWN, NULL, 1, SAMPLES, NULL},
        {"a letter with 3 cursors", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "a", 3, SAMPLES_FEW,
            "the colours after a letter with 3 cursors"},
        {"a letter with 1,000 cursors", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "a", CURSORS_MANY,
            SAMPLES_FEW, "the colours after a letter with 1,000 cursors"},
        {"Enter with 1,000 cursors", BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\n", CURSORS_MANY, SAMPLES_FEW,
            "the colours after Enter with 1,000 cursors"},
        {"a line down with 1,000 cursors", BLK_DO_DOWN, 0, NULL, CURSORS_MANY, SAMPLES_FEW, NULL},
    };
    TEST_CHECK(argc == 5);
    const uint32_t size_mib = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(size_mib > 0);
    TEST_CHECK(size_mib <= 1024);
    static bench self;
    self.about = (report_about){.kind = argv[1], .size_mib = size_mib, .state = "new"};
    self.random.state = 7;
    self.percent = (uint32_t)strtoul(argv[4], NULL, 10);
    TEST_CHECK(self.percent > 0);
    TEST_CHECK(self.percent <= 100);
    text_read(&self, argv[3], size_mib);
    bench_open(&self, argv[1]);
    colours_finish(&self);
    const uint32_t allocations = self.memory.allocations;
    for (uint32_t index = 0; index < sizeof(scenarios) / sizeof(scenarios[0]); index += 1) {
        bench_scenario(&self, &scenarios[index]);
    }
    bench_typing(&self);
    report_value(&self.about, "allocations after creation", self.memory.allocations - allocations);
    bench_indenting(&self);
    TEST_CHECK(blk_editor_colours_set(self.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self.colours);
    TEST_CHECK(blk_editor_language_set(self.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self.languages);
    blk_editor_destroy(self.editor);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    free(self.text);
    return 0;
}
