// The settings that an object has now are the last ones that it took, and giving them again changes
// nothing. The model is the struct that was given.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct settings_world {
    view_world world;
    blk_document_indents *indents;
    blk_folds *folds;
    blk_picks *picks;
    blk_completion *completion;
    blk_formatting *formatting;
    blk_signatures *signatures;
    blk_growing *growing;
} settings_world;

static void world_open(settings_world *self, const char *text) {
    *self = (settings_world){.indents = NULL};
    view_world_open(&self->world, text, NULL);
    blk_editor *editor = self->world.editor;
    const blk_allocator allocator = app_allocator(&self->world.memory);
    const blk_document_indents_options indents = {
        .size = sizeof(indents), .allocator = allocator, .document = self->world.document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(editor, self->indents) == BLK_OK);
    const blk_folds_options folds = {
        .size = sizeof(folds), .limit = 70, .allocator = allocator, .editor = editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
    const blk_picks_options picks = {.size = sizeof(picks), .allocator = allocator};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    const blk_completion_options completion = {.size = sizeof(completion),
        .items_max = 16,
        .allocator = allocator,
        .editor = editor,
        .picks = self->picks};
    TEST_CHECK(blk_completion_create(&completion, &self->completion) == BLK_OK);
    const blk_formatting_options formatting = {.size = sizeof(formatting),
        .flags = BLK_FORMATTING_ON_TYPE,
        .allocator = allocator,
        .editor = editor};
    TEST_CHECK(blk_formatting_create(&formatting, &self->formatting) == BLK_OK);
    const blk_signatures_options signatures = {.size = sizeof(signatures),
        .flags = BLK_SIGNATURES_AUTOMATIC,
        .allocator = allocator,
        .editor = editor};
    TEST_CHECK(blk_signatures_create(&signatures, &self->signatures) == BLK_OK);
    TEST_CHECK(blk_growing_create(&allocator, WORLD_CURSORS_MAX, &self->growing) == BLK_OK);
}

static void world_close(settings_world *self) {
    TEST_CHECK(blk_editor_growing_set(self->world.editor, NULL, 0) == BLK_OK);
    blk_growing_destroy(self->growing);
    blk_signatures_destroy(self->signatures);
    blk_formatting_destroy(self->formatting);
    blk_completion_destroy(self->completion);
    blk_picks_destroy(self->picks);
    blk_folds_destroy(self->folds);
    blk_view_destroy(self->world.view);
    blk_editor_destroy(self->world.editor);
    blk_document_indents_destroy(self->indents);
    TEST_CHECK(blk_document_destroy(self->world.document) == BLK_OK);
    TEST_CHECK(self->world.memory.alive == 0);
}

static int32_t lines_compare(
    void *context, const uint8_t *a, uint64_t a_bytes, const uint8_t *b, uint64_t b_bytes) {
    (void)context;
    (void)a;
    (void)b;
    return a_bytes < b_bytes ? -1 : a_bytes > b_bytes;
}

static void the_ones_of_an_editor(void) {
    static settings_world self;
    world_open(&self, "a-b\n");
    blk_editor *editor = self.world.editor;
    // It was made without any: they are zero, as an app would give them.
    blk_editor_settings wanted = {.size = sizeof(wanted)};
    blk_editor_settings now = {.size = sizeof(now), .tab_size = 7};
    TEST_CHECK(blk_editor_settings_get(editor, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    static const uint8_t separators[] = "-+";
    wanted = (blk_editor_settings){.size = sizeof(wanted),
        .flags = BLK_SETTING_TABS | BLK_SETTING_TRIMS_ON_DELETE,
        .tab_size = 3,
        .cursors_limit = 9,
        .auto_indent = BLK_INDENT_KEEP,
        .close_quotes = BLK_CLOSE_NEVER,
        .multi_paste = BLK_PASTE_FULL,
        .match_mode = BLK_MATCH_ANY_CASE,
        .word_separators = separators,
        .word_separators_bytes = 2,
        .compare = lines_compare,
        .compare_context = &self};
    TEST_CHECK(blk_editor_settings_set(editor, &wanted) == BLK_OK);
    TEST_CHECK(blk_editor_settings_get(editor, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    // The ones that are refused are not there, and one is changed without knowing the others.
    now.tab_size = UINT32_MAX;
    TEST_CHECK(blk_editor_settings_set(editor, &now) == BLK_INVALID);
    TEST_CHECK(blk_editor_settings_get(editor, &now) == BLK_OK && now.tab_size == 3);
    now.tab_size = 5;
    wanted.tab_size = 5;
    TEST_CHECK(blk_editor_settings_set(editor, &now) == BLK_OK);
    TEST_CHECK(blk_editor_settings_get(editor, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    now.size = sizeof(now) + 64U; // Of a much later version.
    TEST_CHECK(blk_editor_settings_get(editor, &now) == BLK_UNSUPPORTED);
    now.size = 4;
    TEST_CHECK(blk_editor_settings_get(editor, &now) == BLK_INVALID);
    world_close(&self);
}

static void the_ones_of_a_view(void) {
    static settings_world self;
    world_open(&self, "one two\n");
    blk_view *view = self.world.view;
    blk_view_settings wanted = view_world_settings();
    blk_view_settings now = {.size = sizeof(now)};
    TEST_CHECK(blk_view_settings_get(view, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    wanted.width += 40;
    wanted.wrap = BLK_WRAP_ON;
    wanted.owner = 3;
    wanted.colour_lines = 12;
    TEST_CHECK(blk_view_settings_set(view, &wanted) == BLK_OK);
    TEST_CHECK(blk_view_settings_get(view, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    now.row_height = 0;
    TEST_CHECK(blk_view_settings_set(view, &now) == BLK_INVALID);
    TEST_CHECK(blk_view_settings_get(view, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    world_close(&self);
}

// The direction of the text is only for a view that may turn its rows.
static void the_direction_of_a_view(void) {
    static settings_world self;
    world_open(&self, "text");
    blk_view_settings now = {.size = sizeof(now)};
    TEST_CHECK(blk_view_settings_get(self.world.view, &now) == BLK_OK);
    TEST_CHECK(now.direction == BLK_DIRECTION_FROM_LEFT);
    blk_view *other = NULL;
    blk_view_options options = view_world_options(&self.world);
    blk_view_settings settings = view_world_settings();
    settings.direction = BLK_DIRECTION_BY_TEXT;
    options.settings = &settings;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_INVALID);
    options.bidi_bytes_max = 10000;
    blk_view_destroy(self.world.view); // An editor has only one.
    TEST_CHECK(blk_view_create(&options, &other) == BLK_OK);
    self.world.view = other;
    TEST_CHECK(blk_view_settings_get(other, &now) == BLK_OK);
    TEST_CHECK(now.direction == BLK_DIRECTION_BY_TEXT);
    now.direction = BLK_DIRECTION_FROM_RIGHT;
    TEST_CHECK(blk_view_settings_set(other, &now) == BLK_OK);
    TEST_CHECK(blk_view_settings_get(other, &now) == BLK_OK);
    TEST_CHECK(now.direction == BLK_DIRECTION_FROM_RIGHT);
    world_close(&self);
}

static uint32_t rows_of(blk_view *view) {
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(view, &info) == BLK_OK);
    return info.rows_count;
}

// The view has the letters and not their text, so it says that it keeps them.
static void the_letters_where_a_row_ends(void) {
    static settings_world self;
    world_open(&self, "aaaaaaaaaaaaxbbbbbbbbbbbbxcccccccccccc");
    blk_view *view = self.world.view;
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_ON;
    settings.flags = BLK_VIEW_KEEPS_BREAKS; // It has the usual ones, and it keeps them.
    TEST_CHECK(blk_view_settings_set(view, &settings) == BLK_OK);
    TEST_CHECK(rows_of(view) == 2);
    blk_view_settings now = {.size = sizeof(now)};
    TEST_CHECK(blk_view_settings_get(view, &now) == BLK_OK && now.flags == 0);
    char letters[] = "x";
    settings.flags = 0;
    settings.break_after = (blk_piece){.text = (const uint8_t *)letters, .text_bytes = 1};
    TEST_CHECK(blk_view_settings_set(view, &settings) == BLK_OK);
    letters[0] = 'c'; // They were copied.
    TEST_CHECK(rows_of(view) == 3);
    TEST_CHECK(blk_view_settings_get(view, &now) == BLK_OK);
    TEST_CHECK(now.flags == BLK_VIEW_KEEPS_BREAKS && now.break_after.text == NULL);
    now.height += 1;
    TEST_CHECK(blk_view_settings_set(view, &now) == BLK_OK);
    TEST_CHECK(rows_of(view) == 3);
    TEST_CHECK(blk_view_settings_get(view, &now) == BLK_OK && now.flags == BLK_VIEW_KEEPS_BREAKS);
    // Either it keeps them or it gets others.
    now.break_after = settings.break_after;
    TEST_CHECK(blk_view_settings_set(view, &now) == BLK_INVALID);
    now.break_after.text = NULL;
    now.break_after.text_bytes = 0;
    now.flags = 0;
    TEST_CHECK(blk_view_settings_set(view, &now) == BLK_OK && rows_of(view) == 2);
    // A new view has none to keep.
    blk_view *other = NULL;
    blk_view_options options = view_world_options(&self.world);
    self.world.settings.flags = BLK_VIEW_KEEPS_BREAKS;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_INVALID);
    world_close(&self);
}

static void the_looks_of_the_brackets(void) {
    static settings_world self;
    world_open(&self, "(a)\n");
    blk_bracket_looks now = {.size = sizeof(now), .looks_count = 4};
    blk_bracket_looks wanted = {.size = sizeof(wanted)};
    TEST_CHECK(blk_view_brackets_get(self.world.view, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    wanted.shows = BLK_BRACKETS_SHOW_ALWAYS;
    wanted.match = (blk_decoration){.look = 4, .paint = BLK_PAINT_BACK};
    wanted.look_first = 5;
    wanted.looks_count = 6;
    TEST_CHECK(blk_view_brackets_set(self.world.view, &wanted) == BLK_OK);
    TEST_CHECK(blk_view_brackets_get(self.world.view, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    TEST_CHECK(blk_view_brackets_set(self.world.view, NULL) == BLK_OK);
    TEST_CHECK(blk_view_brackets_get(self.world.view, &now) == BLK_OK && now.looks_count == 0);
    world_close(&self);
}

static void the_ones_of_the_proposals(void) {
    static settings_world self;
    world_open(&self, "a\n");
    blk_completion_settings wanted = {.size = sizeof(wanted)};
    blk_completion_settings now = {.size = sizeof(now)};
    TEST_CHECK(blk_completion_settings_usual(&wanted) == BLK_OK);
    TEST_CHECK(blk_completion_settings_get(self.completion, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    wanted.flags ^= BLK_COMPLETION_LETTERS | BLK_COMPLETION_LOCALITY;
    wanted.focus = BLK_FOCUS_QUICK;
    wanted.hidden_kinds = 5;
    TEST_CHECK(blk_completion_settings_set(self.completion, &wanted) == BLK_OK);
    now.enter = 99;
    TEST_CHECK(blk_completion_settings_set(self.completion, &now) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_completion_settings_get(self.completion, &now) == BLK_OK);
    TEST_CHECK(memcmp(&now, &wanted, sizeof(now)) == 0);
    TEST_CHECK(blk_picks_selection_get(self.picks) == 0);
    TEST_CHECK(blk_picks_selection_set(self.picks, BLK_PICKS_RECENT_BY_PREFIX) == BLK_OK);
    TEST_CHECK(blk_picks_selection_get(self.picks) == BLK_PICKS_RECENT_BY_PREFIX);
    world_close(&self);
}

static void the_ones_that_are_only_flags(void) {
    static settings_world self;
    world_open(&self, "a\n");
    TEST_CHECK(blk_formatting_flags_get(self.formatting) == BLK_FORMATTING_ON_TYPE);
    TEST_CHECK(blk_signatures_flags_get(self.signatures) == BLK_SIGNATURES_AUTOMATIC);
    uint32_t limit = 0;
    TEST_CHECK(blk_folds_settings_get(self.folds, &limit) == 0 && limit == 70);
    TEST_CHECK(blk_editor_growing_get(self.world.editor) == 0);
    for (uint32_t flags = 0; flags < 16; flags += 1) {
        TEST_CHECK(blk_formatting_flags_set(self.formatting, flags % 4U) == BLK_OK);
        TEST_CHECK(blk_formatting_flags_get(self.formatting) == flags % 4U);
        TEST_CHECK(blk_signatures_flags_set(self.signatures, flags % 4U) == BLK_OK);
        TEST_CHECK(blk_signatures_flags_get(self.signatures) == flags % 4U);
        TEST_CHECK(blk_editor_growing_set(self.world.editor, self.growing, flags % 4U) == BLK_OK);
        TEST_CHECK(blk_editor_growing_get(self.world.editor) == flags % 4U);
        TEST_CHECK(blk_folds_settings_set(self.folds, flags, flags + 1U) == BLK_OK);
        TEST_CHECK(blk_folds_settings_get(self.folds, &limit) == flags && limit == flags + 1U);
        TEST_CHECK(blk_folds_settings_get(self.folds, NULL) == flags);
    }
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_ones_of_an_editor),
        TEST_CASE(the_ones_of_a_view), TEST_CASE(the_direction_of_a_view),
        TEST_CASE(the_letters_where_a_row_ends), TEST_CASE(the_looks_of_the_brackets),
        TEST_CASE(the_ones_of_the_proposals), TEST_CASE(the_ones_that_are_only_flags)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
