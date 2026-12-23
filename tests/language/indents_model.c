#include "language/indents_model.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky_grammars.h"
#include "language/indents.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES_MAX (1U << 17U)
#define LINES_MAX 5000U
#define TEXT_LINES_MAX 65536U
#define MANY_LINES 3000U
#define MANY_BYTES (MANY_LINES * 16U)
#define MODEL_EDITS_MAX 4U
#define MEMORY_BYTES (1U << 20U)

typedef struct indents_model {
    bk_document *document;
    bk_indents indents;
    bool has_marks; // The language says what a region is.
    uint32_t tab_size;
} indents_model;

typedef struct indents_source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} indents_source;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_indents[MEMORY_BYTES];
static uint8_t text_now[TEXT_BYTES_MAX];
static bk_head expected[TEXT_LINES_MAX];
static char text_many[MANY_BYTES];
static uint32_t many_starts[MANY_LINES + 1U];
static app_memory languages_memory; // They stay until the end of the program.
static bk_languages *languages;

static uint32_t take(indents_source *from, uint32_t limit) {
    const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
    from->at += 1;
    return byte % limit;
}

static uint32_t take_wide(indents_source *from, uint32_t limit) {
    const uint32_t high = take(from, 256);
    return ((high << 8U) | take(from, 256)) % limit;
}

// Many lines that start in many ways, to be written at once.
static void many_open(void) {
    const blk_grammar *const grammars[] = {blk_grammar_csharp(), blk_grammar_python()};
    const blk_allocator allocator = app_allocator(&languages_memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 2, &languages) == BK_OK);
    static const char *const lines[] = {
        "a\n", "\n", "    b\n", "\tc\n", "  \n", " #region\n", "#endregion\n", "  \td e\n", "\n"};
    uint32_t bytes = 0;
    for (uint32_t line = 0; line < MANY_LINES; line += 1) {
        // A long run of blank ones, longer than a page.
        const bool is_empty = line > 500 && line < 1800;
        const char *text = is_empty ? "\n" : lines[(line * line + (line / 7U)) % 9U];
        many_starts[line] = bytes;
        TEST_CHECK(bytes + strlen(text) < MANY_BYTES);
        memcpy(&text_many[bytes], text, strlen(text));
        bytes += (uint32_t)strlen(text);
    }
    many_starts[MANY_LINES] = bytes;
}

static bool starts_with(const uint8_t *text, uint32_t size, const char *word) {
    const uint32_t length = (uint32_t)strlen(word);
    if (size < length || memcmp(text, word, length) != 0) return false;
    if (size == length) return true;
    const uint8_t next = text[length];
    const uint8_t low = next | 0x20U;
    return !((low >= 'a' && low <= 'z') || (next >= '0' && next <= '9') || next == '_');
}

// `computeIndentLevel`, and the marks of `csharp`: `^\s*#region\b` and `^\s*#endregion\b`.
static bk_head head_slowly(const indents_model *self, const uint8_t *text, uint32_t size) {
    uint32_t depth = 0;
    uint32_t at = 0;
    while (at < size && (text[at] == ' ' || text[at] == '\t')) {
        depth += 1;
        while (text[at] == '\t' && depth % self->tab_size != 0) depth += 1;
        at += 1;
    }
    if (at == size) return (bk_head){.kind = BK_HEAD_BLANK};
    bk_head head = {.kind = BK_HEAD_TEXT, .depth = depth};
    if (self->has_marks && starts_with(&text[at], size - at, "#region")) {
        head.kind = BK_HEAD_OPENS;
    }
    if (self->has_marks && starts_with(&text[at], size - at, "#endregion")) {
        head.kind = BK_HEAD_CLOSES;
    }
    return head;
}

static uint32_t text_read(const indents_model *self) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = (uint32_t)bk_reader_copy(
        &reader, (bk_byte){0}, text_now, sizeof(text_now));
    uint32_t lines = 0;
    uint32_t start = 0;
    for (uint32_t at = 0; at <= size; at += 1) {
        if (at < size && text_now[at] != '\n') continue;
        TEST_CHECK(lines < TEXT_LINES_MAX);
        expected[lines] = head_slowly(self, &text_now[start], at - start);
        lines += 1;
        start = at + 1U;
    }
    TEST_CHECK(lines == bk_line_count(&reader));
    return lines;
}

static void neighbours_check(const indents_model *self, uint32_t line) {
    uint32_t before = UINT32_MAX;
    for (uint32_t at = line; at > 0 && before == UINT32_MAX; at -= 1) {
        if (expected[at - 1U].kind != BK_HEAD_BLANK) before = at - 1U;
    }
    uint32_t after = UINT32_MAX;
    for (uint32_t at = line + 1U; at < self->indents.known && after == UINT32_MAX; at += 1) {
        if (expected[at].kind != BK_HEAD_BLANK) after = at;
    }
    TEST_CHECK(bk_indents_text_before(&self->indents, line) == before);
    TEST_CHECK(bk_indents_text_after(&self->indents, line) == after);
}

static void model_check(indents_model *self, indents_source *from) {
    const uint32_t lines = text_read(self);
    const bk_indents *indents = &self->indents;
    bk_indents_check(indents);
    TEST_CHECK(indents->known <= lines);
    TEST_CHECK(indents->known <= LINES_MAX);
    const bool is_done = indents->known == lines || indents->known == LINES_MAX;
    TEST_CHECK(bk_indents_is_done(indents) == is_done);
    for (uint32_t line = 0; line < indents->known;) {
        const bk_heads heads = bk_indents_around(indents, line);
        TEST_CHECK(heads.line == line);
        for (uint32_t at = 0; at < heads.lines; at += 1) {
            const bk_head head = bk_head_of(heads.of[at]);
            TEST_CHECK(head.kind == expected[line].kind);
            TEST_CHECK(head.depth == expected[line].depth);
            line += 1;
        }
    }
    const bk_reader reader = bk_document_reader(self->document);
    for (uint32_t round = 0; round < 4; round += 1) {
        const uint32_t line = take_wide(from, lines);
        const bk_head head = bk_indents_at(&self->indents, &reader, (bk_line){line});
        TEST_CHECK(head.kind == expected[line].kind && head.depth == expected[line].depth);
        if (line < indents->known) neighbours_check(self, line);
    }
}

static void model_edit(indents_model *self, indents_source *from) {
    static const char *const texts[] = {
        "", "", " ", "\n", "\t", "x", "\n\n", "#region", "#endregion x", "\n  y\n", "   "};
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    blk_edit edits[MODEL_EDITS_MAX];
    const uint32_t count = 1U + take(from, MODEL_EDITS_MAX);
    uint32_t start = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        start += take_wide(from, size - start + 1U);
        const uint32_t kind = take(from, 16);
        uint32_t removed = kind < 6 ? take(from, 12) : 0;
        if (kind == 6) removed = take_wide(from, size + 1U);
        if (removed > size - start) removed = size - start;
        const char *text = texts[take(from, 11)];
        uint32_t text_bytes = (uint32_t)strlen(text);
        if (take(from, 16) == 0) {
            const uint32_t first = take_wide(from, MANY_LINES);
            const uint32_t last = first + take_wide(from, MANY_LINES - first + 1U);
            text = &text_many[many_starts[first]];
            text_bytes = many_starts[last] - many_starts[first];
        }
        edits[index] = (blk_edit){.start = start,
            .end = start + removed,
            .text = (const uint8_t *)text,
            .text_bytes = text_bytes};
        start += removed;
    }
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
}

static bk_indents_rules rules_take(indents_model *self, indents_source *from) {
    const uint32_t chosen = take(from, 3);
    self->has_marks = chosen < languages->count; // Both have the same marks.
    self->tab_size = 1U + take(from, 8);
    return (bk_indents_rules){.language = self->has_marks ? &languages->languages[chosen] : NULL,
        .tab_size = self->tab_size};
}

static void model_step(indents_model *self, indents_source *from) {
    const uint32_t action = take(from, 32);
    bk_answer answer;
    if (action < 8) {
        const bool more = !bk_indents_is_done(&self->indents);
        TEST_CHECK(bk_indents_step(&self->indents) == more);
    } else if (action < 11) {
        while (bk_indents_step(&self->indents)) continue;
    } else if (action < 14) {
        (void)bk_document_undo(self->document, &answer);
    } else if (action < 16) {
        (void)bk_document_redo(self->document, &answer);
    } else if (action == 16) {
        const bk_indents_rules rules = rules_take(self, from);
        bk_indents_rules_set(&self->indents, &rules);
    } else {
        // What is kept does not change without a new version.
        const uint64_t version = self->indents.version;
        const uint32_t known = self->indents.known;
        model_edit(self, from);
        if (self->indents.known != known) TEST_CHECK(self->indents.version != version);
    }
}

void indents_model_run(const uint8_t *actions, uint32_t action_bytes) {
    indents_source from = {.bytes = actions, .count = action_bytes};
    app_memory memory = {.allocations = 0};
    if (many_starts[MANY_LINES] == 0) many_open();
    const bk_indents_limits limits = {.lines_max = LINES_MAX,
        .line_bytes_max = BK_HEAD_BLANKS_MAX,
        .pattern_ways_max = 256,
        .pattern_marks_words = 1024};
    bk_arena arena = bk_arena_open(memory_of_indents, sizeof(memory_of_indents));
    indents_model self = {.document = app_document(&memory, "a\n  b\n\n\tc\n", TEXT_BYTES_MAX),
        .indents = bk_indents_create(&arena, &limits)};
    const bk_indents_rules rules = rules_take(&self, &from);
    TEST_CHECK(bk_indents_attach(&self.indents, self.document, &rules) == BK_OK);
    while (from.at < from.count) {
        model_step(&self, &from);
        model_check(&self, &from);
    }
    bk_indents_detach(&self.indents);
    bk_arena_close(&arena);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
}
