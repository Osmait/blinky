// The colours of the lines of a document, as an app uses them. What the keys do with them is in
// `editor_test.c`, and what a frame does, in `view_frame_test.c`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/brackets_world.h"
#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static blk_document_colours_options colours_options(brackets_world *self, blk_document *document) {
    return (blk_document_colours_options){.size = sizeof(blk_document_colours_options),
        .allocator = app_allocator(&self->world.memory),
        .languages = self->languages,
        .document = document};
}

static void lines_get_their_colours(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "const a = 1;\nb\nc");
    const blk_frame frame = view_world_frame(&self.world);
    const uint8_t *name = NULL;
    uint64_t bytes = 0;
    const uint32_t token = frame.pieces[frame.rows[0].pieces].token;
    TEST_CHECK(blk_document_colours_type(self.colours, token, &name, &bytes) == BLK_OK);
    TEST_CHECK(bytes == 10 && memcmp(name, "keyword.ts", 10) == 0);
    TEST_CHECK(blk_document_colours_type(self.colours, UINT32_MAX, &name, &bytes) == BLK_INVALID);
    TEST_CHECK(blk_document_colours_language_set(self.colours, 1) == BLK_INVALID);
    // From the start again, some lines in each call.
    TEST_CHECK(blk_document_colours_language_set(self.colours, 0) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self.colours, 1) == 0);
    TEST_CHECK(blk_document_colours_run(self.colours, 2) == 1);
    brackets_world_close(&self);
}

static void of_another_document(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a");
    static view_world other;
    view_world_open(&other, "b", NULL);
    blk_document_colours_options options = colours_options(&self, other.document);
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, colours) == BLK_INVALID);
    blk_document_colours_destroy(colours);
    options.language = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_INVALID);
    options.language = BLK_LANGUAGE_UNKNOWN;
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    options.size = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_INVALID);
    view_world_close(&other);
    brackets_world_close(&self);
}

static void colours_leave_first(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "()");
    TEST_CHECK(blk_editor_colours_set(self.world.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self.colours);
}

static void the_brackets_go_before_their_colours(void) {
    TEST_CHECK_ASSERTS(colours_leave_first, "made->brackets == NULL");
}

// Colours that have no language are drawn too, and taking it away takes its colours (#45).
static void without_a_language(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "const a = 1;");
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].pieces_count > 1);
    const uint64_t stamp = frame.rows[0].stamp;
    TEST_CHECK(blk_document_colours_language_set(self.colours, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].stamp != stamp);
    TEST_CHECK(frame.rows[0].pieces_count == 1);
    brackets_world_close(&self);
    static view_world other;
    view_world_open(&other, "var a", NULL);
    const blk_allocator allocator = app_allocator(&other.memory);
    blk_languages *languages = NULL;
    const blk_grammar *grammar = blk_grammar_javascript();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &languages) == BLK_OK);
    const blk_document_colours_options options = {.size = sizeof(options),
        .allocator = allocator,
        .languages = languages,
        .document = other.document,
        .language = BLK_LANGUAGE_UNKNOWN};
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(other.editor, colours) == BLK_OK);
    frame = view_world_frame(&other);
    view_world_row_is(&frame, 0, "var a");
    TEST_CHECK(blk_editor_colours_set(other.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(colours);
    blk_languages_destroy(languages);
    view_world_close(&other);
}

// Any number in a limit is taken or refused, and it never ends the program (#70).
static void any_limit_is_good_or_not(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a");
    blk_document_colours_options options = colours_options(&self, self.world.document);
    blk_document_colours *colours = NULL;
    options.lines_max = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_INVALID);
    options.lines_max = 2;
    options.command_lines = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    blk_document_colours_destroy(colours);
    options.lines_max = UINT32_MAX;
    options.command_lines = UINT32_MAX;
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    brackets_world_close(&self);
}

static blk_document_colours_info info_of(blk_document_colours *colours) {
    blk_document_colours_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_colours_info_get(colours, &info) == BLK_OK);
    return info;
}

// The lines after the last one with room are plain, and an app can know it and make them again.
static void lines_without_room(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a\nb\nc\nvar d");
    blk_document_colours_info info = info_of(self.colours);
    TEST_CHECK(info.lines_known == 4 && info.lines_max > 4 && info.is_full == 0);
    // An edit of the app, which nobody told to them.
    const blk_edit edit = {.start = 2, .end = 2, .text = (const uint8_t *)"x\n", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(info_of(self.colours).lines_known == 1);
    info.size = 1;
    TEST_CHECK(blk_document_colours_info_get(self.colours, &info) == BLK_INVALID);
    blk_document_colours_options options = colours_options(&self, self.world.document);
    options.lines_max = 4;
    blk_document_colours *few = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &few) == BLK_OK);
    TEST_CHECK(info_of(few).lines_known == 0);
    TEST_CHECK(blk_document_colours_run(few, 100) == 1);
    info = info_of(few);
    TEST_CHECK(info.lines_known == 3 && info.lines_max == 3 && info.is_full == 1);
    blk_document_colours_destroy(few);
    options.lines_max = 6;
    TEST_CHECK(blk_document_colours_create(&options, &few) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(few, 100) == 1);
    info = info_of(few);
    TEST_CHECK(info.lines_known == 5 && info.lines_max == 5 && info.is_full == 0);
    blk_document_colours_destroy(few);
    brackets_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(lines_get_their_colours),
        TEST_CASE(of_another_document),
        TEST_CASE(the_brackets_go_before_their_colours),
        TEST_CASE(without_a_language),
        TEST_CASE(any_limit_is_good_or_not),
        TEST_CASE(lines_without_room),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
