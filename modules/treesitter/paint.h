// From what a query finds in a tree to tokens: in order, and none over another.
#pragma once

#include "base/arena.h"
#include "language/given_tokens.h"
#include "rules/pattern_match.h"
#include "text/reader.h"
#include "treesitter/colours.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stdint.h>

/// Nodes with a colour, one inside of another. A deeper one has the colour of the last of them.
#define TS_NESTED_MAX 64U

typedef struct ts_nested {
    uint32_t end;
    uint32_t value;
} ts_nested;

/// Where the tokens of a part are made. The nodes come by their start.
typedef struct ts_flat {
    bk_given_token *tokens;
    uint32_t max;
    uint32_t count;
    uint32_t place;                  // Everything before it is written.
    uint32_t end;                    // Of the part.
    ts_nested nested[TS_NESTED_MAX]; // The outer ones first.
    uint32_t nested_count;
    bool is_full; // Then the part ends at `place`.
} ts_flat;

/// `max` is at least one.
void ts_flat_open(ts_flat *flat, ts_part part, bk_given_token *tokens, uint32_t max);

/// A node with a colour. It starts where the last one or after it, and of two with the same letters
/// the last one counts.
void ts_flat_add(ts_flat *flat, ts_part node, uint32_t value);

/// Writes what is left.
void ts_flat_close(ts_flat *flat);

/// Paints the start of a part, up to where the tokens fit, and answers it. Where it ends, another
/// one goes on. `is_lost` says that the block was full, and then the tree is not there any more.
typedef struct ts_painted {
    ts_part part;
    uint32_t count;
    bool is_lost;
} ts_painted;

typedef struct ts_paint_room {
    bk_given_token *tokens;
    uint32_t tokens_max;
    bk_pattern_room *patterns;
} ts_paint_room;

ts_painted ts_paint(ts_parse *parse, const ts_colours *colours, const bk_reader *text, ts_part part,
    const ts_paint_room *room);
