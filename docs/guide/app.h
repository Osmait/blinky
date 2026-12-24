// What the pages after `start.md` have in common, so that each one shows only what it is about.
#pragma once

#include <blinky.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline void *app_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    const uint64_t rounded = (size_bytes + alignment_bytes - 1U) / alignment_bytes;
    return aligned_alloc((size_t)alignment_bytes, (size_t)(rounded * alignment_bytes));
}

static inline void app_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static const blk_allocator app_allocator = {.allocate = app_allocate, .release = app_release};

// Ends the program if something failed. A real app tells its user.
static inline void check(blk_result result, const char *what) {
    if (result == BLK_OK) return;
    (void)fprintf(stderr, "%s: %d\n", what, (int)result);
    exit(EXIT_FAILURE);
}

static inline blk_document *document_open(const char *text) {
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = strlen(text) + 1048576U};
    blk_document *document = NULL;
    check(blk_document_create(&options, &document), "open a document");
    return document;
}

static inline void text_print(const blk_text *text) {
    uint8_t part[256];
    uint64_t copied = 0;
    for (uint64_t at = 0;; at += copied) {
        check(blk_text_read(text, at, part, sizeof(part), &copied), "read");
        if (copied == 0) break;
        (void)fwrite(part, 1, (size_t)copied, stdout);
    }
}
