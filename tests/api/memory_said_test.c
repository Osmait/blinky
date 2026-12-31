// How much each object asks for, and what its comment in `blinky.h` says. An app that counts its
// memory reads only the comment. If one grows on purpose, its comment changes with this table. The
// ones of a large file are in `tests/large/memory_test.c`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define KIB ((uint64_t)1 << 10U)
#define MIB ((uint64_t)1 << 20U)
#define HEADER_BYTES_MAX (1U << 20U)
#define COMMENT_BYTES_MAX 4096U
#define COUNTS 3U

// An allocator that adds what it is asked for, and the objects that the others need.
typedef struct said_world {
    app_memory memory;
    uint64_t asked_bytes;
    uint64_t before_bytes;
    uint64_t found_bytes; // By the last object that was made.
    blk_languages *languages;
    blk_document *document;
    blk_editor *editor;
    blk_picks *picks;
} said_world;

// What a comment says: so much, and so many tenths of a byte for each line, bracket or token.
typedef struct said {
    const char *name;
    const char *words;
    uint64_t bytes;
    uint32_t each_tenths;
    uint32_t count; // Zero is several, one after another.
    void (*make)(said_world *self, uint32_t count);
} said;

static void *counted_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    said_world *self = context;
    self->asked_bytes += size_bytes;
    const blk_allocator from = app_allocator(&self->memory);
    return from.allocate(from.context, size_bytes, alignment_bytes);
}

static void counted_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    said_world *self = context;
    self->asked_bytes -= size_bytes;
    const blk_allocator from = app_allocator(&self->memory);
    from.release(from.context, memory, size_bytes, alignment_bytes);
}

static blk_allocator counted(said_world *self) {
    return (blk_allocator){
        .context = self, .allocate = counted_allocate, .release = counted_release};
}

// The object is there, so what was asked for since the last time is its own.
static void made(said_world *self, blk_result result) {
    TEST_CHECK(result == BLK_OK);
    self->found_bytes = self->asked_bytes - self->before_bytes;
}

static void world_open(said_world *self) {
    *self = (said_world){.asked_bytes = 0};
    const blk_allocator allocator = counted(self);
    const blk_grammar *grammar = blk_grammar_typescript();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    const blk_document_options document = {
        .size = sizeof(document), .allocator = allocator, .text_bytes_max = MIB};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = allocator, .document = self->document};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    const blk_picks_options picks = {.size = sizeof(picks), .allocator = allocator};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    self->before_bytes = self->asked_bytes;
}

static void world_close(said_world *self) {
    blk_picks_destroy(self->picks);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    blk_languages_destroy(self->languages);
    TEST_CHECK(self->asked_bytes == 0 && self->memory.alive == 0);
}

// Each object, with room for so many of what it has -----------------------------------------------

static void lexer_make(said_world *self, uint32_t count) {
    TEST_CHECK(count == 1);
    const blk_allocator allocator = counted(self);
    blk_lexer *lexer = NULL;
    made(self, blk_lexer_create(&allocator, self->languages, &lexer));
    blk_lexer_destroy(lexer);
}

static void colours_make(said_world *self, uint32_t count) {
    const blk_document_colours_options options = {.size = sizeof(options),
        .lines_max = count,
        .allocator = counted(self),
        .languages = self->languages,
        .document = self->document};
    blk_document_colours *colours = NULL;
    made(self, blk_document_colours_create(&options, &colours));
    blk_document_colours_destroy(colours);
}

static void brackets_make(said_world *self, uint32_t count) {
    const blk_document_brackets_options options = {.size = sizeof(options),
        .brackets_max = count,
        .allocator = counted(self),
        .languages = self->languages,
        .document = self->document};
    blk_document_brackets *brackets = NULL;
    made(self, blk_document_brackets_create(&options, &brackets));
    blk_document_brackets_destroy(brackets);
}

static void given_make(said_world *self, uint32_t count) {
    const blk_allocator allocator = counted(self);
    blk_given *given = NULL;
    made(self, blk_given_create(&allocator, self->document, count, 0, &given));
    blk_given_destroy(given);
}

static void decorations_make(said_world *self, uint32_t count) {
    const blk_allocator allocator = counted(self);
    blk_decorations *decorations = NULL;
    made(self, blk_decorations_create(&allocator, self->document, count, &decorations));
    blk_decorations_destroy(decorations);
}

static void indents_make(said_world *self, uint32_t count) {
    const blk_document_indents_options options = {.size = sizeof(options),
        .lines_max = count,
        .allocator = counted(self),
        .document = self->document,
        .languages = self->languages};
    blk_document_indents *indents = NULL;
    made(self, blk_document_indents_create(&options, &indents));
    blk_document_indents_destroy(indents);
}

static void completion_make(said_world *self, uint32_t count) {
    TEST_CHECK(count == 1);
    const blk_completion_options options = {.size = sizeof(options),
        .allocator = counted(self),
        .editor = self->editor,
        .picks = self->picks};
    blk_completion *completion = NULL;
    made(self, blk_completion_create(&options, &completion));
    blk_completion_destroy(completion);
}

static void formatting_make(said_world *self, uint32_t count) {
    TEST_CHECK(count == 1);
    const blk_formatting_options options = {
        .size = sizeof(options), .allocator = counted(self), .editor = self->editor};
    blk_formatting *formatting = NULL;
    made(self, blk_formatting_create(&options, &formatting));
    blk_formatting_destroy(formatting);
}

static void signatures_make(said_world *self, uint32_t count) {
    TEST_CHECK(count == 1);
    const blk_signatures_options options = {
        .size = sizeof(options), .allocator = counted(self), .editor = self->editor};
    blk_signatures *signatures = NULL;
    made(self, blk_signatures_create(&options, &signatures));
    blk_signatures_destroy(signatures);
}

static void diff_make(said_world *self, uint32_t count) {
    const blk_diff_options options = {.size = sizeof(options),
        .lines_max = count,
        .text_bytes_max = (uint64_t)count * 40U,
        .allocator = counted(self)};
    blk_diff *diff = NULL;
    made(self, blk_diff_create(&options, &diff));
    blk_diff_destroy(diff);
}

static void smaller_make(said_world *self, uint32_t count) {
    TEST_CHECK(count == 1);
    const blk_smaller_options options = {.size = sizeof(options), .allocator = counted(self)};
    blk_smaller *smaller = NULL;
    made(self, blk_smaller_create(&options, &smaller));
    blk_smaller_destroy(smaller);
}

static void pattern_make(said_world *self, uint32_t count) {
    TEST_CHECK(count == 1);
    const blk_allocator allocator = counted(self);
    blk_pattern *pattern = NULL;
    made(self, blk_pattern_create(&allocator, &pattern));
    blk_pattern_destroy(pattern);
}

static const said sizes[] = {
    {"blk_lexer_create", "once, 1.6 MiB.", MIB * 16U / 10U, 0, 1, lexer_make},
    {"blk_document_colours_create", "once, 2.5 MiB and 4 bytes for each line.", MIB * 25U / 10U, 40,
        0, colours_make},
    {"blk_document_brackets_create",
        "once, up to 14 bytes for each one of `brackets_max`, and 240 KB.", 240000, 140, 0,
        brackets_make},
    {"blk_given_create", "once, 25 bytes for each token that there may be, and 16 KiB.", 16U * KIB,
        250, 0, given_make},
    {"blk_decorations_create", "once, 56 bytes for each one that there may be.", 0, 560, 0,
        decorations_make},
    {"blk_document_indents_create", "once, 4.2 bytes for each line, and 100 KiB.", 100U * KIB, 42,
        0, indents_make},
    {"blk_completion_create", "once: 1.9 MiB with the usual limits.", MIB * 19U / 10U, 0, 1,
        completion_make},
    {"blk_formatting_create", "once, less than 1 KiB.", 0, 0, 1, formatting_make},
    {"blk_signatures_create", "once: less than 1 KiB.", 0, 0, 1, signatures_make},
    {"blk_diff_create", "once: 1.5 MiB for 1,000 lines of 40 bytes,", MIB * 15U / 10U, 0, 1000,
        diff_make},
    {"blk_diff_create", "and 23 MiB for 100,000.", 23U * MIB, 0, 100000, diff_make},
    {"blk_smaller_create", "23 MiB with all.", 23U * MIB, 0, 1, smaller_make},
    {"blk_pattern_create", "once, 1.6 MiB.", MIB * 16U / 10U, 0, 1, pattern_make},
};
#define SIZES (sizeof(sizes) / sizeof(sizes[0]))

// Never more than it says, but some bytes, and not much less.
static void size_check(said_world *self, const said *row, uint32_t count) {
    self->found_bytes = 0;
    row->make(self, count);
    TEST_CHECK(self->asked_bytes == self->before_bytes);
    const uint64_t most = row->bytes + ((uint64_t)count * row->each_tenths / 10U) + KIB;
    const bool is_right = self->found_bytes <= most && self->found_bytes >= (most - KIB) / 2U;
    if (!is_right) {
        (void)printf("%s of %u: it says %llu bytes and asks for %llu\n", row->name, count,
            (unsigned long long)(most - KIB), (unsigned long long)self->found_bytes);
    }
    TEST_CHECK(is_right);
}

static void each_one_asks_for_what_its_comment_says(void) {
    static const uint32_t counts[COUNTS] = {1000, 100000, 1000000};
    static said_world self;
    world_open(&self);
    for (uint32_t index = 0; index < SIZES; index += 1) {
        const said *row = &sizes[index];
        if (row->count > 0) size_check(&self, row, row->count);
        for (uint32_t at = 0; at < COUNTS && row->count == 0; at += 1) {
            size_check(&self, row, counts[at]);
        }
    }
    world_close(&self);
}

// The comments ------------------------------------------------------------------------------------

static const char *header_read(void) {
    static char header[HEADER_BYTES_MAX];
    FILE *file = fopen(TEST_SOURCE_FOLDER "/include/blinky.h", "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(header, 1, sizeof(header) - 1U, file);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(bytes > 0 && bytes < sizeof(header) - 1U);
    header[bytes] = '\0';
    return header;
}

// What a comment says from `**Allocates**` on, as one line, and the function after it.
typedef struct allocates {
    char words[COMMENT_BYTES_MAX];
    char name[COMMENT_BYTES_MAX];
} allocates;

static void allocates_read(allocates *self, const char *place) {
    uint32_t count = 0;
    const char *at = place;
    for (; *at != '\0' && strncmp(at, "\nblk_", 5) != 0; at += 1) {
        TEST_CHECK(count + 1U < COMMENT_BYTES_MAX);
        const bool is_next_line = strncmp(at, "\n// ", 4) == 0;
        self->words[count] = is_next_line ? ' ' : *at;
        if (is_next_line) at += 3;
        count += 1;
    }
    self->words[count] = '\0';
    const char *name = strstr(at, " blk_");
    TEST_CHECK(name != NULL);
    const size_t bytes = strcspn(name + 1, "(");
    TEST_CHECK(bytes < COMMENT_BYTES_MAX);
    memcpy(self->name, name + 1, bytes);
    self->name[bytes] = '\0';
}

static bool has_size(const char *words) {
    static const char *const units[] = {" bytes for each ", " KB", " KiB", " MiB"};
    for (uint32_t index = 0; index < sizeof(units) / sizeof(units[0]); index += 1) {
        if (strstr(words, units[index]) != NULL) return true;
    }
    return false;
}

static void each_size_of_a_comment_is_measured(void) {
    static allocates found;
    bool is_found[SIZES] = {false};
    uint32_t count = 0;
    const char *place = strstr(header_read(), "// **Allocates**");
    for (; place != NULL; place = strstr(place + 1, "// **Allocates**")) {
        allocates_read(&found, place);
        bool is_measured = false;
        for (uint32_t index = 0; index < SIZES; index += 1) {
            if (strcmp(sizes[index].name, found.name) != 0) continue;
            is_measured = true;
            is_found[index] = strstr(found.words, sizes[index].words) != NULL;
        }
        if (is_measured != has_size(found.words)) (void)printf("%s: no row\n", found.name);
        TEST_CHECK(is_measured == has_size(found.words));
        count += 1;
    }
    TEST_CHECK(count > SIZES);
    for (uint32_t index = 0; index < SIZES; index += 1) {
        if (!is_found[index]) (void)printf("%s: it says another size\n", sizes[index].name);
        TEST_CHECK(is_found[index]);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(each_one_asks_for_what_its_comment_says),
        TEST_CASE(each_size_of_a_comment_is_measured),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
