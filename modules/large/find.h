// Finding a text in the whole file, a page after another, and replacing it.
#pragma once

#include "large/parts.h"
#include "large/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_large_wanted {
    const uint8_t *pattern;
    const uint8_t *separators; // NULL if any match is good.
    uint32_t pattern_bytes;
    uint32_t separators_bytes;
    bool ignores_case;
} bk_large_wanted;

/// One of the whole file.
typedef struct bk_large_match {
    uint64_t start;
    uint64_t end;
    uint32_t text_bytes; // In a document.
    bool is_found;
} bk_large_match;

/// BLK_INVALID if it is no text, and BLK_LIMIT_REACHED if it is too long.
blk_result bk_large_wanted_check(const blk_large_find *find, const bk_large_wanted *wanted);

/// **Reads.** Looks in the page that has `*from` for the first match that starts there or later. If
/// there is none, `*from` is the end of the page. BLK_NOTHING_TO_DO at the end of the file.
blk_result bk_large_find_next(
    blk_large_find *find, const bk_large_wanted *wanted, uint64_t *from, bk_large_match *match);

/// The same backwards: the last one that starts before `*from`, or the start of the page.
blk_result bk_large_find_before(
    blk_large_find *find, const bk_large_wanted *wanted, uint64_t *from, bk_large_match *match);

typedef struct bk_large_replaced {
    uint64_t next;
    uint64_t count;
    uint64_t skipped; // They are in a page that cannot be edited.
    bool has_changed; // Some text was another one, so there is a step of undo.
} bk_large_replaced;

/// **Reads.** Replaces the matches of a page from `next` on, as many as one command may have, and
/// `next` goes after them. They are of the last step of undo if it `has_changed`. If it is not
/// BLK_OK, `replaced` did not change. BLK_NOTHING_TO_DO at the end of the file.
blk_result bk_large_find_replace(blk_large_find *find, const bk_large_wanted *wanted,
    blk_piece text, bk_large_replaced *replaced);
