// What an app gives to a document, for the tests.
#pragma once

#include "base/allocator.h"
#include "text/document.h"

#include <stdint.h>

typedef struct app_memory {
    uint32_t allocations;
    uint32_t alive;
    uint32_t fails_at; // This allocation gives nothing. Zero is never.
} app_memory;

blk_allocator app_allocator(app_memory *memory);

/// A document with a text, or the end of the test.
blk_document *app_document(app_memory *memory, const char *text, uint32_t text_bytes_max);

/// Changes a range for a text, or ends the test.
void app_edit(blk_document *document, uint32_t start, uint32_t end, const char *text);

/// Ends the test if the text is another one.
void app_text_check(const blk_reader *reader, const char *expected);
