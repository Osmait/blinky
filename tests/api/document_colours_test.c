// The colours of the lines of a document, as an app uses them. What the keys do with them is in
// `editor_test.c`, and what a frame does, in `view_frame_test.c`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/brackets_world.h"
#include "api/view_world.h"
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

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(lines_get_their_colours),
        TEST_CASE(of_another_document),
        TEST_CASE(the_brackets_go_before_their_colours),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
