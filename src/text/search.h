// Finds a literal text, a part in each call. `docs/budgets/search.md` has the rules.
#pragma once

#include "base/bytes.h"
#include "base/result.h"
#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Everything here belongs to the app, and has to last as long as the search.
typedef struct blk_search_options {
    const uint8_t *pattern; // With `\n` in each line break, as the document has them.
    uint32_t pattern_bytes;
    bool ignores_case; // `blk_fold` says which letters are the same.
    // Only whole words: the letters that end one, besides spaces and line breaks. NULL for any.
    const uint8_t *separators;
    uint32_t separators_bytes;
    blk_byte start; // Both ends are places of the text.
    blk_byte end;
    bool is_apart; // A word also ends where the range does.
} blk_search_options;

typedef struct blk_search {
    blk_reader reader; // Valid as long as the text does not change. With a snapshot, until it goes.
    blk_search_options options;
    blk_byte_pair pair; // What every match has. The first byte is in its first letter.
    uint32_t bytes_min; // Of a match. Ignoring the case, a letter may have another size.
    uint32_t bytes_max;
    uint32_t at;
} blk_search;

typedef struct blk_match {
    blk_byte start;
    blk_byte end;
} blk_match;

typedef enum blk_search_state {
    BLK_SEARCH_END,   // There are no more.
    BLK_SEARCH_FOUND, // The next call looks for the one after it.
    BLK_SEARCH_MORE,  // It did its work, and there is text left.
} blk_search_state;

/// BLK_LIMIT_REACHED if the pattern has more than 256 MiB. BLK_INVALID if the pattern is empty or
/// is not UTF-8, or if the range is not one of the text.
blk_result blk_search_open(
    const blk_reader *reader, const blk_search_options *options, blk_search *opened);

/// Looks at `work_bytes` more or less, and at one place at least.
blk_search_state blk_search_next(blk_search *search, uint32_t work_bytes, blk_match *match);
