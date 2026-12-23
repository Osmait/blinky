#include "language/grow.h"

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "language/bracket_world.h"
#include "language/grow_ranges.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define CURSORS 4U

static bracket_world self;
static bk_grow grow;
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 17U];

static void open_text(const char *text) {
    bracket_world_open(&self, text, 1000);
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    grow = bk_grow_create(&arena, CURSORS);
}

static bk_selection from_to(uint32_t anchor, uint32_t place) {
    return (bk_selection){.anchor = {.column = anchor}, .place = {.column = place}};
}

static void put(uint32_t anchor, uint32_t place) {
    const bk_selection selection = from_to(anchor, place);
    TEST_CHECK(bk_editor_select(&self.editor, &selection, 1).result == BK_OK);
}

static void step(bool is_growing) {
    const bk_grow_options options = {.has_lines = true, .has_subwords = true};
    const bk_done done = bk_grow_do(&grow, &self.pairs, &self.editor, options, is_growing);
    TEST_CHECK(done.result == BK_OK);
}

static void selects(uint32_t index, uint32_t count, uint32_t anchor, uint32_t place) {
    bk_selection selections[CURSORS];
    TEST_CHECK(bk_editor_selections(&self.editor, selections, CURSORS) == count);
    TEST_CHECK(bk_spot_is_same(selections[index].anchor, from_to(anchor, place).anchor));
    TEST_CHECK(bk_spot_is_same(selections[index].place, from_to(anchor, place).place));
}

static void there_and_back(void) {
    open_text("f(fooBar, [x]);");
    put(4, 4);
    static const uint32_t steps[][2] = {{4, 4}, {2, 5}, {2, 8}, {2, 13}, {1, 14}, {0, 15}};
    for (uint32_t index = 1; index < 6U; index += 1) {
        step(true);
        selects(0, 1, steps[index][0], steps[index][1]);
    }
    step(true); // There is nothing more.
    selects(0, 1, 0, 15);
    for (uint32_t index = 5; index > 0; index -= 1) {
        step(false);
        selects(0, 1, steps[index - 1U][0], steps[index - 1U][1]);
    }
    step(false);
    selects(0, 1, 4, 4);
    bracket_world_close(&self);
}

static void only_what_has_the_selection(void) {
    open_text("f(fooBar, [x]);");
    put(7, 3);
    step(true);
    selects(0, 1, 2, 8);
    step(false); // It is the same one, from its start to its end.
    selects(0, 1, 3, 7);
    bracket_world_close(&self);
}

static void it_starts_again(void) {
    open_text("f(fooBar, [x]);");
    put(4, 4);
    step(true);
    step(true);
    put(11, 11);
    step(false); // It has not grown from here.
    selects(0, 1, 11, 11);
    step(true);
    selects(0, 1, 11, 12);
    step(true);
    selects(0, 1, 10, 13);
    const bk_do type = {
        .kind = BK_DO_TYPE, .is_keyboard = true, .text = (const uint8_t *)"y", .text_bytes = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &type).result == BK_OK);
    step(false);
    selects(0, 1, 11, 11);
    bracket_world_close(&self);
}

// Two that become the same one are two again when they shrink.
static void some_cursors(void) {
    open_text("(ab cd)");
    const bk_selection two[] = {from_to(2, 2), from_to(5, 5)};
    TEST_CHECK(bk_editor_select(&self.editor, two, 2).result == BK_OK);
    step(true);
    selects(0, 2, 1, 3);
    selects(1, 2, 4, 6);
    step(true);
    selects(0, 1, 1, 6);
    step(true);
    selects(0, 1, 0, 7);
    step(false);
    step(false);
    selects(0, 2, 1, 3);
    selects(1, 2, 4, 6);
    bracket_world_close(&self);
}

static void without_brackets(void) {
    open_text("(ab)");
    put(2, 2);
    const bk_grow_options options = {.has_lines = true};
    TEST_CHECK(bk_grow_do(&grow, NULL, &self.editor, options, true).result == BK_OK);
    selects(0, 1, 1, 3);
    TEST_CHECK(bk_grow_do(&grow, NULL, &self.editor, options, true).result == BK_OK);
    selects(0, 1, 0, 4);
    bracket_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(there_and_back),
        TEST_CASE(only_what_has_the_selection),
        TEST_CASE(it_starts_again),
        TEST_CASE(some_cursors),
        TEST_CASE(without_brackets),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
