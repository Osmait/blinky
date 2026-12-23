#include "features/echoes.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "edit/occurrences.h"
#include "edit/reveals.h"
#include "test.h"
#include "text/search.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct marks {
    editor_world world;
    bk_echoes echoes;
} marks;

static const bk_echoes_options usual = {.units_max = 200};

static marks *marks_open(const char *text, uint32_t matches_max) {
    static marks self;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 16U];
    editor_world_open(&self.world, text, 8, 256);
    bk_editor_focus(&self.world.editor, true);
    bk_editor_text_focus(&self.world.editor, true);
    bk_memory_allow(memory, sizeof(memory)); // The one before left it closed.
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_echoes_limits limits = {.text_bytes_max = 16, .matches_max = matches_max};
    self.echoes = bk_echoes_create(&arena, &limits);
    TEST_CHECK(bk_echoes_open(&self.echoes, &self.world.editor) == BK_OK);
    return &self;
}

static void marks_close(marks *self) {
    bk_echoes_close(&self->echoes);
    editor_world_close(&self->world);
}

static void marks_wait(marks *self) {
    uint32_t calls = 0;
    while (bk_echoes_step(&self->echoes, 4)) {
        calls += 1;
        TEST_CHECK(calls < 10000);
    }
}

// The marks of a part of the text, from their bytes: two for each one.
static void part_is(marks *self, bk_match part, const uint32_t *bytes, uint32_t count) {
    bk_echoes_walk walk = bk_echoes_walk_open(&self->echoes, part);
    bk_echo echo;
    for (uint32_t index = 0; index < count; index += 2U) {
        TEST_CHECK(bk_echoes_walk_next(&walk, &echo));
        TEST_CHECK(echo.match.start.at == bytes[index]);
        TEST_CHECK(echo.match.end.at == bytes[index + 1U]);
    }
    TEST_CHECK(!bk_echoes_walk_next(&walk, &echo));
}

static void marks_are(marks *self, const uint32_t *bytes, uint32_t count) {
    part_is(self, (bk_match){.end = {EDITOR_WORLD_TEXT}}, bytes, count);
}

static void find_is(marks *self, const char *text, bool is_matching_case, bool is_regex) {
    const bk_find_change change = {.fields = BK_FIND_ALL,
        .text = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)},
        .is_revealed = true,
        .is_regex = is_regex,
        .is_whole_word = is_regex,
        .is_matching_case = is_matching_case};
    TEST_CHECK(bk_editor_find(&self->world.editor, &change) == BK_OK);
}

static void look(marks *self) {
    TEST_CHECK(bk_echoes_of_selection(&self->echoes, &usual) == BK_OK);
    marks_wait(self);
}

static const char foos[] = "foo\nFOO\nfooBar\nFOOBar";
static const uint32_t foos_any[] = {4, 7, 8, 11, 15, 18};
static const uint32_t foos_case[] = {8, 11};

// `selection highlighting uses match case`, and `refreshes on case-only configuration changes`.
static void the_case_of_the_selection(void) {
    marks *self = marks_open(foos, 16);
    self->world.editor.settings.match_mode = BK_MATCH_ANY_CASE;
    find_is(self, "f.*", true, true);
    editor_world_select(&self->world, 0, 0, 0, 3);
    look(self);
    marks_are(self, foos_any, 6);
    self->world.editor.settings.match_mode = BK_MATCH_CASE;
    find_is(self, "f.*", false, true);
    look(self);
    marks_are(self, foos_case, 2);
    self->world.editor.settings.match_mode = BK_MATCH_ANY_CASE;
    look(self);
    marks_are(self, foos_any, 6);
    marks_close(self);
}

// `only suppress duplicate Find highlights with the same matching rules`.
static void what_find_marks_already(void) {
    marks *self = marks_open(foos, 16);
    editor_world_select(&self->world, 0, 0, 0, 3);
    self->world.editor.settings.match_mode = BK_MATCH_ANY_CASE;
    find_is(self, "Foo", false, false);
    look(self);
    marks_are(self, NULL, 0);
    find_is(self, "foo", true, false);
    look(self);
    marks_are(self, foos_any, 6);
    self->world.editor.settings.match_mode = BK_MATCH_CASE;
    look(self);
    marks_are(self, NULL, 0);
    find_is(self, "foo", false, false);
    look(self);
    marks_are(self, foos_case, 2);
    marks_close(self);
}

static void what_is_not_marked(void) {
    marks *self = marks_open("ab  ab\nab\nabcdefghijklmnopqrstu ab", 16);
    static const uint32_t shown[] = {4, 6, 7, 9, 10, 12, 32, 34};
    editor_world_select(&self->world, 0, 0, 0, 2);
    look(self);
    marks_are(self, shown, 8);
    editor_world_select(&self->world, 0, 1, 0, 1); // Nothing is selected.
    look(self);
    marks_are(self, NULL, 0);
    editor_world_select(&self->world, 0, 2, 0, 3); // Blanks.
    look(self);
    marks_are(self, NULL, 0);
    editor_world_select(&self->world, 0, 5, 1, 0); // Two lines.
    look(self);
    marks_are(self, NULL, 0);
    static const uint32_t lines[] = {8, 10};
    const bk_echoes_options options = {.units_max = 2, .has_lines = true};
    TEST_CHECK(bk_echoes_of_selection(&self->echoes, &options) == BK_OK);
    marks_wait(self);
    marks_are(self, lines, 2);
    editor_world_select(&self->world, 2, 0, 2, 3); // Too long for the option.
    TEST_CHECK(bk_echoes_of_selection(&self->echoes, &options) == BK_OK);
    marks_wait(self);
    marks_are(self, NULL, 0);
    editor_world_select(&self->world, 2, 0, 2, 20); // Too long for the room.
    TEST_CHECK(bk_echoes_of_selection(&self->echoes, &usual) == BK_LIMIT_REACHED);
    marks_are(self, NULL, 0);
    marks_close(self);
}

// The ones that are selected are not marked, nor the one that goes into the next selection.
static void some_selections(void) {
    marks *self = marks_open("aa aa aa aa", 16);
    const bk_selection two[] = {editor_world_range(0, 8, 0, 6), editor_world_range(0, 0, 0, 2)};
    TEST_CHECK(bk_editor_select(&self->world.editor, two, 2).result == BK_OK);
    look(self);
    static const uint32_t shown[] = {3, 5, 9, 11};
    marks_are(self, shown, 4);
    part_is(self, (bk_match){.start = {6}, .end = {8}}, NULL, 0);
    part_is(self, (bk_match){.start = {5}, .end = {8}}, shown, 2);
    const bk_selection other[] = {editor_world_range(0, 0, 0, 2), editor_world_range(0, 4, 0, 6)};
    TEST_CHECK(bk_editor_select(&self->world.editor, other, 2).result == BK_OK);
    look(self); // They are not the same text.
    marks_are(self, NULL, 0);
    editor_world_select(&self->world, 0, 0, 0, 2);
    look(self);
    // Nobody looked again after this one, as Monaco waits after an edit.
    editor_world_select(&self->world, 0, 4, 0, 7);
    static const uint32_t rest[] = {0, 2, 6, 8, 9, 11};
    marks_are(self, rest, 6);
    marks_close(self);
}

static void they_follow_the_edits(void) {
    marks *self = marks_open("one one one", 16);
    editor_world_select(&self->world, 0, 0, 0, 3);
    look(self);
    static const uint32_t before[] = {4, 7, 8, 11};
    marks_are(self, before, 4);
    editor_world_select(&self->world, 0, 0, 0, 0);
    const bk_do type = {.kind = BK_DO_TYPE, .text = (const uint8_t *)"one ", .text_bytes = 4};
    TEST_CHECK(bk_editor_do(&self->world.editor, &type).result == BK_OK);
    editor_world_select(&self->world, 0, 0, 0, 3);
    static const uint32_t moved[] = {4, 7, 8, 11, 12, 15};
    marks_are(self, moved, 6); // The first one was hidden, and now it is not selected.
    TEST_CHECK(bk_echoes_of_selection(&self->echoes, &usual) == BK_OK);
    marks_are(self, moved, 6); // The old ones, until it ends.
    marks_wait(self);
    marks_are(self, moved, 6);
    marks_close(self);
}

static void only_the_first_ones(void) {
    marks *self = marks_open("a a a a a", 3);
    editor_world_select(&self->world, 0, 8, 0, 9);
    look(self);
    static const uint32_t shown[] = {0, 1, 2, 3, 4, 5};
    marks_are(self, shown, 6);
    marks_close(self);
}

static void the_word_at_the_cursor(void) {
    marks *self = marks_open("foo Foo foo_ foo.foo", 16);
    static const uint32_t shown[] = {0, 3, 13, 16, 17, 20};
    editor_world_select(&self->world, 0, 14, 0, 14);
    TEST_CHECK(bk_echoes_of_word(&self->echoes) == BK_OK);
    marks_wait(self);
    marks_are(self, shown, 6);
    // On one of them they stay, and the search does not start again.
    editor_world_select(&self->world, 0, 1, 0, 3);
    TEST_CHECK(bk_echoes_of_word(&self->echoes) == BK_OK);
    TEST_CHECK(!self->echoes.is_running);
    marks_are(self, shown, 6);
    static const uint32_t other[] = {4, 7};
    editor_world_select(&self->world, 0, 5, 0, 5);
    TEST_CHECK(bk_echoes_of_word(&self->echoes) == BK_OK);
    marks_wait(self);
    marks_are(self, other, 2);
    editor_world_select(&self->world, 0, 5, 0, 9); // More than a word.
    TEST_CHECK(bk_echoes_of_word(&self->echoes) == BK_OK);
    marks_are(self, NULL, 0);
    marks_close(self);
}

static void going_from_one_to_another(void) {
    marks *self = marks_open("foo bar foo foo", 16);
    bk_reveal reveal;
    TEST_CHECK(bk_echoes_go(&self->echoes, false, &reveal) == BK_NOTHING_TO_DO);
    editor_world_select(&self->world, 0, 1, 0, 1);
    TEST_CHECK(bk_echoes_of_word(&self->echoes) == BK_OK);
    marks_wait(self);
    static const uint32_t next[] = {8, 12, 0};
    for (uint32_t index = 0; index < 3U; index += 1) {
        TEST_CHECK(bk_echoes_go(&self->echoes, false, &reveal) == BK_OK);
        TEST_CHECK(reveal.range.place.column == next[index] + 3U);
        editor_world_check(&self->world, 0, editor_world_range(0, next[index], 0, next[index]));
    }
    TEST_CHECK(bk_echoes_go(&self->echoes, true, &reveal) == BK_OK);
    editor_world_check(&self->world, 0, editor_world_range(0, 12, 0, 12));
    editor_world_select(&self->world, 0, 5, 0, 5); // On none of them.
    TEST_CHECK(bk_echoes_go(&self->echoes, true, &reveal) == BK_OK);
    editor_world_check(&self->world, 0, editor_world_range(0, 8, 0, 8));
    marks_close(self);
}

static void the_ones_of_a_server(void) {
    marks *self = marks_open("a = \xC3\xB1 + a", 2);
    bk_echo echoes[] = {{.match = {.end = {1}}, .kind = BK_ECHO_WRITE},
        {.match = {.start = {9}, .end = {10}}, .kind = BK_ECHO_READ}};
    TEST_CHECK(bk_echoes_give(&self->echoes, echoes, 2) == BK_OK);
    bk_echoes_walk walk = bk_echoes_walk_open(&self->echoes, (bk_match){.end = {10}});
    bk_echo echo;
    TEST_CHECK(bk_echoes_walk_next(&walk, &echo));
    TEST_CHECK(echo.kind == BK_ECHO_WRITE);
    TEST_CHECK(bk_echoes_walk_next(&walk, &echo));
    TEST_CHECK(echo.kind == BK_ECHO_READ);
    TEST_CHECK(!bk_echoes_walk_next(&walk, &echo));
    // Bad ones change nothing.
    static const uint32_t bad[][2] = {{5, 6}, {9, 11}, {3, 2}};
    static const uint32_t shown[] = {0, 1, 9, 10};
    for (uint32_t index = 0; index < 3U; index += 1) {
        const bk_echo one = {.match = {.start = {bad[index][0]}, .end = {bad[index][1]}}};
        TEST_CHECK(bk_echoes_give(&self->echoes, &one, 1) == BK_INVALID);
        marks_are(self, shown, 4);
    }
    const bk_echo turned[] = {echoes[1], echoes[0]};
    TEST_CHECK(bk_echoes_give(&self->echoes, turned, 2) == BK_INVALID);
    TEST_CHECK(bk_echoes_give(&self->echoes, NULL, 0) == BK_OK);
    marks_are(self, NULL, 0);
    marks_close(self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_case_of_the_selection),
        TEST_CASE(what_find_marks_already),
        TEST_CASE(what_is_not_marked),
        TEST_CASE(some_selections),
        TEST_CASE(they_follow_the_edits),
        TEST_CASE(only_the_first_ones),
        TEST_CASE(the_word_at_the_cursor),
        TEST_CASE(going_from_one_to_another),
        TEST_CASE(the_ones_of_a_server),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
