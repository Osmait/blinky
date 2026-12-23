// How far from the cursor the closest use of the word of a proposal is, in blocks: what
// `suggest.localityBonus` orders by. `wordDistance.ts` of Monaco.
#pragma once

#include "base/arena.h"
#include "features/completion_list.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// The distance of a word that is not in the text around, and of a keyword.
#define BK_COMPLETION_FAR (2U << 20U)
/// If the smallest block is larger, there are no distances: Monaco looks in another thread.
#define BK_COMPLETION_NEAR_BYTES_MAX (1U << 20U)

typedef struct bk_completion_near {
    uint32_t *slots; // The first item with each label, plus one, or 0.
    uint32_t *same;  // For each item, the first one with its label.
    uint32_t *distances;
    uint32_t count_max; // Zero if there is no room for them.
} bk_completion_near;

/// A pair of brackets around the cursor, in bytes of the document.
typedef struct bk_completion_block {
    uint32_t start;
    uint32_t end;
} bk_completion_block;

typedef struct bk_completion_near_ask {
    const bk_reader *reader;
    const bk_language *language; // Of the text, or NULL.
    bk_pattern_room *room;
    uint8_t *line; // Room for a line.
    uint32_t line_bytes_max;
    const bk_completion_block *blocks; // From the smallest one.
    uint32_t blocks_count;
    uint32_t line_at; // Where the list was asked.
    bk_name word;     // From its start to the cursor. Its other uses do not count.
} bk_completion_near_ask;

bk_completion_near bk_completion_near_create(bk_arena *arena, uint32_t count_max);

/// The distance of each item, or NULL if there are none: no blocks, too many items, or a text that
/// is too long. They are valid until the next time.
const uint32_t *bk_completion_near_find(
    bk_completion_near *near, const bk_completion_list *list, const bk_completion_near_ask *ask);
