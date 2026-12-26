// From what a query finds in a tree to tokens: in order, and none over another.
#pragma once

#define BLK_UNSTABLE
#include "base/arena.h"
#include "blinky.h"
#include "rules/pattern_match.h"
#include "treesitter/colours.h"
#include "treesitter/conditions.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stdint.h>
#include <tree_sitter/api.h>

/// Nodes with a colour, one inside of another. A deeper one has the colour of the last of them.
#define TS_NESTED_MAX 64U

typedef struct bk_ts_nested {
    uint32_t end;
    uint32_t value;
} bk_ts_nested;

/// Where the tokens of a part are made. The nodes come by their start.
typedef struct bk_ts_flat {
    blk_given_token *tokens;
    uint32_t max;
    uint32_t count;
    uint32_t place;                     // Everything before it is written.
    uint32_t end;                       // Of the part.
    bk_ts_nested nested[TS_NESTED_MAX]; // The outer ones first.
    uint32_t nested_count;
    bool is_full; // Then the part ends at `place`.
} bk_ts_flat;

/// `max` is at least one.
void bk_ts_flat_open(bk_ts_flat *flat, bk_ts_part part, blk_given_token *tokens, uint32_t max);

/// A node with a colour. It starts where the last one or after it, and of two with the same letters
/// the last one counts.
void bk_ts_flat_add(bk_ts_flat *flat, bk_ts_part node, uint32_t value);

/// Writes what is left.
void bk_ts_flat_close(bk_ts_flat *flat);

typedef enum bk_ts_paint_result {
    TS_PAINT_DONE,    // `flat` has the tokens up to its `place`. Another part goes on from there.
    TS_PAINT_MORE,    // It did its steps. Call again with the same part.
    TS_PAINT_GAVE_UP, // The block is empty, so the tree is not there any more.
} bk_ts_paint_result;

typedef struct bk_ts_paint_room {
    blk_given_token *tokens;
    uint32_t tokens_max;
    bk_pattern_room *patterns;
    bk_ts_check *checks; // `TS_MATCHES_MAX`.
    bk_ts_flat flat;     // Of the part that is being painted.
    TSQueryMatch match;  // If `is_waiting`: the steps ended while its conditions were looked at.
    uint32_t match_index;
    bool is_waiting;
} bk_ts_paint_room;

/// Makes the last part as long as the matches that touch it, or what is beside it, and whose
/// condition looks at several nodes: the ones that did not change may have another colour now.
bk_ts_paint_result bk_ts_paint_reach(
    bk_ts_parse *parse, const bk_ts_colours *colours, const blk_text *text, uint32_t steps);

/// Paints the start of a part, up to where the tokens fit.
bk_ts_paint_result bk_ts_paint(bk_ts_parse *parse, const bk_ts_colours *colours,
    const blk_text *text, bk_ts_part part, bk_ts_paint_room *room, uint32_t steps);
