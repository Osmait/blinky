// The decorations of a document, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>

static blk_decoration_options mark_of(uint64_t start, uint64_t end, uint32_t look) {
    return (blk_decoration_options){.size = sizeof(blk_decoration_options),
        .start = start,
        .end = end,
        .decoration = {.look = look, .paint = BLK_PAINT_BACK}};
}

static blk_decorations *decorations_open(view_world *self, uint32_t count_max) {
    const blk_allocator allocator = app_allocator(&self->memory);
    blk_decorations *decorations = NULL;
    TEST_CHECK(
        blk_decorations_create(&allocator, self->document, count_max, &decorations) == BLK_OK);
    return decorations;
}

static void they_follow_the_text(void) {
    view_world self;
    view_world_open(&self, "one two", NULL);
    blk_decorations *decorations = decorations_open(&self, 4);
    blk_decoration_options options = mark_of(4, 7, 1);
    options.marks = BLK_MARK_START_AFTER;
    blk_mark added = {.index = 9};
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_OK);
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "zero ") == BLK_OK);
    blk_decoration_options now = {.size = sizeof(now)};
    TEST_CHECK(blk_decorations_get(decorations, added, &now) == BLK_OK);
    TEST_CHECK(now.start == 9 && now.end == 12);
    TEST_CHECK(now.marks == BLK_MARK_START_AFTER);
    TEST_CHECK(now.decoration.look == 1);
    options = mark_of(0, 4, 2);
    TEST_CHECK(blk_decorations_change(decorations, added, &options) == BLK_OK);
    TEST_CHECK(blk_decorations_get(decorations, added, &now) == BLK_OK);
    TEST_CHECK(now.start == 0 && now.end == 4 && now.decoration.look == 2);
    TEST_CHECK(blk_decorations_remove(decorations, added) == BLK_OK);
    TEST_CHECK(blk_decorations_remove(decorations, added) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_decorations_change(decorations, added, &options) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_decorations_get(decorations, added, &now) == BLK_NOTHING_TO_DO);
    blk_decorations_destroy(decorations);
    view_world_close(&self);
}

static void what_is_found(void) {
    view_world self;
    view_world_open(&self, "one two three", NULL);
    blk_decorations *decorations = decorations_open(&self, 3);
    blk_mark added;
    blk_decoration_options options = mark_of(8, 13, 1);
    options.decoration.owner = 5;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_OK);
    options = mark_of(0, 3, 2);
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_OK);
    // It paints nothing, and only follows the text.
    options = mark_of(4, 7, 3);
    options.decoration.paint = 0;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_OK);
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_LIMIT_REACHED);
    blk_decoration_found found[2];
    TEST_CHECK(blk_decorations_find(decorations, 0, UINT64_MAX, found, 2) == 3);
    TEST_CHECK(found[0].decoration.look == 2 && found[1].decoration.look == 3);
    TEST_CHECK(found[1].start == 4 && found[1].end == 7);
    TEST_CHECK(blk_decorations_find(decorations, 5, 6, found, 2) == 1);
    TEST_CHECK(blk_decorations_find(decorations, 6, 5, found, 2) == 0);
    TEST_CHECK(blk_decorations_find(decorations, UINT64_MAX, UINT64_MAX, found, 2) == 0);
    blk_decorations_clear(decorations, 5);
    TEST_CHECK(blk_decorations_find(decorations, 0, 13, NULL, 0) == 2);
    blk_decorations_destroy(decorations);
    view_world_close(&self);
}

// With one of a whole line around, each one is still read as an app gave it (#162).
static void what_is_read_may_be_given_back(void) {
    enum { COUNT = 7 };
    view_world self;
    view_world_open(&self, "a\nb\nc\nd\ne\nf\ng", NULL);
    blk_decorations *decorations = decorations_open(&self, COUNT);
    blk_mark added[COUNT];
    for (uint32_t index = 0; index < COUNT; index += 1) {
        blk_decoration_options options = mark_of(
            UINT64_C(2) * index, (UINT64_C(2) * index) + 1U, 1);
        options.marks = BLK_MARK_END_AFTER;
        if (index + 1U == COUNT) options.decoration.flags = BLK_DECORATION_WHOLE_LINE;
        TEST_CHECK(blk_decorations_add(decorations, &options, &added[index]) == BLK_OK);
    }
    for (uint32_t index = 0; index < COUNT; index += 1) {
        blk_decoration_options now = {.size = sizeof(now)};
        TEST_CHECK(blk_decorations_get(decorations, added[index], &now) == BLK_OK);
        TEST_CHECK(now.marks == BLK_MARK_END_AFTER);
        now.decoration.look = 2;
        TEST_CHECK(blk_decorations_change(decorations, added[index], &now) == BLK_OK);
    }
    blk_decorations_destroy(decorations);
    view_world_close(&self);
}

static void what_is_refused(void) {
    view_world self;
    view_world_open(&self, "caf\xC3\xA9", NULL);
    const blk_allocator allocator = app_allocator(&self.memory);
    blk_decorations *decorations = NULL;
    TEST_CHECK(blk_decorations_create(&allocator, self.document, 0, &decorations) == BLK_INVALID);
    self.memory.fails_at = self.memory.allocations + 1U;
    TEST_CHECK(
        blk_decorations_create(&allocator, self.document, 1, &decorations) == BLK_OUT_OF_MEMORY);
    self.memory.fails_at = 0;
    decorations = decorations_open(&self, 4);
    blk_mark added;
    blk_decoration_options options = mark_of(0, 4, 1);
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_INVALID);
    options = mark_of(3, 0, 1);
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_INVALID);
    options = mark_of(0, 3, 1);
    options.marks = 8;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_UNSUPPORTED);
    options = mark_of(0, 3, 1);
    options.decoration.paint = 4096;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_UNSUPPORTED);
    options = mark_of(0, 3, 1);
    options.decoration.lane = 8;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_INVALID);
    options = mark_of(0, 3, 1);
    options.size = 0;
    TEST_CHECK(blk_decorations_add(decorations, &options, &added) == BLK_INVALID);
    blk_decorations_destroy(decorations);
    view_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(they_follow_the_text),
        TEST_CASE(what_is_found),
        TEST_CASE(what_is_read_may_be_given_back),
        TEST_CASE(what_is_refused),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
