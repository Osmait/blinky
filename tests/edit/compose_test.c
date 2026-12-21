#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LETTERS_MAX 64U
#define TEXT_MAX 512U

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(world *self, const char *chars, bool is_overtyping) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, chars, 4096);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 32,
        .text_bytes_max = 512,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 256,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .is_overtyping = is_overtyping}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static void world_at(world *self, uint32_t line, uint32_t column) {
    const bk_selection selection = {
        .anchor = {.line = {line}, .column = column}, .place = {.line = {line}, .column = column}};
    (void)bk_editor_select(&self->editor, &selection, 1);
}

static void world_compose(
    world *self, const char *text, uint32_t before, uint32_t after, int32_t moved) {
    const bk_do command = {.kind = BK_DO_COMPOSE,
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text),
        .units_before = before,
        .units_after = after,
        .units_moved = moved};
    (void)bk_editor_do(&self->editor, &command);
}

static void world_mark(world *self, bk_do_kind kind, bool is_keyboard) {
    const bk_do command = {.kind = kind, .is_keyboard = is_keyboard};
    (void)bk_editor_do(&self->editor, &command);
}

static void world_check(world *self, const char *expected, uint32_t line, uint32_t column) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
    const bk_selection got = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(bk_selection_is_empty(&got));
    TEST_CHECK(got.place.line.at == line);
    TEST_CHECK(got.place.column == column);
}

// The model: one line of letters, one or two units of UTF-16 each --------------------------------

static const char *const letters[] = {"a", "\xc3\xb1", "\xf0\x9f\x98\x80"}; // a, ñ and an emoji.

typedef struct model {
    uint32_t letters[LETTERS_MAX]; // An index in `letters`.
    uint32_t count;
} model;

static uint32_t model_units(uint32_t letter) {
    return letter == 2U ? 2U : 1U;
}

static uint32_t model_units_before(const model *self, uint32_t index) {
    uint32_t units = 0;
    for (uint32_t at = 0; at < index; at += 1) units += model_units(self->letters[at]);
    return units;
}

static uint32_t model_bytes_before(const model *self, uint32_t index) {
    uint32_t bytes = 0;
    for (uint32_t at = 0; at < index; at += 1) {
        bytes += (uint32_t)strlen(letters[self->letters[at]]);
    }
    return bytes;
}

// The letter that starts at a unit, or the one that has it inside, and then the one after it if
// `is_after`.
static uint32_t model_letter_at(const model *self, int64_t unit, bool is_after) {
    if (unit <= 0) return 0;
    uint32_t units = 0;
    for (uint32_t at = 0; at < self->count; at += 1) {
        if ((int64_t)units == unit) return at;
        units += model_units(self->letters[at]);
        if ((int64_t)units > unit) return is_after ? at + 1U : at;
    }
    return self->count;
}

static void model_text(const model *self, const char *before, const char *after, char *text) {
    (void)memcpy(text, before, strlen(before) + 1U);
    for (uint32_t at = 0; at < self->count; at += 1) {
        (void)memcpy(&text[strlen(text)], letters[self->letters[at]],
            strlen(letters[self->letters[at]]) + 1U);
    }
    (void)memcpy(&text[strlen(text)], after, strlen(after) + 1U);
}

// `compositionType` at the letter `cursor`: a range widened to whole letters takes the text, and
// the cursor ends `moved` units from its end, before a letter that it would be inside of. An edit
// that changes nothing is no edit, and its cursor stays, unless nothing at all was asked.
static uint32_t model_compose(model *self, uint32_t cursor, const model *with, uint32_t before,
    uint32_t after, int32_t moved) {
    const int64_t at = model_units_before(self, cursor);
    const uint32_t start = model_letter_at(self, at - (int64_t)before, false);
    const uint32_t end = model_letter_at(self, at + (int64_t)after, true);
    const bool is_asked = with->count > 0 || before > 0 || after > 0;
    if (start == end && with->count == 0 && is_asked) return cursor;
    TEST_CHECK(self->count - (end - start) + with->count <= LETTERS_MAX);
    uint32_t rest[LETTERS_MAX];
    const uint32_t rest_count = self->count - end;
    (void)memcpy(rest, &self->letters[end], sizeof(uint32_t) * rest_count);
    (void)memcpy(&self->letters[start], with->letters, sizeof(uint32_t) * with->count);
    (void)memcpy(&self->letters[start + with->count], rest, sizeof(uint32_t) * rest_count);
    self->count = start + with->count + rest_count;
    const int64_t place = model_units_before(self, start + with->count) + (int64_t)moved;
    return model_letter_at(self, place, false);
}

static void model_random(model *self, test_random *random, uint32_t count_max) {
    self->count = test_random_next(random) % (count_max + 1U);
    for (uint32_t at = 0; at < self->count; at += 1) {
        self->letters[at] = test_random_next(random) % 3U;
    }
}

// Random texts composed on the middle line, with random units before and after, and random places
// for the cursor, against the model.
static void compositions_go_as_the_model_says(void) {
    test_random random = {.state = 5};
    for (uint32_t round = 0; round < 3000U; round += 1) {
        model self;
        model_random(&self, &random, 8);
        uint32_t cursor = test_random_next(&random) % (self.count + 1U);
        static char text[TEXT_MAX];
        model_text(&self, "zz\n", "\nyy", text);
        world wide;
        world_open(&wide, text, false);
        world_at(&wide, 1, model_bytes_before(&self, cursor));
        world_mark(&wide, BK_DO_COMPOSE_START, true);
        const uint32_t steps = 1U + test_random_next(&random) % 4U;
        for (uint32_t step = 0; step < steps; step += 1) {
            model with;
            model_random(&with, &random, 3);
            static char typed[TEXT_MAX];
            model_text(&with, "", "", typed);
            const uint32_t before = test_random_next(&random) % 6U;
            const uint32_t after = test_random_next(&random) % 6U;
            const int32_t moved = (int32_t)(test_random_next(&random) % 13U) - 6;
            cursor = model_compose(&self, cursor, &with, before, after, moved);
            world_compose(&wide, typed, before, after, moved);
            model_text(&self, "zz\n", "\nyy", text);
            world_check(&wide, text, 1, model_bytes_before(&self, cursor));
        }
        // Not from the keyboard, the end changes nothing.
        world_mark(&wide, BK_DO_COMPOSE_END, false);
        world_check(&wide, text, 1, model_bytes_before(&self, cursor));
        world_close(&wide);
    }
}

// In overtype, what came at the end takes the place of as many units after it.
static void overtype_takes_the_place_at_the_end(void) {
    world self;
    world_open(&self, "abcdef\ngh", true);
    world_at(&self, 0, 1);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "x", 0, 0, 0);
    world_compose(&self, "xy", 1, 0, 0);
    world_check(&self, "axybcdef\ngh", 0, 3);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "axydef\ngh", 0, 3);
    // Not past the end of the line.
    world_at(&self, 1, 1);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "\xf0\x9f\x98\x80", 0, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "axydef\ng\xf0\x9f\x98\x80", 1, 5);
    // From elsewhere than the keyboard, nothing.
    world_at(&self, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "q", 0, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_END, false);
    world_check(&self, "qaxydef\ng\xf0\x9f\x98\x80", 0, 1);
    world_close(&self);
}

// While a composition goes on, a typed letter takes no place in overtype, and Enter is a letter.
static void typing_in_a_composition_is_plain(void) {
    world self;
    world_open(&self, "    ab", true);
    world_at(&self, 0, 5);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    const bk_do enter = {
        .kind = BK_DO_TYPE, .text = (const uint8_t *)"\n", .text_bytes = 1, .is_keyboard = true};
    (void)bk_editor_do(&self.editor, &enter);
    world_check(&self, "    a\nb", 1, 0);
    world_mark(&self, BK_DO_COMPOSE_END, false);
    // After it, overtype again.
    const bk_do letter = {
        .kind = BK_DO_TYPE, .text = (const uint8_t *)"z", .text_bytes = 1, .is_keyboard = true};
    (void)bk_editor_do(&self.editor, &letter);
    world_check(&self, "    a\nz", 1, 1);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(compositions_go_as_the_model_says),
        TEST_CASE(overtype_takes_the_place_at_the_end),
        TEST_CASE(typing_in_a_composition_is_plain),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
