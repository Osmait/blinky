// Asks what `oracle/looks.mjs` asked Monaco, which says there how the file is.
//
// Usage: looks_replay [FILE]
#include "features/edit_look.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "features/edit_lines.h"
#include "features/edit_piece.h"
#include "json.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/looks.jsonl"
#define LINE_BYTES_MAX (1U << 14U)
#define NODES_MAX 1024U
#define TEXT_BYTES_MAX (1U << 12U)
#define PIECES_MAX 8U
#define MEMORY_BYTES (1U << 16U)
#define WRONG_SHOWN_MAX 10U

static const char *file_name = FILE_NAME;

// By `bk_edit_look`.
static const char *const names[] = {"insertionInline", "insertionMultiLine", "deletion",
    "wordReplacements", "lineReplacement", "sideBySide"};

typedef struct played {
    const json *record;
    bk_edit_look_question question;
    bk_edit_lines lines;
} played;

static uint32_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bool text_is(const json *record, uint32_t node, bk_name text) {
    static char expected[TEXT_BYTES_MAX];
    const uint32_t size = json_text(record, node, expected, TEXT_BYTES_MAX);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    return size == text.size && (size == 0 || memcmp(expected, text.text, size) == 0);
}

static bool lines_are(const played *self) {
    const json *record = self->record;
    if (self->lines.first != number_of(record, 0, 7)) return false;
    if (self->lines.old_count != number_of(record, 0, 8)) return false;
    const uint32_t expected = json_item(record, 0, 9);
    if (self->lines.new_count != record->nodes[expected].count) return false;
    for (uint32_t line = 0; line < self->lines.new_count; line += 1) {
        const bk_name text = bk_edit_lines_get(&self->lines, line);
        if (!text_is(record, json_item(record, expected, line), text)) return false;
    }
    return true;
}

static bk_edit_look look_of(const played *self, bool may_beside, bool fits) {
    bk_edit_look_question question = self->question;
    const json *record = self->record;
    question.goes_beside = may_beside && fits;
    const bk_edit_look look = bk_edit_look_of(&question);
    if (question.shift == BK_EDIT_SHIFT_ALWAYS) return look;
    const bk_edit_span covered = bk_edit_look_covers(look, &self->lines);
    const uint32_t cursors = json_item(record, 0, 2);
    for (uint32_t index = 0; index < record->nodes[cursors].count; index += 1) {
        const bk_byte cursor = {number_of(record, cursors, index)};
        const uint32_t line = bk_reader_place(question.reader, cursor).of[BK_SUM_BREAKS];
        if (line >= covered.start && line < covered.end) return BK_EDIT_LOOK_BESIDE;
    }
    return look;
}

static bool words_are(const played *self) {
    const json *record = self->record;
    bk_edit_word words[PIECES_MAX];
    const uint32_t count = bk_edit_look_words(&self->question, words);
    const uint32_t expected = json_item(record, 0, 10);
    if (count != record->nodes[expected].count) return false;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t own = json_item(record, expected, index);
        if (words[index].start.at != number_of(record, own, 0)) return false;
        if (words[index].end.at != number_of(record, own, 1)) return false;
        const bk_edit_span span = words[index].text;
        const bk_name text = {&self->lines.text[span.start], span.end - span.start};
        if (!text_is(record, json_item(record, own, 2), text)) return false;
    }
    return true;
}

static bool question_play(const json *record) {
    static char text[TEXT_BYTES_MAX];
    static char written[PIECES_MAX][TEXT_BYTES_MAX];
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    const uint32_t text_bytes = json_text(record, json_item(record, 0, 0), text, TEXT_BYTES_MAX);
    TEST_CHECK(text_bytes < TEXT_BYTES_MAX);
    text[text_bytes] = 0;
    bk_edit_piece pieces[PIECES_MAX];
    const uint32_t edits = json_item(record, 0, 1);
    const uint32_t count = record->nodes[edits].count;
    TEST_CHECK(count > 0 && count <= PIECES_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t edit = json_item(record, edits, index);
        const uint32_t size = json_text(
            record, json_item(record, edit, 2), written[index], TEXT_BYTES_MAX);
        pieces[index] = (bk_edit_piece){.edit = {.start = {number_of(record, edit, 0)},
                                            .end = {number_of(record, edit, 1)},
                                            .text = {(const uint8_t *)written[index], size}}};
    }
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    const bk_edit_lines_limits limits = {
        .pieces = PIECES_MAX, .lines = 64, .text_bytes = TEXT_BYTES_MAX};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    played self = {.record = record, .lines = bk_edit_lines_create(&arena, &limits)};
    TEST_CHECK(bk_edit_lines_set(&self.lines, &reader, pieces, count));
    const uint32_t shift = number_of(record, 0, 3);
    self.question = (bk_edit_look_question){.reader = &reader,
        .pieces = pieces,
        .lines = &self.lines,
        .count = count,
        .cursor = {number_of(record, json_item(record, 0, 2), 0)},
        .shift = (bk_edit_shift)shift};
    const bk_edit_look look = look_of(
        &self, number_of(record, 0, 4) != 0, number_of(record, 0, 5) != 0);
    bool is_right = lines_are(&self) && json_is_text(record, json_item(record, 0, 6), names[look]);
    if (is_right && look == BK_EDIT_LOOK_WORDS) is_right = words_are(&self);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return is_right;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        count += 1;
        if (question_play(&record)) continue;
        wrong += 1;
        if (wrong <= WRONG_SHOWN_MAX) (void)printf("line %u: %s", count, line);
    }
    (void)printf("%u questions, %u wrong\n", count, wrong);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count > 0);
    TEST_CHECK(wrong == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
