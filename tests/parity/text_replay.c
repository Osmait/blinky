// Every test of Monaco about text, as `oracle/text.mjs` saved it. After each step the whole text is
// compared, and at the end of each test everything is undone and done again.
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "json.h"
#include "parity/replay.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_BYTES_MAX (1U << 22U)
#define NODES_MAX (1U << 17U)
#define EDITS_MAX 64U

// -------------------------------------------------------------------------------- Texts and places

// What Monaco counts before a place: a line break is two units if it is saved as `\r\n`.
static uint32_t offset_of(const blk_tree_sums *place, bool is_pair) {
    return place->of[BLK_SUM_UNITS] + (is_pair ? place->of[BLK_SUM_BREAKS] : 0U);
}

static void reader_check(replay *self, const blk_reader *reader, const replay_text *text) {
    const uint64_t size = blk_reader_copy(
        reader, (blk_byte){0}, (uint8_t *)self->scratch, REPLAY_TEXT_BYTES_MAX);
    replay_check(self, size == text->expected_bytes, "the size of the text");
    if (size != text->expected_bytes) return;
    replay_check(
        self, memcmp(self->scratch, text->expected, text->expected_bytes) == 0, "the text");
}

void replay_text_check(replay *self, const replay_text *text) {
    const blk_reader reader = blk_document_reader(text->document);
    reader_check(self, &reader, text);
}

// Compares what there is between two places.
static void between_check(
    replay *self, const replay_text *text, const blk_places *places, uint32_t expected) {
    static char wanted[REPLAY_TEXT_BYTES_MAX];
    const uint32_t wanted_bytes = replay_string(self, expected, wanted);
    const uint32_t from = places->start.of[BLK_SUM_BYTES];
    const uint32_t size = places->end.of[BLK_SUM_BYTES] - from;
    replay_check(self, size == wanted_bytes, "how long it is");
    if (size != wanted_bytes) return;
    const blk_reader reader = blk_document_reader(text->document);
    (void)blk_reader_copy(&reader, (blk_byte){from}, (uint8_t *)self->scratch, size);
    replay_check(self, memcmp(self->scratch, wanted, size) == 0, "what it says");
}

static void position_check(
    replay *self, const replay_text *text, const blk_tree_sums *place, uint32_t at) {
    const blk_reader reader = blk_document_reader(text->document);
    const blk_position position = blk_position_of(&reader, place, BLK_ENCODING_UTF16);
    replay_check(self, position.line.at + 1 == replay_number(self, at), "the line");
    replay_check(self, position.column + 1 == replay_number(self, at + 1), "the column");
}

// The place of an offset of Monaco. Inside of a `\r\n` it says the end of the line.
static blk_tree_sums offset_find(const replay_text *text, int64_t offset) {
    const blk_reader reader = blk_document_reader(text->document);
    if (offset < 0) return (blk_tree_sums){0};
    if (!text->document->newline_is_pair)
        return blk_unit_find(&reader, (blk_unit){(uint32_t)offset});
    const uint32_t count = blk_line_count(&reader);
    // Each line before adds one. A place between `\r` and `\n` is the end of its line.
    for (uint32_t line = 0; line < count; line += 1) {
        const uint32_t end = blk_line_end(&reader, (blk_line){line}).of[BLK_SUM_UNITS];
        if (offset > (int64_t)end + line + 1) continue;
        const uint32_t unit = (uint32_t)offset - line;
        return blk_unit_find(&reader, (blk_unit){unit < end ? unit : end});
    }
    return blk_reader_end(&reader);
}

// ----------------------------------------------------------------------------------------- Changes

static void step_open(replay *self) {
    replay_text *text = replay_target(self);
    TEST_CHECK(text->document == NULL);
    const uint32_t size = replay_string(self, replay_value(self, 2), self->scratch);
    const blk_document_options options = {
        .allocator = app_allocator(&text->memory),
        .limits = {.text_bytes_max = (uint64_t)size + (1U << 16U),
            .undo_records_max = 1000,
            .edits_max = EDITS_MAX,
            .anchors_max = REPLAY_MARKS_MAX * 2U},
        .text = (const uint8_t *)self->scratch,
        .text_bytes = size,
        .replaces_invalid = true,
    };
    TEST_CHECK(blk_document_create(&options, &text->document) == BLK_OK);
    const bool has_lines = memchr(self->scratch, '\n', size) || memchr(self->scratch, '\r', size);
    if (!has_lines) text->document->newline_is_pair = replay_flag(self, 3);
    replay_check(self, text->document->newline_is_pair == replay_flag(self, 3), "its line ending");
}

static void step_is(replay *self) {
    replay_text *text = replay_target(self);
    if (text->expected == NULL) text->expected = malloc(REPLAY_TEXT_BYTES_MAX);
    TEST_CHECK(text->expected != NULL);
    text->expected_bytes = replay_string(self, replay_value(self, 2), text->expected);
    replay_text_check(self, text);
}

static void step_text(replay *self) {
    replay_text *text = replay_target(self);
    const uint32_t start = (uint32_t)replay_number(self, 2);
    const uint32_t removed = (uint32_t)replay_number(self, 3);
    const uint32_t added = replay_string(self, replay_value(self, 4), self->scratch);
    TEST_CHECK(start + removed <= text->expected_bytes);
    TEST_CHECK(text->expected_bytes - removed + added <= REPLAY_TEXT_BYTES_MAX);
    (void)memmove(&text->expected[start + added], &text->expected[start + removed],
        text->expected_bytes - start - removed);
    (void)memcpy(&text->expected[start], self->scratch, added);
    text->expected_bytes += added;
    text->expected_bytes -= removed;
    replay_text_check(self, text);
}

static blk_result edits_try(replay *self, const blk_edit *edits, uint32_t count, bool continues) {
    const blk_edit_batch batch = {.edits = edits, .count = count, .continues = continues};
    blk_answer answer;
    return blk_document_edit(replay_target(self)->document, &batch, &answer);
}

static void edits_apply(replay *self, const blk_edit *edits, uint32_t count) {
    replay_check(self, edits_try(self, edits, count, false) == BLK_OK, "the edit is refused");
}

static void step_insert(replay *self) {
    static char inserted[REPLAY_TEXT_BYTES_MAX];
    const blk_tree_sums place = offset_find(replay_target(self), replay_number(self, 2));
    const uint32_t size = replay_string(self, replay_value(self, 3), inserted);
    const blk_edit edit = {.start = place.of[BLK_SUM_BYTES],
        .end = place.of[BLK_SUM_BYTES],
        .text = (const uint8_t *)inserted,
        .text_bytes = size};
    edits_apply(self, &edit, 1);
}

static void step_delete(replay *self) {
    const replay_text *text = replay_target(self);
    const int64_t offset = replay_number(self, 2);
    const blk_tree_sums start = offset_find(text, offset);
    const blk_tree_sums end = offset_find(text, offset + replay_number(self, 3));
    const blk_edit edit = {.start = start.of[BLK_SUM_BYTES], .end = end.of[BLK_SUM_BYTES]};
    edits_apply(self, &edit, 1);
}

static void step_set(replay *self) {
    static char written[REPLAY_TEXT_BYTES_MAX];
    const blk_reader reader = blk_document_reader(replay_target(self)->document);
    const uint32_t size = replay_string(self, replay_value(self, 2), written);
    const blk_edit edit = {.end = blk_reader_end(&reader).of[BLK_SUM_BYTES],
        .text = (const uint8_t *)written,
        .text_bytes = size};
    edits_apply(self, &edit, 1);
}

// Monaco takes them in any order. Two in the same place stay in the order in which they came.
static void edits_sort(blk_edit *edits, uint32_t count) {
    for (uint32_t last = 1; last < count; last += 1) {
        const blk_edit edit = edits[last];
        uint32_t at = last;
        while (
            at > 0 && (edits[at - 1U].end > edit.end ||
                          (edits[at - 1U].end == edit.end && edits[at - 1U].start > edit.start))) {
            edits[at] = edits[at - 1U];
            at -= 1;
        }
        edits[at] = edit;
    }
}

blk_result replay_edits(replay *self, bool continues) {
    static char written[REPLAY_TEXT_BYTES_MAX];
    const uint32_t list = replay_value(self, 2);
    const uint32_t count = self->test.nodes[list].count;
    TEST_CHECK(count <= EDITS_MAX);
    blk_edit edits[EDITS_MAX];
    uint32_t written_bytes = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t edit = json_item(&self->test, list, index);
        replay_range range = {0};
        TEST_CHECK(replay_range_read(self, edit, &range));
        const blk_places places = replay_places(replay_target(self), &range);
        const uint32_t text = json_item(&self->test, edit, 4);
        TEST_CHECK(written_bytes + json_text(&self->test, text, NULL, 0) <= sizeof(written));
        const uint32_t size = json_text(
            &self->test, text, &written[written_bytes], (uint32_t)sizeof(written) - written_bytes);
        const uint32_t moves = json_item(&self->test, edit, 5);
        edits[index] = (blk_edit){.start = places.start.of[BLK_SUM_BYTES],
            .end = places.end.of[BLK_SUM_BYTES],
            .text = (const uint8_t *)&written[written_bytes],
            .text_bytes = size,
            .moves_anchors = self->test.nodes[moves].kind == JSON_TRUE};
        written_bytes += size;
    }
    edits_sort(edits, count);
    return edits_try(self, edits, count, continues);
}

static void step_edit(replay *self) {
    replay_check(self, replay_edits(self, false) == BLK_OK, "the edit is refused");
}

static void step_refused(replay *self) {
    replay_check(self, replay_edits(self, false) == BLK_INVALID, "the edit is not refused");
}

// What the app is told: the same changes, in the same order.
static void step_changes(replay *self) {
    const blk_document *document = replay_target(self)->document;
    const uint32_t list = replay_value(self, 2);
    const uint32_t count = self->test.nodes[list].count;
    replay_check(self, document->changes_count == count, "how many changes");
    for (uint32_t index = 0; index < count && index < document->changes_count; index += 1) {
        const blk_change *change = &document->changes[index];
        const uint32_t told = json_item(&self->test, list, index);
        replay_range range = {0};
        TEST_CHECK(replay_range_read(self, told, &range));
        int64_t offset = 0;
        int64_t length = 0;
        TEST_CHECK(json_integer(&self->test, json_item(&self->test, told, 4), &offset));
        TEST_CHECK(json_integer(&self->test, json_item(&self->test, told, 5), &length));
        const uint32_t size = json_text(&self->test, json_item(&self->test, told, 6), NULL, 0);
        const bool is_pair = document->newline_is_pair;
        const uint32_t start = offset_of(&change->start, is_pair);
        const uint32_t end = offset_of(&change->end_old, is_pair);
        replay_check(self, change->start.of[BLK_SUM_BREAKS] + 1U == range.start_line, "its line");
        replay_check(self, change->end_old.of[BLK_SUM_BREAKS] + 1U == range.end_line, "its end");
        replay_check(self, start == offset, "its offset");
        replay_check(self, end - start == length, "how much it removes");
        const uint32_t written = change->end_new.of[BLK_SUM_BYTES] -
                                 change->start.of[BLK_SUM_BYTES];
        replay_check(self, written == size, "how much it writes");
    }
}

static void step_newline(replay *self) {
    blk_answer answer;
    const blk_result result = blk_document_newline_set(
        replay_target(self)->document, replay_flag(self, 2), false, &answer);
    replay_check(
        self, result == BLK_OK || result == BLK_NOTHING_TO_DO, "the line ending is refused");
}

// The texts that have to stay as they were until the end of the test.
typedef struct snapshot_kept {
    blk_snapshot *snapshot;
    char *text;
    uint32_t text_bytes;
} snapshot_kept;

static snapshot_kept snapshots[BLK_SNAPSHOTS_MAX];

static void step_snapshot(replay *self) {
    const replay_text *text = replay_target(self);
    uint32_t free_at = 0;
    while (snapshots[free_at].snapshot != NULL) free_at += 1;
    snapshot_kept *kept = &snapshots[free_at];
    kept->snapshot = blk_snapshot_take(text->document);
    TEST_CHECK(kept->snapshot != NULL);
    kept->text_bytes = text->expected_bytes;
    kept->text = malloc((size_t)kept->text_bytes + 1U);
    TEST_CHECK(kept->text != NULL);
    (void)memcpy(kept->text, text->expected, kept->text_bytes);
}

static void snapshots_check(replay *self) {
    for (uint32_t at = 0; at < BLK_SNAPSHOTS_MAX && snapshots[at].snapshot != NULL; at += 1) {
        const replay_text old = {
            .expected = snapshots[at].text, .expected_bytes = snapshots[at].text_bytes};
        reader_check(self, blk_snapshot_reader(snapshots[at].snapshot), &old);
        blk_snapshot_release(snapshots[at].snapshot);
        free(snapshots[at].text);
        snapshots[at] = (snapshot_kept){0};
    }
}

// --------------------------------------------------------------------------------------- Questions

static void step_offset(replay *self) {
    const replay_text *text = replay_target(self);
    const blk_tree_sums place = replay_place(text, replay_number(self, 2), replay_number(self, 3));
    const uint32_t offset = offset_of(&place, text->document->newline_is_pair);
    replay_check(self, offset == replay_number(self, 4), "the offset");
}

static void step_position(replay *self) {
    const blk_tree_sums place = offset_find(replay_target(self), replay_number(self, 2));
    position_check(self, replay_target(self), &place, 3);
}

static void step_moved(replay *self) {
    const replay_text *text = replay_target(self);
    const blk_tree_sums from = replay_place(text, replay_number(self, 2), replay_number(self, 3));
    const int64_t offset = offset_of(&from, text->document->newline_is_pair) +
                           replay_number(self, 4);
    const blk_tree_sums place = offset_find(text, offset);
    position_check(self, text, &place, 5);
}

static void step_valid(replay *self) {
    const replay_text *text = replay_target(self);
    const blk_tree_sums place = replay_place(text, replay_number(self, 2), replay_number(self, 3));
    position_check(self, text, &place, 4);
}

static void step_valid_range(replay *self) {
    const replay_text *text = replay_target(self);
    replay_range range = {0};
    TEST_CHECK(replay_range_read(self, replay_value(self, 2), &range));
    const blk_places found = replay_places(text, &range);
    TEST_CHECK(replay_range_read(self, replay_value(self, 3), &range));
    const blk_tree_sums start = replay_place(text, range.start_line, range.start_column);
    const blk_tree_sums end = replay_place(text, range.end_line, range.end_column);
    replay_check(self, memcmp(&found.start, &start, sizeof(start)) == 0, "where it starts");
    replay_check(self, memcmp(&found.end, &end, sizeof(end)) == 0, "where it ends");
}

static void step_lines(replay *self) {
    const blk_reader reader = blk_document_reader(replay_target(self)->document);
    replay_check(self, blk_line_count(&reader) == replay_number(self, 2), "how many lines");
}

static void step_line(replay *self) {
    const replay_text *text = replay_target(self);
    const blk_reader reader = blk_document_reader(text->document);
    const blk_line line = {(uint32_t)replay_number(self, 2) - 1U};
    const blk_places places = {
        .start = blk_line_start(&reader, line), .end = blk_line_end(&reader, line)};
    between_check(self, text, &places, replay_value(self, 3));
}

static void step_line_end(replay *self) {
    const blk_reader reader = blk_document_reader(replay_target(self)->document);
    const blk_tree_sums end = blk_line_end(
        &reader, (blk_line){(uint32_t)replay_number(self, 2) - 1U});
    const blk_position position = blk_position_of(&reader, &end, BLK_ENCODING_UTF16);
    replay_check(self, position.column + 1 == replay_number(self, 3), "where the line ends");
}

static void step_end(replay *self) {
    const blk_reader reader = blk_document_reader(replay_target(self)->document);
    const blk_tree_sums end = blk_reader_end(&reader);
    position_check(self, replay_target(self), &end, 2);
}

static void step_value(replay *self) {
    const replay_text *text = replay_target(self);
    replay_range range = {0};
    TEST_CHECK(replay_range_read(self, replay_value(self, 2), &range));
    const blk_places places = replay_places(text, &range);
    between_check(self, text, &places, replay_value(self, 3));
}

// The third value says how to count a line break: as the text does, as one unit, or as two.
static void step_length(replay *self) {
    const replay_text *text = replay_target(self);
    replay_range range = {0};
    TEST_CHECK(replay_range_read(self, replay_value(self, 2), &range));
    const blk_places places = replay_places(text, &range);
    const int64_t kind = replay_number(self, 3);
    const bool is_pair = kind == 0 ? text->document->newline_is_pair : kind == 2;
    const uint32_t size = offset_of(&places.end, is_pair) - offset_of(&places.start, is_pair);
    replay_check(self, size == replay_number(self, 4), "how long it is");
}

static void step_newline_is(replay *self) {
    const bool is_pair = replay_target(self)->document->newline_is_pair;
    replay_check(self, is_pair == replay_flag(self, 2), "the line ending");
}

// A unit of UTF-16. These tests only ask for the ones that are one byte.
static void step_unit(replay *self) {
    const replay_text *text = replay_target(self);
    const blk_tree_sums place = replay_place(
        text, replay_number(self, 2), replay_number(self, 3) + 1);
    const blk_reader reader = blk_document_reader(text->document);
    uint8_t letter = 0;
    (void)blk_reader_copy(&reader, (blk_byte){place.of[BLK_SUM_BYTES]}, &letter, 1);
    replay_check(self, letter == replay_number(self, 4), "the letter");
}

// ------------------------------------------------------------------------------------------- Tests

typedef struct step_kind {
    const char *name;
    void (*run)(replay *self);
} step_kind;

static const step_kind kinds[] = {
    {"open", step_open},
    {"is", step_is},
    {"text", step_text},
    {"insert", step_insert},
    {"delete", step_delete},
    {"edit", step_edit},
    {"refused", step_refused},
    {"set", step_set},
    {"changes", step_changes},
    {"newline", step_newline},
    {"snapshot", step_snapshot},
    {"offset", step_offset},
    {"position", step_position},
    {"moved", step_moved},
    {"valid", step_valid},
    {"valid_range", step_valid_range},
    {"lines", step_lines},
    {"line", step_line},
    {"line_end", step_line_end},
    {"end", step_end},
    {"value", step_value},
    {"length", step_length},
    {"newline_is", step_newline_is},
    {"unit", step_unit},
};

// What was played, and what waits for another phase.
typedef struct replay_counts {
    uint32_t played;
    uint32_t skipped;
    uint32_t searches_waiting;
    uint32_t tests_different;
} replay_counts;

static void step_run(replay *self, replay_counts *counts) {
    const uint32_t name = replay_value(self, 0);
    if (json_is_text(&self->test, name, "skip")) {
        counts->skipped += 1;
        return;
    }
    for (uint32_t kind = 0; kind < sizeof(kinds) / sizeof(kinds[0]); kind += 1) {
        if (!json_is_text(&self->test, name, kinds[kind].name)) continue;
        kinds[kind].run(self);
        counts->played += 1;
        return;
    }
    if (replay_session(self, name)) {
        counts->played += 1;
        return;
    }
    char find[16] = "";
    TEST_CHECK(json_text(&self->test, name, find, sizeof(find) - 1U) < sizeof(find));
    if (replay_search(self, find)) {
        counts->played += 1;
    } else {
        counts->searches_waiting += 1;
    }
}

// Monaco keeps undo somewhere else, and its own tests of this are in other files. Here every edit
// that was recorded is also an undo. At the end, everything is as it was.
static void text_undo_check(replay *self, const replay_text *text) {
    blk_answer answer;
    blk_document *document = text->document;
    document_check(document);
    uint32_t undone = 0;
    while (blk_document_redo(document, &answer) == BLK_OK) undone += 1;
    uint32_t groups = 0;
    while (blk_document_undo(document, &answer) == BLK_OK) groups += 1;
    document_check(document);
    TEST_CHECK(undone <= groups);
    for (uint32_t group = undone; group < groups; group += 1) {
        TEST_CHECK(blk_document_redo(document, &answer) == BLK_OK);
    }
    replay_text_check(self, text);
}

static void test_play(replay *self, replay_counts *counts) {
    if (json_member(&self->test, 0, "different") != JSON_NONE) {
        counts->tests_different += 1;
        return;
    }
    const uint32_t steps = json_member(&self->test, 0, "steps");
    TEST_CHECK(steps != JSON_NONE);
    uint32_t step = steps + 1U;
    for (uint32_t index = 0; index < self->test.nodes[steps].count; index += 1) {
        self->step = step;
        step_run(self, counts);
        step = self->test.nodes[step].next;
    }
    snapshots_check(self);
    replay_marks_remove(self);
    for (uint32_t index = 0; index < REPLAY_TEXTS_MAX; index += 1) {
        replay_text *text = &self->texts[index];
        if (text->document == NULL) continue;
        text_undo_check(self, text);
        TEST_CHECK(blk_document_destroy(text->document) == BLK_OK);
        TEST_CHECK(text->memory.alive == 0);
        free(text->expected);
        *text = (replay_text){0};
    }
}

static char *file_read(const char *path, uint32_t *size) {
    char *text = malloc(FILE_BYTES_MAX);
    TEST_CHECK(text != NULL);
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    const size_t read = fread(text, 1, FILE_BYTES_MAX, file);
    TEST_CHECK(read < FILE_BYTES_MAX);
    TEST_CHECK(fclose(file) == 0);
    *size = (uint32_t)read;
    return text;
}

static void file_play(const char *path) {
    uint32_t size = 0;
    char *text = file_read(path, &size);
    static json_node nodes[NODES_MAX];
    static char scratch[REPLAY_TEXT_BYTES_MAX];
    static replay self;
    self.scratch = scratch;
    replay_counts counts = {0};
    uint32_t tests = 0;
    for (uint32_t start = 0; start < size;) {
        const char *end = memchr(&text[start], '\n', size - start);
        TEST_CHECK(end != NULL);
        const uint32_t line_bytes = (uint32_t)(end - &text[start]);
        self.test = (json){
            .text = &text[start], .text_bytes = line_bytes, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&self.test));
        test_play(&self, &counts);
        tests += 1;
        start += line_bytes + 1U;
    }
    free(text);
    (void)printf("%u tests, %u different; %u steps, %u skipped, %u searches wait\n", tests,
        counts.tests_different, counts.played, counts.skipped, counts.searches_waiting);
    TEST_CHECK(self.failures == 0);
}

static void the_tests_of_monaco(void) {
    file_play(TEST_PARITY_FOLDER "/recorded/text.jsonl");
}

static void random_sessions_in_monaco(void) {
    file_play(TEST_PARITY_FOLDER "/recorded/sessions.jsonl");
}

// With files, only those. There can be many more sessions than the ones that are in the repository.
int main(int argc, char **argv) {
    for (int32_t index = 1; index < argc; index += 1) file_play(argv[index]);
    if (argc > 1) return EXIT_SUCCESS;
    static const test_case cases[] = {
        TEST_CASE(the_tests_of_monaco),
        TEST_CASE(random_sessions_in_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
