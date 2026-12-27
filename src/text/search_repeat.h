// A literal text that is nearly in every place of another one, as a line of `=` in a file full of
// them, or `aaab` in `aaaa`. Comparing it whole at each place takes one time the other: this is the
// Two-Way algorithm of Crochemore and Perrin, which reads each letter a few times however long the
// text is, and only needs some numbers. `docs/budgets/search.md` says when it is used.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_SEARCH_NOWHERE UINT32_MAX

/// What is worked out of the text that is looked for, once. In letters, as ignoring the case one of
/// them may have another size.
typedef struct bk_search_repeat {
    uint32_t letters;
    uint32_t cut; // How many go before the cut. The ones after it are compared first.
    uint32_t cut_byte;
    uint32_t period; // How far it goes when only the ones before the cut are others.
    uint32_t kept;   // How many are known to be the same after that, or zero.
    uint32_t kept_byte;
} bk_search_repeat;

/// Where it is. What was read after a place is not read again for the next one.
typedef struct bk_search_walk {
    uint32_t at;    // The place that the rest is about, or `BK_SEARCH_NOWHERE`.
    uint32_t front; // Where the letter `front_letter` after it starts.
    uint32_t front_letter;
    uint32_t known; // Letters from it on that are the same: zero, or `kept`.
} bk_search_walk;

/// `pattern` is UTF-8, and not empty. It takes a few steps for each letter.
bk_search_repeat bk_search_repeat_of(
    const uint8_t *pattern, uint32_t pattern_bytes, bool ignores_case);

typedef struct bk_search_try {
    const bk_reader *reader;
    const bk_search_repeat *repeat;
    const uint8_t *pattern;
    uint32_t end; // No letter of a match is after it.
    bool ignores_case;
    uint64_t *letters_read; // It adds how many letters it read.
} bk_search_try;

/// Goes on from a place, for some letters and the ones that it needs to end the place where it is.
/// Answers where a match starts, and leaves in `at` where it ends. If there is none yet it is
/// `BK_SEARCH_NOWHERE`, and `at` is the next place that may have one: `end` if there are no more.
uint32_t bk_search_repeat_next(
    const bk_search_try *self, bk_search_walk *saved, uint32_t *at, uint32_t letters_max);
