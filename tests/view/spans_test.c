#include "view/spans.h"

#include "base/arena.h"
#include "base/tree.h"
#include "test.h"
#include "view/spans_check.h"
#include "view/spans_model.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define ACTIONS 4000U
#define MEMORY_BYTES (4U << 20U)

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_spans[MEMORY_BYTES];
static uint8_t actions[ACTIONS];

static bk_spans spans_open(uint32_t spans_max, uint32_t lines) {
    bk_arena arena = bk_arena_open(memory_of_spans, sizeof(memory_of_spans));
    bk_spans spans = bk_spans_create(&arena, spans_max);
    bk_spans_open(&spans, lines);
    return spans;
}

static uint32_t spans_count(const bk_spans *spans) {
    return bk_tree_count(&spans->nodes, spans->root).items;
}

static void random_steps_are_as_in_the_array(void) {
    uint32_t sweeps = 0;
    for (uint32_t seed = 0; seed < 60; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        sweeps += spans_model_run(actions, ACTIONS);
    }
    TEST_CHECK(sweeps > 100);
}

// Twenty million lines that do not wrap are the least that there can be.
static void equal_lines_are_one_span(void) {
    const uint32_t lines = 20U << 20U;
    bk_spans spans = spans_open(64, lines);
    const uint32_t count_min = (lines / BK_SPAN_LINES_MAX) + 1U;
    TEST_CHECK(spans_count(&spans) == count_min);
    for (uint32_t line = 0; line < lines; line += 4096) {
        const bk_spans_measure measure = {
            .line = line, .lines = 4096, .rows = 4096, .is_even = true};
        const bk_span span = bk_spans_at_line(&spans, line);
        const uint32_t left = span.line + span.lines - line;
        if (left < 4096) {
            bk_spans_measured(&spans,
                &(bk_spans_measure){.line = line, .lines = left, .rows = left, .is_even = true});
            bk_spans_measured(&spans, &(bk_spans_measure){.line = line + left,
                                          .lines = 4096U - left,
                                          .rows = 4096U - left,
                                          .is_even = true});
        } else {
            bk_spans_measured(&spans, &measure);
        }
    }
    TEST_CHECK(spans_count(&spans) <= count_min + 1U);
    TEST_CHECK(bk_spans_at_line(&spans, lines / 2U).kind == BK_SPAN_EVEN);
    TEST_CHECK(bk_spans_at_row(&spans, lines - 1U).kind == BK_SPAN_EVEN);
    spans_check(&spans);
}

// A line of 1 row and one of 2, a million times: more than the spans that there are.
static void what_does_not_fit_keeps_its_rows(void) {
    const uint32_t lines = 1U << 20U;
    bk_spans spans = spans_open(2000, lines);
    uint32_t line = 0;
    bk_spans_keep(&spans, 1000, 60);
    while (line < lines) {
        const bk_span span = bk_spans_at_line(&spans, line);
        const uint32_t left = span.line + span.lines - line;
        const uint32_t part = left < 32U ? left : 32U;
        const uint32_t odd = line % 2U;
        const uint32_t rows = part + ((part + odd) / 2U);
        bk_spans_measured(&spans, &(bk_spans_measure){.line = line, .lines = part, .rows = rows});
        TEST_CHECK(bk_spans_at_line(&spans, line).lines <= BK_SPAN_MIXED_LINES_MAX);
        line += part;
    }
    TEST_CHECK(spans.sweep_count > 0);
    TEST_CHECK(bk_spans_total(&spans).rows == lines + (lines / 2U));
    TEST_CHECK(bk_spans_at_line(&spans, 0).kind == BK_SPAN_TOTAL);
    TEST_CHECK(bk_spans_at_line(&spans, 0).lines > BK_SPAN_MIXED_LINES_MAX);
    // What is on the screen is as it was.
    TEST_CHECK(bk_spans_at_line(&spans, 1000).lines <= BK_SPAN_MIXED_LINES_MAX);
    TEST_CHECK(bk_spans_at_line(&spans, 1059).lines <= BK_SPAN_MIXED_LINES_MAX);
    spans_check(&spans);
}

static void a_cut_shares_out_the_rows(void) {
    bk_spans spans = spans_open(64, 10);
    bk_spans_measured(&spans, &(bk_spans_measure){.line = 0, .lines = 10, .rows = 25});
    bk_spans_measured(&spans, &(bk_spans_measure){.line = 4, .lines = 1, .rows = 3});
    // Four of the ten lines had 10 of the 25 rows, and five had 12, so the others had 13.
    TEST_CHECK(bk_spans_at_line(&spans, 0).rows == 10);
    TEST_CHECK(bk_spans_at_line(&spans, 4).rows == 3);
    TEST_CHECK(bk_spans_at_line(&spans, 9).rows == 13);
}

// So that finding a row does not measure many of them again.
static void few_rows_go_together(void) {
    bk_spans spans = spans_open(64, 6);
    bk_spans_measured(&spans, &(bk_spans_measure){.line = 0, .lines = 2, .rows = 30});
    bk_spans_measured(&spans, &(bk_spans_measure){.line = 2, .lines = 2, .rows = 34});
    TEST_CHECK(bk_spans_at_line(&spans, 0).lines == 4);
    bk_spans_measured(&spans, &(bk_spans_measure){.line = 4, .lines = 2, .rows = 3});
    TEST_CHECK(bk_spans_at_line(&spans, 0).lines == 4);
    TEST_CHECK(bk_spans_at_line(&spans, 4).lines == 2);
}

static void another_width_makes_a_guess_of_all(void) {
    bk_spans spans = spans_open(64, 200);
    const bk_spans_measure measure = {.line = 0, .lines = 100, .rows = 300, .is_even = true};
    // These are measured once, and are never known again.
    bk_spans_measured(
        &spans, &(bk_spans_measure){.line = 100, .lines = 100, .rows = 200, .is_even = true});
    bk_spans_stale(&spans);
    // More than there are numbers for.
    for (uint32_t width = 0; width < 40000; width += 1) {
        TEST_CHECK(bk_spans_at_line(&spans, 50).kind == BK_SPAN_GUESS);
        TEST_CHECK(bk_spans_at_line(&spans, 150).kind == BK_SPAN_GUESS);
        if (width % 8192U != 5U) {
            bk_spans_stale(&spans);
            continue;
        }
        bk_spans_measured(&spans, &measure);
        TEST_CHECK(bk_spans_at_line(&spans, 50).kind == BK_SPAN_EVEN);
        bk_spans_stale(&spans);
        // The best guess is what there was.
        TEST_CHECK(bk_spans_total(&spans).rows == 500);
    }
    spans_check(&spans);
}

static void rows_and_heights_with_extras(void) {
    bk_spans spans = spans_open(64, 10);
    bk_spans_measured(
        &spans, &(bk_spans_measure){.line = 0, .lines = 10, .rows = 20, .is_even = true});
    // A zone of 50 in the line 3, and a row of 30 in the line 6.
    bk_spans_extra_set(&spans, 3, (bk_span_extra){.height = 50});
    bk_spans_extra_set(&spans, 6, (bk_span_extra){.rows = 1, .height = 30});
    const bk_span total = bk_spans_total(&spans);
    TEST_CHECK(total.rows == 20);
    TEST_CHECK(bk_spans_height(total.rows, total.extra, 20) == (19U * 20U) + 80U);
    TEST_CHECK(bk_spans_at_height(&spans, 119, 20).line == 0);
    TEST_CHECK(bk_spans_at_height(&spans, 120, 20).line == 3);
    TEST_CHECK(bk_spans_at_height(&spans, 209, 20).line == 3);
    TEST_CHECK(bk_spans_at_height(&spans, 210, 20).line == 4);
    TEST_CHECK(bk_spans_at_height(&spans, 290, 20).line == 6);
    TEST_CHECK(bk_spans_at_height(&spans, 340, 20).line == 7);
    // A zone may be seen in a hidden line.
    bk_spans_hide(&spans, 3, 1, BK_HIDDEN_BY_APP);
    TEST_CHECK(bk_spans_total(&spans).rows == 18);
    TEST_CHECK(bk_spans_total(&spans).extra.height == 30);
    bk_spans_extra_set(&spans, 3, (bk_span_extra){.height = 50});
    TEST_CHECK(bk_spans_at_height(&spans, 120, 20).kind == BK_SPAN_HIDDEN);
    TEST_CHECK(bk_spans_at_row(&spans, 6).line == 4);
}

static void measure_what_is_hidden(void) {
    bk_spans spans = spans_open(64, 10);
    bk_spans_hide(&spans, 2, 3, BK_HIDDEN_BY_APP);
    bk_spans_measured(&spans, &(bk_spans_measure){.line = 3, .lines = 1, .rows = 1});
}

static void hidden_ranges_until_there_is_no_room(void) {
    const uint32_t spans_max = 1000;
    bk_spans spans = spans_open(spans_max, 10000);
    uint32_t count = 0;
    while (bk_spans_has_room(&spans, 1)) {
        bk_spans_hide(&spans, (count * 4U) + 1U, 2, BK_HIDDEN_BY_APP);
        count += 1;
        TEST_CHECK(spans.alone_count == count);
    }
    TEST_CHECK(count == (spans_max / 2U) - 1U);
    // What is between them is measured, and joined when there is no room.
    for (uint32_t line = 0; line < 2000; line += 4) {
        if (bk_spans_at_line(&spans, line).kind == BK_SPAN_HIDDEN) continue;
        bk_spans_measured(&spans, &(bk_spans_measure){.line = line, .lines = 1, .rows = 2});
    }
    spans_check(&spans);
    bk_spans_show(&spans, 0, 100, BK_HIDDEN_BY_APP);
    TEST_CHECK(bk_spans_has_room(&spans, 25));
    TEST_CHECK(!bk_spans_has_room(&spans, 26));
}

static void find_a_row_past_the_end(void) {
    const bk_spans spans = spans_open(64, 10);
    (void)bk_spans_at_row(&spans, 10);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(measure_what_is_hidden, "span.kind != BK_SPAN_HIDDEN");
    TEST_CHECK_ASSERTS(find_a_row_past_the_end, "row < ");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_steps_are_as_in_the_array),
        TEST_CASE(equal_lines_are_one_span),
        TEST_CASE(what_does_not_fit_keeps_its_rows),
        TEST_CASE(a_cut_shares_out_the_rows),
        TEST_CASE(few_rows_go_together),
        TEST_CASE(another_width_makes_a_guess_of_all),
        TEST_CASE(rows_and_heights_with_extras),
        TEST_CASE(hidden_ranges_until_there_is_no_room),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
