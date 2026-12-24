#include "edit/undo.h"

#include "base/arena.h"
#include "base/memory.h"
#include "edit/cursor.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

static uint64_t undo_bytes;

static bk_undo undo_make(void **memory, uint32_t groups_max, uint32_t selections_max) {
    bk_arena arena = bk_arena_measure();
    (void)bk_undo_create(&arena, groups_max, selections_max);
    undo_bytes = arena.used_bytes;
    *memory = aligned_alloc(64, (size_t)((undo_bytes + 63U) / 64U * 64U));
    TEST_CHECK(*memory != NULL);
    arena = bk_arena_open(*memory, undo_bytes);
    const bk_undo undo = bk_undo_create(&arena, groups_max, selections_max);
    bk_arena_seal(&arena);
    return undo;
}

static bk_cursor at(uint32_t column) {
    const bk_spot spot = {.line = {0}, .column = column};
    return bk_cursor_of((bk_selection){.anchor = spot, .place = spot});
}

// Undo goes from the content after to the one before, and redo back.
static void a_group_is_found_both_ways(void) {
    void *memory = NULL;
    bk_undo undo = undo_make(&memory, 4, 16);
    const bk_cursor before[2] = {at(1), at(5)};
    const bk_cursor after[1] = {at(3)};
    bk_undo_open(&undo, 10, before, 2);
    TEST_CHECK(bk_undo_is_last(&undo, 10));
    bk_undo_close(&undo, 11, after, 1);
    TEST_CHECK(bk_undo_is_last(&undo, 11));
    bk_undo_close(&undo, 12, after, 1); // A second edit of the same group.
    uint32_t count = 0;
    const bk_selection *found = bk_undo_find(&undo, 12, 10, &count);
    TEST_CHECK(found != NULL);
    TEST_CHECK(count == 2);
    TEST_CHECK(found[1].place.column == 5);
    found = bk_undo_find(&undo, 10, 12, &count);
    TEST_CHECK(found != NULL);
    TEST_CHECK(count == 1);
    TEST_CHECK(found[0].place.column == 3);
    TEST_CHECK(bk_undo_find(&undo, 11, 10, &count) == NULL);
    TEST_CHECK(count == 0);
    bk_memory_allow(memory, undo_bytes);
    free(memory);
}

// Old groups go when their room is needed, and so do the ones that do not fit.
static void old_groups_are_forgotten(void) {
    void *memory = NULL;
    bk_undo undo = undo_make(&memory, 2, 6);
    const bk_cursor some[4] = {at(0), at(1), at(2), at(3)};
    bk_undo_open(&undo, 1, some, 2);
    bk_undo_close(&undo, 2, some, 2);
    uint32_t count = 0;
    TEST_CHECK(bk_undo_find(&undo, 2, 1, &count) != NULL);
    bk_undo_open(&undo, 2, some, 3); // Does not fit after the first group, so it starts again.
    bk_undo_close(&undo, 3, some, 1);
    TEST_CHECK(bk_undo_find(&undo, 2, 1, &count) == NULL);
    TEST_CHECK(bk_undo_find(&undo, 3, 2, &count) != NULL);
    TEST_CHECK(count == 3);
    bk_undo_open(&undo, 3, some, 1);
    bk_undo_close(&undo, 4, some, 1);
    bk_undo_open(&undo, 4, some, 1); // Only two groups are kept.
    bk_undo_close(&undo, 5, some, 1);
    TEST_CHECK(bk_undo_find(&undo, 3, 2, &count) == NULL);
    TEST_CHECK(bk_undo_find(&undo, 5, 4, &count) != NULL);
    const bk_cursor many[7] = {at(0), at(0), at(0), at(0), at(0), at(0), at(0)};
    bk_undo_open(&undo, 5, many, 7); // More than the whole ring: undo of it is not known.
    TEST_CHECK(bk_undo_is_last(&undo, 5));
    bk_undo_close(&undo, 6, some, 1);
    TEST_CHECK(bk_undo_find(&undo, 6, 5, &count) == NULL);
    TEST_CHECK(bk_undo_find(&undo, 5, 6, &count) != NULL);
    TEST_CHECK(bk_undo_find(&undo, 5, 4, &count) != NULL); // The group before keeps its own.
    bk_memory_allow(memory, undo_bytes);
    free(memory);
}

// Each letter of a word closes its group again, and only the last one is of use.
static void a_long_group_keeps_what_was_before(void) {
    void *memory = NULL;
    bk_undo undo = undo_make(&memory, 4, 16);
    const bk_cursor before[2] = {at(1), at(5)};
    bk_undo_open(&undo, 10, before, 2);
    for (uint32_t key = 1; key < 100; key += 1) {
        // Two of them meet for a while.
        const bk_cursor after[2] = {at(key), at(key + 5U)};
        bk_undo_close(&undo, 10U + key, after, key == 50 ? 1U : 2U);
        uint32_t count = 0;
        const bk_selection *found = bk_undo_find(&undo, 10U + key, 10, &count);
        TEST_CHECK(found != NULL);
        TEST_CHECK(count == 2);
        TEST_CHECK(found[0].place.column == 1);
        TEST_CHECK(found[1].place.column == 5);
        found = bk_undo_find(&undo, 10, 10U + key, &count);
        TEST_CHECK(found != NULL);
        TEST_CHECK(found[0].place.column == key);
    }
    bk_memory_allow(memory, undo_bytes);
    free(memory);
}

// The cursors after an edit may be more than the whole ring. What was written over stays forgotten.
static void too_many_after_an_edit_bring_nothing_back(void) {
    void *memory = NULL;
    bk_undo undo = undo_make(&memory, 4, 4);
    const bk_cursor first[1] = {at(9)};
    const bk_cursor some[5] = {at(0), at(1), at(2), at(3), at(4)};
    bk_undo_open(&undo, 1, first, 1);
    bk_undo_close(&undo, 2, some, 1);
    bk_undo_open(&undo, 2, some, 1);
    bk_undo_close(&undo, 3, some, 2); // Over the selection of the first group.
    uint32_t count = 0;
    TEST_CHECK(bk_undo_find(&undo, 2, 1, &count) == NULL);
    bk_undo_close(&undo, 4, some, 5);
    TEST_CHECK(bk_undo_find(&undo, 2, 1, &count) == NULL);
    TEST_CHECK(bk_undo_find(&undo, 2, 4, &count) == NULL);
    TEST_CHECK(bk_undo_find(&undo, 4, 2, &count) != NULL);
    TEST_CHECK(count == 1);
    bk_memory_allow(memory, undo_bytes);
    free(memory);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_group_is_found_both_ways),
        TEST_CASE(old_groups_are_forgotten),
        TEST_CASE(a_long_group_keeps_what_was_before),
        TEST_CASE(too_many_after_an_edit_bring_nothing_back),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
