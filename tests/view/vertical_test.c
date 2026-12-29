#include "view/vertical.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/zone_place.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NARROW 16U
#define RECORD_BYTES_MAX 16384U
#define NODES_MAX 4096U
#define ZONES_MAX 16U
#define LINES_MAX 32U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_projection[1U << 20U];
static app_memory memory;
static bk_document *document;
static bk_projection projection;
static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

static void projection_open(const char *text, uint32_t letters, uint32_t spans_max) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    const bk_projection_limits limits = {.spans_max = spans_max,
        .zones_max = ZONES_MAX,
        .tall_max = 8,
        .hints_max = 4,
        .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)letters * NARROW};
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
}

static void projection_close(void) {
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static uint32_t number(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    return (uint32_t)value;
}

static uint32_t member(const json *record, const char *key) {
    return json_member(record, 0, key);
}

static uint32_t item_number(const json *record, uint32_t list, uint32_t index) {
    return number(record, json_item(record, list, index));
}

// The lines have one letter, so the line `n` from one ends at the byte `2 * n - 1`.
static void record_heights_add(const json *record, bk_mark *zones) {
    const uint32_t list = member(record, "zones");
    for (uint32_t index = 0; json_item(record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, list, index);
        const uint32_t after = item_number(record, item, 0);
        const bk_zone_options options = {
            .place = after > 0 ? (after * 2U) - 1U : 0,
            .ordinal = (int32_t)item_number(record, item, 1),
            .height = item_number(record, item, 2),
            .is_first = after == 0,
        };
        TEST_CHECK(index < ZONES_MAX);
        TEST_CHECK(bk_vertical_zone_add(&projection, &options, &zones[index]) == BK_OK);
    }
    const uint32_t tall = member(record, "tall");
    for (uint32_t index = 0; json_item(record, tall, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, tall, index);
        const bk_mark_range range = {.start = (item_number(record, item, 0) * 2U) - 2U,
            .end = (item_number(record, item, 1) * 2U) - 1U};
        const uint32_t parts = item_number(record, item, 2) * (BK_ROW_PARTS / 8U);
        bk_mark added;
        TEST_CHECK(bk_vertical_tall_add(&projection, range, parts, &added) == BK_OK);
    }
    const uint32_t changed = member(record, "changed");
    for (uint32_t index = 0; json_item(record, changed, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, changed, index);
        const uint32_t zone = item_number(record, item, 0);
        const uint32_t height = item_number(record, item, 1);
        TEST_CHECK(bk_vertical_zone_change(&projection, zones[zone], height) == BK_OK);
    }
    const uint32_t removed = member(record, "removed");
    for (uint32_t index = 0; json_item(record, removed, index) != JSON_NONE; index += 1) {
        bk_vertical_zone_remove(&projection, zones[item_number(record, removed, index)]);
    }
}

static void record_check(const json *record) {
    char text[(LINES_MAX * 2U) + 1U];
    const uint32_t lines = number(record, member(record, "lines"));
    TEST_CHECK(lines <= LINES_MAX);
    for (uint32_t line = 0; line < lines; line += 1) memcpy(&text[(size_t)line * 2U], "x\n", 2);
    text[(lines * 2U) - 1U] = 0;
    projection_open(text, 0, 256);
    bk_vertical_row_height_set(&projection, number(record, member(record, "row")));
    bk_mark zones[ZONES_MAX] = {{.index = 0}};
    record_heights_add(record, zones);

    TEST_CHECK(bk_vertical_height(&projection) == number(record, member(record, "total")));
    const uint32_t tops = member(record, "line_tops");
    const uint32_t heights = member(record, "line_heights");
    for (uint32_t line = 0; line < lines; line += 1) {
        const bk_box box = bk_vertical_row(&projection, line);
        TEST_CHECK(box.top == item_number(record, tops, line));
        TEST_CHECK(box.height == item_number(record, heights, line));
    }
    const uint32_t zone_tops = member(record, "zone_tops");
    for (uint32_t index = 0; json_item(record, zone_tops, index) != JSON_NONE; index += 1) {
        const uint32_t node = json_item(record, zone_tops, index);
        if (nodes[node].kind == JSON_NULL) continue;
        const bk_box box = zone_place(&projection, zones[index]);
        TEST_CHECK(box.height == projection.heights.entries[zones[index].index].height);
        TEST_CHECK(box.height == 0 || box.top == number(record, node));
    }
    const uint32_t at = member(record, "at");
    for (uint32_t index = 0; json_item(record, at, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, at, index);
        const bk_vertical_spot spot = bk_vertical_at(&projection, item_number(record, item, 0));
        TEST_CHECK(spot.row + 1U == item_number(record, item, 1));
        const uint32_t zone = item_number(record, item, 2);
        TEST_CHECK(spot.zone == (zone == UINT32_MAX ? BK_NO_ZONE : zones[zone].index));
    }
    projection_close();
}

static void the_heights_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/layout.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        record_check(&record);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 400);
}

static uint64_t zone_height(bk_mark zone) {
    return zone_place(&projection, zone).height;
}

// Monaco looks at the line after the zone: the one of a comment under a folded block goes with it.
static void a_zone_is_seen_if_the_next_line_is(void) {
    projection_open("one\ntwo\nthree\nfour", 0, 256);
    bk_vertical_row_height_set(&projection, 10);
    bk_mark header;
    bk_mark last;
    bk_mark always;
    TEST_CHECK(bk_vertical_zone_add(
                   &projection, &(bk_zone_options){.place = 3, .height = 5}, &header) == BK_OK);
    TEST_CHECK(bk_vertical_zone_add(
                   &projection, &(bk_zone_options){.place = 13, .height = 6}, &last) == BK_OK);
    const bk_zone_options options = {.place = 7, .height = 7, .is_in_hidden = true};
    TEST_CHECK(bk_vertical_zone_add(&projection, &options, &always) == BK_OK);
    TEST_CHECK(bk_vertical_height(&projection) == 58);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 2, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(zone_height(header) == 0);
    TEST_CHECK(zone_height(last) == 6);
    TEST_CHECK(zone_height(always) == 7);
    TEST_CHECK(bk_vertical_height(&projection) == 33);
    TEST_CHECK(bk_vertical_row(&projection, 1).top == 23);
    TEST_CHECK(bk_vertical_line_at(&projection, 9).at == 0);
    TEST_CHECK(bk_vertical_line_at(&projection, 15).at == 3);
    TEST_CHECK(bk_projection_show(&projection, (bk_line){1}, 2, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_vertical_height(&projection) == 58);
    projection_close();
}

static void a_row_height_changes_what_is_in_rows(void) {
    projection_open("one\ntwo", 0, 256);
    bk_vertical_row_height_set(&projection, 10);
    bk_mark added;
    const bk_zone_options first = {
        .height = BK_ROW_PARTS * 2U, .is_in_rows = true, .is_first = true};
    TEST_CHECK(bk_vertical_zone_add(&projection, &first, &added) == BK_OK);
    const bk_zone_options second = {.place = 3, .height = BK_ROW_PARTS / 2U, .is_in_rows = true};
    TEST_CHECK(bk_vertical_zone_add(&projection, &second, &added) == BK_OK);
    const bk_mark_range range = {.start = 4, .end = 4};
    TEST_CHECK(bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 3U, &added) == BK_OK);
    TEST_CHECK(bk_vertical_height(&projection) == 20 + 10 + 5 + 30);
    bk_vertical_row_height_set(&projection, 20);
    TEST_CHECK(bk_vertical_height(&projection) == 40 + 20 + 10 + 60);
    projection_close();
}

// Tall lines stop when there is no room, and then they are as the others. Zones always have theirs.
static void tall_lines_until_there_is_no_room(void) {
    static char text[1001];
    for (uint32_t at = 0; at < 1000; at += 2) memcpy(&text[at], "x\n", 2);
    text[1000] = 0;
    projection_open(text, 0, 128);
    bk_vertical_row_height_set(&projection, 10);
    bk_mark tall;
    const bk_mark_range range = {.start = 0, .end = 1000};
    TEST_CHECK(bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 2U, &tall) == BK_OK);
    const uint32_t alone = projection.spans.alone_count;
    TEST_CHECK(alone > 10);
    TEST_CHECK(alone < 64);
    TEST_CHECK(bk_vertical_height(&projection) == (501U * 10U) + (alone * 10U));
    TEST_CHECK(
        bk_projection_hide(&projection, (bk_line){400}, 5, BK_HIDDEN_BY_APP) == BK_LIMIT_REACHED);
    bk_mark zones[ZONES_MAX];
    for (uint32_t index = 0; index < ZONES_MAX; index += 1) {
        const bk_zone_options options = {.place = 801U + (index * 4U), .height = 3};
        TEST_CHECK(bk_vertical_zone_add(&projection, &options, &zones[index]) == BK_OK);
    }
    TEST_CHECK(bk_vertical_height(&projection) == (501U * 10U) + (alone * 10U) + (ZONES_MAX * 3U));
    TEST_CHECK(bk_spans_has_room(&projection.spans, 0));
    // A line that is tall stays so, and the ones after them still have no room.
    app_edit(document, 0, 1, "z");
    TEST_CHECK(projection.spans.alone_count == alone + ZONES_MAX);
    TEST_CHECK(bk_vertical_row(&projection, 0).height == 20);
    TEST_CHECK(bk_vertical_row(&projection, 300).height == 10);
    // An edit of all the lines needs room too.
    app_edit(document, 0, 1000, "y\ny\ny");
    bk_vertical_tall_remove(&projection, tall);
    TEST_CHECK(bk_vertical_height(&projection) == 30 + (ZONES_MAX * 3U));
    for (uint32_t index = 0; index < ZONES_MAX; index += 1) {
        bk_vertical_zone_remove(&projection, zones[index]);
    }
    TEST_CHECK(bk_vertical_height(&projection) == 30);
    TEST_CHECK(projection.spans.alone_count == 0);
    projection_close();
}

// An empty range where two rows meet is in the first one, and one that is not is in both.
static void tall_rows_of_one_line(void) {
    projection_open("aaaabbbbcccc", 4, 256);
    bk_vertical_row_height_set(&projection, 10);
    bk_mark added;
    const bk_mark_range empty = {.start = 4, .end = 4};
    TEST_CHECK(bk_vertical_tall_add(&projection, empty, BK_ROW_PARTS * 2U, &added) == BK_OK);
    TEST_CHECK(bk_vertical_row(&projection, 0).height == 20);
    TEST_CHECK(bk_vertical_row(&projection, 1).height == 10);
    bk_vertical_tall_remove(&projection, added);
    const bk_mark_range range = {.start = 4, .end = 5};
    TEST_CHECK(bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 2U, &added) == BK_OK);
    TEST_CHECK(bk_vertical_row(&projection, 0).height == 10);
    TEST_CHECK(bk_vertical_row(&projection, 1).height == 20);
    bk_vertical_tall_remove(&projection, added);
    // A row always has some height.
    TEST_CHECK(bk_vertical_tall_add(&projection, range, 1, &added) == BK_OK);
    TEST_CHECK(bk_vertical_height(&projection) == 21);
    TEST_CHECK(bk_vertical_at(&projection, 10).row == 1);
    projection_close();
}

// Text that nobody measured is measured until what is at a height is known.
static void a_height_in_a_guess(void) {
    static char text[20001];
    memset(text, 'x', 20000);
    for (uint32_t at = 19; at < 20000; at += 20) text[at] = '\n';
    text[20000] = 0;
    const uint32_t letters[] = {5, 40};
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        projection_open(text, 5, 256);
        bk_vertical_row_height_set(&projection, 10);
        while (turn == 1 && bk_projection_step(&projection)) {
        }
        // Now each line has four rows, and with the other width it has one.
        bk_line_rules rules = projection.rules;
        rules.row_width = (uint64_t)letters[turn] * NARROW;
        bk_projection_rules_set(&projection, &rules);
        for (uint32_t height = 7000; height > 777; height -= 777) {
            const bk_vertical_spot spot = bk_vertical_at(&projection, height);
            TEST_CHECK(spot.box.top <= height && height < spot.box.top + spot.box.height);
        }
        const bk_vertical_spot last = bk_vertical_at(&projection, 39999);
        if (turn == 1) TEST_CHECK(last.row + 1U == bk_projection_rows(&projection));
        projection_close();
    }
}

// Measuring makes everything shorter than the height that was asked.
// Lines of two rows each, and then another width: until they are measured again they are where they
// were.
static void lines_that_nobody_measured(void) {
    projection_open("aaaaaa\naaaaaa\naaaaaa\naaaaaa\naaaaaa", 4, 128);
    bk_vertical_row_height_set(&projection, 10);
    bk_box box;
    TEST_CHECK(bk_vertical_line_box(&projection, (bk_line){3}, &box));
    TEST_CHECK(box.top == 30);
    TEST_CHECK(box.height == 10);
    while (bk_projection_step(&projection)) continue;
    TEST_CHECK(!bk_vertical_line_box(&projection, (bk_line){3}, &box));
    TEST_CHECK(bk_vertical_line_at(&projection, 59).at == 2);
    TEST_CHECK(bk_vertical_line_at(&projection, 60).at == 3);
    bk_line_rules rules = projection.rules;
    rules.row_width = (uint64_t)5 * NARROW;
    bk_projection_rules_set(&projection, &rules);
    const bk_zone_options zone = {.is_first = true, .height = 7};
    bk_mark added;
    TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &added) == BK_OK);
    const uint64_t measures = projection.measures;
    TEST_CHECK(bk_vertical_line_box(&projection, (bk_line){3}, &box));
    TEST_CHECK(box.top == 67);
    TEST_CHECK(box.height == 20);
    TEST_CHECK(bk_vertical_line_at(&projection, 0).at == 0);
    TEST_CHECK(bk_vertical_line_at(&projection, 66).at == 2);
    TEST_CHECK(bk_vertical_line_at(&projection, 67).at == 3);
    TEST_CHECK(bk_vertical_line_at(&projection, 86).at == 3);
    TEST_CHECK(bk_vertical_line_at(&projection, 1000).at == 4);
    TEST_CHECK(projection.measures == measures);
    projection_close();
}

// Lines that were measured: the ones of one row are where the count says, and the others are read.
static void lines_of_one_row_are_not_read(void) {
    projection_open("a\nb\nc\naaaaaa\nd\ne\nf\ng\nh", 4, 128);
    bk_vertical_row_height_set(&projection, 10);
    const bk_zone_options zone = {.place = 17, .height = 7}; // After `e`.
    bk_mark added;
    TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &added) == BK_OK);
    while (bk_projection_step(&projection)) continue;
    uint32_t known = 0;
    for (uint32_t line = 0; line < 9; line += 1) {
        const uint32_t row = line < 4 ? line : line + 1U;
        const bk_box right = bk_vertical_row(&projection, row);
        const uint64_t measures = projection.measures;
        bk_box box;
        if (!bk_vertical_line_box(&projection, (bk_line){line}, &box)) continue;
        TEST_CHECK(box.top == right.top);
        TEST_CHECK(box.height == right.height);
        TEST_CHECK(projection.measures == measures);
        TEST_CHECK(line != 3 && line != 5);
        known += 1;
    }
    TEST_CHECK(known > 0);
    projection_close();
}

static void a_height_that_goes_away(void) {
    projection_open("aaaabbbb\naaaabbbb\naaaabbbb", 2, 256);
    bk_vertical_row_height_set(&projection, 10);
    while (bk_projection_step(&projection)) {
    }
    TEST_CHECK(bk_vertical_height(&projection) == 120);
    bk_line_rules rules = projection.rules;
    rules.row_width = (uint64_t)20U * NARROW;
    bk_projection_rules_set(&projection, &rules);
    TEST_CHECK(bk_vertical_height(&projection) == 120);
    TEST_CHECK(bk_vertical_at(&projection, 35).row == 2);
    TEST_CHECK(bk_vertical_height(&projection) == 30);
    projection_close();
}

static void zones_when_every_line_is_seen_again(void) {
    projection_open("one\ntwo\nthree", 0, 256);
    bk_vertical_row_height_set(&projection, 10);
    bk_mark added;
    const bk_zone_options options = {.place = 1, .height = 5};
    TEST_CHECK(bk_vertical_zone_add(&projection, &options, &added) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 2, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_vertical_height(&projection) == 10);
    app_edit(document, 5, 13, "");
    TEST_CHECK(bk_vertical_height(&projection) == 25);
    projection_close();
}

static void show_a_line_of_a_hidden_range_without_room(void) {
    static char text[1001];
    memset(text, 'x', 1000);
    for (uint32_t at = 1; at < 1000; at += 2) text[at] = '\n';
    projection_open(text, 0, 128);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 400, BK_HIDDEN_BY_APP) == BK_OK);
    uint32_t line = 2;
    while (bk_projection_show(&projection, (bk_line){line}, 1, BK_HIDDEN_BY_APP) == BK_OK)
        line += 2;
    TEST_CHECK(line > 10);
    TEST_CHECK(line < 128);
    TEST_CHECK(!bk_projection_is_seen(&projection, (bk_line){line}));
    // At its end, the range is not cut.
    TEST_CHECK(bk_projection_show(&projection, (bk_line){300}, 101, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_show(&projection, (bk_line){0}, 501, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(projection.spans.alone_count == 0);
    projection_close();
}

// What was added was of the other text.
static void another_document(void) {
    projection_open("one\ntwo", 0, 256);
    bk_vertical_row_height_set(&projection, 10);
    bk_mark added;
    const bk_zone_options zone = {.height = 50, .min_width = 90, .is_first = true};
    TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &added) == BK_OK);
    const bk_mark_range range = {.start = 4, .end = 4};
    TEST_CHECK(bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 3U, &added) == BK_OK);
    const bk_hint_options hint = {.text = (const uint8_t *)"abc", .text_bytes = 3};
    TEST_CHECK(bk_projection_hint_add(&projection, &hint, &added) == BK_OK);
    TEST_CHECK(bk_vertical_height(&projection) == 90);
    const bk_line_rules rules = projection.rules;
    bk_projection_detach(&projection);
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
    TEST_CHECK(bk_vertical_height(&projection) == 20);
    TEST_CHECK(bk_projection_row(&projection, 0).bytes == 3);
    TEST_CHECK(projection.heights.zones_width == 0);
    projection_close();
}

static void what_is_too_high_is_refused(void) {
    projection_open("\xE4\xBD\xA0", 0, 256);
    bk_mark added;
    const bk_zone_options high = {.height = BK_HEIGHT_MAX + 1U};
    TEST_CHECK(bk_vertical_zone_add(&projection, &high, &added) == BK_INVALID);
    const bk_zone_options inside = {.place = 1, .height = 1};
    TEST_CHECK(bk_vertical_zone_add(&projection, &inside, &added) == BK_INVALID);
    const bk_mark_range range = {.start = 0, .end = 3};
    TEST_CHECK(bk_vertical_tall_add(&projection, range, 0, &added) == BK_INVALID);
    TEST_CHECK(bk_vertical_tall_add(&projection, range, UINT32_MAX, &added) == BK_INVALID);
    const bk_zone_options good = {.place = 3, .height = BK_HEIGHT_MAX};
    TEST_CHECK(bk_vertical_zone_add(&projection, &good, &added) == BK_OK);
    TEST_CHECK(bk_vertical_zone_change(&projection, added, BK_HEIGHT_MAX + 1U) == BK_INVALID);
    TEST_CHECK(bk_vertical_height(&projection) == 1U + BK_HEIGHT_MAX);
    projection_close();
}

// Going row by row, forwards, backwards and anywhere, against asking for each one alone.
static void rows_that_are_near_are_the_same(void) {
    static char text[4096];
    test_random random = {.state = 9};
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) {
        text[at] = test_random_next(&random) % 30U == 0 ? '\n' : 'x';
    }
    text[sizeof(text) - 1U] = 0;
    projection_open(text, 10, 64);
    bk_vertical_row_height_set(&projection, 20);
    for (uint32_t turn = 0; turn < 12; turn += 1) {
        const uint32_t rows = bk_projection_rows(&projection);
        bk_span span = {.lines = 0};
        for (uint32_t step = 0; step < 2U * rows; step += 1) {
            const uint32_t row = step < rows      ? step
                                 : turn % 2U == 0 ? (2U * rows) - 1U - step
                                                  : test_random_next(&random) % rows;
            if (row >= bk_projection_rows(&projection)) continue;
            const bk_box near = bk_vertical_row_near(&projection, row, &span);
            const bk_box alone = bk_vertical_row(&projection, row);
            TEST_CHECK(near.top == alone.top);
            TEST_CHECK(near.height == alone.height);
        }
        bk_mark mark;
        const uint32_t place = test_random_next(&random) % 4000U;
        if (turn % 3U == 0) {
            const bk_mark_range range = {.start = place, .end = place + 9U};
            TEST_CHECK(bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 2U, &mark) == BK_OK);
        } else {
            const bk_zone_options options = {.place = place, .height = 7U + turn};
            TEST_CHECK(bk_vertical_zone_add(&projection, &options, &mark) == BK_OK);
        }
    }
    projection_close();
}

// Many zones in a few lines, one after another. The slow way adds all of them up each time.
#define MANY_LINES 5U
#define MANY_BYTES 4U // Of a line, with its break.

typedef struct many {
    bk_mark marks[ZONES_MAX];
    bk_zone_options zones[ZONES_MAX];
    uint32_t count;
    bool is_hidden[MANY_LINES];
    bk_mark tall; // The row of the second line.
    bool is_tall;
} many;

static uint64_t many_height(const many *self, uint32_t row_height) {
    uint64_t height = 0;
    for (uint32_t line = 0; line < MANY_LINES; line += 1) {
        height += self->is_hidden[line] ? 0U : row_height;
    }
    for (uint32_t index = 0; index < self->count; index += 1) {
        const bk_zone_options *zone = &self->zones[index];
        const uint32_t line = zone->place / MANY_BYTES;
        const bool is_line_end = zone->place % MANY_BYTES == MANY_BYTES - 1U;
        // It goes with the line after it, and the last one, which is empty, is always hidden.
        const uint32_t with = is_line_end ? line + 1U : line;
        const bool is_seen = zone->is_first || zone->is_in_hidden ||
                             (with < MANY_LINES && !self->is_hidden[with]);
        const uint32_t own = zone->is_in_rows ? zone->height / BK_ROW_PARTS * row_height
                                              : zone->height;
        height += is_seen ? own : 0U;
    }
    return height;
}

static void many_change(many *self, test_random *random) {
    const uint32_t action = test_random_next(random) % 5U;
    const uint32_t index = self->count > 0 ? test_random_next(random) % self->count : 0;
    const uint32_t height = test_random_next(random) % 4U;
    if (action < 2 && self->count < ZONES_MAX) {
        const uint32_t kinds = test_random_next(random);
        bk_zone_options *zone = &self->zones[self->count];
        *zone = (bk_zone_options){.place = test_random_next(random) % (MANY_LINES * MANY_BYTES),
            .height = height,
            .ordinal = (int32_t)(kinds % 3U),
            .is_in_rows = kinds / 3U % 3U == 0,
            .is_first = kinds / 9U % 6U == 0,
            .is_in_hidden = kinds / 54U % 4U == 0};
        if (zone->is_in_rows) zone->height *= BK_ROW_PARTS;
        if (zone->is_first) zone->place = 0;
        TEST_CHECK(bk_vertical_zone_add(&projection, zone, &self->marks[self->count]) == BK_OK);
        self->count += 1;
    } else if (action == 2 && self->count > 0) {
        bk_vertical_zone_remove(&projection, self->marks[index]);
        self->count -= 1;
        self->marks[index] = self->marks[self->count];
        self->zones[index] = self->zones[self->count];
    } else if (action == 3 && self->count > 0) {
        bk_zone_options *zone = &self->zones[index];
        zone->height = zone->is_in_rows ? height * BK_ROW_PARTS : height;
        const bk_mark mark = self->marks[index];
        TEST_CHECK(bk_vertical_zone_change(&projection, mark, zone->height) == BK_OK);
    } else if (action == 4) {
        const uint32_t line = test_random_next(random) % MANY_LINES;
        const bk_result result = self->is_hidden[line] ? bk_projection_show(&projection,
                                                             (bk_line){line}, 1, BK_HIDDEN_BY_APP)
                                                       : bk_projection_hide(&projection,
                                                             (bk_line){line}, 1, BK_HIDDEN_BY_APP);
        TEST_CHECK(result == BK_OK || result == BK_INVALID); // The last one that is seen.
        if (result == BK_OK) self->is_hidden[line] = !self->is_hidden[line];
    }
}

static void many_tall(many *self) {
    const bk_mark_range range = {.start = 5, .end = 6};
    const uint32_t parts = BK_ROW_PARTS * 3U;
    if (self->is_tall) {
        bk_vertical_tall_remove(&projection, self->tall);
    } else {
        TEST_CHECK(bk_vertical_tall_add(&projection, range, parts, &self->tall) == BK_OK);
    }
    self->is_tall = !self->is_tall;
}

static void many_zones_of_a_line_add_up(void) {
    for (uint32_t seed = 1; seed <= 60; seed += 1) {
        projection_open("abc\nabc\nabc\nabc\nabc\n", 0, 256);
        TEST_CHECK(bk_projection_hide(&projection, (bk_line){MANY_LINES}, 1, BK_HIDDEN_BY_APP) ==
                   BK_OK); // The empty one at the end.
        bk_vertical_row_height_set(&projection, 10);
        test_random random = {.state = seed};
        many self = {.count = 0};
        for (uint32_t step = 0; step < 300; step += 1) {
            many_change(&self, &random);
            if (test_random_next(&random) % 16U == 0) many_tall(&self);
            const uint64_t more = self.is_tall && !self.is_hidden[1] ? 20U : 0U;
            TEST_CHECK(bk_vertical_height(&projection) == many_height(&self, 10) + more);
            for (uint32_t index = 0; index < self.count; index += 1) {
                (void)zone_place(&projection, self.marks[index]);
            }
        }
        projection_close();
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_heights_of_monaco),
        TEST_CASE(a_zone_is_seen_if_the_next_line_is),
        TEST_CASE(a_row_height_changes_what_is_in_rows),
        TEST_CASE(tall_lines_until_there_is_no_room),
        TEST_CASE(tall_rows_of_one_line),
        TEST_CASE(a_height_in_a_guess),
        TEST_CASE(lines_that_nobody_measured),
        TEST_CASE(lines_of_one_row_are_not_read),
        TEST_CASE(a_height_that_goes_away),
        TEST_CASE(zones_when_every_line_is_seen_again),
        TEST_CASE(show_a_line_of_a_hidden_range_without_room),
        TEST_CASE(another_document),
        TEST_CASE(what_is_too_high_is_refused),
        TEST_CASE(rows_that_are_near_are_the_same),
        TEST_CASE(many_zones_of_a_line_add_up),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
