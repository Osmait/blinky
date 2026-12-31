#include "edit/rows.h"
#include "view/scroll.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/heights.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/vertical.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NARROW 16U
#define RECORD_BYTES_MAX 8192U
#define NODES_MAX 2048U
#define LINES_MAX 128U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];
static app_memory memory;
static bk_document *document;
static bk_projection projection;
static bk_scroll scroll;
static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

static void view_open(const char *text, uint32_t letters, const bk_scroll_options *options) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 1024, .zones_max = 8, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)letters * NARROW};
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
    bk_vertical_row_height_set(&projection, 10);
    scroll = bk_scroll_create(&arena);
    bk_scroll_attach(&scroll, &projection, options);
}

static void view_close(void) {
    bk_scroll_detach(&scroll);
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static uint32_t number(const json *record, uint32_t list, uint32_t index) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, index), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bk_scroll_options options_read(const json *record) {
    const uint32_t list = json_member(record, 0, "options");
    return (bk_scroll_options){
        .width = number(record, list, 0),
        .height = number(record, list, 1),
        .space_top = number(record, list, 2),
        .space_bottom = number(record, list, 3),
        .bar_width = number(record, list, 4),
        .bar_height = number(record, list, 5),
        .space_right = number(record, list, 6),
        .rows_around = number(record, list, 7),
        .is_around_always = number(record, list, 8) == 1,
        .is_past_end = number(record, list, 9) == 1,
        .is_cut_at_width = number(record, list, 10) == 1,
    };
}

// The lines have one letter, so the line `n` from one starts at the byte `2 * n - 2`.
static void step_do(const json *record, uint32_t step) {
    char does[16] = {0};
    TEST_CHECK(json_text(record, json_item(record, step, 0), does, sizeof(does)) < sizeof(does));
    const uint32_t first = number(record, step, 1);
    if (strcmp(does, "top") == 0) {
        bk_scroll_top_set(&scroll, first);
    } else if (strcmp(does, "left") == 0) {
        bk_scroll_left_set(&scroll, first);
    } else if (strcmp(does, "widest") == 0) {
        bk_scroll_widest_set(&scroll, first);
    } else if (strcmp(does, "columns") == 0) {
        const bk_scroll_columns columns = {.start = first,
            .end = number(record, step, 2),
            .space_left = 30,
            .space_right = number(record, step, 3),
            .is_cursors = number(record, step, 4) == 1,
            .is_minimal = number(record, step, 5) == 1};
        bk_scroll_reveal_columns(&scroll, &columns);
    } else {
        TEST_CHECK(strcmp(does, "rows") == 0);
        const uint32_t kind = number(record, step, 3);
        const bk_scroll_target target = {
            .range = {.start = (first * 2U) - 2U, .end = (number(record, step, 2) * 2U) - 2U},
            .kind = (bk_scroll_kind)kind,
            .is_cursors = number(record, step, 4) == 1,
            .is_minimal = number(record, step, 5) == 1,
            .is_mouse = number(record, step, 6) == 1};
        bk_scroll_reveal(&scroll, &target);
    }
}

static void state_check(const json *record, uint32_t state) {
    const bk_scroll_window window = bk_scroll_window_get(&scroll);
    TEST_CHECK(bk_scroll_top(&scroll) == window.top);
    TEST_CHECK(window.top == number(record, state, 0));
    TEST_CHECK(bk_scroll_left(&scroll) == number(record, state, 1));
    TEST_CHECK(bk_scroll_height(&scroll) == number(record, state, 2));
    TEST_CHECK(bk_scroll_width(&scroll) == number(record, state, 3));
    TEST_CHECK(window.first + 1U == number(record, state, 4));
    TEST_CHECK(window.last + 1U == number(record, state, 5));
    TEST_CHECK(window.first_whole + 1U == number(record, state, 6));
    TEST_CHECK(window.last_whole + 1U == number(record, state, 7));
    TEST_CHECK(window.center + 1U == number(record, state, 8));
}

static void record_check(const json *record) {
    char text[(LINES_MAX * 2U) + 1U];
    int64_t lines = 0;
    int64_t row_height = 0;
    TEST_CHECK(json_integer(record, json_member(record, 0, "lines"), &lines));
    TEST_CHECK(json_integer(record, json_member(record, 0, "row"), &row_height));
    TEST_CHECK(lines > 0 && lines <= LINES_MAX);
    const uint32_t bytes = ((uint32_t)lines * 2U) - 1U;
    memset(text, 'x', sizeof(text));
    for (uint32_t at = 1; at < bytes; at += 2) text[at] = '\n';
    text[bytes] = 0;
    const bk_scroll_options options = options_read(record);
    view_open(text, 0, &options);
    bk_vertical_row_height_set(&projection, (uint32_t)row_height);
    const uint32_t zones = json_member(record, 0, "zones");
    for (uint32_t index = 0; json_item(record, zones, index) != JSON_NONE; index += 1) {
        const uint32_t zone = json_item(record, zones, index);
        const uint32_t after = number(record, zone, 0);
        const bk_zone_options added_options = {.place = after > 0 ? (after * 2U) - 1U : 0,
            .height = number(record, zone, 1),
            .min_width = number(record, zone, 2),
            .is_first = after == 0};
        bk_mark added;
        TEST_CHECK(bk_vertical_zone_add(&projection, &added_options, &added) == BK_OK);
    }
    const uint32_t steps = json_member(record, 0, "steps");
    for (uint32_t index = 0; json_item(record, steps, index) != JSON_NONE; index += 1) {
        const uint32_t step = json_item(record, steps, index);
        step_do(record, json_item(record, step, 0));
        state_check(record, json_item(record, step, 1));
    }
    view_close();
}

static void the_screens_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/scroll.jsonl", "r");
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
    TEST_CHECK(count == 300);
}

static char long_text[60001];

// Lines of up to 60 letters.
static uint32_t long_text_fill(test_random *random, uint32_t bytes) {
    TEST_CHECK(bytes < sizeof(long_text));
    memset(long_text, 'x', bytes);
    uint32_t at = 0;
    while (at < bytes) {
        long_text[at] = '\n';
        at += 1U + (test_random_next(random) % 60U);
    }
    long_text[bytes] = 0;
    return bytes;
}

typedef struct seen_first {
    uint32_t place; // Of the text.
    int64_t above;  // Pixels of it that are above the screen.
} seen_first;

static seen_first seen_now(void) {
    const bk_scroll_window window = bk_scroll_window_get(&scroll);
    const bk_view_place place = {.row = window.first, .at = 0};
    const bk_box box = bk_vertical_row(&projection, window.first);
    return (seen_first){.place = bk_projection_text_at(&projection, place).at,
        .above = (int64_t)window.top - (int64_t)box.top};
}

static void seen_check(seen_first before) {
    const seen_first now = seen_now();
    TEST_CHECK(now.place == before.place);
    TEST_CHECK(now.above == before.above);
}

static void nothing_moves_while_lines_are_measured(void) {
    const bk_scroll_options options = {.width = 100, .height = 200};
    for (uint32_t seed = 0; seed < 40; seed += 1) {
        test_random random = {.state = seed};
        const uint32_t bytes = long_text_fill(&random, 60000);
        view_open(long_text, 8, &options);
        for (uint32_t turn = 0; turn < 8; turn += 1) {
            const uint32_t place = test_random_next(&random) % bytes;
            const bk_scroll_target target = {.range = {.start = place, .end = place},
                .kind = (bk_scroll_kind)(test_random_next(&random) % 7U)};
            if (turn % 2U == 0) {
                bk_scroll_reveal(&scroll, &target);
                const bk_scroll_window window = bk_scroll_window_get(&scroll);
                const uint32_t row =
                    bk_projection_place_of(&projection, (bk_byte){place}, BK_AFFINITY_RIGHT).row;
                TEST_CHECK(window.first_whole <= row);
                TEST_CHECK(row <= window.last_whole);
            } else {
                const uint64_t height = bk_scroll_height(&scroll);
                bk_scroll_top_set(&scroll, test_random_next(&random) % height);
            }
            const seen_first before = seen_now();
            for (uint32_t step = 0; step < 3; step += 1) (void)bk_projection_step(&projection);
            seen_check(before);
        }
        const seen_first before = seen_now();
        while (bk_projection_step(&projection)) {
        }
        seen_check(before);
        view_close();
    }
}

static void the_end_is_the_end(void) {
    test_random random = {.state = 3};
    const uint32_t bytes = long_text_fill(&random, 60000);
    const bk_scroll_options options = {.width = 100, .height = 200};
    view_open(long_text, 8, &options);
    bk_scroll_top_set(&scroll, UINT64_MAX);
    bk_scroll_window window = bk_scroll_window_get(&scroll);
    TEST_CHECK(window.last + 1U == bk_projection_rows(&projection));
    TEST_CHECK(window.last_whole == window.last);
    while (bk_projection_step(&projection)) {
    }
    window = bk_scroll_window_get(&scroll);
    TEST_CHECK(window.last + 1U == bk_projection_rows(&projection));
    // As in Monaco, who went to the end stays there when more text comes.
    app_edit(document, bytes, bytes, "\nmore\nand more");
    window = bk_scroll_window_get(&scroll);
    TEST_CHECK(window.last + 1U == bk_projection_rows(&projection));
    view_close();
}

// But who went to the end to see a place, as its cursor, stays where it is when more text comes.
static void what_shows_the_end_does_not_follow_it(void) {
    static const char text[] = "one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine";
    const bk_scroll_options options = {.width = 100, .height = 30, .rows_around = 1};
    view_open(text, 0, &options);
    const uint32_t end = (uint32_t)strlen(text);
    const bk_scroll_target target = {.range = {.start = end, .end = end}};
    bk_scroll_reveal(&scroll, &target);
    TEST_CHECK(bk_scroll_top(&scroll) == 60);
    app_edit(document, end, end, "\nmore\nand more");
    TEST_CHECK(bk_scroll_top(&scroll) == 60);
    TEST_CHECK(bk_scroll_window_get(&scroll).first == 6);
    view_close();
}

static void what_changes_above_moves_nothing(void) {
    static const char text[] = "one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine";
    const bk_scroll_options options = {.width = 100, .height = 30};
    view_open(text, 0, &options);
    bk_scroll_top_set(&scroll, 43);
    TEST_CHECK(seen_now().place == 19);
    app_edit(document, 0, 3, "ONE\nmore\nlines");
    TEST_CHECK(bk_scroll_top(&scroll) == 63);
    seen_check((seen_first){.place = 30, .above = 3});
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 3, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_scroll_top(&scroll) == 33);
    seen_check((seen_first){.place = 30, .above = 3});
    bk_vertical_row_height_set(&projection, 20);
    seen_check((seen_first){.place = 30, .above = 3});
    bk_mark added;
    const bk_zone_options zone = {.height = 50, .is_first = true};
    TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &added) == BK_OK);
    seen_check((seen_first){.place = 30, .above = 3});
    // What is written just there goes on the screen.
    app_edit(document, 30, 30, "\n");
    seen_check((seen_first){.place = 30, .above = 3});
    // At the start, it is the start that stays.
    bk_scroll_top_set(&scroll, 0);
    app_edit(document, 0, 0, "zero\n");
    TEST_CHECK(bk_scroll_top(&scroll) == 0);
    view_close();
}

static void another_width_keeps_the_text(void) {
    test_random random = {.state = 9};
    (void)long_text_fill(&random, 60000);
    const bk_scroll_options options = {.width = 100, .height = 200};
    view_open(long_text, 40, &options);
    bk_scroll_top_set(&scroll, 5003);
    const seen_first before = seen_now();
    for (uint32_t letters = 40; letters > 4; letters -= 1) {
        bk_line_rules rules = projection.rules;
        rules.row_width = (uint64_t)letters * NARROW;
        bk_projection_rules_set(&projection, &rules);
        const bk_scroll_window window = bk_scroll_window_get(&scroll);
        const bk_view_place place = bk_projection_place_of(
            &projection, (bk_byte){before.place}, BK_AFFINITY_RIGHT);
        TEST_CHECK(place.row == window.first);
    }
    view_close();
}

static void bytes_change(uint32_t place, bool has_breaks) {
    // As many come in as go out, so a line may have as many rows as it had.
    const uint32_t bytes = (uint32_t)strlen(long_text);
    const uint32_t start = place < bytes - 8U ? place : bytes - 8U;
    app_edit(document, start, start + 8U, has_breaks ? "\nyy\n\nyyy" : "yyyyyyyy");
}

// Something that leaves lines on the screen that nobody measured, or that moves it. `zone` is the
// one before the first row.
static void screen_change(test_random *random, bk_scroll_options *options, bk_mark zone) {
    const uint32_t place = test_random_next(random) % (uint32_t)strlen(long_text);
    const uint32_t some = test_random_next(random) % 300U;
    const bk_scroll_target target = {
        .range = {.start = place, .end = place}, .kind = (bk_scroll_kind)(some % 7U)};
    bk_line_rules rules = projection.rules;
    switch (test_random_next(random) % 10U) {
    case 0:
        bk_scroll_top_set(&scroll, test_random_next(random) % bk_scroll_height(&scroll));
        break;
    case 1:
        bk_scroll_top_set(&scroll, bk_scroll_top(&scroll) + some);
        break;
    case 2:
        bk_scroll_top_set(&scroll, some % 2U == 0 ? 0 : UINT64_MAX);
        break;
    case 3:
        options->height = 10U + some;
        options->bar_height = some % 2U == 0 ? 70U : 0;
        options->space_top = some % 5U == 0 ? 25U : 0;
        bk_scroll_options_set(&scroll, options);
        break;
    case 4:
        bk_scroll_widest_set(&scroll, some);
        break;
    case 5:
        rules.row_width = (uint64_t)(4U + (some % 40U)) * NARROW;
        bk_projection_rules_set(&projection, &rules);
        break;
    case 6:
        bytes_change(place, some % 2U == 0);
        break;
    case 7:
        TEST_CHECK(bk_vertical_zone_change(&projection, zone, some) == BK_OK);
        break;
    case 8:
        bk_vertical_row_height_set(&projection, 5U + (some % 10U));
        break;
    default:
        bk_scroll_reveal(&scroll, &target);
        break;
    }
}

// Without asking for any row, as that measures it.
static bool screen_is_known(const bk_scroll_options *options) {
    const uint64_t top = bk_scroll_top(&scroll);
    for (uint32_t at = options->space_top; at < options->height; at += 1) {
        const bk_line line = bk_vertical_line_at(&projection, top + at - options->space_top);
        const bk_span span = bk_spans_at_line(&projection.spans, line.at);
        if (!bk_span_is_known(&span)) return false;
    }
    return true;
}

// Whatever came before it, no line of the screen is a guess after this.
static void the_screen_is_measured(void) {
    for (uint32_t seed = 0; seed < 100; seed += 1) {
        test_random random = {.state = seed};
        (void)long_text_fill(&random, 20000);
        bk_scroll_options options = {.width = 100, .height = 200};
        view_open(long_text, 8, &options);
        bk_mark zone;
        const bk_zone_options first = {.height = 50, .is_first = true};
        TEST_CHECK(bk_vertical_zone_add(&projection, &first, &zone) == BK_OK);
        for (uint32_t step = 0; step < 60; step += 1) {
            screen_change(&random, &options, zone);
            bk_scroll_measure(&scroll);
            TEST_CHECK(screen_is_known(&options));
            const uint64_t top = bk_scroll_top(&scroll);
            TEST_CHECK(bk_scroll_window_get(&scroll).top == top);
        }
        view_close();
    }
}

static uint32_t row_of(uint32_t place) {
    return bk_projection_place_of(&projection, (bk_byte){place}, BK_AFFINITY_RIGHT).row;
}

// What is before it was one row for each line, until somebody looked. The center would then be
// before the start, and the screen stayed there without what was asked.
static void what_is_close_to_the_start_is_seen(void) {
    static char text[(200U * 51U) + 1U];
    memset(text, 'x', sizeof(text) - 1U);
    for (uint32_t at = 50; at < sizeof(text) - 1U; at += 51U) text[at] = '\n';
    const bk_scroll_options options = {.width = 100, .height = 100};
    for (uint32_t kind = BK_SCROLL_NEAREST; kind <= BK_SCROLL_NEAR_TOP_OUTSIDE; kind += 1) {
        for (uint32_t line = 0; line < 12; line += 1) {
            view_open(text, 10, &options);
            bk_scroll_top_set(&scroll, UINT32_MAX);
            const uint32_t place = line * 51U;
            const bk_scroll_target target = {
                .range = {.start = place, .end = place}, .kind = (bk_scroll_kind)kind};
            bk_scroll_reveal(&scroll, &target);
            const bk_scroll_window window = bk_scroll_window_get(&scroll);
            TEST_CHECK(window.first_whole <= line * 5U);
            TEST_CHECK(line * 5U <= window.last_whole);
            TEST_CHECK(scroll.is_at_start == (window.top == 0));
            view_close();
        }
    }
}

// Nobody measured what is between the screen and the place, nor between both ends of a range.
static void what_is_revealed_is_seen(void) {
    const bk_scroll_options options = {.width = 100, .height = 200};
    for (uint32_t seed = 0; seed < 200; seed += 1) {
        test_random random = {.state = seed};
        const uint32_t bytes = long_text_fill(&random, 60000);
        view_open(long_text, 8, &options);
        const uint32_t top = test_random_next(&random) % (bk_projection_rows(&projection) * 10U);
        bk_scroll_top_set(&scroll, top);
        const uint32_t start = test_random_next(&random) % (bytes - 400U);
        const bk_scroll_target far = {.range = {.start = start, .end = start}, .is_minimal = true};
        if (seed % 2U == 0) bk_scroll_reveal(&scroll, &far);
        // Close to the screen, or anywhere, with some lines between its ends.
        const uint32_t end = start + (test_random_next(&random) % 400U);
        const bk_scroll_target target = {.range = {.start = start, .end = end},
            .kind = seed % 3U == 0 ? BK_SCROLL_TOP : BK_SCROLL_BOTTOM,
            .is_minimal = true};
        bk_scroll_reveal(&scroll, &target);
        const bk_scroll_window window = bk_scroll_window_get(&scroll);
        const bool is_top = target.kind == BK_SCROLL_TOP;
        const bool is_end = window.last + 1U == bk_projection_rows(&projection);
        if (is_top && !is_end) TEST_CHECK(row_of(start) == window.first);
        if (!is_top && window.first > 0 && window.first != row_of(start)) {
            // A range that ends where two rows meet has nothing in the second one.
            const bk_affinity side = start < end ? BK_AFFINITY_LEFT : BK_AFFINITY_RIGHT;
            const bk_view_place last = bk_projection_place_of(&projection, (bk_byte){end}, side);
            TEST_CHECK(last.row == window.last);
        }
        // Now something close, without looking at the screen before.
        const uint32_t near = start + (test_random_next(&random) % 400U);
        bk_scroll_top_set(&scroll, (uint64_t)row_of(start) * 10U);
        const bk_scroll_target close = {.range = {.start = near, .end = near}, .is_minimal = true};
        bk_scroll_reveal(&scroll, &close);
        const bk_scroll_window now = bk_scroll_window_get(&scroll);
        TEST_CHECK(now.first_whole <= row_of(near));
        TEST_CHECK(row_of(near) <= now.last_whole);
        view_close();
    }
}

static void what_stays_is_what_is_seen_first(void) {
    const bk_scroll_options options = {.width = 100, .height = 30};
    view_open("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine", 0, &options);
    const bk_scroll_target target = {.range = {.start = 24, .end = 24}, .is_minimal = true};
    bk_scroll_reveal(&scroll, &target);
    TEST_CHECK(seen_now().place == 14);
    // Between the first row and the one that was revealed.
    app_edit(document, 18, 18, "\nmore\nlines");
    seen_check((seen_first){.place = 14, .above = 0});
    // At the start, a zone before the first row is seen.
    bk_scroll_top_set(&scroll, 0);
    bk_mark added;
    const bk_zone_options zone = {.height = 50, .is_first = true};
    TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &added) == BK_OK);
    TEST_CHECK(bk_scroll_top(&scroll) == 0);
    // Another time, it starts at the start.
    bk_scroll_top_set(&scroll, 60);
    bk_scroll_detach(&scroll);
    bk_scroll_attach(&scroll, &projection, &options);
    TEST_CHECK(bk_scroll_top(&scroll) == 0);
    view_close();
}

static void a_row_in_the_middle_of_a_line_stays(void) {
    const bk_scroll_options options = {.width = 100, .height = 30};
    view_open("aaaabbbbccccddddeeeeffff", 4, &options);
    bk_scroll_top_set(&scroll, 23);
    seen_check((seen_first){.place = 8, .above = 3});
    bk_vertical_row_height_set(&projection, 20);
    seen_check((seen_first){.place = 8, .above = 3});
    view_close();
}

static void a_tall_row_is_all_seen(void) {
    const bk_scroll_options options = {.width = 100, .height = 40};
    view_open("one\ntwo\nthree\nfour\nfive\nsix", 0, &options);
    bk_mark added;
    const bk_mark_range range = {.start = 19, .end = 23};
    TEST_CHECK(bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 3U, &added) == BK_OK);
    const bk_scroll_target target = {.range = {.start = 20, .end = 20}, .is_minimal = true};
    bk_scroll_reveal(&scroll, &target);
    TEST_CHECK(bk_scroll_top(&scroll) == 30);
    TEST_CHECK(bk_scroll_window_get(&scroll).last_whole == 4);
    view_close();
}

static void the_widest_zone(void) {
    const bk_scroll_options options = {.width = 100, .height = 30};
    view_open("one", 0, &options);
    bk_mark zones[5];
    // Two are the widest, and the last one has no width.
    static const uint32_t widths[] = {150, 400, 300, 400, 0};
    for (uint32_t index = 0; index < 5; index += 1) {
        const bk_zone_options zone = {.height = 5, .min_width = widths[index]};
        TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &zones[index]) == BK_OK);
    }
    TEST_CHECK(bk_scroll_width(&scroll) == 400);
    bk_vertical_zone_remove(&projection, zones[0]);
    TEST_CHECK(bk_scroll_width(&scroll) == 400);
    bk_vertical_zone_remove(&projection, zones[1]);
    TEST_CHECK(bk_scroll_width(&scroll) == 400);
    bk_vertical_zone_remove(&projection, zones[4]);
    TEST_CHECK(bk_scroll_width(&scroll) == 400);
    bk_vertical_zone_remove(&projection, zones[3]);
    TEST_CHECK(bk_scroll_width(&scroll) == 300);
    bk_vertical_zone_remove(&projection, zones[2]);
    TEST_CHECK(bk_scroll_width(&scroll) == 100);
    const bk_zone_options zone = {.height = 5, .min_width = BK_HEIGHT_MAX + 1U};
    TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &zones[0]) == BK_INVALID);
    view_close();
}

// A place where two rows meet is in the one that `aside` says, and a range ends in the first one.
static void the_side_of_a_cut(void) {
    const bk_scroll_options options = {.width = 100, .height = 10};
    view_open("aaaabbbbccccdddd", 4, &options);
    bk_scroll_target target = {.range = {.start = 8, .end = 8}, .is_minimal = true};
    bk_scroll_reveal(&scroll, &target);
    TEST_CHECK(bk_scroll_top(&scroll) == 20);
    target.aside = bk_projection_aside(&projection, (bk_view_place){.row = 1, .at = 4});
    TEST_CHECK(target.aside != 0);
    bk_scroll_reveal(&scroll, &target);
    TEST_CHECK(bk_scroll_top(&scroll) == 10);
    bk_scroll_top_set(&scroll, 30);
    const bk_scroll_target range = {.range = {.start = 5, .end = 8}, .is_minimal = true};
    bk_scroll_reveal(&scroll, &range);
    TEST_CHECK(bk_scroll_top(&scroll) == 10);
    view_close();
}

static void it_goes_back(void) {
    const bk_scroll_options options = {.width = 100, .height = 30};
    view_open("aaaabbbbccccddddeeeeffff", 4, &options);
    bk_scroll_top_set(&scroll, 23);
    bk_scroll_widest_set(&scroll, 500);
    bk_scroll_left_set(&scroll, 70);
    const bk_scroll_state state = bk_scroll_state_get(&scroll);
    bk_scroll_top_set(&scroll, 0);
    bk_scroll_left_set(&scroll, 0);
    bk_scroll_widest_set(&scroll, 0);
    bk_scroll_state_set(&scroll, &state);
    TEST_CHECK(bk_scroll_top(&scroll) == 23);
    TEST_CHECK(bk_scroll_left(&scroll) == 70);
    TEST_CHECK(bk_scroll_width(&scroll) == 500);
    seen_check((seen_first){.place = 8, .above = 3});
    view_close();
}

// When rows wrap at the width of the view, the room after a cursor widens nothing.
static void nothing_is_wider_than_what_wraps(void) {
    const bk_scroll_options options = {.width = 100, .height = 30, .is_cut_at_width = true};
    view_open("aaaabbbb", 4, &options);
    bk_scroll_widest_set(&scroll, 90);
    const bk_scroll_columns columns = {.start = 95, .end = 95, .space_left = 30, .space_right = 15};
    bk_scroll_reveal_columns(&scroll, &columns);
    TEST_CHECK(bk_scroll_width(&scroll) == 100);
    TEST_CHECK(bk_scroll_left(&scroll) == 0);
    view_close();
}

// The rest of a view of cells: with one of them before the cursor, and not the 30 of a screen.
static void the_space_before_the_columns(void) {
    const bk_scroll_options options = {.width = 17, .height = 30};
    view_open("aaaabbbb", 0, &options);
    bk_scroll_columns columns = {.start = 27, .end = 27, .space_left = 1, .space_right = 1};
    bk_scroll_reveal_columns(&scroll, &columns);
    TEST_CHECK(bk_scroll_left(&scroll) == 11);
    // To the left, it goes so that the space is seen too.
    columns.start = 5;
    columns.end = 5;
    bk_scroll_reveal_columns(&scroll, &columns);
    TEST_CHECK(bk_scroll_left(&scroll) == 4);
    // What does not fit with its space is seen from there.
    columns = (bk_scroll_columns){.start = 27, .end = 27, .space_left = 20};
    bk_scroll_reveal_columns(&scroll, &columns);
    TEST_CHECK(bk_scroll_left(&scroll) == 7);
    view_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_screens_of_monaco),
        TEST_CASE(nothing_moves_while_lines_are_measured),
        TEST_CASE(the_space_before_the_columns),
        TEST_CASE(the_end_is_the_end),
        TEST_CASE(what_shows_the_end_does_not_follow_it),
        TEST_CASE(what_changes_above_moves_nothing),
        TEST_CASE(another_width_keeps_the_text),
        TEST_CASE(the_screen_is_measured),
        TEST_CASE(what_is_close_to_the_start_is_seen),
        TEST_CASE(what_is_revealed_is_seen),
        TEST_CASE(what_stays_is_what_is_seen_first),
        TEST_CASE(a_row_in_the_middle_of_a_line_stays),
        TEST_CASE(a_tall_row_is_all_seen),
        TEST_CASE(the_widest_zone),
        TEST_CASE(the_side_of_a_cut),
        TEST_CASE(it_goes_back),
        TEST_CASE(nothing_is_wider_than_what_wraps),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
