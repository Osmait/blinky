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

// Who knows that a text came back asks by the number that the group ended with, whatever number the
// text has now. And after redo gave it another one, the group is found by it.
static void a_group_is_found_by_its_end(void) {
    void *memory = NULL;
    bk_undo undo = undo_make(&memory, 4, 16);
    const bk_cursor before[2] = {at(1), at(5)};
    const bk_cursor after[1] = {at(3)};
    uint32_t count = 0;
    TEST_CHECK(bk_undo_side(&undo, 10, true, &count) == NULL);
    for (uint32_t group = 0; group < 2U; group += 1) {
        bk_undo_open(&undo, 10 + group, before, 2);
        bk_undo_close(&undo, 11 + group, after, 1);
    }
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        const uint64_t end = turn == 0 ? 12 : 15;
        const bk_selection *found = bk_undo_side(&undo, end, true, &count);
        TEST_CHECK(found != NULL && count == 2);
        TEST_CHECK(found[1].place.column == 5);
        found = bk_undo_side(&undo, end, false, &count);
        TEST_CHECK(found != NULL && count == 1);
        TEST_CHECK(found[0].place.column == 3);
        TEST_CHECK(bk_undo_side(&undo, 13, true, &count) == NULL && count == 0);
        if (turn == 1U) break;
        // A command that changed nothing left a group after it.
        bk_undo_open(&undo, 13, before, 2);
        bk_undo_renumber(&undo, 11, 14); // Not the last one, so it stays.
        TEST_CHECK(bk_undo_side(&undo, 11, true, &count) != NULL);
        bk_undo_renumber(&undo, 12, 15);
        TEST_CHECK(bk_undo_side(&undo, 12, true, &count) == NULL);
    }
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

// Who takes several commands back asks for the cursors of before the first one.
static void what_was_kept_comes_back_until_it_is_written_over(void) {
    void *memory = NULL;
    bk_undo undo = undo_make(&memory, 4, 6);
    const bk_cursor some[7] = {at(0), at(1), at(2), at(3), at(4), at(5), at(6)};
    const bk_undo_kept nothing = {.count = 0};
    TEST_CHECK(bk_undo_kept_get(&undo, &nothing) == NULL);
    const bk_undo_kept too_many = bk_undo_keep(&undo, some, 7);
    TEST_CHECK(too_many.count == 0);
    TEST_CHECK(bk_undo_kept_get(&undo, &too_many) == NULL);
    const bk_undo_kept kept = bk_undo_keep(&undo, &some[2], 3);
    TEST_CHECK(kept.count == 3);
    bk_undo_open(&undo, 1, some, 1);
    for (uint32_t key = 2; key < 20; key += 1) bk_undo_close(&undo, key, some, 1);
    const bk_selection *found = bk_undo_kept_get(&undo, &kept);
    TEST_CHECK(found != NULL);
    for (uint32_t index = 0; index < 3; index += 1) {
        TEST_CHECK(found[index].place.column == 2U + index);
    }
    bk_undo_open(&undo, 20, some, 2);
    TEST_CHECK(bk_undo_kept_get(&undo, &kept) == NULL);
    bk_memory_allow(memory, undo_bytes);
    free(memory);
}

static uint32_t random_below(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(random) % limit;
}

// The slow way: every group that there was, and the ones that fit are looked at from the last one.
#define MODEL_GROUPS 600U
#define MODEL_CURSORS 5U

typedef struct model_group {
    uint64_t before;
    uint64_t after;
    uint64_t before_start; // As the ring counts them.
    uint64_t after_start;
    uint32_t before_column; // Of its first cursor. The others go after it.
    uint32_t after_column;
    uint32_t before_count;
    uint32_t after_count;
} model_group;

typedef struct model {
    model_group groups[MODEL_GROUPS];
    uint32_t count;
    uint32_t groups_max; // Less one while the last command is one that changed nothing.
} model;

static uint32_t model_cursors(test_random *random, bk_cursor *cursors, uint32_t column) {
    const uint32_t count = 1U + random_below(random, MODEL_CURSORS);
    for (uint32_t index = 0; index < count; index += 1) cursors[index] = at(column + index);
    return count;
}

static void model_check(const model *self, const bk_undo *undo, uint64_t from, uint64_t to) {
    const model_group *right = NULL;
    for (uint32_t age = 0; age < self->count && age < self->groups_max; age += 1) {
        const model_group *group = &self->groups[self->count - 1U - age];
        const bool is_it = (group->after == from && group->before == to) ||
                           (group->before == from && group->after == to);
        if (is_it && right == NULL) right = group;
    }
    uint32_t count = 0;
    const bk_selection *found = bk_undo_find(undo, from, to, &count);
    const bool is_undo = from > to;
    if (right != NULL) {
        const uint64_t start = is_undo ? right->before_start : right->after_start;
        if (undo->written - start > undo->selections_max) right = NULL;
    }
    TEST_CHECK((found != NULL) == (right != NULL));
    TEST_CHECK(count == (right == NULL ? 0U : is_undo ? right->before_count : right->after_count));
    if (right == NULL) return;
    const uint32_t column = is_undo ? right->before_column : right->after_column;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(found[index].place.column == column + index);
    }
}

// Some cursors that somebody kept, and how much was in the ring by then.
typedef struct model_kept {
    bk_undo_kept kept;
    uint64_t start;
    uint32_t column;
    uint32_t count;
} model_kept;

static model_kept model_keep(test_random *random, bk_undo *undo, uint32_t column) {
    bk_cursor cursors[MODEL_CURSORS];
    model_kept now = {.column = column};
    now.count = model_cursors(random, cursors, column);
    now.kept = bk_undo_keep(undo, cursors, now.count);
    now.start = undo->written - now.count;
    return now;
}

static void model_kept_check(const model_kept *self, const bk_undo *undo) {
    const bk_selection *found = bk_undo_kept_get(undo, &self->kept);
    TEST_CHECK((found != NULL) == (undo->written - self->start <= undo->selections_max));
    if (found == NULL) return;
    TEST_CHECK(self->kept.count == self->count);
    for (uint32_t index = 0; index < self->count; index += 1) {
        TEST_CHECK(found[index].place.column == self->column + index);
    }
}

// Commands that change something or nothing, and others that nobody wrote here, after some undos.
static void any_group_is_the_one_of_the_slow_way(void) {
    for (uint32_t seed = 0; seed < 40; seed += 1) {
        test_random random = {.state = seed};
        static model self;
        self = (model){.groups_max = 1U + random_below(&random, 40)};
        void *memory = NULL;
        bk_undo undo = undo_make(&memory, self.groups_max, 8U + random_below(&random, 300));
        uint64_t content = 0;
        uint64_t newest = 0;
        model_kept kept = model_keep(&random, &undo, 7);
        for (uint32_t step = 0; step < 500; step += 1) {
            bk_cursor cursors[MODEL_CURSORS];
            if (random_below(&random, 8) == 0) kept = model_keep(&random, &undo, 7U * step);
            // An edit that this editor did not make, or an undo: the next one starts from there.
            if (random_below(&random, 4) == 0) content = newest += 1;
            if (random_below(&random, 4) == 0) {
                content = (uint64_t)random_below(&random, (uint32_t)newest + 1U);
            }
            model_group group = {.before = content, .before_column = 10U * step};
            group.before_count = model_cursors(&random, cursors, group.before_column);
            bk_undo_open(&undo, content, cursors, group.before_count);
            group.before_start = undo.written - group.before_count;
            const bool is_nothing = random_below(&random, 5) == 0;
            if (!is_nothing) content = newest += 1U + random_below(&random, 2);
            group.after = content;
            group.after_column = (10U * step) + 5U;
            group.after_count = model_cursors(&random, cursors, group.after_column);
            bk_undo_close(&undo, content, cursors, group.after_count);
            group.after_start = undo.written - group.after_count;
            // Nobody finds one where nothing changed, and the next one takes its place.
            if (!is_nothing) self.groups[self.count++] = group;
            self.groups_max = undo.groups_max - (is_nothing ? 1U : 0U);
            model_kept_check(&kept, &undo);
            for (uint32_t ask = 0; ask < 4 && self.count > 0; ask += 1) {
                const uint32_t age = random_below(&random, self.count);
                const model_group *asked = &self.groups[self.count - 1U - (ask == 0 ? 0 : age)];
                model_check(&self, &undo, asked->after, asked->before);
                model_check(&self, &undo, asked->before, asked->after);
                model_check(&self, &undo, asked->after, asked->before + 1U);
                model_check(&self, &undo, asked->before, newest + 1U);
            }
        }
        bk_memory_allow(memory, undo_bytes);
        free(memory);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_group_is_found_both_ways),
        TEST_CASE(a_group_is_found_by_its_end),
        TEST_CASE(old_groups_are_forgotten),
        TEST_CASE(a_long_group_keeps_what_was_before),
        TEST_CASE(too_many_after_an_edit_bring_nothing_back),
        TEST_CASE(what_was_kept_comes_back_until_it_is_written_over),
        TEST_CASE(any_group_is_the_one_of_the_slow_way),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
