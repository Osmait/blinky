// Whether the conditions of a match hold. tree-sitter gives a match once for each one of its nodes,
// and here each node is looked at once.
#pragma once

#include "blinky.h"
#include "rules/pattern_match.h"
#include "treesitter/colours.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stdint.h>
#include <tree_sitter/api.h>

/// Matches that are open at once in one place. More of them leave the oldest one.
#define TS_MATCHES_MAX 1024U

/// What is known of a match, in the place that its number says.
typedef struct bk_ts_check {
    const void *node; // The last one that tree-sitter gave, or NULL.
    uint32_t index;   // Its place in the match.
    uint32_t match;
    uint32_t count;  // The first nodes, which were looked at.
    bool is_wrong;   // One of them does not hold, so no other one matters.
    bool is_same;    // The nodes that have to be equal are, with those.
    bool is_waiting; // The steps ended before the last node.
    bool is_split;   // There are two matches with that number.
} bk_ts_check;

typedef enum bk_ts_holds {
    TS_HOLDS,
    TS_HOLDS_NOT,
    TS_HOLDS_LATER, // The steps of this call ended. Ask again for the same match.
} bk_ts_holds;

typedef struct bk_ts_conditions {
    const bk_ts_colours *colours;
    const blk_text *text;
    bk_pattern_room *patterns;
    bk_ts_check *checks; // `TS_MATCHES_MAX`.
    bk_ts_parse *parse;  // It pays for the work.
} bk_ts_conditions;

/// Before the matches of another cursor, whose numbers start from zero.
void bk_ts_conditions_clear(bk_ts_check *checks);

/// Whether the conditions of a match hold in that text. One whose pattern takes too long does not,
/// also if it asks for no match. `index` is the place of the node that tree-sitter gives now.
bk_ts_holds bk_ts_conditions_hold(
    const bk_ts_conditions *self, const TSQueryMatch *match, uint32_t index);
