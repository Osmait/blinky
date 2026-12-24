#include "edit/rows.h"
#include "view/line_rows.h"

#include "json.h"
#include "test.h"
#include "view/row_places.h"
#include "view/wrapping.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX 32768U
#define NODES_MAX 8192U
#define HINTS_MAX 16U
#define ROWS_MAX 128U
#define AFFINITIES 5U

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static bk_row_hint hints[HINTS_MAX];
static bk_wrapping_cut cuts[ROWS_MAX];

static int64_t item_number(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    return value;
}

static bk_line_rows rows_read(const json *record) {
    const uint32_t hints_list = json_member(record, 0, "hints");
    const uint32_t cuts_list = json_member(record, 0, "cuts");
    bk_line_rows rows = {.hints = hints, .cuts = cuts};
    uint32_t before = 0;
    while (json_item(record, hints_list, rows.hints_count) != JSON_NONE) {
        const uint32_t item = json_item(record, hints_list, rows.hints_count);
        const int64_t stops = item_number(record, item, 2);
        TEST_CHECK(rows.hints_count < HINTS_MAX);
        TEST_CHECK(stops >= BK_HINT_STOPS_BOTH && stops <= BK_HINT_STOPS_NONE);
        hints[rows.hints_count] = (bk_row_hint){.at = (uint32_t)item_number(record, item, 0),
            .before = before,
            .bytes = (uint32_t)item_number(record, item, 1),
            .stops = (bk_hint_stops)stops};
        before += hints[rows.hints_count].bytes;
        rows.hints_count += 1;
    }
    while (json_item(record, cuts_list, rows.rows_count) != JSON_NONE) {
        TEST_CHECK(rows.rows_count < ROWS_MAX);
        cuts[rows.rows_count] = (bk_wrapping_cut){
            .at = (uint32_t)item_number(record, cuts_list, rows.rows_count)};
        rows.rows_count += 1;
    }
    return rows;
}

static void place_check(const json *record, uint32_t item, bk_row_place place) {
    TEST_CHECK(item != JSON_NONE);
    TEST_CHECK(item_number(record, item, 0) == place.row);
    TEST_CHECK(item_number(record, item, 1) == place.at);
}

static void affinity_check(const json *record, const bk_line_rows *rows, uint32_t index) {
    const bk_affinity affinity = (bk_affinity)index;
    int64_t bytes = 0;
    TEST_CHECK(json_integer(record, json_member(record, 0, "bytes"), &bytes));
    const uint32_t places = json_item(record, json_member(record, 0, "rows"), index);
    for (uint32_t at = 0; at <= bytes; at += 1) {
        place_check(record, json_item(record, places, at), row_places_place(rows, at, affinity));
    }
    const uint32_t stops = json_item(record, json_member(record, 0, "normal"), index);
    uint32_t count = 0;
    for (uint32_t row = 0; row < rows->rows_count; row += 1) {
        for (uint32_t at = 0; at <= row_places_bytes(rows, row); at += 1) {
            const bk_row_place place = {.row = row, .at = at};
            place_check(
                record, json_item(record, stops, count), row_places_stop(rows, place, affinity));
            count += 1;
        }
    }
    TEST_CHECK(json_item(record, stops, count) == JSON_NONE);
}

static void line_check(const json *record) {
    const bk_line_rows rows = rows_read(record);
    for (uint32_t index = 0; index < AFFINITIES; index += 1) affinity_check(record, &rows, index);
    const uint32_t places = json_member(record, 0, "places");
    const uint32_t inside = json_member(record, 0, "inside");
    uint32_t count = 0;
    for (uint32_t row = 0; row < rows.rows_count; row += 1) {
        for (uint32_t at = 0; at <= row_places_bytes(&rows, row); at += 1) {
            const bk_row_place place = {.row = row, .at = at};
            TEST_CHECK(item_number(record, places, count) == row_places_text_at(&rows, place));
            const uint32_t hint = row_places_hint(&rows, place);
            const int64_t expected = item_number(record, inside, count);
            TEST_CHECK(expected == (hint == BK_LINE_ROWS_NO_HINT ? -1 : (int64_t)hint));
            count += 1;
        }
    }
    TEST_CHECK(json_item(record, places, count) == JSON_NONE);
}

static void the_rows_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/line-rows.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        line_check(&record);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 304);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_rows_of_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
