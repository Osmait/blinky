// Plays the sessions of the box of find that Monaco answered, with an editor over a document.
// `oracle/finding.mjs` wrote them, and says there how the file is.
//
// Usage: finding_replay [FILE]
#include "features/finding.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "features/matches.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/finding.jsonl"
#define NODES_MAX (1U << 18U)
#define LINE_BYTES_MAX (1U << 22U)
#define TEXT_BYTES_MAX (1U << 18U)
#define CURSORS_MAX 8192U
#define SHOWN_MAX 20000U
#define CALLS_MAX 10000000U

static const char *file_name = FILE_NAME;

// What there is after a step. What a step does not say is as before.
typedef struct expected {
    uint32_t cursors; // Nodes of the record.
    uint32_t matches;
    uint32_t current;
    uint32_t scopes;
    uint32_t start;
    uint32_t at;
    uint32_t count;
    char text[TEXT_BYTES_MAX];
} expected;

typedef struct session {
    const json *record;
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
    bk_finding finding;
    expected expected;
    test_random random;
    uint32_t step;
    bool is_wrong;
} session;

static uint32_t node_number(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static uint32_t node_at(const json *record, uint32_t array, uint32_t at) {
    return node_number(record, json_item(record, array, at));
}

static bool node_flag(const json *record, uint32_t node) {
    TEST_CHECK(node != JSON_NONE);
    TEST_CHECK(record->nodes[node].kind == JSON_TRUE || record->nodes[node].kind == JSON_FALSE);
    return record->nodes[node].kind == JSON_TRUE;
}

static void session_layout(session *self, bk_arena *arena, uint32_t limit) {
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = CURSORS_MAX,
        .text_bytes_max = TEXT_BYTES_MAX,
        .undo_groups_max = 64,
        .undo_selections_max = 64U * 64U,
        .line_bytes_max = 4096,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_trimming = true,
            .is_merging_overlaps = true}};
    self->editor = bk_editor_create(arena, &options);
    const bk_finding_options finding = {.text_bytes_max = 256,
        .matches_max = limit,
        .shown_max = 2U * limit > SHOWN_MAX ? SHOWN_MAX : 2U * limit,
        .scopes_max = 2,
        .edits_max = 4096, // One round. `finding_test.c` has the ones of several.
        .written_bytes_max = TEXT_BYTES_MAX,
        .selections_max = CURSORS_MAX,
        .ways_max = 4096,
        .marks_words = 8192,
        .pattern = {.nodes_max = 1024,
            .ops_max = 1024,
            .sets_max = 64,
            .ranges_max = 1024,
            .drafts_max = 1024}};
    self->finding = bk_finding_create(arena, &finding);
}

static void session_open(session *self, uint32_t limit) {
    self->memory = (app_memory){.allocations = 0};
    const bk_document_options options = {
        .allocator = app_allocator(&self->memory),
        .limits = {.text_bytes_max = 1U << 20U,
            .undo_records_max = 4096,
            .edits_max = 4096,
            .anchors_max = 4U * CURSORS_MAX},
        .text = (const uint8_t *)self->expected.text,
        .text_bytes = strlen(self->expected.text),
    };
    TEST_CHECK(bk_document_create(&options, &self->document) == BK_OK);
    bk_arena arena = bk_arena_measure();
    session_layout(self, &arena, limit);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    session_layout(self, &arena, limit);
    bk_arena_seal(&arena);
    bk_editor_focus(&self->editor, true);
    TEST_CHECK(bk_finding_open(&self->finding, &self->editor) == BK_OK);
}

static void session_close(session *self) {
    bk_finding_close(&self->finding);
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static void session_wrong(session *self, const char *what) {
    if (!self->is_wrong) {
        int64_t seed = 0;
        (void)json_integer(self->record, json_member(self->record, 0, "seed"), &seed);
        (void)printf("session %lld, step %u: %s\n", (long long)seed, self->step, what);
    }
    self->is_wrong = true;
}

// Until there is nothing left, in calls of any size.
static void session_wait(session *self) {
    for (uint32_t call = 0; call < CALLS_MAX; call += 1) {
        const uint32_t work = 1U + (test_random_next(&self->random) % 2000U);
        if (!bk_finding_step(&self->finding, work)) return;
    }
    TEST_CHECK(false);
}

static bool span_is(const session *self, uint32_t node, uint32_t start, uint32_t end) {
    return node_at(self->record, node, 0) == start && node_at(self->record, node, 1) == end;
}

static void cursors_check(session *self, const bk_reader *reader) {
    static bk_selection selections[CURSORS_MAX];
    const json *record = self->record;
    const uint32_t count = bk_editor_selections(&self->editor, selections, CURSORS_MAX);
    if (count != record->nodes[self->expected.cursors].count) {
        session_wrong(self, "how many cursors");
        return;
    }
    uint32_t node = self->expected.cursors + 1U;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t anchor = (uint32_t)bk_executor_byte(reader, selections[index].anchor);
        const uint32_t place = (uint32_t)bk_executor_byte(reader, selections[index].place);
        if (!span_is(self, node, anchor, place)) session_wrong(self, "a cursor");
        node = record->nodes[node].next;
    }
}

static void matches_check(session *self) {
    const json *record = self->record;
    const bk_finding *finding = &self->finding;
    const uint32_t count = bk_matches_count(&finding->matches);
    if (finding->at != self->expected.at) session_wrong(self, "the number of the match");
    if (finding->count != self->expected.count) session_wrong(self, "how many matches");
    if (count != record->nodes[self->expected.matches].count) {
        session_wrong(self, "how many matches there are");
        return;
    }
    uint32_t node = self->expected.matches + 1U;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_match match = bk_matches_at(&finding->matches, index);
        if (!span_is(self, node, match.start.at, match.end.at)) session_wrong(self, "a match");
        node = record->nodes[node].next;
    }
    const bool has_current = !(record->nodes[self->expected.current].kind == JSON_NULL);
    if (has_current != (finding->current != BK_MATCHES_NONE)) {
        session_wrong(self, "whether one is marked");
    } else if (has_current) {
        const bk_match match = bk_matches_at(&finding->matches, finding->current);
        if (!span_is(self, self->expected.current, match.start.at, match.end.at)) {
            session_wrong(self, "the one that is marked");
        }
    }
}

static void places_check(session *self, const bk_reader *reader) {
    const json *record = self->record;
    const bk_finding *finding = &self->finding;
    const uint32_t scopes = self->expected.scopes;
    if (finding->scopes.count != record->nodes[scopes].count) {
        session_wrong(self, "how many scopes");
        return;
    }
    for (uint32_t index = 0; index < finding->scopes.count; index += 1) {
        const bk_mark_range range = bk_marks_range(
            &finding->scopes, bk_marks_at(&finding->scopes, index));
        if (!span_is(self, json_item(record, scopes, index), range.start, range.end)) {
            session_wrong(self, "a scope");
        }
    }
    const bk_tree_sums place = bk_position_find(reader, finding->start, BK_ENCODING_UTF16);
    const bk_position valid = bk_position_of(reader, &place, BK_ENCODING_UTF16);
    const bool is_same = valid.line.at == finding->start.line.at &&
                         valid.column == finding->start.column;
    if (!span_is(self, self->expected.start, place.of[BK_SUM_BYTES], is_same ? 0 : 1)) {
        session_wrong(self, "where the next search starts");
    }
}

static void step_check(session *self, uint32_t step) {
    const json *record = self->record;
    expected *now = &self->expected;
    const uint32_t text = json_member(record, step, "text");
    if (text != JSON_NONE) {
        const uint32_t size = json_text(record, text, now->text, TEXT_BYTES_MAX - 1U);
        TEST_CHECK(size < TEXT_BYTES_MAX);
        now->text[size] = 0;
    }
    const char *const keys[] = {"cursors", "matches", "current", "scopes", "start"};
    uint32_t *const nodes[] = {
        &now->cursors, &now->matches, &now->current, &now->scopes, &now->start};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        const uint32_t node = json_member(record, step, keys[index]);
        if (node != JSON_NONE) *nodes[index] = node;
    }
    const uint32_t at = json_member(record, step, "at");
    const uint32_t count = json_member(record, step, "count");
    if (at != JSON_NONE) now->at = node_number(record, at);
    if (count != JSON_NONE) now->count = node_number(record, count);
    const bk_reader reader = bk_document_reader(self->document);
    static char written[TEXT_BYTES_MAX];
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(size < sizeof(written));
    bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)written, size);
    written[size] = 0;
    if (strcmp(written, now->text) != 0) {
        session_wrong(self, "the text");
        (void)printf("  now: %s\n", written);
        return; // The places would not be of it.
    }
    if (json_member(record, step, "only_text") != JSON_NONE) return;
    cursors_check(self, &reader);
    matches_check(self);
    places_check(self, &reader);
    if (!self->is_wrong) return;
    (void)printf("  now: at %u of %u, starts at %u:%u, cursors", self->finding.at,
        self->finding.count, self->finding.start.line.at, self->finding.start.column);
    for (uint32_t index = 0; index < self->editor.cursors.count && index < 20; index += 1) {
        const bk_selection selection = bk_cursor_selection(&self->editor.cursors.cursors[index]);
        (void)printf(" %u-%u", (uint32_t)bk_executor_byte(&reader, selection.anchor),
            (uint32_t)bk_executor_byte(&reader, selection.place));
    }
    (void)printf(", matches");
    for (uint32_t index = 0; index < bk_matches_count(&self->finding.matches); index += 1) {
        const bk_match match = bk_matches_at(&self->finding.matches, index);
        (void)printf(" %u-%u", match.start.at, match.end.at);
    }
    (void)printf("\n");
}

static void change_do(session *self, uint32_t asked, bool is_moving) {
    const json *record = self->record;
    char text[256];
    char replacement[256];
    const uint32_t text_bytes = json_text(
        record, json_member(record, asked, "text"), text, sizeof(text));
    const uint32_t replacement_bytes = json_text(
        record, json_member(record, asked, "replace"), replacement, sizeof(replacement));
    TEST_CHECK(text_bytes <= sizeof(text));
    TEST_CHECK(replacement_bytes <= sizeof(replacement));
    const bk_finding_asked options = {.text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .replacement = (const uint8_t *)replacement,
        .replacement_bytes = replacement_bytes,
        .is_regex = node_flag(record, json_member(record, asked, "regex")),
        .is_whole_word = node_flag(record, json_member(record, asked, "word")),
        .is_matching_case = node_flag(record, json_member(record, asked, "case")),
        .is_keeping_case = node_flag(record, json_member(record, asked, "keep")),
        .is_looping = node_flag(record, json_member(record, asked, "loop"))};
    TEST_CHECK(bk_finding_change(&self->finding, &options, is_moving) == BK_OK);
}

static void scopes_do(session *self, uint32_t node, bool is_moving) {
    bk_match scopes[2];
    const json *record = self->record;
    const bool has_scopes = !(record->nodes[node].kind == JSON_NULL);
    const uint32_t count = has_scopes ? record->nodes[node].count : 0;
    TEST_CHECK(count <= 2);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t scope = json_item(record, node, index);
        scopes[index] = (bk_match){
            .start = {node_at(record, scope, 0)}, .end = {node_at(record, scope, 1)}};
    }
    TEST_CHECK(bk_finding_scopes_set(&self->finding, scopes, count, is_moving) == BK_OK);
}

// What the person does in the editor, outside of the box.
static void editor_step(session *self, uint32_t step, const char *name) {
    const json *record = self->record;
    const bk_reader reader = bk_document_reader(self->document);
    char text[256];
    if (strcmp(name, "select") == 0) {
        bk_selection selections[2];
        const uint32_t spans = json_item(record, step, 1);
        const uint32_t count = record->nodes[spans].count;
        TEST_CHECK(count <= 2);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t span = json_item(record, spans, index);
            selections[index] = (bk_selection){
                .anchor = bk_executor_spot(&reader, node_at(record, span, 0)),
                .place = bk_executor_spot(&reader, node_at(record, span, 1))};
        }
        (void)bk_editor_select(&self->editor, selections, count);
        return;
    }
    const uint64_t version = self->document->version;
    const uint32_t cursors = self->editor.cursors.count;
    const bk_selection before = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    bk_do command = {.kind = BK_DO_UNDO};
    blk_edit edit = {0};
    if (strcmp(name, "move") == 0) {
        command.kind = BK_DO_MOVE_TO;
        command.spot = bk_executor_spot(&reader, node_at(record, step, 1));
    } else if (strcmp(name, "type") == 0) {
        command.kind = BK_DO_TYPE;
        command.text_bytes = json_text(record, json_item(record, step, 1), text, sizeof(text));
        command.text = (const uint8_t *)text;
        command.is_keyboard = true;
    } else if (strcmp(name, "edit") == 0) {
        command.kind = BK_DO_EDITS;
        edit.start = node_at(record, step, 1);
        edit.end = node_at(record, step, 2);
        edit.text_bytes = json_text(record, json_item(record, step, 3), text, sizeof(text));
        edit.text = (const uint8_t *)text;
        command.edits = &edit;
        command.edits_count = 1;
        bk_document_group_close(self->document);
    } else if (strcmp(name, "redo") == 0) {
        command.kind = BK_DO_REDO;
    } else {
        TEST_CHECK(strcmp(name, "undo") == 0);
    }
    (void)bk_editor_do(&self->editor, &command);
    if (command.kind == BK_DO_EDITS) bk_document_group_close(self->document);
    const bk_selection after = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    const bool is_moved = !bk_spot_is_same(before.anchor, after.anchor) ||
                          !bk_spot_is_same(before.place, after.place);
    const bool is_other = version != self->document->version;
    if (is_moved || is_other || cursors != self->editor.cursors.count) {
        bk_finding_moved(&self->finding);
    }
    const bool is_undo = command.kind == BK_DO_UNDO || command.kind == BK_DO_REDO;
    if (is_undo) TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_SEARCH, 0) == BK_OK);
}

static void step_do(session *self, uint32_t step) {
    static const struct {
        const char *name;
        bk_finding_command command;
    } commands[] = {{"settle", BK_FINDING_SEARCH}, {"next", BK_FINDING_NEXT},
        {"previous", BK_FINDING_PREVIOUS}, {"go", BK_FINDING_GO}, {"replace", BK_FINDING_REPLACE},
        {"replaceAll", BK_FINDING_REPLACE_ALL}, {"selectAll", BK_FINDING_SELECT_ALL}};
    const json *record = self->record;
    char name[16];
    const uint32_t size = json_text(record, json_item(record, step, 0), name, sizeof(name) - 1U);
    TEST_CHECK(size < sizeof(name));
    name[size] = 0;
    if (strcmp(name, "open") == 0) return;
    if (strcmp(name, "change") == 0) {
        change_do(self, json_item(record, step, 1), node_flag(record, json_item(record, step, 2)));
        return;
    }
    if (strcmp(name, "scopes") == 0) {
        scopes_do(self, json_item(record, step, 1), node_flag(record, json_item(record, step, 2)));
        return;
    }
    for (uint32_t index = 0; index < sizeof(commands) / sizeof(commands[0]); index += 1) {
        if (strcmp(name, commands[index].name) != 0) continue;
        const bool is_go = commands[index].command == BK_FINDING_GO;
        const uint32_t to = is_go ? node_at(record, step, 1) : 0;
        TEST_CHECK(bk_finding_do(&self->finding, commands[index].command, to) == BK_OK);
        return;
    }
    editor_step(self, step, name);
}

static uint32_t session_play(session *self) {
    const json *record = self->record;
    const uint32_t size = json_text(
        record, json_member(record, 0, "text"), self->expected.text, TEXT_BYTES_MAX - 1U);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    self->expected.text[size] = 0;
    self->is_wrong = false;
    session_open(self, node_number(record, json_member(record, 0, "limit")));
    self->finding.is_moving = node_flag(record, json_member(record, 0, "moves"));
    const uint32_t steps = json_member(record, 0, "steps");
    uint32_t step = steps + 1U;
    uint32_t played = 0;
    for (self->step = 0; self->step < record->nodes[steps].count; self->step += 1) {
        step_do(self, json_member(record, step, "do"));
        session_wait(self);
        TEST_CHECK(self->finding.result == BK_OK);
        step_check(self, step);
        played += 1;
        if (self->is_wrong) break;
        step = record->nodes[step].next;
    }
    session_close(self);
    return played;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static session self = {.random = {.state = 11}};
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t sessions = 0;
    uint32_t steps = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {.text = line,
            .text_bytes = (uint32_t)size - 1U,
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        self.record = &record;
        steps += session_play(&self);
        sessions += 1;
        wrong += self.is_wrong ? 1U : 0U;
    }
    (void)printf("%u sessions of find, %u steps, %u wrong\n", sessions, steps, wrong);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(steps > 0);
    TEST_CHECK(wrong == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
