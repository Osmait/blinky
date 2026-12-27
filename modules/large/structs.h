// Everything that a large file remembers. `docs/budgets/large.md` says who owns what and how much
// it takes. And how large each struct with `size` of `blinky_large.h` was in its first version, as
// `base/app_structs.h` has the ones of `blinky.h`.
#pragma once

#define BLK_UNSTABLE
#include "blinky_large.h"

#include "base/app_struct.h"
#include "base/assert.h"
#include "base/pieces.h"
#include "large/history.h"
#include "large/pages.h"
#include "large/store.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

BK_APP_STRUCT(large_options, reserved, 88)
BK_APP_STRUCT(large_info, reserved, 80)
BK_APP_STRUCT(large_undone, end, 24)
BK_APP_STRUCT(large_place_info, line, 24)
BK_APP_STRUCT(large_page, next, 56)
BK_APP_STRUCT(large_counts, to, 40)
BK_APP_STRUCT(large_find_options, reserved, 56)
BK_APP_STRUCT(large_found, reserved, 40)
BK_APP_STRUCT(large_replaced, reserved, 40)
BK_APP_STRUCT(large_erased, reserved, 32)

/// A page whose text is in the document. They are one after the other in it, and in the file.
typedef struct bk_large_shown {
    uint32_t index; // In the table of pages.
    uint32_t text_bytes;
} bk_large_shown;

/// What a page of the window would be after a command.
typedef struct bk_large_plan {
    uint32_t text_bytes;
    bool is_edited; // By this command.
} bk_large_plan;

/// How many changes of one command are followed one by one. With more they are one.
#define BK_LARGE_PIECES_MAX 1024U

typedef struct bk_large_limits {
    uint32_t page_bytes;
    uint32_t window_bytes;
    uint32_t pages_max;
    uint32_t anchors_max;
    uint32_t blocks_max;  // Of edited text.
    uint32_t records_max; // Of undo.
    uint32_t undo_text_max;
    uint32_t document_more; // Bytes of the document, besides the ones that the window needs.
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
    // Why the last command could not be, if the document could not be put back as it was before it.
    // Nothing else is done until it is.
    blk_result refused;
    // If the window had to be empty for that, it is until these pages are there again.
    bool is_emptied;
    uint32_t emptied_first;
    uint32_t emptied_last;
    bool has_room; // For any edit of the user. If not, somebody else has a snapshot.
    bk_large_shown *shown;
    bk_large_plan *plan; // One for each of `shown`.
    uint32_t shown_count;
    uint32_t shown_max;
    uint32_t shown_room; // Of the list. A paste may leave more pages than `shown_max` for a moment.

    bk_large_store store;
    bk_large_history history;
    bk_pieces pieces;
    uint64_t edits; // It goes up with each change of the file.
    uint32_t finds; // That are alive.

    // What was read last. Both are good until somebody reads again.
    uint8_t *raw;
    uint8_t *text;
};
