#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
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

static void world_type(world *self, const char *text) {
    const bk_do command = {.kind = BK_DO_TYPE,
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text),
        .is_keyboard = true};
    (void)bk_editor_do(&self->editor, &command);
}

static void world_carets(world *self, const uint32_t *columns, uint32_t count) {
    bk_selection carets[4];
    TEST_CHECK(count <= 4U);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_spot spot = {.line = {0}, .column = columns[index]};
        carets[index] = (bk_selection){.anchor = spot, .place = spot};
    }
    (void)bk_editor_select(&self->editor, carets, count);
}

static void world_carets_check(
    world *self, const char *expected, const uint32_t *columns, uint32_t count) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
    TEST_CHECK(self->editor.cursors.count == count);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_selection got = bk_cursor_selection(&self->editor.cursors.cursors[index]);
        TEST_CHECK(bk_selection_is_empty(&got));
        TEST_CHECK(got.place.column == columns[index]);
    }
}

// What the composition did not write is not deleted when it ends: nothing was composed, and the
// cursor or the text moved.
static void an_empty_composition_deletes_nothing(void) {
    world self;
    world_open(&self, "abcdefghij", true);
    world_at(&self, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_at(&self, 0, 3);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "abcdefghij", 0, 3);
    world_at(&self, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    app_edit(self.document, 0, 0, "NEW");
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "NEWabcdefghij", 0, 3);
    // What is selected did not come from it, also when something else was asked of it.
    for (uint32_t steps = 0; steps < 2U; steps += 1) {
        const bk_selection selected = {.anchor = {{0}, 0}, .place = {{0}, 3}};
        (void)bk_editor_select(&self.editor, &selected, 1);
        world_mark(&self, BK_DO_COMPOSE_START, true);
        if (steps > 0) world_compose(&self, "x", 0, 0, 0);
        world_mark(&self, BK_DO_COMPOSE_END, true);
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, "NEWabcdefghij");
    }
    world_close(&self);
}

// The same after something was composed. What came after a move that came first counts alone.
static void a_composition_that_was_interrupted_deletes_nothing_else(void) {
    world self;
    world_open(&self, "abcdefghij", true);
    world_at(&self, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "x", 0, 0, 0);
    world_at(&self, 0, 4);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "xabcdefghij", 0, 4);
    world_at(&self, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "y", 0, 0, 0);
    app_edit(self.document, 0, 0, "NEW");
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "NEWyxabcdefghij", 0, 4);
    world_at(&self, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_at(&self, 0, 5);
    world_compose(&self, "z", 0, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "NEWyxzbcdefghij", 0, 6);
    world_close(&self);
}

// Each cursor of a line takes the place of as much as it wrote, as when the letters are typed.
static void cursors_of_one_line_overtype_what_each_one_wrote(void) {
    static const uint32_t orders[][3] = {{0, 3, 6}, {6, 3, 0}, {3, 0, 6}};
    for (uint32_t order = 0; order < 3U; order += 1) {
        for (uint32_t count = 1; count <= 3U; count += 1) {
            world typed;
            world_open(&typed, "abcdefghij", true);
            world_carets(&typed, orders[order], count);
            world_type(&typed, "x");
            world self;
            world_open(&self, "abcdefghij", true);
            world_carets(&self, orders[order], count);
            world_mark(&self, BK_DO_COMPOSE_START, true);
            world_compose(&self, "k", 0, 0, 0);
            world_compose(&self, "x", 1, 0, 0);
            world_mark(&self, BK_DO_COMPOSE_END, true);
            char expected[TEXT_MAX];
            const bk_reader reader = bk_document_reader(typed.document);
            const uint64_t bytes = bk_reader_copy(
                &reader, (bk_byte){0}, (uint8_t *)expected, TEXT_MAX - 1U);
            expected[bytes] = '\0';
            uint32_t columns[3] = {0};
            for (uint32_t index = 0; index < count; index += 1) {
                columns[index] = typed.editor.cursors.cursors[index].place.column;
            }
            world_carets_check(&self, expected, columns, count);
            world_close(&self);
            world_close(&typed);
        }
    }
}

// What another cursor wrote is not in the place that one takes, and the end of the line stops it.
static void overtype_stops_at_what_another_cursor_wrote(void) {
    world self;
    world_open(&self, "abc", true);
    world_carets(&self, (const uint32_t[]){0, 1}, 2);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "xy", 0, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_carets_check(&self, "xyxy", (const uint32_t[]){2, 4}, 2);
    world_carets(&self, (const uint32_t[]){4, 0}, 2);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "zw", 0, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_carets_check(&self, "zwxyzw", (const uint32_t[]){6, 2}, 2);
    world_close(&self);
}

// The model of several cursors in one line -------------------------------------------------------

#define CARETS_MAX 4U

// A line cut where the cursors are, and what each one wrote there.
typedef struct carets_model {
    model line;
    uint32_t at[CARETS_MAX]; // Letters of the line before each cursor, in the order of the text.
    uint32_t count;
    model wrote; // The same for all of them.
} carets_model;

static void carets_random(carets_model *self, test_random *random) {
    self->count = 0;
    const uint32_t wanted = 1U + test_random_next(random) % CARETS_MAX;
    for (uint32_t at = 0; at <= self->line.count && self->count < wanted; at += 1) {
        const uint32_t rest = self->line.count + 1U - at;
        if (test_random_next(random) % rest >= wanted - self->count) continue;
        self->at[self->count] = at;
        self->count += 1;
    }
    TEST_CHECK(self->count > 0);
}

// The text now, and where each cursor is. With `is_over`, what each one wrote took the place of
// the letters after it that are as many units, up to the next cursor.
static void carets_text(const carets_model *self, bool is_over, char *text, uint32_t *columns) {
    model all = {.count = 0};
    uint32_t next = 0;
    uint32_t over = 0;
    for (uint32_t at = 0; at <= self->line.count; at += 1) {
        if (next < self->count && self->at[next] == at) {
            (void)memcpy(
                &all.letters[all.count], self->wrote.letters, sizeof(uint32_t) * self->wrote.count);
            all.count += self->wrote.count;
            columns[next] = 2U + model_bytes_before(&all, all.count);
            over = is_over ? model_units_before(&self->wrote, self->wrote.count) : 0U;
            next += 1;
        }
        if (at == self->line.count) break;
        const uint32_t units = model_units(self->line.letters[at]);
        if (over == 0) {
            all.letters[all.count] = self->line.letters[at];
            all.count += 1;
        }
        over = over > units ? over - units : 0U;
    }
    TEST_CHECK(all.count <= LETTERS_MAX);
    model_text(&all, "zz", "\nyy", text);
}

static void carets_check(world *wide, const carets_model *self, bool is_over, bool is_back) {
    static char text[TEXT_MAX];
    uint32_t columns[CARETS_MAX] = {0};
    carets_text(self, is_over, text, columns);
    uint32_t expected[CARETS_MAX];
    for (uint32_t index = 0; index < self->count; index += 1) {
        expected[index] = columns[is_back ? self->count - 1U - index : index];
    }
    world_carets_check(wide, text, expected, self->count);
}

static void carets_set(world *wide, const carets_model *self, bool is_back) {
    static char text[TEXT_MAX];
    uint32_t columns[CARETS_MAX] = {0};
    carets_text(self, false, text, columns);
    uint32_t wanted[CARETS_MAX];
    for (uint32_t index = 0; index < self->count; index += 1) {
        wanted[index] = columns[is_back ? self->count - 1U - index : index];
    }
    world_carets(wide, wanted, self->count);
}

// Compositions at several cursors of a line, in overtype, where the cursors or the text may move
// before the first letter. Each step writes all of it again, as an input method does.
static void cursors_overtype_as_the_model_says(void) {
    test_random random = {.state = 11};
    for (uint32_t round = 0; round < 3000U; round += 1) {
        carets_model self = {.count = 0};
        model_random(&self.line, &random, 9);
        carets_random(&self, &random);
        const bool is_back = test_random_next(&random) % 2U == 0;
        static char text[TEXT_MAX];
        model_text(&self.line, "zz", "\nyy", text);
        world wide;
        world_open(&wide, text, true);
        carets_set(&wide, &self, is_back);
        world_mark(&wide, BK_DO_COMPOSE_START, true);
        const uint32_t before = test_random_next(&random) % 4U;
        if (before == 1U) {
            carets_random(&self, &random);
            carets_set(&wide, &self, is_back);
        }
        if (before == 2U) app_edit(wide.document, 0, 0, "q\n");
        if (before == 2U) app_edit(wide.document, 0, 2, "");
        const uint32_t steps = test_random_next(&random) % 4U;
        for (uint32_t step = 0; step < steps; step += 1) {
            const uint32_t units = model_units_before(&self.wrote, self.wrote.count);
            model_random(&self.wrote, &random, 3);
            static char typed[TEXT_MAX];
            model_text(&self.wrote, "", "", typed);
            world_compose(&wide, typed, units, 0, 0);
            carets_check(&wide, &self, false, is_back);
        }
        world_mark(&wide, BK_DO_COMPOSE_END, true);
        carets_check(&wide, &self, true, is_back);
        // It ended, so another end does nothing.
        world_mark(&wide, BK_DO_COMPOSE_END, true);
        carets_check(&wide, &self, true, is_back);
        world_close(&wide);
    }
}

// Something else wrote in the line or moved the cursors after the first letter: the end leaves the
// text as it is, whatever that was.
static void an_interruption_deletes_nothing(void) {
    test_random random = {.state = 17};
    for (uint32_t round = 0; round < 2000U; round += 1) {
        carets_model self = {.count = 0};
        model_random(&self.line, &random, 9);
        carets_random(&self, &random);
        static char text[TEXT_MAX];
        model_text(&self.line, "zz", "\nyy", text);
        world wide;
        world_open(&wide, text, true);
        carets_set(&wide, &self, false);
        world_mark(&wide, BK_DO_COMPOSE_START, true);
        world_compose(&wide, "k", 0, 0, 0);
        const uint32_t kind = test_random_next(&random) % 4U;
        if (kind == 0) world_at(&wide, 0, test_random_next(&random) % 2U);
        if (kind == 1) app_edit(wide.document, 0, 0, "NEW");
        if (kind == 2) app_edit(wide.document, 0, 1, "");
        if (kind == 3) app_edit(wide.document, 1, 1, "\n");
        if (test_random_next(&random) % 2U == 0) world_compose(&wide, "m", 1, 0, 0);
        uint8_t was[TEXT_MAX];
        bk_reader reader = bk_document_reader(wide.document);
        const uint64_t bytes = bk_reader_copy(&reader, (bk_byte){0}, was, TEXT_MAX);
        world_mark(&wide, BK_DO_COMPOSE_END, true);
        uint8_t now[TEXT_MAX];
        reader = bk_document_reader(wide.document);
        TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, now, TEXT_MAX) == bytes);
        TEST_CHECK(memcmp(was, now, (size_t)bytes) == 0);
        world_close(&wide);
    }
}

static void world_read_only(world *self, bool is_read_only) {
    bk_editor_settings settings = self->editor.settings;
    settings.is_read_only = is_read_only;
    bk_editor_settings_set(&self->editor, &settings);
}

// The input method goes on while nobody may write, and what it says of itself counts.
static void a_composition_starts_and_ends_while_read_only(void) {
    world self;
    world_open(&self, "abcdef", true);
    world_at(&self, 0, 0);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_read_only(&self, true);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "abcdef", 0, 0);
    world_read_only(&self, false);
    world_type(&self, "X");
    world_check(&self, "Xbcdef", 0, 1);
    world_type(&self, "Y");
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "XYcdef", 0, 2);
    // With a letter that was composed: it ended, so it takes no place later.
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "z", 0, 0, 0);
    world_read_only(&self, true);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_read_only(&self, false);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "XYzcdef", 0, 3);
    // And one that starts then goes on.
    world_read_only(&self, true);
    world_mark(&self, BK_DO_COMPOSE_START, true);
    world_compose(&self, "k", 0, 0, 0);
    world_check(&self, "XYzcdef", 0, 3);
    world_read_only(&self, false);
    world_type(&self, "k");
    world_check(&self, "XYzkcdef", 0, 4);
    world_mark(&self, BK_DO_COMPOSE_END, true);
    world_check(&self, "XYzkdef", 0, 4);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(compositions_go_as_the_model_says),
        TEST_CASE(overtype_takes_the_place_at_the_end),
        TEST_CASE(typing_in_a_composition_is_plain),
        TEST_CASE(an_empty_composition_deletes_nothing),
        TEST_CASE(a_composition_that_was_interrupted_deletes_nothing_else),
        TEST_CASE(cursors_of_one_line_overtype_what_each_one_wrote),
        TEST_CASE(overtype_stops_at_what_another_cursor_wrote),
        TEST_CASE(cursors_overtype_as_the_model_says),
        TEST_CASE(an_interruption_deletes_nothing),
        TEST_CASE(a_composition_starts_and_ends_while_read_only),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
