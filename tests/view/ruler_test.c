#include "view/ruler.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/decorations.h"
#include "view/heights.h"
#include "view/layers.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/scroll.h"
#include "view/spans.h"
#include "view/vertical.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NARROW 16U
#define MARKS_MAX 1024U
// Of the random decorations. All of them together are remembered by the ruler.
#define LOOKS 3U
#define LANES 2U
#define ORDERS 2U
#define TEXT_MAX 65536U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];
static app_memory memory;
static bk_document *document;
static bk_projection projection;
static bk_scroll scroll;
static bk_decorations decorations;
static bk_ruler_mark marks[MARKS_MAX];
static const bk_layers everything = {.decorations = &decorations};

static void view_open(const char *text, uint32_t letters, uint32_t space_top) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, TEXT_MAX);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 1024, .zones_max = 8, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)letters * NARROW};
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
    bk_vertical_row_height_set(&projection, 10);
    const bk_scroll_options options = {.width = 100, .height = 50, .space_top = space_top};
    scroll = bk_scroll_create(&arena);
    bk_scroll_attach(&scroll, &projection, &options);
    decorations = bk_decorations_create(&arena, 4096);
    TEST_CHECK(bk_decorations_attach(&decorations, document) == BK_OK);
}

static void view_close(void) {
    bk_decorations_detach(&decorations, document);
    bk_scroll_detach(&scroll);
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void mark_add(uint32_t start, uint32_t end, uint32_t look, int32_t order, uint32_t lane) {
    const bk_decoration_options options = {.range = {.start = start, .end = end},
        .decoration = {.look = look, .order = order, .lane = lane, .paint = BK_PAINT_RULER}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added) == BK_OK);
}

// The tests of `overviewZoneManager.test.ts`: fifty lines of 20 pixels. There, the line 50 starts
// where the last one ends.
static void zones_check(uint32_t height, uint32_t height_min, const uint32_t (*expected)[2]) {
    static const uint32_t lines[4][2] = {{1, 1}, {10, 10}, {30, 31}, {50, 50}};
    const bk_ruler_options options = {.height = height, .height_min = height_min};
    for (uint32_t index = 0; index < 4; index += 1) {
        const bk_ruler_part part = bk_ruler_part_of(
            &options, 1000, (uint64_t)20 * lines[index][0], (uint64_t)20 * (lines[index][1] + 1U));
        TEST_CHECK(part.from == expected[index][0]);
        TEST_CHECK(part.to == expected[index][1]);
    }
}

static void pixel_ratio_1_dom_height_600(void) {
    zones_check(600, 4, (const uint32_t[4][2]){{12, 24}, {120, 132}, {360, 384}, {588, 600}});
}

static void pixel_ratio_1_dom_height_300(void) {
    zones_check(300, 4, (const uint32_t[4][2]){{6, 12}, {60, 66}, {180, 192}, {294, 300}});
}

static void pixel_ratio_2_dom_height_300(void) {
    zones_check(600, 8, (const uint32_t[4][2]){{12, 24}, {120, 132}, {360, 384}, {588, 600}});
}

static void what_is_short_is_made_higher(void) {
    const bk_ruler_options options = {.height = 100, .height_min = 6};
    const bk_ruler_part first = bk_ruler_part_of(&options, 10000, 0, 10);
    TEST_CHECK(first.from == 0);
    TEST_CHECK(first.to == 6);
    const bk_ruler_part middle = bk_ruler_part_of(&options, 10000, 5000, 5010);
    TEST_CHECK(middle.from == 47);
    TEST_CHECK(middle.to == 53);
    const bk_ruler_part last = bk_ruler_part_of(&options, 10000, 9990, 10000);
    TEST_CHECK(last.from == 94);
    TEST_CHECK(last.to == 100);
    // An odd one also has all its pixels.
    const bk_ruler_options odd = {.height = 100, .height_min = 1};
    const bk_ruler_part one = bk_ruler_part_of(&odd, 10000, 5000, 5010);
    TEST_CHECK(one.to - one.from == 1);
}

// The marks that touch are one, for each look and lane, and the higher ones go last.
static void marks_are_joined(void) {
    view_open("a\na\na\na\na\na\na\na\na\na", 0, 0);
    mark_add(0, 0, 5, 1, 1);
    mark_add(2, 2, 5, 1, 1);
    mark_add(4, 4, 6, 0, 1);
    mark_add(4, 4, 5, 1, 2);
    mark_add(18, 18, 5, 1, 1);
    const bk_ruler_options options = {.height = 100, .height_min = 2};
    TEST_CHECK(bk_ruler_marks(&scroll, &options, &everything, marks, 8) == 4);
    TEST_CHECK(marks[0].look == 6);
    TEST_CHECK(marks[0].part.from == 20);
    TEST_CHECK(marks[0].part.to == 30);
    TEST_CHECK(marks[1].look == 5);
    TEST_CHECK(marks[1].lane == 1);
    TEST_CHECK(marks[1].part.from == 0);
    TEST_CHECK(marks[1].part.to == 20);
    TEST_CHECK(marks[2].part.from == 90);
    TEST_CHECK(marks[2].part.to == 100);
    TEST_CHECK(marks[3].lane == 2);
    // It says how many there are when they do not fit.
    TEST_CHECK(bk_ruler_marks(&scroll, &options, &everything, marks, 1) == 4);
    TEST_CHECK(bk_ruler_marks(&scroll, &options, &everything, NULL, 0) >= 4);
    const bk_ruler_part cursor = bk_ruler_range(
        &scroll, &options, (bk_mark_range){.start = 10, .end = 10});
    TEST_CHECK(cursor.from == 50);
    TEST_CHECK(cursor.to == 60);
    view_close();
}

// The same look over and under another one: it may not lose its order, or what goes over the other
// one would not be seen (#553).
static void each_order_is_apart(void) {
    view_open("a\na\na\na\na\na\na\na\na\na", 0, 0);
    mark_add(0, 18, 5, 1, 1);
    mark_add(4, 8, 6, 5, 1);
    mark_add(4, 4, 5, 10, 1);
    mark_add(6, 6, 5, 10, 1);
    mark_add(18, 18, 5, -3, 1);
    const bk_ruler_options options = {.height = 100, .height_min = 2};
    TEST_CHECK(bk_ruler_marks(&scroll, &options, &everything, marks, 8) == 4);
    TEST_CHECK(marks[0].order == -3 && marks[0].part.from == 90 && marks[0].part.to == 100);
    TEST_CHECK(marks[1].order == 1 && marks[1].part.from == 0 && marks[1].part.to == 100);
    TEST_CHECK(marks[2].look == 6 && marks[2].order == 5);
    TEST_CHECK(marks[3].look == 5 && marks[3].order == 10);
    TEST_CHECK(marks[3].part.from == 20 && marks[3].part.to == 40);
    view_close();
}

// A layer starts again at the top, also with the look of the decorations.
static void layers_go_one_after_another(void) {
    view_open("a\na\na\na\na\na\na\na\na\na", 0, 0);
    mark_add(18, 18, 5, 0, 0);
    const bk_decoration look = {.look = 5, .paint = BK_PAINT_RULER};
    const bk_layers both = {.decorations = &decorations,
        .layers = {{.range = {.start = 2, .end = 2}, .look = look},
            {.range = {.start = 6, .end = 6}, .look = look}},
        .count = 2};
    const bk_ruler_options options = {.height = 100, .height_min = 2};
    TEST_CHECK(bk_ruler_marks(&scroll, &options, &both, marks, 8) == 3);
    TEST_CHECK(marks[0].part.from == 10 && marks[0].part.to == 20);
    TEST_CHECK(marks[1].part.from == 30 && marks[1].part.to == 40);
    TEST_CHECK(marks[2].part.from == 90 && marks[2].part.to == 100);
    view_close();
}

// More looks than the ones that are remembered: some marks are not joined, and all are there.
static void many_looks(void) {
    view_open("a\na\na\na\na\na\na\na\na\na", 0, 0);
    for (uint32_t line = 0; line < 2; line += 1) {
        for (uint32_t look = 0; look < 20; look += 1) mark_add(2U * line, 2U * line, look, 0, 0);
    }
    const bk_ruler_options options = {.height = 100, .height_min = 2};
    const uint32_t count = bk_ruler_marks(&scroll, &options, &everything, marks, MARKS_MAX);
    TEST_CHECK(count >= 20);
    TEST_CHECK(count <= 40);
    for (uint32_t look = 0; look < 20; look += 1) {
        bool is_seen[2] = {false, false};
        for (uint32_t index = 0; index < count; index += 1) {
            if (marks[index].look != look) continue;
            if (marks[index].part.from == 0) is_seen[0] = true;
            if (marks[index].part.to == 20) is_seen[1] = true;
        }
        TEST_CHECK(is_seen[0]);
        TEST_CHECK(is_seen[1]);
    }
    view_close();
}

// Every decoration asks where it is, without leaving any out, for one look with one
// order in one lane.
static uint32_t marks_slow(
    const bk_ruler_options *options, const bk_ruler_mark *of, bk_ruler_mark *found) {
    const bk_decorations_filter ruler = {.paint = BK_PAINT_RULER};
    bk_decorations_walk walk = bk_decorations_search(
        &decorations, (bk_mark_range){.start = 0, .end = UINT32_MAX}, &ruler);
    bk_decoration_found each;
    uint32_t count = 0;
    while (bk_decorations_next(&decorations, &walk, &each)) {
        if (each.decoration.look != of->look || each.decoration.lane != of->lane) continue;
        if (each.decoration.order != of->order) continue;
        const bk_ruler_part part = bk_ruler_range(&scroll, options, each.range);
        if (count > 0 && part.from <= found[count - 1U].part.to + 1U) {
            bk_ruler_mark *last = &found[count - 1U];
            if (part.to > last->part.to) last->part.to = part.to;
            continue;
        }
        TEST_CHECK(count < MARKS_MAX);
        found[count] = *of;
        found[count].part = part;
        count += 1;
    }
    return count;
}

static void slow_check(const bk_ruler_options *options) {
    static bk_ruler_mark slow[MARKS_MAX];
    const uint32_t count = bk_ruler_marks(&scroll, options, &everything, marks, MARKS_MAX);
    TEST_CHECK(count <= MARKS_MAX);
    uint32_t at = 0;
    // As they are painted: by order, by look and by lane.
    for (uint32_t kind = 0; kind < ORDERS * LOOKS * LANES; kind += 1) {
        const bk_ruler_mark of = {.order = (int32_t)(kind / (LOOKS * LANES)) - 1,
            .look = kind / LANES % LOOKS,
            .lane = kind % LANES};
        const uint32_t expected = marks_slow(options, &of, slow);
        TEST_CHECK(at + expected <= count);
        for (uint32_t index = 0; index < expected; index += 1) {
            TEST_CHECK(marks[at + index].order == of.order);
            TEST_CHECK(marks[at + index].look == of.look);
            TEST_CHECK(marks[at + index].lane == of.lane);
            TEST_CHECK(marks[at + index].part.from == slow[index].part.from);
            TEST_CHECK(marks[at + index].part.to == slow[index].part.to);
        }
        at += expected;
    }
    TEST_CHECK(at == count);
}

static uint32_t below(test_random *random, uint32_t limit) {
    return test_random_next(random) % limit;
}

// Lines of any length, some of them wrapped and some hidden, with zones between them.
static uint32_t text_write(test_random *random, char *text, uint32_t lines) {
    uint32_t bytes = 0;
    for (uint32_t line = 0; line < lines; line += 1) {
        const uint32_t letters = below(random, 40);
        TEST_CHECK(bytes + letters + 2U < TEXT_MAX);
        (void)memset(&text[bytes], 'a', letters);
        bytes += letters;
        if (line + 1U == lines) break;
        text[bytes] = '\n';
        bytes += 1;
    }
    text[bytes] = '\0';
    return bytes;
}

static void any_decorations(void) {
    static char text[TEXT_MAX];
    for (uint32_t seed = 1; seed <= 80; seed += 1) {
        test_random random = {.state = seed};
        const uint32_t lines = 1U + below(&random, 600);
        const uint32_t bytes = text_write(&random, text, lines);
        const bool is_wrapped = seed % 2U == 0;
        view_open(text, is_wrapped ? 11 : 0, below(&random, 2) * 25U);
        for (uint32_t index = 0; index < 4 && lines > 20; index += 1) {
            const bk_line hidden = {below(&random, lines - 10U)};
            const uint32_t hidden_lines = 1U + below(&random, 9);
            TEST_CHECK(
                bk_projection_hide(&projection, hidden, hidden_lines, BK_HIDDEN_BY_APP) == BK_OK);
            const uint32_t place = below(&random, bytes + 1U);
            const bk_zone_options zone = {.place = place, .height = 1U + below(&random, 300)};
            bk_mark added;
            TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &added) == BK_OK);
        }
        const uint32_t count = below(&random, 1000);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t start = below(&random, bytes + 1U);
            const uint32_t most = bytes - start < 60U ? bytes - start : 60U;
            const uint32_t size = below(&random, 4) == 0 ? below(&random, most + 1U) : 0;
            const uint32_t look = below(&random, LOOKS);
            const int32_t order = (int32_t)below(&random, ORDERS) - 1;
            mark_add(start, start + size, look, order, below(&random, LANES));
        }
        const uint32_t height = 50U + below(&random, 1500);
        const bk_ruler_options options = {.height = height, .height_min = 1U + below(&random, 12)};
        // The rows of another width are a better guess than none.
        if (seed % 4U == 0) {
            while (bk_projection_step(&projection)) continue;
            bk_line_rules rules = projection.rules;
            rules.row_width = (uint64_t)7 * NARROW;
            bk_projection_rules_set(&projection, &rules);
        }
        // Also while lines are a guess, and it leaves them so.
        const uint64_t measures = projection.measures;
        slow_check(&options);
        TEST_CHECK(projection.measures == measures);
        while (bk_projection_step(&projection)) continue;
        slow_check(&options);
        view_close();
    }
}

// A mark that is pushed up to fit may be all of it over the space above the text (#68).
static void over_the_space_above_the_text(void) {
    view_open("abc", 0, 40);
    mark_add(0, 1, 5, 0, 1);
    static const uint32_t heights[][2] = {{8, 8}, {60, 60}, {8, 1}, {100, 3}};
    for (uint32_t index = 0; index < 4U; index += 1) {
        const bk_ruler_options options = {
            .height = heights[index][0], .height_min = heights[index][1]};
        TEST_CHECK(bk_ruler_marks(&scroll, &options, &everything, marks, 8) == 1);
        TEST_CHECK(marks[0].look == 5);
        TEST_CHECK(marks[0].part.to <= heights[index][0]);
    }
    view_close();
}

// How many there are does not depend on the room, and the ones that fit are whole (#69).
static void any_room_has_the_same_marks(void) {
    static char text[TEXT_MAX];
    test_random random = {.state = 3};
    const uint32_t bytes = text_write(&random, text, 400);
    view_open(text, 0, 0);
    // Two looks that touch, one after another.
    for (uint32_t start = 0; start + 10U <= bytes; start += 10U) {
        mark_add(start, start + 10U, start / 10U % 2U, 0, 0);
    }
    const bk_ruler_options options = {.height = 400, .height_min = 3};
    for (uint32_t room = 0; room < 4U; room += 1) {
        TEST_CHECK(bk_ruler_marks(&scroll, &options, &everything, marks, room) == 2);
        const uint32_t there = room < 2U ? room : 2U;
        for (uint32_t index = 0; index < there; index += 1) {
            TEST_CHECK(marks[index].part.from == 0);
            TEST_CHECK(marks[index].part.to > 390U);
        }
    }
    view_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(pixel_ratio_1_dom_height_600),
        TEST_CASE(pixel_ratio_1_dom_height_300),
        TEST_CASE(pixel_ratio_2_dom_height_300),
        TEST_CASE(what_is_short_is_made_higher),
        TEST_CASE(marks_are_joined),
        TEST_CASE(each_order_is_apart),
        TEST_CASE(layers_go_one_after_another),
        TEST_CASE(many_looks),
        TEST_CASE(any_decorations),
        TEST_CASE(over_the_space_above_the_text),
        TEST_CASE(any_room_has_the_same_marks),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
