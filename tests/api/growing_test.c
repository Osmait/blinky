// Growing and shrinking the selections, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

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
    TEST_CHECK(blk_editor_growing_set(world.editor, growing, 4) == BLK_UNSUPPORTED);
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

typedef struct colours_world {
    view_world world;
    blk_languages *languages;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_growing *growing;
} colours_world;

static void colours_open(colours_world *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_allocator allocator = app_allocator(&self->world.memory);
    const blk_grammar *grammar = blk_grammar_typescript();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .allocator = allocator,
        .languages = self->languages,
        .document = self->world.document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = allocator,
        .document = self->world.document,
        .colours = self->colours};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    blk_editor *editor = self->world.editor;
    TEST_CHECK(blk_editor_language_set(editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor, self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(editor, self->brackets) == BLK_OK);
    TEST_CHECK(blk_growing_create(&allocator, WORLD_CURSORS_MAX, &self->growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(editor, self->growing, 0) == BLK_OK);
}

static void colours_close(colours_world *self) {
    blk_editor *editor = self->world.editor;
    TEST_CHECK(blk_editor_growing_set(editor, NULL, 0) == BLK_OK);
    blk_growing_destroy(self->growing);
    TEST_CHECK(blk_editor_brackets_set(editor, NULL) == BLK_OK);
    blk_document_brackets_destroy(self->brackets);
    TEST_CHECK(blk_editor_colours_set(editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_editor_language_set(editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self->languages);
    view_world_close(&self->world);
}

// The brackets were not in a string until the colours came, so there are fewer ranges than steps
// (#92).
static void ranges_change(uint32_t kind, uint32_t way) {
    static colours_world self;
    const char *text = "x = `\n((((a))))\n`;";
    colours_open(&self, text);
    view_world_cursor(&self.world, 10);
    for (uint32_t step = 0; step < 5U; step += 1) {
        TEST_CHECK(view_world_run(&self.world, BLK_DO_GROW, NULL) == BLK_OK);
    }
    selection_is(&self.world, 6, 15);
    blk_editor *editor = self.world.editor;
    if (way == 0) {
        while (blk_document_colours_run(self.colours, 100) == 0) continue;
    } else if (way == 1) {
        TEST_CHECK(blk_editor_language_set(editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    } else {
        TEST_CHECK(blk_editor_brackets_set(editor, NULL) == BLK_OK);
    }
    TEST_CHECK(view_world_run(&self.world, kind, NULL) == BLK_OK);
    if (kind == BLK_DO_GROW) selection_is(&self.world, 0, strlen(text));
    TEST_CHECK(view_world_run(&self.world, BLK_DO_SHRINK, NULL) == BLK_OK);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_GROW, NULL) == BLK_OK);
    colours_close(&self);
}

static void the_ranges_change_between_two_steps(void) {
    for (uint32_t way = 0; way < 3U; way += 1) {
        ranges_change(BLK_DO_GROW, way);
        ranges_change(BLK_DO_SHRINK, way);
    }
}

// One is enough for all the editors, and what it remembers is of one text (#92).
static void of_another_text(void) {
    static view_world one;
    static view_world other;
    view_world_open(&one, "aa\nlong line here word\nzz", NULL);
    view_world_open(&other, "aa\nb\nzz", NULL);
    const blk_allocator allocator = app_allocator(&one.memory);
    blk_growing *growing = NULL;
    TEST_CHECK(blk_growing_create(&allocator, WORLD_CURSORS_MAX, &growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(one.editor, growing, 0) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(other.editor, growing, 0) == BLK_OK);
    view_world_cursor(&one, 21);
    for (uint32_t step = 0; step < 3U; step += 1) {
        TEST_CHECK(view_world_run(&one, BLK_DO_GROW, NULL) == BLK_OK);
    }
    selection_is(&one, 0, 25);
    const blk_selection all = {.anchor = 0, .cursor = 7};
    TEST_CHECK(blk_editor_select(other.editor, &all, 1, NULL) == BLK_OK);
    (void)view_world_run(&other, BLK_DO_SHRINK, NULL);
    selection_is(&other, 0, 7);
    TEST_CHECK(blk_editor_growing_set(one.editor, NULL, 0) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(other.editor, NULL, 0) == BLK_OK);
    blk_growing_destroy(growing);
    view_world_close(&other);
    view_world_close(&one);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_grows_and_goes_back),
        TEST_CASE(what_is_asked_is_checked),
        TEST_CASE(the_ranges_change_between_two_steps),
        TEST_CASE(of_another_text),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
