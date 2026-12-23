// How well some letters match a word, as `fuzzyScore` of Monaco: all of them are in the word, in
// that order, and it is better if they are together, at its start, after a separator or capitals.
#pragma once

#include "base/arena.h"
#include "features/fuzzy_text.h"

#include <stdbool.h>
#include <stdint.h>

/// As many neighbours as Monaco tries in the other order, at most.
#define BK_FUZZY_SWAPS_MAX 6U

typedef struct bk_fuzzy_options {
    bool is_weak_allowed; // `firstMatchCanBeWeak`: the first letter may match in the middle.
    bool is_whole_better; // `boostFullMatch`: a word with nothing else goes first.
} bk_fuzzy_options;

/// The tables of one comparison. One serves for all of them, one after another.
typedef struct bk_fuzzy_room {
    int16_t *scores;  // Row by row, a letter of the pattern each. The row 0 is all zeros.
    uint8_t *lengths; // How many letters in a row matched up to there.
    uint8_t *steps;   // Where the best way comes from.
    uint8_t *marks;   // What each letter of the word is.
    uint16_t *first;  // For each letter of the pattern, the first and the last one it may match.
    uint16_t *last;
} bk_fuzzy_room;

bk_fuzzy_room bk_fuzzy_room_create(bk_arena *arena);

/// Letters to look for, with the ones that come from swapping two neighbours.
typedef struct bk_fuzzy_pattern {
    bk_fuzzy_text text;
    bk_fuzzy_text swaps[BK_FUZZY_SWAPS_MAX];
    uint32_t swaps_at[BK_FUZZY_SWAPS_MAX];
    uint32_t swaps_count;
    bool has_swaps;
} bk_fuzzy_pattern;

/// Without `has_swaps`, `bk_fuzzy_graceful` cannot be used with it.
void bk_fuzzy_pattern_read(bk_fuzzy_pattern *pattern, bk_name from, bool has_swaps);

/// Where to look: from a letter of the pattern on, and from a letter of the word on.
typedef struct bk_fuzzy_ask {
    const bk_fuzzy_text *word;
    uint32_t pattern_start;
    uint32_t word_start;
    bk_fuzzy_options options;
} bk_fuzzy_ask;

/// Where each letter matched, from the last one to the first, from the start of the word on.
typedef struct bk_fuzzy_places {
    uint32_t count;
    uint8_t at[BK_FUZZY_LETTERS_MAX];
} bk_fuzzy_places;

/// `fuzzyScore`. False if it does not match. `places` may be NULL.
bool bk_fuzzy_score(bk_fuzzy_room *room, const bk_fuzzy_text *pattern, const bk_fuzzy_ask *ask,
    int32_t *score, bk_fuzzy_places *places);

/// `fuzzyScoreGracefulAggressive`: also with two neighbours in the other order, if that is better.
/// Without `is_aggressive`, `fuzzyScoreGraceful`: only if it does not match without it.
bool bk_fuzzy_graceful(bk_fuzzy_room *room, const bk_fuzzy_pattern *pattern,
    const bk_fuzzy_ask *ask, bool is_aggressive, int32_t *score, bk_fuzzy_places *places);

/// `anyScore`: as many of the last letters of the pattern as match, or none, which is zero.
int32_t bk_fuzzy_any(bk_fuzzy_room *room, const bk_fuzzy_text *pattern, const bk_fuzzy_ask *ask,
    bk_fuzzy_places *places);
