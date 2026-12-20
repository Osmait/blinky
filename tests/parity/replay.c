#include "parity/replay.h"

#include "base/tree_nodes.h"
#include "json.h"
#include "test.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

void replay_check(replay *self, bool condition, const char *what) {
    if (condition) return;
    self->failures += 1;
    const json *test = &self->test;
    const json_node *title = &test->nodes[json_member(test, 0, "title")];
    const json_node *step = &test->nodes[self->step];
    const uint32_t step_bytes = step->end - step->start;
    (void)fprintf(stderr, "%.*s\n    %s: %.*s\n", (int32_t)(title->end - title->start),
        &test->text[title->start], what, (int32_t)(step_bytes < 300 ? step_bytes : 300),
        &test->text[step->start]);
}

uint32_t replay_value(const replay *self, uint32_t at) {
    const uint32_t node = json_item(&self->test, self->step, at);
    TEST_CHECK(node != JSON_NONE);
    return node;
}

int64_t replay_number(const replay *self, uint32_t at) {
    int64_t number = 0;
    TEST_CHECK(json_integer(&self->test, replay_value(self, at), &number));
    return number;
}

bool replay_flag(const replay *self, uint32_t at) {
    const json_kind kind = self->test.nodes[replay_value(self, at)].kind;
    TEST_CHECK(kind == JSON_TRUE || kind == JSON_FALSE);
    return kind == JSON_TRUE;
}

bool replay_range_read(const replay *self, uint32_t node, replay_range *range) {
    if (self->test.nodes[node].kind == JSON_NULL) return false;
    int64_t *const numbers[] = {
        &range->start_line, &range->start_column, &range->end_line, &range->end_column};
    for (uint32_t at = 0; at < 4; at += 1) {
        TEST_CHECK(json_integer(&self->test, json_item(&self->test, node, at), numbers[at]));
    }
    return true;
}

uint32_t replay_string(const replay *self, uint32_t node, char *to) {
    TEST_CHECK(self->test.nodes[node].kind == JSON_STRING);
    const uint32_t size = json_text(&self->test, node, to, REPLAY_TEXT_BYTES_MAX);
    TEST_CHECK(size <= REPLAY_TEXT_BYTES_MAX);
    return size;
}

replay_text *replay_target(replay *self) {
    const int64_t id = replay_number(self, 1);
    TEST_CHECK(id >= 0);
    TEST_CHECK(id < REPLAY_TEXTS_MAX);
    return &self->texts[id];
}

// Before the first line there is nothing, and before the first column there is that one.
static blk_position position_from(int64_t line, int64_t column) {
    TEST_CHECK(line <= INT32_MAX);
    TEST_CHECK(column <= INT32_MAX);
    if (line < 1) return (blk_position){.column = 0};
    return (blk_position){
        .line = {(uint32_t)(line - 1)}, .column = column < 1 ? 0 : (uint32_t)(column - 1)};
}

blk_tree_sums replay_place(const replay_text *text, int64_t line, int64_t column) {
    const blk_reader reader = blk_document_reader(text->document);
    return blk_position_find(&reader, position_from(line, column), BLK_ENCODING_UTF16);
}

blk_places replay_places(const replay_text *text, const replay_range *range) {
    const blk_reader reader = blk_document_reader(text->document);
    const blk_range asked = {.start = position_from(range->start_line, range->start_column),
        .end = position_from(range->end_line, range->end_column)};
    return blk_range_find(&reader, &asked, BLK_ENCODING_UTF16);
}
