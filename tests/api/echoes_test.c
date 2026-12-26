// What is equal to the selection or to the word, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LOOK_TEXT 1U
#define LOOK_READ 2U
#define LOOK_WRITE 3U

typedef struct marked {
    view_world world;
    blk_echoes *echoes;
} marked;

static blk_echoes_options marked_options(marked *self) {
    const uint16_t paint = BLK_PAINT_BACK | BLK_PAINT_RULER;
    return (blk_echoes_options){.size = sizeof(blk_echoes_options),
        .text_bytes_max = 16,
        .matches_max = 8,
        .allocator = app_allocator(&self->world.memory),
        .looks = {{.look = LOOK_TEXT, .paint = paint}, {.look = LOOK_READ, .paint = paint},
            {.look = LOOK_WRITE, .paint = paint}}};
}

static void marked_open(marked *self, const char *text, uint32_t place) {
    view_world_open(&self->world, text, NULL);
    blk_editor_focus_set(self->world.editor, 1);
    const blk_echoes_options options = marked_options(self);
    TEST_CHECK(blk_echoes_create(&options, &self->echoes) == BLK_OK);
    TEST_CHECK(blk_echoes_of_word(self->echoes) == BLK_INVALID); // They are closed.
    TEST_CHECK(blk_echoes_open(self->echoes, self->world.editor) == BLK_OK);
    TEST_CHECK(blk_echoes_open(self->echoes, self->world.editor) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_view_echoes_set(self->world.view, place, self->echoes) == BLK_OK);
}

static void marked_close(marked *self) {
    TEST_CHECK(blk_view_echoes_set(self->world.view, 0, NULL) == BLK_OK);
    TEST_CHECK(blk_view_echoes_set(self->world.view, 1, NULL) == BLK_OK);
    blk_echoes_destroy(self->echoes);
    view_world_close(&self->world);
}

static void marked_wait(marked *self) {
    uint32_t calls = 0;
    while (blk_echoes_step(self->echoes, 4) == 0) {
        calls += 1;
        TEST_CHECK(calls < 10000);
    }
}

static void marked_select(marked *self, uint64_t start, uint64_t end) {
    const blk_selection selection = {.anchor = start, .cursor = end};
    TEST_CHECK(blk_editor_select(self->world.editor, &selection, 1, NULL) == BLK_OK);
}

// How many decorations of a look a row has, and that the pieces under them say the same.
static uint32_t row_looks(marked *self, uint32_t row, uint32_t look) {
    const blk_frame frame = view_world_frame(&self->world);
    TEST_CHECK(row < frame.rows_count);
    uint32_t count = 0;
    for (uint32_t index = 0; index < frame.rows[row].decorations_count; index += 1) {
        const uint32_t at = frame.rows[row].decorations + index;
        if (frame.decorations[at].decoration.look == look) count += 1;
    }
    return count;
}

static void a_view_paints_what_is_equal_to_the_selection(void) {
    static marked self;
    marked_open(&self, "one two one\nthree\none one", 0);
    marked_select(&self, 0, 3);
    TEST_CHECK(blk_echoes_of_selection(self.echoes, 0, 200) == BLK_OK);
    marked_wait(&self);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 1); // The one that is selected is not marked.
    TEST_CHECK(row_looks(&self, 1, LOOK_TEXT) == 0);
    TEST_CHECK(row_looks(&self, 2, LOOK_TEXT) == 2);
    blk_echo found[2];
    TEST_CHECK(blk_echoes_find(self.echoes, 0, UINT64_MAX, found, 2) == 3);
    TEST_CHECK(found[0].range.start == 8);
    TEST_CHECK(found[0].range.end == 11);
    TEST_CHECK(found[0].kind == BLK_ECHO_TEXT);
    TEST_CHECK(found[1].range.start == 18);
    TEST_CHECK(blk_echoes_find(self.echoes, 12, 17, found, 2) == 0);
    TEST_CHECK(blk_echoes_find(self.echoes, 3, 2, found, 2) == 0);
    // Another one is selected before anybody asks again: the frame sees it at once.
    marked_select(&self, 8, 11);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 1);
    blk_echoes_clear(self.echoes);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 0);
    marked_close(&self);
}

static void the_word_and_going_to_another(void) {
    static marked self;
    marked_open(&self, "one two\none\n\n\n\n\n\n\n\n\n\n\none", 1);
    view_world_cursor(&self.world, 1);
    TEST_CHECK(blk_echoes_of_word(self.echoes) == BLK_OK);
    marked_wait(&self);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 1);
    TEST_CHECK(row_looks(&self, 1, LOOK_TEXT) == 1);
    TEST_CHECK(blk_echoes_go(self.echoes, 0) == BLK_OK);
    TEST_CHECK(blk_echoes_go(self.echoes, 0) == BLK_OK);
    blk_selection one;
    TEST_CHECK(blk_editor_selections(self.world.editor, &one, 1) == 1);
    TEST_CHECK(one.cursor == 22);
    // The view went with it.
    const blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[frame.rows_count - 1U].line == 12);
    TEST_CHECK(blk_echoes_go(self.echoes, 2) == BLK_OK); // Any number but zero is yes.
    TEST_CHECK(blk_editor_selections(self.world.editor, &one, 1) == 1);
    TEST_CHECK(one.cursor == 8);
    marked_close(&self);
}

// Goes four times from a place, and answers where the cursor was each time.
static void goes_by(uint64_t from, uint32_t is_back, const blk_echo *given, uint32_t count,
    const uint64_t *expected) {
    static marked self;
    marked_open(&self, "abcdef", 1);
    TEST_CHECK(blk_echoes_give(self.echoes, given, count) == BLK_OK);
    view_world_cursor(&self.world, from);
    for (uint32_t step = 0; step < 4; step += 1) {
        TEST_CHECK(blk_echoes_go(self.echoes, is_back) == BLK_OK);
        blk_selection one;
        TEST_CHECK(blk_editor_selections(self.world.editor, &one, 1) == 1);
        TEST_CHECK(one.cursor == expected[step]);
    }
    marked_close(&self);
}

static void going_through_the_ones_that_touch(void) {
    const blk_echo next_to[] = {{.range = {0, 1}}, {.range = {1, 2}}, {.range = {2, 3}}};
    goes_by(0, 0, next_to, 3, (const uint64_t[]){1, 2, 0, 1});
    goes_by(1, 1, next_to, 3, (const uint64_t[]){0, 2, 1, 0});
    // One over the start of the next ones.
    const blk_echo over[] = {{.range = {0, 2}}, {.range = {1, 3}}, {.range = {2, 6}}};
    goes_by(0, 0, over, 3, (const uint64_t[]){1, 2, 0, 1});
    goes_by(2, 1, over, 3, (const uint64_t[]){1, 0, 2, 1});
    // From the inside or the end of one, that one is where the cursor is.
    goes_by(3, 0, next_to, 3, (const uint64_t[]){0, 1, 2, 0});
    goes_by(3, 1, next_to, 3, (const uint64_t[]){1, 0, 2, 1});
}

// Any marks, one over another or with the same start: each step goes to the next place where one
// starts, or the one before, and nobody stays out.
static void going_through_any_marks(void) {
    static marked self;
    marked_open(&self, "abcdefghij", 1);
    test_random random = {.state = 489};
    for (uint32_t round = 0; round < 300; round += 1) {
        blk_echo given[6];
        const uint32_t count = 1U + test_random_next(&random) % 6U;
        blk_range last = {.start = 0, .end = 0};
        uint32_t starts = 0; // A bit for each place where one starts.
        for (uint32_t index = 0; index < count; index += 1) {
            last.start += test_random_next(&random) % 3U;
            if (last.start > 10) last.start = 10;
            if (last.end < last.start) last.end = last.start;
            last.end += test_random_next(&random) % 3U;
            if (last.end > 10) last.end = 10;
            given[index] = (blk_echo){.range = last};
            starts |= 1U << (uint32_t)last.start;
        }
        TEST_CHECK(blk_echoes_give(self.echoes, given, count) == BLK_OK);
        const uint32_t is_back = round % 2U;
        view_world_cursor(&self.world, last.start);
        uint32_t place = (uint32_t)last.start;
        for (uint32_t step = 0; step < 8; step += 1) {
            do {
                place = (place + (is_back != 0 ? 10U : 1U)) % 11U;
            } while (((starts >> place) & 1U) == 0);
            TEST_CHECK(blk_echoes_go(self.echoes, is_back) == BLK_OK);
            blk_selection one;
            TEST_CHECK(blk_editor_selections(self.world.editor, &one, 1) == 1);
            TEST_CHECK(one.cursor == place);
        }
    }
    marked_close(&self);
}

static void the_ones_of_a_server_have_kinds(void) {
    static marked self;
    marked_open(&self, "a = \xC3\xB1 + a", 1);
    const blk_echo given[] = {{.range = {.start = 0, .end = 1}, .kind = BLK_ECHO_WRITE},
        {.range = {.start = 9, .end = 10}, .kind = BLK_ECHO_READ}};
    TEST_CHECK(blk_echoes_give(self.echoes, given, 2) == BLK_OK);
    TEST_CHECK(row_looks(&self, 0, LOOK_WRITE) == 1);
    TEST_CHECK(row_looks(&self, 0, LOOK_READ) == 1);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 0);
    // Bad ones change nothing.
    const blk_echo bad[] = {{.range = {.start = 5, .end = 6}}, {.range = {.start = 9, .end = 11}},
        {.range = {.start = 3, .end = 2}}, {.range = {.start = UINT64_MAX - 1U, .end = UINT64_MAX}},
        {.range = {.start = 0, .end = 1}, .kind = BLK_ECHO_KINDS},
        {.range = {.start = 0, .end = 1}, .reserved = 1}};
    for (uint32_t index = 0; index < sizeof(bad) / sizeof(bad[0]); index += 1) {
        const blk_result expected = index < 4 ? BLK_INVALID : BLK_UNSUPPORTED;
        TEST_CHECK(blk_echoes_give(self.echoes, &bad[index], 1) == expected);
        TEST_CHECK(blk_echoes_find(self.echoes, 0, 10, NULL, 0) == 2);
    }
    static const blk_echo many[9] = {{.kind = 0}};
    TEST_CHECK(blk_echoes_give(self.echoes, many, 9) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_echoes_give(self.echoes, NULL, 0) == BLK_OK);
    TEST_CHECK(blk_echoes_find(self.echoes, 0, 10, NULL, 0) == 0);
    marked_close(&self);
}

static void what_is_asked_is_checked(void) {
    static marked self;
    marked_open(&self, "a", 0);
    blk_echoes *other = NULL;
    blk_echoes_options options = marked_options(&self);
    options.size -= 1;
    TEST_CHECK(blk_echoes_create(&options, &other) == BLK_INVALID);
    options = marked_options(&self);
    options.looks[1].paint = BLK_PAINT_GLYPH;
    TEST_CHECK(blk_echoes_create(&options, &other) == BLK_INVALID);
    options = marked_options(&self);
    options.allocator.release = NULL;
    TEST_CHECK(blk_echoes_create(&options, &other) == BLK_INVALID);
    options = marked_options(&self);
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_echoes_create(&options, &other) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    TEST_CHECK(blk_echoes_of_selection(self.echoes, 2, 0) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_view_echoes_set(self.world.view, 2, self.echoes) == BLK_UNSUPPORTED);
    // Closed ones paint nothing.
    blk_echoes_close(self.echoes);
    blk_echoes_close(self.echoes);
    blk_echoes_clear(self.echoes);
    TEST_CHECK(blk_echoes_step(self.echoes, 0) == 1);
    TEST_CHECK(blk_echoes_go(self.echoes, 0) == BLK_INVALID);
    TEST_CHECK(blk_echoes_give(self.echoes, NULL, 0) == BLK_INVALID);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 0);
    marked_close(&self);
}

// The old text of the separators can be released after others are set, also in the middle (#119).
static void the_separators_are_the_ones_of_now(void) {
    static marked self;
    char text[700] = "foo foo-bar foo";
    memset(&text[15], ' ', 600);
    marked_open(&self, text, 0);
    char *old = malloc(1);
    TEST_CHECK(old != NULL);
    *old = '-';
    blk_editor_settings settings = {.size = sizeof(settings),
        .word_separators = (const uint8_t *)old,
        .word_separators_bytes = 1};
    TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
    const blk_find find = {.size = sizeof(find), .fields = BLK_FIND_WHOLE_WORD, .is_whole_word = 1};
    TEST_CHECK(blk_editor_find_set(self.world.editor, &find) == BLK_OK);
    blk_editor_focus_set(self.world.editor, 0);
    marked_select(&self, 0, 3);
    TEST_CHECK(blk_echoes_of_selection(self.echoes, 0, 200) == BLK_OK);
    marked_wait(&self);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 2);
    settings.word_separators = (const uint8_t *)".";
    TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
    free(old);
    TEST_CHECK(blk_echoes_of_selection(self.echoes, 0, 200) == BLK_OK);
    TEST_CHECK(blk_echoes_step(self.echoes, 1) == 0);
    marked_wait(&self);
    TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 1);
    marked_close(&self);
}

// The next ones may be in the memory of the ones before, also in the middle (#465).
static void the_separators_change_in_the_same_place(void) {
    for (uint32_t is_running = 0; is_running < 2; is_running += 1) {
        static marked self;
        char text[700] = "foo foo-bar foo";
        memset(&text[15], ' ', 600);
        marked_open(&self, text, 0);
        uint8_t separator = '-';
        const blk_editor_settings none = {.size = sizeof(none)};
        const blk_editor_settings settings = {
            .size = sizeof(settings), .word_separators = &separator, .word_separators_bytes = 1};
        TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
        const blk_find find = {
            .size = sizeof(find), .fields = BLK_FIND_WHOLE_WORD, .is_whole_word = 1};
        TEST_CHECK(blk_editor_find_set(self.world.editor, &find) == BLK_OK);
        blk_editor_focus_set(self.world.editor, 0);
        marked_select(&self, 0, 3);
        TEST_CHECK(blk_echoes_of_selection(self.echoes, 0, 200) == BLK_OK);
        if (is_running == 1) TEST_CHECK(blk_echoes_step(self.echoes, 1) == 0);
        if (is_running == 0) marked_wait(&self);
        TEST_CHECK(blk_editor_settings_set(self.world.editor, &none) == BLK_OK);
        separator = '.';
        TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
        if (is_running == 0) {
            TEST_CHECK(blk_echoes_of_selection(self.echoes, 0, 200) == BLK_OK);
        }
        marked_wait(&self);
        TEST_CHECK(row_looks(&self, 0, LOOK_TEXT) == 1);
        marked_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_view_paints_what_is_equal_to_the_selection),
        TEST_CASE(the_word_and_going_to_another),
        TEST_CASE(going_through_the_ones_that_touch),
        TEST_CASE(going_through_any_marks),
        TEST_CASE(the_ones_of_a_server_have_kinds),
        TEST_CASE(what_is_asked_is_checked),
        TEST_CASE(the_separators_are_the_ones_of_now),
        TEST_CASE(the_separators_change_in_the_same_place),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
