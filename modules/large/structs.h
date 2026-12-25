// Everything that a large file remembers. `docs/budgets/large.md` says who owns what and how much
// it takes. And how large each struct with `size` of `blinky_large.h` was in its first version, as
// `base/app_structs.h` has the ones of `blinky.h`.
#pragma once

#define BLK_UNSTABLE
#include "blinky_large.h"

#include "base/app_struct.h"
#include "base/assert.h"
#include "large/pages.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

BK_APP_STRUCT(large_options, reserved, 72)
BK_APP_STRUCT(large_info, reserved, 64)
BK_APP_STRUCT(large_place_info, line, 24)
BK_APP_STRUCT(large_page, next, 56)
BK_APP_STRUCT(large_counts, to, 40)

/// A page whose text is in the document. They are one after the other in it, and in the file.
typedef struct bk_large_shown {
    uint32_t index; // In the table of pages.
    uint32_t text_bytes;
} bk_large_shown;

typedef struct bk_large_limits {
    uint32_t page_bytes;
    uint32_t window_bytes;
    uint32_t pages_max;
    uint32_t anchors_max;
} bk_large_limits;

struct blk_large {
    blk_allocator allocator;
    uint64_t size_bytes;
    bk_large_limits limits;

    blk_large_read read;
    void *read_context;
    uint64_t file_bytes;
    uint32_t file_age; // How many files there were in its place.
    bool has_pairs;    // How the lines of the first page end. New ones are written so.
    bool has_mark;

    bk_large_pages pages;

    blk_document *document;
    blk_snapshot *before; // The text of the document when somebody looked at it for the last time.
    uint64_t version;     // The one that the document had then.
    bk_large_shown *shown;
    uint32_t shown_count;
    uint32_t shown_max;

    // What was read last. Both are good until somebody reads again.
    uint8_t *raw;
    uint8_t *text;
};
