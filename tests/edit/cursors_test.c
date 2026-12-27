#include "edit/cursors.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define CURSORS_MAX 64U

// The model: `CursorCollection.normalize` of Monaco, as it is written, with its sort and its
// splices.
typedef struct model {
    bk_selection selections[CURSORS_MAX];
    uint32_t count;
    uint32_t last_added;
} model;

typedef struct sorted {
    uint32_t index;
    bk_selection selection;
} sorted;

static int32_t range_compare(const bk_selection *a, const bk_selection *b) {
    const int32_t order = bk_spot_compare(bk_selection_first(a), bk_selection_first(b));
    return order != 0 ? order : bk_spot_compare(bk_selection_last(a), bk_selection_last(b));
}

static bool is_forward(const bk_selection *selection) {
    return bk_spot_is_same(selection->anchor, bk_selection_first(selection));
}

static void model_remove(model *self, uint32_t index) {
    if (self->last_added >= index) self->last_added -= 1;
    for (uint32_t at = index; at + 1U < self->count; at += 1) {
        self->selections[at] = self->selections[at + 1U];
    }
    self->count -= 1;
}

static bk_selection model_joined(model *self, const sorted *winner, const sorted *loser) {
    const bk_spot first = bk_spot_compare(bk_selection_first(&loser->selection),
                              bk_selection_first(&winner->selection)) < 0
                              ? bk_selection_first(&loser->selection)
                              : bk_selection_first(&winner->selection);
    const bk_spot last = bk_spot_compare(bk_selection_last(&loser->selection),
                             bk_selection_last(&winner->selection)) > 0
                             ? bk_selection_last(&loser->selection)
                             : bk_selection_last(&winner->selection);
    bool forward = is_forward(&winner->selection);
    if (loser->index == self->last_added) {
        forward = is_forward(&loser->selection);
        self->last_added = winner->index;
    }
    return forward ? (bk_selection){.anchor = first, .place = last}
                   : (bk_selection){.anchor = last, .place = first};
}

static void model_normalize(model *self) {
    if (self->count == 1) return;
    static sorted order[CURSORS_MAX];
    uint32_t count = self->count;
    for (uint32_t index = 0; index < count; index += 1) {
        order[index] = (sorted){.index = index, .selection = self->selections[index]};
    }
    // An insertion sort keeps the order of equal ones, as the sort of JavaScript.
    for (uint32_t index = 1; index < count; index += 1) {
        const sorted moved = order[index];
        uint32_t at = index;
        while (at > 0 && range_compare(&order[at - 1U].selection, &moved.selection) > 0) {
            order[at] = order[at - 1U];
            at -= 1;
        }
        order[at] = moved;
    }
    for (int32_t at = 0; at + 1 < (int32_t)count; at += 1) {
        const sorted now = order[at];
        const sorted next = order[at + 1];
        const bool has_empty = bk_selection_is_empty(&now.selection) ||
                               bk_selection_is_empty(&next.selection);
        const int32_t order_of = bk_spot_compare(
            bk_selection_first(&next.selection), bk_selection_last(&now.selection));
        if (has_empty ? order_of > 0 : order_of >= 0) continue;
        const int32_t winner = now.index < next.index ? at : at + 1;
        const int32_t loser = now.index < next.index ? at + 1 : at;
        const uint32_t loser_index = order[loser].index;
        const bool is_same = bk_spot_is_same(
                                 order[loser].selection.anchor, order[winner].selection.anchor) &&
                             bk_spot_is_same(
                                 order[loser].selection.place, order[winner].selection.place);
        if (!is_same) {
            const bk_selection joined = model_joined(self, &order[winner], &order[loser]);
            order[winner].selection = joined;
            self->selections[order[winner].index] = joined;
        }
        for (uint32_t index = 0; index < count; index += 1) {
            if (order[index].index > loser_index) order[index].index -= 1;
        }
        model_remove(self, loser_index);
        for (uint32_t index = (uint32_t)loser; index + 1U < count; index += 1) {
            order[index] = order[index + 1U];
        }
        count -= 1;
        at -= 1;
    }
}

// ----------------------------------------------------------------------------------------- Tests

static void *memory_of(bk_cursors *cursors, uint32_t count_max, uint64_t *size) {
    bk_arena arena = bk_arena_measure();
    (void)bk_cursors_create(&arena, count_max);
    *size = arena.used_bytes;
    void *memory = aligned_alloc(64, (size_t)((arena.used_bytes + 63U) / 64U * 64U));
    TEST_CHECK(memory != NULL);
    arena = bk_arena_open(memory, *size);
    *cursors = bk_cursors_create(&arena, count_max);
    bk_arena_seal(&arena);
    return memory;
}

static void memory_free(void *memory, uint64_t size) {
    bk_memory_allow(memory, size);
    free(memory);
}

static bk_spot spot_random(test_random *random) {
    return (bk_spot){
        .line = {test_random_next(random) % 3U}, .column = test_random_next(random) % 5U};
}

static void joined_as_in_monaco(void) {
    bk_cursors cursors;
    uint64_t size = 0;
    void *memory = memory_of(&cursors, CURSORS_MAX, &size);
    test_random random = {.state = 7};
    for (uint32_t round = 0; round < 20000; round += 1) {
        model expected = {.count = 1U + (test_random_next(&random) % 12U)};
        bk_cursors_next_start(&cursors);
        for (uint32_t index = 0; index < expected.count; index += 1) {
            const bk_selection selection = {
                .anchor = spot_random(&random), .place = spot_random(&random)};
            expected.selections[index] = selection;
            bk_cursors_next_add(&cursors, bk_cursor_of(selection));
        }
        TEST_CHECK(bk_cursors_take(&cursors, CURSORS_MAX) == 0);
        expected.last_added = test_random_next(&random) % expected.count;
        cursors.last_added = expected.last_added;
        model_normalize(&expected);
        bk_cursors_join(&cursors);
        TEST_CHECK(cursors.count == expected.count);
        TEST_CHECK(
            bk_cursors_last_added(&cursors) == (expected.count == 1 ? 0 : expected.last_added));
        for (uint32_t index = 0; index < expected.count; index += 1) {
            const bk_selection got = bk_cursor_selection(&cursors.cursors[index]);
            TEST_CHECK(bk_spot_is_same(got.anchor, expected.selections[index].anchor));
            TEST_CHECK(bk_spot_is_same(got.place, expected.selections[index].place));
        }
    }
    memory_free(memory, size);
}

// The limit leaves out the last ones, and what did not fit is counted too.
static void a_limit_leaves_out_the_last(void) {
    bk_cursors cursors;
    uint64_t size = 0;
    void *memory = memory_of(&cursors, 4, &size);
    bk_cursors_next_start(&cursors);
    for (uint32_t index = 0; index < 6; index += 1) {
        const bk_spot spot = {.line = {index}, .column = 0};
        bk_cursors_next_add(&cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
    }
    TEST_CHECK(cursors.next_count == 4);
    TEST_CHECK(bk_cursors_take(&cursors, 3) == 3);
    TEST_CHECK(cursors.count == 3);
    TEST_CHECK(bk_cursors_last_added(&cursors) == 2);
    TEST_CHECK(cursors.cursors[2].place.line.at == 2);
    bk_cursors_resize(&cursors, 1);
    TEST_CHECK(bk_cursors_last_added(&cursors) == 0);
    memory_free(memory, size);
}

// Giving them one by one at their own place, in any order, is as giving the whole list.
static void each_at_its_place_is_the_same_list(void) {
    bk_cursors cursors;
    uint64_t size = 0;
    void *memory = memory_of(&cursors, 5, &size);
    for (uint32_t each = 1; each <= 2; each += 1) {
        bk_cursors_next_start(&cursors);
        for (uint32_t index = 0; index < 4; index += 1) {
            const bk_spot spot = {.line = {index}, .column = 0};
            bk_cursors_next_add(
                &cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
        }
        TEST_CHECK(bk_cursors_take(&cursors, 5) == 0);
        bk_cursors_next_start(&cursors);
        bk_cursors_next_each(&cursors, each);
        for (uint32_t left = 4 * each; left > 0; left -= 1) {
            const bk_spot spot = {.line = {left - 1U}, .column = 7};
            bk_cursors_next_put(
                &cursors, left - 1U, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
        }
        const uint32_t dropped = each == 1 ? 0 : 3;
        TEST_CHECK(bk_cursors_take(&cursors, 5) == dropped);
        TEST_CHECK(cursors.count == (4 * each) - dropped);
        for (uint32_t index = 0; index < cursors.count; index += 1) {
            TEST_CHECK(cursors.cursors[index].place.line.at == index);
            TEST_CHECK(cursors.cursors[index].place.column == 7);
        }
        bk_cursors_resize(&cursors, 1);
    }
    memory_free(memory, size);
}

// The order of the text, whatever the one of the cursors. Equal ones keep theirs.
static void sorted_as_the_text(void) {
    bk_cursors cursors;
    uint64_t size = 0;
    void *memory = memory_of(&cursors, CURSORS_MAX, &size);
    test_random random = {.state = 5};
    for (uint32_t round = 0; round < 3000; round += 1) {
        const uint32_t count = 1U + (test_random_next(&random) % 12U);
        const uint32_t shape = round % 3U; // As they go in the text, from its end, or any.
        bk_cursors_next_start(&cursors);
        for (uint32_t index = 0; index < count; index += 1) {
            bk_spot spot = spot_random(&random);
            const uint32_t along = shape == 0 ? index : count - index;
            if (shape != 2) spot = (bk_spot){.line = {along / 4U}, .column = along % 4U};
            bk_cursors_next_add(
                &cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
        }
        TEST_CHECK(bk_cursors_take(&cursors, CURSORS_MAX) == 0);
        bk_cursors_order(&cursors);
        for (uint32_t at = 1; at < count; at += 1) {
            const uint32_t before = cursors.order[at - 1U];
            const uint32_t now = cursors.order[at];
            const int32_t order = bk_spot_compare(
                cursors.cursors[before].place, cursors.cursors[now].place);
            TEST_CHECK(order < 0 || (order == 0 && before < now));
        }
    }
    memory_free(memory, size);
}

// Ten thousand cursors on the same place become one, quickly.
static void many_cursors_join_quickly(void) {
    bk_cursors cursors;
    uint64_t size = 0;
    void *memory = memory_of(&cursors, 10000, &size);
    bk_cursors_next_start(&cursors);
    for (uint32_t index = 0; index < 10000; index += 1) {
        const bk_spot spot = {.line = {(10000U - index) / 2U}, .column = 0};
        bk_cursors_next_add(&cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
    }
    TEST_CHECK(bk_cursors_take(&cursors, 10000) == 0);
    bk_cursors_join(&cursors);
    TEST_CHECK(cursors.count == 5001);
    TEST_CHECK(cursors.cursors[0].place.line.at == 5000);
    memory_free(memory, size);
}

// Moving any end of any cursor changes the number, and in units a letter that takes more bytes does
// not.
static void the_number_tells_whether_they_moved(void) {
    app_memory text_memory = {.allocations = 0};
    bk_document *document = app_document(&text_memory, "ab\xC3\xA9z\nabcdefgh", 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_cursors cursors;
    uint64_t size = 0;
    void *memory = memory_of(&cursors, 4, &size);
    bk_cursors_next_start(&cursors);
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_spot spot = {.line = {index}, .column = 1};
        bk_cursors_next_add(&cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
    }
    TEST_CHECK(bk_cursors_take(&cursors, 4) == 0);
    const uint64_t before = bk_cursors_hash(&cursors, NULL);
    TEST_CHECK(bk_cursors_hash(&cursors, &reader) == before);
    cursors.cursors[1].place.column = 2;
    const uint64_t after = bk_cursors_hash(&cursors, NULL);
    TEST_CHECK(after != before);
    TEST_CHECK(bk_cursors_hash(&cursors, &reader) == after);
    cursors.cursors[1].place.column = 1;
    TEST_CHECK(bk_cursors_hash(&cursors, NULL) == before);
    // After the letter of two bytes it is the third unit.
    cursors.cursors[0].place.column = 4;
    const uint64_t in_units = bk_cursors_hash(&cursors, &reader);
    TEST_CHECK(bk_cursors_hash(&cursors, NULL) != in_units);
    memory_free(memory, size);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(joined_as_in_monaco),
        TEST_CASE(a_limit_leaves_out_the_last),
        TEST_CASE(each_at_its_place_is_the_same_list),
        TEST_CASE(sorted_as_the_text),
        TEST_CASE(many_cursors_join_quickly),
        TEST_CASE(the_number_tells_whether_they_moved),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
