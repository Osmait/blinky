#include "text/app.h"

#include "base/allocator.h"
#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void *app_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    app_memory *memory = context;
    memory->allocations += 1;
    if (memory->allocations == memory->fails_at) return NULL;
    memory->alive += 1;
    TEST_CHECK(alignment_bytes == BK_ARENA_ALIGNMENT_BYTES_MAX);
    // `aligned_alloc` wants a multiple of the alignment.
    return aligned_alloc(64, (size_t)((size_bytes + 63U) / 64U * 64U));
}

static void app_release(
    void *context, void *released, uint64_t size_bytes, uint64_t alignment_bytes) {
    app_memory *memory = context;
    TEST_CHECK(memory->alive > 0);
    TEST_CHECK(size_bytes > 0);
    TEST_CHECK(alignment_bytes == BK_ARENA_ALIGNMENT_BYTES_MAX);
    memory->alive -= 1;
    free(released);
}

bk_allocator app_allocator(app_memory *memory) {
    return (bk_allocator){.context = memory, .allocate = app_allocate, .release = app_release};
}

bk_document *app_document(app_memory *memory, const char *text, uint32_t text_bytes_max) {
    const bk_document_options options = {
        .allocator = app_allocator(memory),
        .limits = {.text_bytes_max = text_bytes_max,
            .undo_records_max = 100,
            .edits_max = 8,
            .anchors_max = 64},
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
    };
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    return document;
}

void app_edit(bk_document *document, uint32_t start, uint32_t end, const char *text) {
    const bk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
}

void app_text_check(const bk_reader *reader, const char *expected) {
    static uint8_t text[1U << 20U];
    const uint64_t size = bk_reader_copy(reader, (bk_byte){0}, text, sizeof(text));
    TEST_CHECK(size == bk_reader_end(reader).of[BK_SUM_BYTES]);
    const size_t expected_bytes = strlen(expected);
    TEST_CHECK(size == expected_bytes);
    TEST_CHECK(memcmp(text, expected, expected_bytes) == 0);
}
