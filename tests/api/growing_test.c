// Growing and shrinking the selections, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>

static void selection_is(const view_world *world, uint64_t start, uint64_t end) {
    blk_selection found[2];
    TEST_CHECK(blk_editor_selections(world->editor, found, 2) == 1);
    TEST_CHECK(found[0].anchor == start);
    TEST_CHECK(found[0].cursor == end);
}

static void it_grows_and_goes_back(void) {
    static view_world world;
    view_world_open(&world, "  oneTwo three\nfour", NULL);
    TEST_CHECK(view_world_run(&world, BLK_DO_GROW, NULL) == BLK_NOTHING_TO_DO);
    const blk_allocator allocator = app_allocator(&world.memory);
    blk_growing *growing = NULL;
    TEST_CHECK(blk_growing_create(&allocator, WORLD_CURSORS_MAX, &growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(world.editor, growing, 4) == BLK_INVALID);
    const uint32_t flags = BLK_GROW_LINES | BLK_GROW_SUBWORDS;
    TEST_CHECK(blk_editor_growing_set(world.editor, growing, flags) == BLK_OK);
    view_world_cursor(&world, 6);
    // The part of the word, the word, the line without its blanks, with them, and all.
    static const uint64_t steps[][2] = {{5, 8}, {2, 8}, {2, 14}, {0, 14}, {0, 19}};
    for (uint32_t step = 0; step < 5U; step += 1) {
        TEST_CHECK(view_world_run(&world, BLK_DO_GROW, NULL) == BLK_OK);
        selection_is(&world, steps[step][0], steps[step][1]);
    }
    for (uint32_t step = 4; step > 0; step -= 1) {
        TEST_CHECK(view_world_run(&world, BLK_DO_SHRINK, NULL) == BLK_OK);
        selection_is(&world, steps[step - 1U][0], steps[step - 1U][1]);
    }
    // Set again, it forgets where it started: there is nothing to go back to.
    TEST_CHECK(blk_editor_growing_set(world.editor, growing, 0) == BLK_OK);
    (void)view_world_run(&world, BLK_DO_SHRINK, NULL);
    selection_is(&world, 5, 8);
    TEST_CHECK(view_world_run(&world, BLK_DO_GROW, NULL) == BLK_OK);
    selection_is(&world, 2, 8);
    TEST_CHECK(blk_editor_growing_set(world.editor, NULL, 0) == BLK_OK);
    blk_growing_destroy(growing);
    view_world_close(&world);
}

static void what_is_asked_is_checked(void) {
    static view_world world;
    view_world_open(&world, "a", NULL);
    blk_growing *growing = NULL;
    blk_allocator allocator = app_allocator(&world.memory);
    TEST_CHECK(blk_growing_create(&allocator, 0, &growing) == BLK_INVALID);
    TEST_CHECK(blk_growing_create(&allocator, UINT32_MAX, &growing) == BLK_INVALID);
    world.memory.fails_at = world.memory.allocations + 1U;
    TEST_CHECK(blk_growing_create(&allocator, 1, &growing) == BLK_OUT_OF_MEMORY);
    world.memory.fails_at = 0;
    TEST_CHECK(blk_growing_create(&allocator, WORLD_CURSORS_MAX - 1U, &growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(world.editor, growing, 0) == BLK_INVALID);
    blk_growing_destroy(growing);
    allocator.allocate = NULL;
    TEST_CHECK(blk_growing_create(&allocator, 1, &growing) == BLK_INVALID);
    view_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_grows_and_goes_back),
        TEST_CASE(what_is_asked_is_checked),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
