// Finds a literal text, a part in each call. `docs/budgets/search.md` has the rules.
#pragma once

#include "base/result.h"
#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Everything here belongs to the app, and has to last as long as the search.
typedef struct ed_search_options {
    const uint8_t *pattern; // With `\n` in each line break, as the document has them.
    uint32_t pattern_bytes;
    // Only whole words: the letters that end one, besides spaces and line breaks. NULL for any.
    const uint8_t *separators;
    uint32_t separators_bytes;
    ed_byte start; // Both ends are places of the text.
    ed_byte end;
    bool is_apart; // A word also ends where the range does.
} ed_search_options;

typedef struct ed_search {
    ed_reader reader; // Valid as long as the text does not change. With a snapshot, until it goes.
    ed_search_options options;
    uint32_t at;
} ed_search;

typedef struct ed_match {
    ed_byte start;
    ed_byte end;
} ed_match;

typedef enum ed_search_state {
    ED_SEARCH_END,   // There are no more.
    ED_SEARCH_FOUND, // The next call looks for the one after it.
    ED_SEARCH_MORE,  // It did its work, and there is text left.
} ed_search_state;

/// ED_INVALID if the pattern is empty or is not UTF-8, or if the range is not one of the text.
ed_result ed_search_open(
    const ed_reader *reader, const ed_search_options *options, ed_search *opened);

/// Looks at `work_bytes` more or less, and at one place at least.
ed_search_state ed_search_next(ed_search *search, uint32_t work_bytes, ed_match *match);
