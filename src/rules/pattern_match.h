// Runs a pattern over a text.
#pragma once

#include "base/arena.h"
#include "rules/pattern.h"

#include <stdbool.h>
#include <stdint.h>

/// A group that did not take part.
#define BK_PLACE_NONE UINT32_MAX

/// A way that was left open, or something to put back as it was.
typedef struct bk_pattern_way {
    uint32_t op; // With its kind in the high bits.
    uint32_t at;
    uint32_t more;
} bk_pattern_way;

/// Where a pattern works. One thread at a time.
typedef struct bk_pattern_room {
    bk_pattern_way *ways;
    uint64_t *marks;
    uint32_t ways_max;
    uint32_t marks_words;
    uint64_t steps_left; // Whoever asks sets it, for one match or for many.
} bk_pattern_room;

bk_pattern_room bk_pattern_room_create(bk_arena *arena, uint32_t ways_max, uint32_t marks_words);

typedef enum bk_match_result {
    BK_MATCH_NONE,
    BK_MATCH_FOUND,
    BK_MATCH_GAVE_UP, // There were no steps left, or no room.
} bk_match_result;

typedef struct bk_pattern_text {
    const uint8_t *text; // Valid UTF-8.
    uint32_t size_bytes;
    uint32_t from;    // Between two letters. What is before can be looked at.
    bool is_anchored; // It starts there, or there is no match.
} bk_pattern_text;

/// The first match. `places` gets the start and the end of each group, and the first one is the
/// whole match.
bk_match_result bk_pattern_match(const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text, uint32_t places[2U * BK_PATTERN_GROUPS_MAX]);

// Whether `\w` has that byte.
bool bk_pattern_byte_is_word(uint8_t byte);

/// Whether a set has a letter.
bool bk_pattern_set_has(const bk_pattern *pattern, uint32_t set, uint32_t letter);
