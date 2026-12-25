#include "text/history.h"

#include "base/arena.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[1024];

static bk_history history_create(uint32_t count_max) {
    bk_arena arena = bk_arena_open(block, sizeof(block));
    return bk_history_create(&arena, count_max);
}

static void add(bk_history *history, uint32_t at, uint32_t flags) {
    bk_record *record = bk_history_add(history);
    record->at = at;
    record->flags = (uint16_t)flags;
}

static void groups_end_where_the_next_one_opens(void) {
    bk_history history = history_create(8);
    TEST_CHECK(bk_history_undo_group(&history) == 0);
    TEST_CHECK(bk_history_redo_group(&history) == 0);
    TEST_CHECK(!bk_history_has_undo(&history) && !bk_history_has_redo(&history));
    add(&history, 0, BK_RECORD_OPENS);
    add(&history, 1, BK_RECORD_OPENS);
    add(&history, 2, 0);
    add(&history, 3, 0);
    TEST_CHECK(bk_history_undo_group(&history) == 3);
    TEST_CHECK(bk_history_has_undo(&history) && !bk_history_has_redo(&history));
    for (uint32_t step = 0; step < 3; step += 1) bk_history_go_back(&history);
    TEST_CHECK(bk_history_has_undo(&history) && bk_history_has_redo(&history));
    TEST_CHECK(bk_history_undo_group(&history) == 1);
    TEST_CHECK(bk_history_redo_group(&history) == 3);
    bk_history_go_back(&history);
    TEST_CHECK(bk_history_redo_group(&history) == 1);
    TEST_CHECK(!bk_history_has_undo(&history) && bk_history_has_redo(&history));
}

static void redo_is_forgotten_from_its_end(void) {
    bk_history history = history_create(8);
    for (uint32_t at = 0; at < 6; at += 1) add(&history, at, at % 2U == 0 ? BK_RECORD_OPENS : 0U);
    for (uint32_t step = 0; step < 4; step += 1) bk_history_go_back(&history);
    TEST_CHECK(bk_history_forget_redo_last(&history) == 2);
    TEST_CHECK(history.redo_end == 4);
    TEST_CHECK(history.count == 6);
    TEST_CHECK(bk_history_redo_group(&history) == 2);
    TEST_CHECK(bk_history_forget_redo_last(&history) == 2);
    TEST_CHECK(bk_history_redo_group(&history) == 0);
}

static void the_ring_goes_round(void) {
    bk_history history = history_create(4);
    for (uint32_t at = 0; at < 4; at += 1) add(&history, at, BK_RECORD_OPENS);
    for (uint32_t at = 4; at < 30; at += 1) {
        TEST_CHECK(bk_history_at(&history, 0)->at == at - 4U);
        bk_history_remove_first(&history);
        add(&history, at, BK_RECORD_OPENS);
        TEST_CHECK(bk_history_at(&history, 3)->at == at);
    }
}

// What is known of the last group, against looking at every record.
static void check_group(const bk_history *history) {
    uint32_t size = 0;
    uint32_t trees = 0;
    while (size < history->undo_count) {
        size += 1;
        const bk_record *record = bk_history_at(history, history->undo_count - size);
        trees += (record->flags & BK_RECORD_TREE) != 0 ? 1U : 0U;
        if ((record->flags & BK_RECORD_OPENS) != 0) break;
    }
    TEST_CHECK(bk_history_undo_group(history) == size);
    TEST_CHECK(bk_history_trees_are_last(history) == (trees == history->trees));
}

static void forget_first_group(bk_history *history) {
    do {
        bk_history_tree_clear(history, bk_history_at(history, 0));
        bk_history_remove_first(history);
        if (history->undo_count == 0) return;
    } while ((bk_history_at(history, 0)->flags & BK_RECORD_OPENS) == 0);
}

static void add_any(bk_history *history, test_random *random, bool opens) {
    bk_history_forget_redo(history);
    while (history->count > history->redo_end) {
        bk_history_tree_clear(history, bk_history_at(history, history->count - 1U));
        bk_history_remove_last(history);
    }
    if (history->undo_count == history->count_max) forget_first_group(history);
    add(history, 0, opens || history->undo_count == 0 ? BK_RECORD_OPENS : 0U);
    bk_record *last = bk_history_at(history, history->undo_count - 1U);
    if (test_random_next(random) % 4U == 0) bk_history_tree_set(history, last, 1);
}

static void go_any(bk_history *history, bool is_back) {
    uint32_t left = is_back ? bk_history_undo_group(history) : bk_history_redo_group(history);
    for (; left > 0; left -= 1) {
        if (is_back) bk_history_go_back(history);
        if (!is_back) bk_history_go_on(history);
    }
}

static void the_size_of_the_last_group_is_always_right(void) {
    test_random random = {.state = 7};
    bk_history history = history_create(16);
    for (uint32_t step = 0; step < 40000; step += 1) {
        const uint32_t action = test_random_next(&random) % 8U;
        if (action < 4) add_any(&history, &random, action == 0);
        if (action == 4 || action == 5) go_any(&history, action == 4);
        if (action != 7) check_group(&history);
    }
}

// The records before the last one, which is still without its flags when it is added.
static void check_group_is_known(const bk_history *history, uint32_t size) {
    TEST_CHECK(history->group_end == history->undo_count - 1U);
    TEST_CHECK(history->group_size == size);
}

// Counting a group of thousands of records for each edit that goes on with it is what it is for,
// also if a person undid something before (#263).
static void a_group_that_goes_on_is_counted_once(void) {
    bk_history history = history_create(16);
    for (uint32_t at = 0; at < 6; at += 1) add(&history, at, at == 0 ? BK_RECORD_OPENS : 0U);
    check_group_is_known(&history, 5);

    // Two groups of one record are undone.
    for (uint32_t at = 0; at < 2; at += 1) add(&history, at, BK_RECORD_OPENS);
    for (uint32_t at = 0; at < 2; at += 1) bk_history_go_back(&history);
    bk_history_forget_redo(&history);
    add(&history, 9, 0);
    check_group_is_known(&history, 6);

    // The group itself is undone and done again.
    for (uint32_t at = 0; at < 7; at += 1) bk_history_go_back(&history);
    for (uint32_t at = 0; at < 7; at += 1) bk_history_go_on(&history);
    add(&history, 9, 0);
    check_group_is_known(&history, 7);
    add(&history, 9, 0);
    check_group_is_known(&history, 8);
}

static void a_new_record_takes_the_place_of_forgotten_redo(void) {
    bk_history history = history_create(4);
    for (uint32_t at = 0; at < 3; at += 1) add(&history, at, BK_RECORD_OPENS);
    bk_history_go_back(&history);
    bk_history_go_back(&history);
    bk_history_forget_redo(&history);
    add(&history, 9, BK_RECORD_OPENS);
    TEST_CHECK(history.count == 3);
    TEST_CHECK(history.redo_end == 2);
    TEST_CHECK(bk_history_at(&history, 1)->at == 9);
    bk_history_remove_last(&history);
    TEST_CHECK(history.count == 2);
}

static void add_to_a_full_ring(void) {
    bk_history history = history_create(1);
    add(&history, 0, BK_RECORD_OPENS);
    add(&history, 1, BK_RECORD_OPENS);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(add_to_a_full_ring, "undo_count < history->count_max");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(groups_end_where_the_next_one_opens),
        TEST_CASE(redo_is_forgotten_from_its_end),
        TEST_CASE(the_ring_goes_round),
        TEST_CASE(the_size_of_the_last_group_is_always_right),
        TEST_CASE(a_group_that_goes_on_is_counted_once),
        TEST_CASE(a_new_record_takes_the_place_of_forgotten_redo),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
