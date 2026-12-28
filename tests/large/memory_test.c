// What an app needs for a large file: all that its allocator is asked for, with the usual limits.
// The numbers are the ones that `blinky_large.h`, `docs/guide/large.md` and `docs/budgets/large.md`
// say. If one grows on purpose, the three change with it.
#define BLK_UNSTABLE
#include "blinky_large.h"

#include "blinky.h"
#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <string.h>

#define MIB ((uint64_t)1 << 20U)

// An allocator that adds what it is asked for.
typedef struct counted_memory {
    app_memory memory;
    uint64_t asked_bytes;
} counted_memory;

static void *counted_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    counted_memory *self = context;
    self->asked_bytes += size_bytes;
    const blk_allocator from = app_allocator(&self->memory);
    return from.allocate(from.context, size_bytes, alignment_bytes);
}

static void counted_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    counted_memory *self = context;
    self->asked_bytes -= size_bytes;
    const blk_allocator from = app_allocator(&self->memory);
    from.release(from.context, memory, size_bytes, alignment_bytes);
}

static blk_result letters_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    const uint64_t *file_bytes = context;
    const uint64_t left = byte < *file_bytes ? *file_bytes - byte : 0;
    *read_bytes = bytes < left ? bytes : left;
    memset(buffer, 'a', (size_t)*read_bytes);
    return BLK_OK;
}

// What each part asks for, in MiB, and no more.
typedef struct memory_most {
    uint64_t file_bytes;
    uint64_t large;
    uint64_t find;
    uint64_t all; // With an editor and a view, and without finding.
} memory_most;

static void memory_check(const memory_most *most) {
    counted_memory self = {.asked_bytes = 0};
    const blk_allocator allocator = {
        .context = &self, .allocate = counted_allocate, .release = counted_release};
    uint64_t file_bytes = most->file_bytes;
    const blk_large_options options = {.size = sizeof(options),
        .allocator = allocator,
        .read = letters_read,
        .read_context = &file_bytes,
        .file_bytes = file_bytes};
    blk_large *large = NULL;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_OK);
    const uint64_t large_bytes = self.asked_bytes;
    TEST_CHECK(large_bytes <= most->large * MIB);
    blk_large_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
    TEST_CHECK(info.reserved_bytes == large_bytes);

    blk_large_find *find = NULL;
    TEST_CHECK(blk_large_find_create(large, &find) == BLK_OK);
    TEST_CHECK(self.asked_bytes - large_bytes <= most->find * MIB);
    TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
    TEST_CHECK(self.asked_bytes == large_bytes);

    const blk_editor_options with_editor = {
        .size = sizeof(with_editor), .allocator = allocator, .document = blk_large_document(large)};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&with_editor, &editor) == BLK_OK);
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.width = 800;
    settings.row_height = 20;
    settings.units = 1;
    settings.narrow = 8;
    settings.wide = 16;
    settings.control = 8;
    const blk_view_options with_view = {
        .size = sizeof(with_view), .allocator = allocator, .editor = editor, .settings = &settings};
    blk_view *view = NULL;
    TEST_CHECK(blk_view_create(&with_view, &view) == BLK_OK);
    TEST_CHECK(self.asked_bytes <= most->all * MIB);
    blk_view_destroy(view);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
    TEST_CHECK(self.asked_bytes == 0);
}

static void what_is_asked_for_is_what_the_documents_say(void) {
    static const memory_most files[] = {
        {.file_bytes = 10000000000U, .large = 43, .find = 8, .all = 81},
        {.file_bytes = (uint64_t)1 << 40U, .large = 143, .find = 51, .all = 182},
    };
    for (uint32_t index = 0; index < sizeof(files) / sizeof(files[0]); index += 1) {
        memory_check(&files[index]);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(what_is_asked_for_is_what_the_documents_say)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
