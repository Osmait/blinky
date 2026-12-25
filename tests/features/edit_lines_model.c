#include "features/edit_lines_model.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_piece.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 512U
#define PIECES_MAX 4U
#define PIECE_MAX 24U
#define MEMORY_BYTES 8192U

typedef struct bytes_left {
    const uint8_t *data;
    uint32_t left;
} bytes_left;

static uint32_t take(bytes_left *self, uint32_t below) {
    TEST_CHECK(below > 0);
    if (self->left == 0) return 0;
    self->left -= 1U;
    const uint32_t value = self->data[0];
    self->data = &self->data[1];
    return value % below;
}

static void take_text(bytes_left *self, char *text, uint32_t size) {
    static const char letters[] = "ab \n\n\t(";
    for (uint32_t at = 0; at < size; at += 1) {
        text[at] = letters[take(self, (uint32_t)sizeof(letters) - 1U)];
    }
    text[size] = '\0';
}

static void line_add(char *text, const char *line, size_t size, bool is_first) {
    if (!is_first) test_text_add(text, TEXT_MAX, "\n");
    const size_t at = strlen(text);
    TEST_CHECK(at + size < TEXT_MAX);
    memcpy(&text[at], line, size);
    text[at + size] = '\0';
}

// The text with the new lines in the place of the old ones, line by line.
static void model_apply(const char *text, const bk_edit_lines *lines, char *applied) {
    uint32_t line = 0;
    bool is_first = true;
    applied[0] = '\0';
    for (const char *at = text; at != NULL; line += 1) {
        const char *end = strchr(at, '\n');
        const size_t size = end == NULL ? strlen(at) : (size_t)(end - at);
        for (uint32_t index = 0; line == lines->first && index < lines->new_count; index += 1) {
            const bk_name added = bk_edit_lines_get(lines, index);
            line_add(applied, (const char *)added.text, added.size, is_first);
            is_first = false;
        }
        if (line < lines->first || line >= lines->first + lines->old_count) {
            line_add(applied, at, size, is_first);
            is_first = false;
        }
        at = end == NULL ? NULL : end + 1;
    }
    for (uint32_t index = 0; line == lines->first && index < lines->new_count; index += 1) {
        const bk_name added = bk_edit_lines_get(lines, index);
        line_add(applied, (const char *)added.text, added.size, is_first);
        is_first = false;
    }
}

static void check_changes(const bk_edit_lines *lines, const bk_edit_piece *pieces, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_edit_span change = lines->changes[index];
        const bk_name text = pieces[index].edit.text;
        TEST_CHECK(change.end - change.start == text.size);
        TEST_CHECK(memcmp(&lines->text[change.start], text.text, text.size) == 0);
    }
}

// Each word has all of the pieces that are in it, and between two of them something stays.
static void check_words(const bk_edit_look_question *question) {
    bk_edit_word words[PIECES_MAX];
    const uint32_t count = bk_edit_look_words(question, words);
    TEST_CHECK(count > 0 && count <= question->count);
    uint32_t word = 0;
    for (uint32_t index = 0; index < question->count; index += 1) {
        const bk_suggestion_edit *edit = &question->pieces[index].edit;
        if (edit->start.at > words[word].end.at) word += 1U;
        TEST_CHECK(word < count);
        TEST_CHECK(words[word].start.at <= edit->start.at && edit->end.at <= words[word].end.at);
        const bk_edit_span change = question->lines->changes[index];
        TEST_CHECK(words[word].text.start <= change.start && change.end <= words[word].text.end);
    }
    TEST_CHECK(word + 1U == count);
}

static void check_look(bk_edit_look_question *question) {
    const bk_edit_lines *lines = question->lines;
    // Two pieces that change nothing are not suggested.
    if (lines->old_count == 0 && lines->new_count == 0) return;
    question->goes_beside = true;
    const bk_edit_look look = bk_edit_look_of(question);
    question->goes_beside = false;
    const bk_edit_look narrow = bk_edit_look_of(question);
    // What does not fit beside goes under, when both sides have lines. Nothing else changes.
    TEST_CHECK(narrow == look || (look == BK_EDIT_LOOK_BESIDE && narrow == BK_EDIT_LOOK_LINES));
    if (narrow == BK_EDIT_LOOK_BESIDE) TEST_CHECK(lines->old_count == 0 || lines->new_count == 0);
    if (look == BK_EDIT_LOOK_DELETION) {
        for (uint32_t index = 0; index < question->count; index += 1) {
            TEST_CHECK(question->pieces[index].edit.start.at < question->pieces[index].edit.end.at);
        }
    }
    const bk_edit_span covered = bk_edit_look_covers(look, lines);
    TEST_CHECK(covered.start <= covered.end);
    check_words(question);
}

void edit_lines_model_play(const uint8_t *data, uint32_t size_bytes) {
    static char text[TEXT_MAX];
    static char written[PIECES_MAX][PIECE_MAX];
    static char expected[TEXT_MAX];
    static char applied[TEXT_MAX];
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    bytes_left bytes = {.data = data, .left = size_bytes};
    const uint32_t wanted = 1U + take(&bytes, PIECES_MAX);
    bk_edit_look_question question = {.shift = (bk_edit_shift)(size_bytes % 3U)};
    take_text(&bytes, text, take(&bytes, 64));
    const uint32_t size = (uint32_t)strlen(text);
    bk_edit_piece pieces[PIECES_MAX];
    uint32_t count = 0;
    uint32_t from = 0;
    expected[0] = '\0';
    for (uint32_t at = 0; count < wanted && at <= size; count += 1) {
        const uint32_t start = at + take(&bytes, size - at + 1U);
        const uint32_t end = start + (take(&bytes, size - start + 1U) / 2U);
        take_text(&bytes, written[count], take(&bytes, PIECE_MAX / 2U));
        pieces[count] = (bk_edit_piece){
            .edit = {.start = {start},
                .end = {end},
                .text = {(const uint8_t *)written[count], (uint32_t)strlen(written[count])}}};
        line_add(expected, &text[from], start - from, true);
        test_text_add(expected, sizeof(expected), written[count]);
        from = end;
        at = end + 1U;
    }
    line_add(expected, &text[from], size - from, true);
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_edit_lines_limits limits = {.pieces = PIECES_MAX, .lines = 128, .text_bytes = 256};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_edit_lines lines = bk_edit_lines_create(&arena, &limits);
    TEST_CHECK(bk_edit_lines_set(&lines, &reader, pieces, count));
    model_apply(text, &lines, applied);
    TEST_CHECK(strcmp(applied, expected) == 0);
    check_changes(&lines, pieces, count);
    question.reader = &reader;
    question.pieces = pieces;
    question.lines = &lines;
    question.count = count;
    question.cursor = (bk_byte){take(&bytes, size + 1U)};
    check_look(&question);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}
