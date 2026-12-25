// The small document of a search: the page that it looks at, whole, and enough text around it for a
// match that goes on in the next ones. When the search goes to the page at any side, only what is
// new is read, so each page is read once.
#pragma once

#include "large/places.h"
#include "large/structs.h"

#include <stdint.h>

/// The longest text that is looked for, and the longest one that is the same without its case.
#define BK_LARGE_PATTERN_MAX 4096U
#define BK_LARGE_MATCH_MAX (3U * BK_LARGE_PATTERN_MAX)
/// How many matches are replaced by one command.
#define BK_LARGE_MATCHES_MAX 1024U

struct blk_large_find {
    blk_large *large;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_document *document;
    bk_large_shown *pages; // One after the other in the document.
    uint32_t count;
    uint32_t count_max;
    // Of the file when they were read. With other ones they are not good any more.
    uint64_t edits;
    uint32_t file_age;
    blk_edit *matches;
};

blk_result bk_large_parts_open(blk_large *large, blk_large_find **find);
blk_result bk_large_parts_close(blk_large_find *find);

/// **Reads.** A page is in the document, with so many bytes after it and a letter before it, if the
/// file has them. If it had no text once it was read, it is not there.
blk_result bk_large_parts_show(blk_large_find *find, uint32_t index, uint32_t after_bytes);

/// Where a page that was shown is.
bk_large_placed bk_large_parts_at(const blk_large_find *find, uint32_t slot);

/// The slot of a page, or the count if it is not there.
uint32_t bk_large_parts_find(const blk_large_find *find, uint32_t index);

/// All the text that there is.
uint32_t bk_large_parts_bytes(const blk_large_find *find);
