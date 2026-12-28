// What is painted for a suggested edit in rows with letters from right to left. The model says
// where all of it is, and here are the numbers of some.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/next_edit_order_model.h"
#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define ACTIONS_MAX 120U
#define ROUNDS 700U

static uint32_t actions_make(test_random *random, uint8_t *actions) {
    const uint32_t count = 8U + (test_random_next(random) % (ACTIONS_MAX - 8U));
    for (uint32_t at = 0; at < count; at += 1) actions[at] = (uint8_t)test_random_next(random);
    return count;
}

typedef void (*order_model)(const uint8_t *actions, uint32_t action_count);

static void rounds_run(uint32_t state, order_model model) {
    const test_part part = test_part_asked();
    test_random random = {.state = state + (part.at * 4U)};
    uint8_t actions[ACTIONS_MAX];
    for (uint32_t round = 0; round < ROUNDS / part.count; round += 1) {
        const uint32_t count = actions_make(&random, actions);
        model(actions, count);
    }
}

static void a_mirror(void) {
    rounds_run(77, next_edit_mirror_run);
}

static void a_mirror_1(void) {
    rounds_run(78, next_edit_mirror_run);
}

static void as_when_it_is_accepted(void) {
    rounds_run(79, next_edit_accepted_run);
}

static void as_when_it_is_accepted_1(void) {
    rounds_run(80, next_edit_accepted_run);
}

#define ALEF "\xD7\x90"
#define BET "\xD7\x91"
#define GIMEL "\xD7\x92"

// A screen of 100 pixels, with letters of two.
typedef struct order_show {
    view_world world;
    blk_next_edit *next_edit;
    blk_next_edit_shown shown;
} order_show;

static void order_open(order_show *self, const char *text, uint32_t direction) {
    blk_view_settings settings = view_world_settings();
    settings.width = 100;
    settings.height = 100;
    view_world_open(&self->world, text, &settings);
    blk_view_destroy(self->world.view);
    blk_view_options options = view_world_options(&self->world);
    self->world.settings = settings;
    self->world.settings.direction = direction;
    options.bidi_bytes_max = 1000;
    TEST_CHECK(blk_view_create(&options, &self->world.view) == BLK_OK);
    const blk_next_edit_options edits = {.size = sizeof(edits),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor,
        .boxes_max = 64};
    TEST_CHECK(blk_next_edit_create(&edits, &self->next_edit) == BLK_OK);
}

static void order_offer(
    order_show *self, uint64_t start, uint64_t end, const char *text, uint32_t flags) {
    view_world_cursor(&self->world, start);
    const blk_offer one = {.size = sizeof(one),
        .edit = {.start = start,
            .end = end,
            .text = {.text = (const uint8_t *)text, .text_bytes = (uint32_t)strlen(text)},
            .id = 1}};
    TEST_CHECK(blk_next_edit_offer(self->next_edit, &one) == BLK_OK);
    self->shown = (blk_next_edit_shown){.size = sizeof(self->shown)};
    TEST_CHECK(blk_next_edit_show(self->next_edit, flags, &self->shown) == BLK_OK);
}

static void order_close(order_show *self) {
    blk_next_edit_destroy(self->next_edit);
    view_world_close(&self->world);
}

static void has_box(const order_show *self, uint32_t kind, uint32_t left, uint32_t width) {
    bool is_there = false;
    for (uint32_t at = 0; at < self->shown.boxes_count; at += 1) {
        const blk_next_edit_box *box = &self->shown.boxes[at];
        is_there = is_there || (box->kind == kind && box->left == left && box->width == width);
    }
    TEST_CHECK(is_there);
}

static void has_text(const order_show *self, uint32_t kind, uint32_t left, const char *text) {
    const uint32_t bytes = (uint32_t)strlen(text);
    bool is_there = false;
    for (uint32_t at = 0; at < self->shown.boxes_count; at += 1) {
        const blk_next_edit_box *box = &self->shown.boxes[at];
        is_there = is_there ||
                   (box->kind == kind && box->left == left && box->text_bytes == bytes &&
                       memcmp(&self->shown.text[box->text], text, bytes) == 0);
    }
    TEST_CHECK(is_there);
}

static void letters_in_a_row(void) {
    static order_show self;
    // The word goes on to the left, in a line that starts there: the room opens at its right side.
    order_open(&self, "a " ALEF BET " c", BLK_DIRECTION_FROM_LEFT);
    order_offer(&self, 4, 4, GIMEL, 0);
    TEST_CHECK(self.shown.way == BLK_WAY_INSERTION && self.shown.room_width == 2);
    has_text(&self, BLK_BOX_TEXT_FROM_RIGHT, 6, GIMEL);
    order_close(&self);
    // In a line from the right, the letters at the left are the ones that move.
    order_open(&self, ALEF BET, BLK_DIRECTION_FROM_RIGHT);
    order_offer(&self, 4, 4, "ab", 0);
    has_text(&self, BLK_BOX_TEXT, 92, "ab");
    has_box(&self, BLK_BOX_NEW_LETTERS, 92, 4);
    order_offer(&self, 4, 4, "ab" GIMEL, 0);
    has_text(&self, BLK_BOX_TEXT, 92, "ab");
    has_text(&self, BLK_BOX_TEXT_FROM_RIGHT, 90, GIMEL);
    order_close(&self);
}

static void a_word_of_each_side(void) {
    static order_show self;
    // The new word starts at the right side of the old one, under it.
    order_open(&self, ALEF " cat", BLK_DIRECTION_FROM_RIGHT);
    order_offer(&self, 3, 6, "dog", 0);
    TEST_CHECK(self.shown.way == BLK_WAY_WORDS);
    has_box(&self, BLK_BOX_OLD, 90, 6);
    has_box(&self, BLK_BOX_ARROW_FROM_RIGHT, 90, 6);
    has_text(&self, BLK_BOX_TEXT, 84, "dog");
    order_close(&self);
}

static void what_goes_out_in_parts(void) {
    static order_show self;
    // A blank and the first letter of a word that goes to the other side.
    order_open(&self, "a " ALEF BET GIMEL, BLK_DIRECTION_FROM_LEFT);
    order_offer(&self, 1, 4, "", 0);
    TEST_CHECK(self.shown.way == BLK_WAY_DELETION);
    has_box(&self, BLK_BOX_OLD_LETTERS, 2, 2);
    has_box(&self, BLK_BOX_OLD_LETTERS, 8, 2);
    order_close(&self);
}

// What takes the place of a line has its direction, whatever its letters say.
static void a_line_that_somebody_turned(void) {
    static order_show self;
    order_open(&self, "one\ntwo", BLK_DIRECTION_FROM_LEFT);
    const blk_allocator allocator = app_allocator(&self.world.memory);
    blk_decorations *marks = NULL;
    TEST_CHECK(blk_decorations_create(&allocator, self.world.document, 4, &marks) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(self.world.view, marks) == BLK_OK);
    const blk_decoration_options turned = {.size = sizeof(turned),
        .start = 4,
        .end = 4,
        .decoration = {.flags = BLK_DECORATION_FROM_RIGHT}};
    blk_mark mark;
    TEST_CHECK(blk_decorations_add(marks, &turned, &mark) == BLK_OK);
    order_offer(&self, 4, 7, "a (\nb", BLK_SHOW_NOT_BESIDE);
    TEST_CHECK(self.shown.way == BLK_WAY_LINES);
    has_text(&self, BLK_BOX_TEXT_FROM_RIGHT, 94, " (");
    has_text(&self, BLK_BOX_TEXT, 98, "a");
    has_text(&self, BLK_BOX_TEXT, 98, "b");
    TEST_CHECK(blk_view_decorations_set(self.world.view, NULL) == BLK_OK);
    blk_decorations_destroy(marks);
    order_close(&self);
}

// A line that is wider than the screen loses its end, and not its start.
static void a_line_without_room(void) {
    static order_show self;
    order_open(&self, ALEF "\n" BET, BLK_DIRECTION_FROM_RIGHT);
    char text[2U * 64U + 2U] = "";
    for (uint32_t at = 0; at < 64; at += 1) (void)memcpy(&text[(size_t)at * 2U], GIMEL, 2);
    order_offer(&self, 0, 5, text, BLK_SHOW_NOT_BESIDE);
    TEST_CHECK(self.shown.way == BLK_WAY_LINES);
    text[100] = '\0';
    has_text(&self, BLK_BOX_TEXT_FROM_RIGHT, 0, text);
    has_box(&self, BLK_BOX_NEW, 0, 100);
    order_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_mirror),
        TEST_CASE(a_mirror_1),
        TEST_CASE(as_when_it_is_accepted),
        TEST_CASE(as_when_it_is_accepted_1),
        TEST_CASE(letters_in_a_row),
        TEST_CASE(a_word_of_each_side),
        TEST_CASE(what_goes_out_in_parts),
        TEST_CASE(a_line_that_somebody_turned),
        TEST_CASE(a_line_without_room),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
