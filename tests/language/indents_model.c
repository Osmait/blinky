#include "language/indents_model.h"

#include "base/memory.h"
#include "base/tree.h"
#include "base/tree_check.h"
#include "base/tree_nodes.h"
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "language/heads.h"
#include "language/indents.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/line_edits.h"
#include "text/reader.h"
#include "text/room.h"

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
#define MODEL_LINE_EDITS_MAX 90U // The document undoes 100.
#define MEMORY_BYTES (1U << 20U)

typedef struct indents_model {
    bk_document *document;
    bk_indents indents;
    bk_indents_rules rules;
} indents_model;

typedef struct indents_source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} indents_source;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_indents[MEMORY_BYTES];
static bk_head expected[TEXT_LINES_MAX];
static char text_many[MANY_BYTES];
static uint32_t many_starts[MANY_LINES + 1U];

static uint32_t take(indents_source *from, uint32_t limit) {
    TEST_CHECK(limit > 0);
    const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
    from->at += 1;
    return byte % limit;
}

static uint32_t take_wide(indents_source *from, uint32_t limit) {
    TEST_CHECK(limit > 0);
    const uint32_t high = take(from, 256);
    return ((high << 8U) | take(from, 256)) % limit;
}

// Many lines that start in many ways, to be written at once.
static void many_open(void) {
    static const char *const lines[] = {
        "a\n", "\n", "    b\n", "\tc\n", "  \n", " #region\n", "#endregion\n", "  \td e\n", "\n"};
    uint32_t bytes = 0;
    for (uint32_t line = 0; line < MANY_LINES; line += 1) {
        // A long run of blank ones, longer than a page.
        const bool is_empty = line > 500 && line < 1800;
        const char *text = is_empty ? "\n" : lines[((line * line) + (line / 7U)) % 9U];
        const uint32_t text_bytes = (uint32_t)strlen(text);
        many_starts[line] = bytes;
        TEST_CHECK(bytes + text_bytes < MANY_BYTES);
        for (uint32_t at = 0; at < text_bytes; at += 1) text_many[bytes + at] = text[at];
        bytes += text_bytes;
    }
    many_starts[MANY_LINES] = bytes;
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

// The pages are well made: two in a row never fit in one, and each one knows its lines with text.
static void pages_check(const bk_indents *indents) {
    if (indents->root != BK_TREE_NONE) tree_check(&indents->nodes, indents->root);
    TEST_CHECK((indents->root == BK_TREE_NONE) == (indents->known == 0));
    uint32_t pages = 0;
    uint32_t before = BK_INDENTS_PAGE_LINES;
    for (uint32_t line = 0; line < indents->known; pages += 1) {
        const bk_heads heads = bk_indents_around(indents, line);
        TEST_CHECK(before + heads.lines > BK_INDENTS_PAGE_LINES);
        uint32_t texts = 0;
        for (uint32_t at = 0; at < heads.lines; at += 1) {
            if (bk_head_of(heads.of[at]).kind != BK_HEAD_BLANK) texts += 1;
        }
        const bk_tree_goal goal = {.sum = 0, .target = line};
        const bk_tree_found page = bk_tree_find(&indents->nodes, indents->root, &goal);
        TEST_CHECK(page.before.of[0] == line && page.item.sums.of[0] == heads.lines);
        TEST_CHECK(page.item.sums.of[1] == texts);
        before = heads.lines;
        line += heads.lines;
    }
    TEST_CHECK(pages + indents->pages_free == indents->pages_max);
}

static void model_check(indents_model *self, indents_source *from) {
    const uint32_t lines = heads_read(self->document, &self->rules, expected, TEXT_LINES_MAX);
    const bk_indents *indents = &self->indents;
    pages_check(indents);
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
        while (!bk_reader_is_place(&reader, start)) start -= 1;
        const uint32_t kind = take(from, 16);
        uint32_t removed = kind < 6 ? take(from, 12) : 0;
        if (kind == 6) removed = take_wide(from, size + 1U);
        if (removed > size - start) removed = size - start;
        while (!bk_reader_is_place(&reader, start + removed)) removed -= 1;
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

// A command over many lines, as an indent.
static void model_lines(indents_model *self, indents_source *from) {
    blk_edit edits[MODEL_LINE_EDITS_MAX];
    test_random random = {.state = 1U + take_wide(from, 65536U)};
    const uint32_t count = line_edits(self->document, &random, edits, MODEL_LINE_EDITS_MAX);
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
}

// A command with many edits next to each other, as the cursors of one line that write lines, or the
// ones of many lines that join them. What waits for the end moves with each one.
static void model_near(indents_model *self, indents_source *from) {
    static const char *const texts[] = {"", "\n", "\n", "x", "\n  ", " ", "\n\n\t", "\n#region\n"};
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    test_random random = {.state = 1U + take_wide(from, 65536U)};
    blk_edit edits[MODEL_LINE_EDITS_MAX];
    const uint32_t wanted = 1U + take(from, MODEL_LINE_EDITS_MAX);
    const uint32_t apart = 1U + take(from, 40);
    uint32_t start = take_wide(from, size + 1U);
    uint32_t count = 0;
    while (count < wanted && start <= size) {
        while (!bk_reader_is_place(&reader, start)) start += 1;
        uint32_t end = start + test_random_next(&random) % 3U;
        while (end < size && !bk_reader_is_place(&reader, end)) end += 1;
        if (end > size) end = size;
        const char *text = texts[test_random_next(&random) % 8U];
        edits[count] = (blk_edit){
            .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
        count += 1U;
        start = end + test_random_next(&random) % apart;
    }
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED || result == BK_NOTHING_TO_DO);
}

static bk_indents_rules rules_take(indents_model *self, indents_source *from) {
    const uint32_t language = take(from, 3);
    self->rules = heads_rules(language, 1U + take(from, 8));
    return self->rules;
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
        const bk_result result = bk_document_undo(self->document, &answer);
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    } else if (action < 16) {
        const bk_result result = bk_document_redo(self->document, &answer);
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    } else if (action == 16) {
        const bk_indents_rules rules = rules_take(self, from);
        bk_indents_rules_set(&self->indents, &rules);
    } else {
        // What is kept does not change without a new version.
        const uint64_t version = self->indents.version;
        const uint32_t known = self->indents.known;
        if (action < 20) {
            model_lines(self, from);
        } else if (action < 24) {
            model_near(self, from);
        } else {
            model_edit(self, from);
        }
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
    bk_memory_allow(arena.memory, arena.size_bytes);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
}
