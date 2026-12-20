#include "text/history.h"

#include "base/arena.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

static alignas(BLK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[1024];

static blk_history history_create(uint32_t count_max) {
    blk_arena arena = blk_arena_open(block, sizeof(block));
    return blk_history_create(&arena, count_max);
}

static void add(blk_history *history, uint32_t at, uint32_t flags) {
    blk_record *record = blk_history_add(history);
    record->at = at;
    record->flags = (uint16_t)flags;
}

static void groups_end_where_the_next_one_opens(void) {
    blk_history history = history_create(8);
    TEST_CHECK(blk_history_undo_group(&history) == 0);
    TEST_CHECK(blk_history_redo_group(&history) == 0);
    add(&history, 0, BLK_RECORD_OPENS);
    add(&history, 1, BLK_RECORD_OPENS);
    add(&history, 2, 0);
    add(&history, 3, 0);
    TEST_CHECK(blk_history_undo_group(&history) == 3);
    history.undo_count = 1;
    TEST_CHECK(blk_history_undo_group(&history) == 1);
    TEST_CHECK(blk_history_redo_group(&history) == 3);
    history.undo_count = 0;
    TEST_CHECK(blk_history_redo_group(&history) == 1);
}

static void redo_is_forgotten_from_its_end(void) {
    blk_history history = history_create(8);
    for (uint32_t at = 0; at < 6; at += 1) add(&history, at, at % 2U == 0 ? BLK_RECORD_OPENS : 0U);
    history.undo_count = 2;
    TEST_CHECK(blk_history_forget_redo_last(&history) == 2);
    TEST_CHECK(history.redo_end == 4);
    TEST_CHECK(history.count == 6);
    TEST_CHECK(blk_history_redo_group(&history) == 2);
    TEST_CHECK(blk_history_forget_redo_last(&history) == 2);
    TEST_CHECK(blk_history_redo_group(&history) == 0);
}

static void the_ring_goes_round(void) {
    blk_history history = history_create(4);
    for (uint32_t at = 0; at < 4; at += 1) add(&history, at, BLK_RECORD_OPENS);
    for (uint32_t at = 4; at < 30; at += 1) {
        TEST_CHECK(blk_history_at(&history, 0)->at == at - 4U);
        blk_history_remove_first(&history);
        add(&history, at, BLK_RECORD_OPENS);
        TEST_CHECK(blk_history_at(&history, 3)->at == at);
    }
}

static void a_new_record_takes_the_place_of_forgotten_redo(void) {
    blk_history history = history_create(4);
    for (uint32_t at = 0; at < 3; at += 1) add(&history, at, BLK_RECORD_OPENS);
    history.undo_count = 1;
    blk_history_forget_redo(&history);
    add(&history, 9, BLK_RECORD_OPENS);
    TEST_CHECK(history.count == 3);
    TEST_CHECK(history.redo_end == 2);
    TEST_CHECK(blk_history_at(&history, 1)->at == 9);
    blk_history_remove_last(&history);
    TEST_CHECK(history.count == 2);
}

static void add_to_a_full_ring(void) {
    blk_history history = history_create(1);
    add(&history, 0, BLK_RECORD_OPENS);
    add(&history, 1, BLK_RECORD_OPENS);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(add_to_a_full_ring, "undo_count < history->count_max");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(groups_end_where_the_next_one_opens),
        TEST_CASE(redo_is_forgotten_from_its_end),
        TEST_CASE(the_ring_goes_round),
        TEST_CASE(a_new_record_takes_the_place_of_forgotten_redo),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
