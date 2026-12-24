// An app that was built with another version of `blinky.h` than the library: its structs are
// shorter or longer. Each one goes in a block of its own, so ASan sees any byte after its end.
// `cmake/grown.cmake` also runs this with a library that has one field more in every struct.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NEWER_BYTES 64U // More than what the library of tomorrow has.
#define ANY 0xA5

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
} world;

// Its first bytes are the ones of `now`, and the rest has anything. Its `size` is the one given.
static void *block(const void *now, size_t now_bytes, size_t bytes, uint32_t size) {
    uint8_t *made = malloc(bytes);
    TEST_CHECK(made != NULL);
    (void)memset(made, ANY, bytes);
    (void)memcpy(made, now, now_bytes < bytes ? now_bytes : bytes);
    (void)memcpy(made, &size, sizeof(size));
    return made;
}

static bool is_whole(const void *made, size_t bytes, uint32_t size) {
    const uint8_t *all = made;
    uint32_t said = 0;
    (void)memcpy(&said, all, sizeof(said));
    for (size_t at = sizeof(said); at < bytes; at += 1) {
        if (all[at] != ANY) return false;
    }
    return said == size;
}

static blk_editor_options options_of(world *self) {
    return (blk_editor_options){.size = sizeof(blk_editor_options),
        .allocator = app_allocator(&self->memory),
        .document = self->document,
        .settings = {.size = sizeof(blk_editor_settings)}};
}

static blk_result create(world *self, size_t bytes, uint32_t size) {
    const blk_editor_options now = options_of(self);
    blk_editor_options *options = block(&now, sizeof(now), bytes, size);
    const blk_result result = blk_editor_create(options, &self->editor);
    free(options);
    return result;
}

static blk_result type(world *self, size_t bytes, uint32_t size) {
    const blk_editor_command now = {
        .size = sizeof(now), .kind = BLK_DO_TYPE, .text = (const uint8_t *)"b", .text_bytes = 1};
    blk_editor_command *command = block(&now, sizeof(now), bytes, size);
    const blk_result result = blk_editor_do(self->editor, command, NULL);
    free(command);
    return result;
}

static uint64_t version(const world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

static void world_open(world *self) {
    *self = (world){.editor = NULL};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)"a",
        .text_bytes = 1,
        .text_bytes_max = 4096};
    TEST_CHECK(blk_document_create(&options, &self->document) == BLK_OK);
}

static void world_close(world *self) {
    if (self->editor != NULL) blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void an_app_of_this_version(void) {
    world self;
    world_open(&self);
    TEST_CHECK(create(&self, sizeof(blk_editor_options), sizeof(blk_editor_options)) == BLK_OK);
    const uint64_t before = version(&self);
    TEST_CHECK(type(&self, sizeof(blk_editor_command), sizeof(blk_editor_command)) == BLK_OK);
    TEST_CHECK(version(&self) == before + 1U);
    const blk_answer now = {.size = sizeof(now)};
    blk_answer *answer = block(&now, sizeof(now.size), sizeof(now), sizeof(now));
    TEST_CHECK(blk_document_undo(self.document, answer) == BLK_OK);
    TEST_CHECK(answer->size == sizeof(now));
    TEST_CHECK(answer->undo_forgotten == 0 && answer->missing_bytes == 0);
    TEST_CHECK(answer->tag == 0);
    free(answer);
    world_close(&self);
}

static void a_newer_app(void) {
    world self;
    world_open(&self);
    const uint32_t options = sizeof(blk_editor_options) + NEWER_BYTES;
    TEST_CHECK(create(&self, options, options) == BLK_INVALID);
    TEST_CHECK(self.editor == NULL);
    TEST_CHECK(create(&self, sizeof(blk_editor_options), sizeof(blk_editor_options)) == BLK_OK);
    const uint64_t before = version(&self);
    const uint32_t command = sizeof(blk_editor_command) + NEWER_BYTES;
    TEST_CHECK(type(&self, command, command) == BLK_INVALID);
    TEST_CHECK(version(&self) == before);
    TEST_CHECK(type(&self, sizeof(blk_editor_command), sizeof(blk_editor_command)) == BLK_OK);
    // Nothing is done, and nothing is written.
    const uint32_t bytes = sizeof(blk_answer) + NEWER_BYTES;
    blk_answer *answer = block(&bytes, sizeof(bytes), bytes, bytes);
    TEST_CHECK(blk_document_undo(self.document, answer) == BLK_INVALID);
    TEST_CHECK(is_whole(answer, bytes, bytes));
    TEST_CHECK(version(&self) == before + 1U);
    free(answer);
    world_close(&self);
}

// The settings are inside of the options, and have a size of their own.
static void settings_of_another_version(void) {
    world self;
    world_open(&self);
    blk_editor_options options = options_of(&self);
    options.settings.size = sizeof(blk_editor_settings) + NEWER_BYTES;
    TEST_CHECK(blk_editor_create(&options, &self.editor) == BLK_INVALID);
    options.settings.size = 0;
    TEST_CHECK(blk_editor_create(&options, &self.editor) == BLK_INVALID);
    TEST_CHECK(self.editor == NULL);
    world_close(&self);
}

// Smaller than any version there was. Only `size` is there.
static void a_size_that_never_was(void) {
    world self;
    world_open(&self);
    const uint32_t few = sizeof(uint32_t);
    for (uint32_t size = 0; size < sizeof(blk_editor_options); size += few) {
        TEST_CHECK(create(&self, few, size) == BLK_INVALID);
    }
    TEST_CHECK(create(&self, few, UINT32_MAX) == BLK_INVALID);
    TEST_CHECK(create(&self, sizeof(blk_editor_options), sizeof(blk_editor_options)) == BLK_OK);
    for (uint32_t size = 0; size < sizeof(blk_editor_command); size += few) {
        TEST_CHECK(type(&self, few, size) == BLK_INVALID);
    }
    for (uint32_t size = 0; size < sizeof(blk_answer); size += few) {
        blk_answer *answer = block(&size, sizeof(size), few, size);
        TEST_CHECK(blk_document_undo(self.document, answer) == BLK_INVALID);
        TEST_CHECK(is_whole(answer, few, size));
        free(answer);
    }
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_app_of_this_version),
        TEST_CASE(a_newer_app),
        TEST_CASE(settings_of_another_version),
        TEST_CASE(a_size_that_never_was),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
