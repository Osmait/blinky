// How long the brackets of a document take: the first time, after a key, and to answer, with the
// tree of phase 4 (`tree`) and reading the text from its start as before it (`read`). The protocol
// is the one of section 10 of PLAN.md. There is no public API of the brackets yet, so this uses the
// inside of the core.
//
// Usage: brackets_bench LANGUAGE MIB FILE PERCENT
//
// The file is repeated up to that size, and PERCENT of the samples are taken. With `loose` instead
// of a file, the text is `[0, 1)` and `(a]` in turns, where almost nothing closes, and with `none`
// it has no bracket. One process is one run. Five are needed, pinned to one core, while the
// computer does nothing else.
#include "edit/brackets.h"
#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "blinky.h"
#include "edit/brackets_kept.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_guides.h"
#include "language/bracket_pairs.h"
#include "language/bracket_tree.h"
#include "report.h"
#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIB (1U << 20U)
#define SAMPLES 20000U
#define SAMPLES_READ 100U // Of what reads the text from its start.
#define SCREEN_LINES 60U
#define FOUND_MAX 20000U
#define LINE_BYTES_MAX 65536U

typedef struct bench {
    report_about about;
    app_memory memory;
    uint8_t *text;
    uint32_t text_bytes;
    uint32_t brackets_max;
    bk_languages *languages;
    uint32_t language;
    bk_document *document;
    void *place;
    uint64_t place_bytes;
    bk_colours colours;
    bk_editor editor;
    bk_bracket_pairs pairs;
    test_random random;
    uint32_t percent;
} bench;

static void text_read(bench *self, const char *path, uint32_t size_mib) {
    static const char loose[] = "[0, 1)\n(a]\n";
    static const char none[] = "some_key: some value here\n";
    self->text_bytes = size_mib * MIB;
    self->text = malloc((size_t)self->text_bytes);
    TEST_CHECK(self->text != NULL);
    uint32_t size = sizeof(loose) - 1U;
    self->brackets_max = bk_bracket_pairs_usual(self->text_bytes);
    if (strcmp(path, "loose") == 0) {
        self->brackets_max = self->text_bytes / 2U; // Four of each eleven letters are one.
        for (uint32_t at = 0; at < size; at += 1) self->text[at] = (uint8_t)loose[at];
    } else if (strcmp(path, "none") == 0) {
        size = sizeof(none) - 1U;
        for (uint32_t at = 0; at < size; at += 1) self->text[at] = (uint8_t)none[at];
    } else {
        FILE *file = fopen(path, "rb");
        TEST_CHECK(file != NULL);
        size = (uint32_t)fread(self->text, 1, self->text_bytes, file);
        TEST_CHECK(size > 0);
        TEST_CHECK(fclose(file) == 0);
    }
    for (uint32_t at = 0; at < size; at += 1) TEST_CHECK(self->text[at] != '\r');
    for (uint32_t at = size; at < self->text_bytes; at += size) {
        const uint32_t left = self->text_bytes - at;
        (void)memcpy(&self->text[at], self->text, size < left ? size : left);
    }
    while ((self->text[self->text_bytes - 1U] & 0x80U) != 0) self->text_bytes -= 1;
}

static void document_open(bench *self) {
    const bk_document_options options = {.allocator = app_allocator(&self->memory),
        .limits = {.text_bytes_max = self->text_bytes + (16ULL * MIB),
            .undo_records_max = 1000,
            .edits_max = 1024,
            .anchors_max = 64},
        .text = self->text,
        .text_bytes = self->text_bytes};
    TEST_CHECK(bk_document_create(&options, &self->document) == BK_OK);
}

static void bench_make(bench *self, bk_arena *arena) {
    const bk_colours_limits limits = bk_colours_limits_usual(self->text_bytes);
    const bk_lexer_limits lexer = bk_lexer_limits_usual();
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 16,
        .edits_max = 1024,
        .text_bytes_max = LINE_BYTES_MAX,
        .undo_groups_max = 1000,
        .undo_selections_max = 4000,
        .line_bytes_max = LINE_BYTES_MAX,
        .pattern_ways_max = lexer.ways_max,
        .pattern_marks_words = lexer.marks_words,
        .closed_max = 64,
        .compose_bytes_max = LINE_BYTES_MAX,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 16,
            .page_size = 1,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .is_using_tab_stops = true,
            .is_trimming = true,
            .auto_indent = BK_LEVEL_FULL}};
    self->colours = bk_colours_create(arena, self->languages, &limits);
    self->editor = bk_editor_create(arena, &options);
    const uint64_t before = arena->used_bytes;
    self->pairs = bk_bracket_pairs_create(arena, self->languages, self->brackets_max);
    if (bk_arena_is_measuring(arena)) return;
    report_value(
        &self->about, "MiB reserved for the brackets", (double)(arena->used_bytes - before) / MIB);
}

static void bench_open(bench *self, const char *language) {
    self->languages = colours_languages(&self->memory);
    self->language = colours_language(self->languages, language);
    document_open(self);
    bk_arena arena = bk_arena_measure();
    bench_make(self, &arena);
    const uint64_t size = (arena.used_bytes + 63U) / 64U * 64U;
    self->place = aligned_alloc(64, (size_t)size);
    self->place_bytes = size;
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, size);
    bench_make(self, &arena);
    bk_arena_seal(&arena);
    bk_editor_language(&self->editor, self->languages, self->language);
    bk_editor_focus(&self->editor, true);
    self->editor.tokens = (bk_tokens){
        .source = BK_TOKENS_COLOURS, .colours = &self->colours, .is_complete = true};
}

static void bench_run(bench *self, bool has_tree) {
    uint32_t lines = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self->colours, &lines));
    if (!has_tree) return;
    lines = UINT32_MAX;
    TEST_CHECK(bk_bracket_pairs_run(&self->pairs, &lines));
    bk_bracket_pairs_ready(&self->pairs);
}

static double seconds_since(uint64_t start) {
    return (double)(report_now() - start) / 1e9;
}

// The colours alone, then the brackets of a text without them, and then both.
static void bench_first(bench *self) {
    uint32_t lines = UINT32_MAX;
    bk_colours_open(&self->colours, self->document, self->language);
    uint64_t start = report_now();
    TEST_CHECK(bk_colours_run(&self->colours, &lines));
    report_value(&self->about, "seconds of the colours alone", seconds_since(start));
    const bk_bracket_text_of of = {.document = self->document,
        .language = self->language,
        .tokens = &self->editor.tokens,
        .tab_size = 4};
    bk_colours_open(&self->colours, self->document, self->language);
    TEST_CHECK(bk_bracket_pairs_open(&self->pairs, &of) == BK_OK);
    lines = UINT32_MAX;
    start = report_now();
    TEST_CHECK(bk_bracket_pairs_run(&self->pairs, &lines));
    report_value(&self->about, "seconds of the brackets of the plain text", seconds_since(start));
    lines = UINT32_MAX;
    start = report_now();
    TEST_CHECK(bk_colours_run(&self->colours, &lines));
    report_value(&self->about, "seconds of the colours and their brackets", seconds_since(start));
    start = report_now();
    bench_run(self, true);
    bk_bracket_pair pair;
    (void)bk_bracket_find_enclosing(&self->pairs, self->text_bytes, &pair);
    report_value(&self->about, "seconds of the first question", seconds_since(start));
}

static void bench_memory(bench *self, const char *name) {
    const uint32_t used = self->pairs.tree.nodes_top - self->pairs.tree.nodes_free;
    report_value(&self->about, name, (double)used * BK_BRACKET_NODE_BYTES / MIB);
}

static uint32_t samples_of(const bench *self, uint32_t samples) {
    return ((samples * self->percent) + 99U) / 100U;
}

static uint32_t place_next(bench *self) {
    uint32_t place = test_random_next(&self->random) % self->text_bytes;
    while (place > 0 && (self->text[place] & 0xC0U) == 0x80U) place -= 1;
    return place;
}

// A letter where a person types it, at the end of a line: there `(` closes itself, and `}` may be
// alone in its line.
static uint32_t line_end_next(bench *self) {
    const uint32_t place = place_next(self);
    const uint8_t *end = memchr(&self->text[place], '\n', self->text_bytes - place);
    return end == NULL ? self->text_bytes : (uint32_t)(end - self->text);
}

static void do_ok(bench *self, const bk_do *command) {
    TEST_CHECK(bk_editor_do(&self->editor, command).result == BK_OK);
}

static void type_ok(bench *self, const char *text) {
    const bk_do type = {.kind = BK_DO_TYPE,
        .is_keyboard = true,
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text)};
    do_ok(self, &type);
}

static uint64_t text_bytes_now(const bench *self) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

typedef struct key {
    const char *text;
    const char *before; // What was typed just before it, or an empty text.
    const char *name;
    const char *name_after;
} key;

// The key, then undo, and what the app does after each one apart. The text does not change.
static void bench_key(bench *self, const key *one, bool has_tree) {
    const uint32_t samples = samples_of(self, has_tree ? SAMPLES : SAMPLES_READ);
    static uint32_t after[SAMPLES];
    const bk_do undo = {.kind = BK_DO_UNDO};
    self->random.state = 7;
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint32_t place = line_end_next(self);
        const bk_reader reader = bk_document_reader(self->document);
        const bk_spot spot = bk_spot_at(&reader, place);
        const bk_selection at = {.anchor = spot, .place = spot};
        TEST_CHECK(bk_editor_select(&self->editor, &at, 1).result == BK_OK);
        const uint64_t version = self->document->version;
        if (one->before[0] != '\0') type_ok(self, one->before);
        bench_run(self, has_tree);
        uint64_t start = report_now();
        type_ok(self, one->text);
        report_add(report_now() - start);
        start = report_now();
        bench_run(self, has_tree);
        after[index] = (uint32_t)(report_now() - start);
        while (text_bytes_now(self) != self->text_bytes) {
            do_ok(self, &undo);
        }
        TEST_CHECK(self->document->version != version);
        bench_run(self, has_tree);
    }
    report_times(&self->about, one->name);
    for (uint32_t index = 0; index < samples; index += 1) report_add(after[index]);
    report_times(&self->about, one->name_after);
}

static uint32_t name_of(const bench *self, const char *text) {
    const bk_name own = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    return bk_names_find(&self->languages->names, own);
}

// The two questions of typing alone, at any place.
static void bench_typing(bench *self, bool has_tree) {
    const uint32_t samples = samples_of(self, has_tree ? SAMPLES : SAMPLES_READ);
    const uint32_t open = name_of(self, "(");
    const uint32_t close = name_of(self, "}");
    const bk_reader reader = bk_document_reader(self->document);
    self->random.state = 7;
    for (uint32_t question = 0; question < 2; question += 1) {
        for (uint32_t index = 0; index < samples; index += 1) {
            const uint32_t place = place_next(self);
            bk_tokens_ask ask = {.tokens = &self->editor.tokens, .document = self->document};
            uint64_t found = 0;
            bk_brackets_last last = {.is_known = false};
            const uint64_t start = report_now();
            if (question == 0) {
                (void)bk_brackets_unmatched_after(
                    &self->editor.brackets, &reader, &ask, open, place, &last);
            } else {
                (void)bk_brackets_open_of(
                    &self->editor.brackets, &reader, &ask, close, place, &found);
            }
            report_add(report_now() - start);
        }
        report_times(&self->about, question == 0 ? "whether a ) closes nothing after a place"
                                                 : "the { that a } would close");
    }
}

static void bench_find(bench *self) {
    const uint32_t samples = samples_of(self, SAMPLES);
    self->random.state = 7;
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint32_t place = place_next(self);
        bk_bracket_pair pair;
        const uint64_t start = report_now();
        if (!bk_bracket_find_match(&self->pairs, place, &pair)) {
            (void)bk_bracket_find_around(&self->pairs, place, &pair);
        }
        report_add(report_now() - start);
    }
    report_times(&self->about, "the brackets to show at a cursor");
}

static void bench_screen(bench *self) {
    static bk_bracket_mark marks[FOUND_MAX];
    static bk_bracket_pair pairs[FOUND_MAX];
    static bk_bracket_guide guides[FOUND_MAX];
    const uint32_t samples = samples_of(self, SAMPLES);
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t lines = bk_reader_end(&reader).of[BK_SUM_BREAKS] + 1U;
    for (uint32_t part = 0; part < 2; part += 1) {
        self->random.state = 7;
        for (uint32_t index = 0; index < samples; index += 1) {
            const uint32_t place = place_next(self);
            const uint32_t first = bk_spot_at(&reader, place).line.at;
            const uint32_t last = lines - first > SCREEN_LINES ? first + SCREEN_LINES : lines - 1U;
            const bk_bracket_guides_options options = {.line_first = first,
                .line_last = last,
                .active = place,
                .has_inactive = true,
                .highlights_active = true,
                .across = BK_BRACKET_ACROSS_ACTIVE};
            const bk_bracket_range range = {
                .start = bk_reader_line(&reader, (bk_line){first}).start,
                .end = bk_reader_line(&reader, (bk_line){last}).end};
            bk_bracket_found_marks found = {.marks = marks, .max = FOUND_MAX};
            bk_bracket_found_pairs room = {.pairs = pairs, .max = FOUND_MAX};
            bk_bracket_found_guides drawn = {.guides = guides, .max = FOUND_MAX};
            const uint64_t start = report_now();
            if (part == 0) {
                bk_bracket_find_marks(&self->pairs, range, true, &found);
            } else {
                bk_bracket_guides(&self->pairs, &options, &room, &drawn);
            }
            report_add(report_now() - start);
        }
        report_times(
            &self->about, part == 0 ? "the brackets of 60 lines" : "the guides of 60 lines");
    }
}

static void bench_state(bench *self, bool has_tree) {
    static const key keys[] = {
        {"(", " x", "( after a word", "the colours and brackets after ("},
        {"}", "\n", "} in a new line", "the colours and brackets after }"},
        {"a", "", "a letter", "the colours and brackets after a letter"},
    };
    self->about.state = has_tree ? "tree" : "read";
    bk_brackets_index_set(&self->editor.brackets, has_tree ? &self->pairs.index : NULL);
    if (!has_tree) bk_colours_listen(&self->colours, NULL);
    bench_typing(self, has_tree);
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        bench_key(self, &keys[index], has_tree);
    }
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 5);
    const uint32_t size_mib = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(size_mib > 0);
    TEST_CHECK(size_mib <= 1024);
    static bench self;
    self.about = (report_about){.kind = argv[1], .size_mib = size_mib, .state = "tree"};
    self.percent = (uint32_t)strtoul(argv[4], NULL, 10);
    TEST_CHECK(self.percent > 0);
    TEST_CHECK(self.percent <= 100);
    text_read(&self, argv[3], size_mib);
    bench_open(&self, argv[1]);
    const uint32_t allocations = self.memory.allocations;
    bench_first(&self);
    bench_memory(&self, "MiB of the brackets, just opened");
    bench_find(&self);
    bench_screen(&self);
    bench_state(&self, true);
    bench_memory(&self, "MiB of the brackets, after the edits");
    report_value(&self.about, "allocations after creation", self.memory.allocations - allocations);
    bk_bracket_pairs_close(&self.pairs);
    bench_state(&self, false);
    bk_editor_leave(&self.editor);
    bk_memory_allow(self.place, self.place_bytes);
    free(self.place);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
    bk_languages_destroy(self.languages);
    free(self.text);
    return 0;
}
