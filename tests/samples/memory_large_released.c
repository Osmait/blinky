// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// The text of a page of a large file is read after its blocks were given back, or more of it than
// what was written.
#include "base/arena.h"
#include "blinky.h"
#include "large/store.h"

#include "test.h"
#include "text/app.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define BLOCKS 2U
#define TEXT "The text of a page"

int main(int count, char **arguments) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX)
        uint8_t memory[(BLOCKS + 1U) * BK_LARGE_BLOCK_BYTES];
    static uint8_t read[BK_LARGE_BLOCK_BYTES];
    const uint32_t bytes = (uint32_t)strlen(TEXT);
    app_memory app = {.alive = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&app),
        .text = (const uint8_t *)TEXT,
        .text_bytes = bytes,
        .text_bytes_max = 1U << 16U};
    blk_document *document = NULL;
    if (count != 2 || blk_document_create(&options, &document) != BLK_OK) return 1;
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_large_store store = bk_large_store_create(&arena, BLOCKS);
    bk_large_store_clear(&store);
    const uint32_t first = bk_large_store_write(&store, blk_document_text(document), 0, bytes);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    bk_large_store_read(&store, first, bytes, read);
    TEST_CHECK(memcmp(read, TEXT, bytes) == 0);
    const bool is_released = strcmp(arguments[1], "released") == 0;
    if (is_released) bk_large_store_free(&store, first);
    bk_large_store_read(&store, first, is_released ? bytes : bytes + 8U, read);
    return (int)read[0];
}
