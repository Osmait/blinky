// How long the folds and the guides of indentation take: a key, everything from the start, and what
// a view hides. The protocol is the one of section 10 of PLAN.md.
//
// Usage: folds_bench LANGUAGE MIB FILE PERCENT
//
// The steps are also measured with 1, 100 and 10,000 cursors in an editor.
//
// The file, of less than 1 MiB, is repeated up to that size, and PERCENT of the samples are taken.
// One process is one run. Five are needed, pinned to one core, while the computer does nothing
// else.
#include "language/folds.h"
#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "language/fold_commands.h"
#include "language/fold_ranges.h"
#include "language/guides.h"
#include "language/indents.h"
#include "report.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/folding.h"
#include "view/line_walk.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define MIB (1U << 20U)
#define FILE_BYTES_MAX MIB
#define SAMPLES 5000U
#define SAMPLES_SOME 200U // Of what goes on with steps, or goes over all the ranges.
#define KEPT_MAX 1000U
#define SCREEN_LINES 100U
#define GRAMMARS_MAX 128U
#define CURSORS_MAX 10000U
#define NAME_BYTES 64U
#define BLOCKS_MAX 16000U
#define LIMIT_HIGH 60000U // Of the ranges, as an app may ask for.
// Of two bytes. A page has at most twice its lines, and the tree and the ranges are small.
#define ROOM_BYTES ((size_t)256U * MIB)

typedef struct bench {
    report_about about;
    app_memory memory;
    char *text; // With a zero at the end.
    uint64_t text_bytes;
    uint8_t *room;
    bk_languages *languages;
    bk_document *document;
    bk_indents indents;
    bk_folds folds;
    bk_projection projection;
    bk_folding folding;
    test_random random;
    uint32_t percent;
} bench;

// Of zeros, and nobody has it until it is written.
static void *room_open(void) {
    void *room = mmap(NULL, ROOM_BYTES, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    TEST_CHECK(room != MAP_FAILED);
    return room;
}

// Only whole copies, so that no letter is cut.
static void text_read(bench *self, const char *path, uint32_t size_mib) {
    static char one[FILE_BYTES_MAX];
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    const size_t size = fread(one, 1, sizeof(one), file);
    TEST_CHECK(size > 0);
    TEST_CHECK(size < sizeof(one)); // All of it.
    TEST_CHECK(fclose(file) == 0);
    const uint64_t most = (uint64_t)size_mib * MIB;
    self->text = room_open();
    self->text_bytes = 0;
    while (self->text_bytes + size <= most) {
        TEST_CHECK(self->text_bytes < ROOM_BYTES - size);
        // The size of a file is not trusted by the analyzer, though the line above looks at it.
        // NOLINTNEXTLINE(clang-analyzer-security.ArrayBound)
        (void)memcpy(&self->text[self->text_bytes], one, size);
        self->text_bytes += size;
    }
    TEST_CHECK(self->text_bytes > 0);
}

static uint32_t document_lines(const bench *self) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_line_count(&reader);
}

static bk_indents_rules rules_open(bench *self, const char *language) {
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    TEST_CHECK(count <= GRAMMARS_MAX);
    TEST_CHECK(bk_languages_create(&allocator, grammars, count, &self->languages) == BK_OK);
    const uint32_t found = bk_languages_find(
        self->languages, (bk_name){(const uint8_t *)language, (uint32_t)strlen(language)});
    TEST_CHECK(found != BK_INDEX_NONE);
    return (bk_indents_rules){.languages = self->languages, .language = found, .tab_size = 4};
}

static void pieces_create(bench *self) {
    self->room = room_open();
    bk_arena arena = bk_arena_open(self->room, ROOM_BYTES);
    const bk_indents_limits lines = {.lines_max = document_lines(self) + (2U * SAMPLES),
        .line_bytes_max = BK_HEAD_BLANKS_MAX,
        .pattern_ways_max = 256,
        .pattern_marks_words = 1024};
    self->indents = bk_indents_create(&arena, &lines);
    report_value(&self->about, "MiB reserved for the starts", (double)arena.used_bytes / MIB);
    uint64_t before = arena.used_bytes;
    const bk_folds_limits ranges = {.limit_max = BK_FOLDS_LIMIT, .kept_max = KEPT_MAX};
    self->folds = bk_folds_create(&arena, &ranges);
    report_value(
        &self->about, "MiB reserved for the ranges", (double)(arena.used_bytes - before) / MIB);
    before = arena.used_bytes;
    self->folding = bk_folding_create(&arena, BK_FOLDS_LIMIT + KEPT_MAX);
    report_value(&self->about, "MiB reserved for what a view hides",
        (double)(arena.used_bytes - before) / MIB);
    const bk_projection_limits view = {.spans_max = 4U * (BK_FOLDS_LIMIT + KEPT_MAX),
        .zones_max = 4,
        .tall_max = 4,
        .hints_max = 4,
        .hint_text_max = 256};
    self->projection = bk_projection_create(&arena, &view);
}

static uint32_t samples_of(const bench *self, uint32_t samples) {
    return ((samples * self->percent) + 99U) / 100U;
}

// How each line starts, and then the ranges. Each step is a sample.
static void bench_opening(bench *self, const bk_indents_rules *rules) {
    TEST_CHECK(bk_indents_attach(&self->indents, self->document, rules) == BK_OK);
    uint64_t whole = 0;
    bool has_more = true;
    while (has_more) {
        const uint64_t start = report_now();
        has_more = bk_indents_step(&self->indents);
        const uint64_t time = report_now() - start;
        report_add(time);
        whole += time;
    }
    report_times(&self->about, "a step that reads how lines start");
    report_value(&self->about, "ms to read how all of them start", (double)whole / 1e6);
    // Nobody has written in the other ones.
    const uint64_t used = (uint64_t)self->indents.pages_top * BK_INDENTS_PAGE_LINES * 2U;
    report_value(&self->about, "MiB of the pages of starts that are in use", (double)used / MIB);
}

// Every step until the ranges are the ones of the text. Answers how long they took.
static uint64_t settle(bench *self, bool reports) {
    const uint32_t line = 0;
    const bk_fold_lines cursor = {.of = &line, .count = 1};
    uint64_t whole = 0;
    bk_folds_state state = BK_FOLDS_MORE;
    while (state != BK_FOLDS_DONE) {
        const uint64_t start = report_now();
        state = bk_folds_step(&self->folds, &cursor);
        const uint64_t time = report_now() - start;
        TEST_CHECK(state != BK_FOLDS_NEED_RANGES);
        if (reports) report_add(time);
        whole += time;
    }
    return whole;
}

static void bench_ranges(bench *self) {
    const bk_folds_options options = {.is_enabled = true, .limit = BK_FOLDS_LIMIT};
    TEST_CHECK(bk_folds_attach(&self->folds, &self->indents, &options) == BK_OK);
    const uint64_t whole = settle(self, true);
    report_times(&self->about, "a step that finds ranges");
    report_value(&self->about, "ms to find all the ranges", (double)whole / 1e6);
    report_value(&self->about, "ranges that there are", self->folds.found_count);
    report_value(&self->about, "ranges that are kept", self->folds.shown.count);
    const bk_line_rules rules = {
        .widths = {.narrow = 8, .wide = 16, .control = 8, .tab_size = 4}, .row_width = 800};
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &rules) == BK_OK);
    TEST_CHECK(bk_folding_attach(&self->folding, &self->projection, &self->folds) == BK_OK);
}

typedef enum spot {
    WHERE_BEFORE, // Its blanks.
    WHERE_INSIDE, // One letter after them, if there is.
} spot;

// In a line by chance.
static uint32_t place_find(bench *self, spot wanted) {
    const bk_reader reader = bk_document_reader(self->document);
    const bk_line line = {test_random_next(&self->random) % bk_line_count(&reader)};
    const uint32_t start = bk_line_start(&reader, line).of[BK_SUM_BYTES];
    if (wanted == WHERE_BEFORE) return start;
    const uint32_t end = bk_line_end(&reader, line).of[BK_SUM_BYTES];
    uint8_t blanks[128];
    uint64_t size = bk_reader_copy(&reader, (bk_byte){start}, blanks, sizeof(blanks));
    if (size > end - start) size = end - start;
    uint32_t depth = 0;
    while (depth < size && blanks[depth] == ' ') depth += 1;
    return depth < size ? start + depth + 1U : start + depth;
}

// A text goes in at a place by chance, and then it goes away.
static void bench_key(bench *self, const char *name, const char *text, spot wanted) {
    const uint32_t samples = samples_of(self, SAMPLES);
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint32_t place = place_find(self, wanted);
        const uint64_t start = report_now();
        app_edit(self->document, place, place, text);
        if (self->folding.document != NULL) (void)bk_folding_apply(&self->folding);
        report_add(report_now() - start);
        app_edit(self->document, place, place + (uint32_t)strlen(text), "");
    }
    report_times(&self->about, name);
}

// After a key that adds a line, until the ranges are found again.
static void bench_finding_again(bench *self) {
    (void)settle(self, false);
    const uint32_t samples = samples_of(self, SAMPLES_SOME);
    uint64_t whole = 0;
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint32_t place = place_find(self, WHERE_INSIDE);
        app_edit(self->document, place, place, "\n");
        whole += settle(self, true);
        app_edit(self->document, place, place + 1U, "");
        (void)settle(self, false);
    }
    report_times(&self->about, "a step that finds ranges after Enter");
    report_value(
        &self->about, "ms to find them again after Enter", (double)whole / 1e6 / (double)samples);
}

static void bench_folding_all(bench *self) {
    const bk_fold_lines none = {.count = 0};
    const uint32_t samples = samples_of(self, SAMPLES_SOME);
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint64_t start = report_now();
        TEST_CHECK(bk_folds_set_down(&self->folds, true, BK_FOLD_LEVELS_ALL, &none));
        TEST_CHECK(bk_folding_apply(&self->folding));
        report_add(report_now() - start);
        TEST_CHECK(self->folding.left_out == 0);
        TEST_CHECK(bk_folds_set_down(&self->folds, false, BK_FOLD_LEVELS_ALL, &none));
        TEST_CHECK(bk_folding_apply(&self->folding));
    }
    report_times(&self->about, "to fold all, and to hide it");
}

static void bench_guides(bench *self) {
    static uint16_t levels[SCREEN_LINES];
    const uint32_t samples = samples_of(self, SAMPLES);
    const uint32_t lines = document_lines(self);
    TEST_CHECK(lines > SCREEN_LINES);
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint32_t first = test_random_next(&self->random) % (lines - SCREEN_LINES);
        const bk_guides_around around = {
            .line = first + (SCREEN_LINES / 2U), .last_line = lines - 1U};
        const uint64_t start = report_now();
        const bool is_known = bk_guides_of_lines(&self->indents, 4, first, SCREEN_LINES, levels);
        const bk_guide_active active = bk_guides_active(&self->indents, 4, &around);
        report_add(report_now() - start);
        TEST_CHECK(is_known);
        TEST_CHECK(active.is_complete);
    }
    report_times(&self->about, "the guides of 100 lines, and the active one");
}

static void bench_keys(bench *self) {
    bench_key(self, "a letter inside of a line", "a", WHERE_INSIDE);
    bench_key(self, "a blank before a line", " ", WHERE_BEFORE);
    bench_key(self, "Enter inside of a line", "\n", WHERE_INSIDE);
}

typedef struct folds_app {
    blk_document *document;
    blk_editor *editor;
    blk_document_indents *indents;
    blk_folds *folds;
    uint32_t limit; // Zero is the usual one.
} folds_app;

// As an app has them, with a cursor in each of the first lines.
static void app_open(bench *self, folds_app *app, uint32_t cursors) {
    static blk_selection places[CURSORS_MAX];
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options text = {.size = sizeof(text),
        .allocator = allocator,
        .text = (const uint8_t *)self->text,
        .text_bytes = self->text_bytes,
        .text_bytes_max = self->text_bytes + MIB};
    TEST_CHECK(blk_document_create(&text, &app->document) == BLK_OK);
    const blk_editor_options with = {.size = sizeof(with),
        .allocator = allocator,
        .document = app->document,
        .settings = {.size = sizeof(blk_editor_settings)}};
    TEST_CHECK(blk_editor_create(&with, &app->editor) == BLK_OK);
    const blk_document_indents_options starts = {.size = sizeof(starts),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = allocator,
        .document = app->document};
    TEST_CHECK(blk_document_indents_create(&starts, &app->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(app->editor, app->indents) == BLK_OK);
    const blk_folds_options options = {.size = sizeof(options),
        .limit = app->limit,
        .allocator = allocator,
        .editor = app->editor};
    TEST_CHECK(blk_folds_create(&options, &app->folds) == BLK_OK);
    TEST_CHECK(cursors <= CURSORS_MAX);
    for (uint32_t index = 0; index < cursors; index += 1) {
        uint64_t start = 0;
        uint64_t end = 0;
        const blk_text *now = blk_document_text(app->document);
        TEST_CHECK(blk_text_line(now, index, &start, &end) == BLK_OK);
        places[index] = (blk_selection){.anchor = start, .cursor = start};
    }
    TEST_CHECK(blk_editor_select(app->editor, places, cursors, NULL) == BLK_OK);
}

static void app_close(folds_app *app) {
    blk_folds_destroy(app->folds);
    TEST_CHECK(blk_editor_indents_set(app->editor, NULL) == BLK_OK);
    blk_document_indents_destroy(app->indents);
    blk_editor_destroy(app->editor);
    TEST_CHECK(blk_document_destroy(app->document) == BLK_OK);
}

// The steps after a blank before the first line, and one with nothing to do, which an app may ask
// for in each frame.
static void bench_cursors(bench *self, uint32_t cursors) {
    folds_app app = {.document = NULL};
    app_open(self, &app, cursors);
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) TEST_CHECK(blk_folds_step(app.folds, &state) == BLK_OK);
    const blk_edit blank = {.text = (const uint8_t *)" ", .text_bytes = 1};
    const blk_command command = {.size = sizeof(command), .edits = &blank, .count = 1};
    TEST_CHECK(blk_document_edit(app.document, &command, NULL) == BLK_OK);
    uint64_t whole = 0;
    state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) {
        const uint64_t start = report_now();
        TEST_CHECK(blk_folds_step(app.folds, &state) == BLK_OK);
        const uint64_t time = report_now() - start;
        report_add(time);
        whole += time;
    }
    char name[NAME_BYTES];
    (void)snprintf(name, sizeof(name), "a step after an edit, with %u cursors", cursors);
    report_times(&self->about, name);
    (void)snprintf(name, sizeof(name), "ms of all the steps, with %u cursors", cursors);
    report_value(&self->about, name, (double)whole / 1e6);
    for (uint32_t index = 0; index < samples_of(self, SAMPLES_SOME); index += 1) {
        const uint64_t start = report_now();
        TEST_CHECK(blk_folds_step(app.folds, &state) == BLK_OK);
        report_add(report_now() - start);
    }
    (void)snprintf(name, sizeof(name), "a step with nothing to do, with %u cursors", cursors);
    report_times(&self->about, name);
    app_close(&app);
}

// A command that writes many blocks in one line each, and its undo.
static void bench_blocks(bench *self, uint32_t limit) {
    static const char block[] = "f() {\n  return x;\n}\n";
    static const char line[] = " return x; ";
    static blk_edit edits[BLOCKS_MAX];
    static char text[BLOCKS_MAX * sizeof(block)];
    const uint32_t block_bytes = sizeof(block) - 1U;
    const uint32_t count = samples_of(self, BLOCKS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t start = index * block_bytes;
        memcpy(&text[start], block, block_bytes);
        edits[index] = (blk_edit){.start = start + 5U,
            .end = start + block_bytes - 2U,
            .text = (const uint8_t *)line,
            .text_bytes = sizeof(line) - 1U};
    }
    bench blocks = {.memory = {.allocations = 0}, .text = text};
    blocks.text_bytes = (uint64_t)count * block_bytes;
    folds_app app = {.limit = limit};
    app_open(&blocks, &app, 1);
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) TEST_CHECK(blk_folds_step(app.folds, &state) == BLK_OK);
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = count};
    const uint64_t start = report_now();
    TEST_CHECK(blk_document_edit(app.document, &command, NULL) == BLK_OK);
    const uint64_t middle = report_now();
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(app.editor, &undo, NULL) == BLK_OK);
    const uint64_t end = report_now();
    char name[NAME_BYTES];
    (void)snprintf(name, sizeof(name), "ms to join the lines of %u blocks, limit %u", count, limit);
    report_value(&self->about, name, (double)(middle - start) / 1e6);
    (void)snprintf(name, sizeof(name), "ms to undo it, limit %u", limit);
    report_value(&self->about, name, (double)(end - middle) / 1e6);
    app_close(&app);
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 5);
    const uint32_t size_mib = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(size_mib > 0);
    TEST_CHECK(size_mib <= 256);
    static bench self;
    self.about = (report_about){.kind = argv[1], .size_mib = size_mib, .state = "open"};
    self.random.state = 7;
    self.percent = (uint32_t)strtoul(argv[4], NULL, 10);
    TEST_CHECK(self.percent > 0);
    TEST_CHECK(self.percent <= 100);
    text_read(&self, argv[3], size_mib);
    for (uint32_t cursors = 1; cursors <= CURSORS_MAX; cursors *= 100U) {
        bench_cursors(&self, cursors);
    }
    bench_blocks(&self, 0);
    bench_blocks(&self, LIMIT_HIGH);
    self.document = app_document(&self.memory, self.text, (uint32_t)self.text_bytes + MIB);
    TEST_CHECK(munmap(self.text, ROOM_BYTES) == 0);
    report_value(&self.about, "lines", document_lines(&self));
    const bk_indents_rules rules = rules_open(&self, argv[1]);
    pieces_create(&self);
    self.about.state = "alone"; // Nobody follows the text.
    bench_key(&self, "a letter inside of a line", "a", WHERE_INSIDE);
    self.about.state = "opening";
    bench_opening(&self, &rules);
    bench_ranges(&self);
    self.about.state = "open";
    bench_keys(&self);
    bench_finding_again(&self);
    bench_guides(&self);
    bench_folding_all(&self);
    const bk_fold_lines none = {.count = 0};
    TEST_CHECK(bk_folds_set_down(&self.folds, true, BK_FOLD_LEVELS_ALL, &none));
    TEST_CHECK(bk_folding_apply(&self.folding));
    self.about.state = "folded";
    bench_keys(&self);
    bk_folding_detach(&self.folding);
    bk_projection_detach(&self.projection);
    bk_folds_detach(&self.folds);
    bk_indents_detach(&self.indents);
    bk_languages_destroy(self.languages);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
    TEST_CHECK(munmap(self.room, ROOM_BYTES) == 0);
    return 0;
}
