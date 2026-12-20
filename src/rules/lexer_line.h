// Colours one line with Monarch.
#pragma once

#include "blinky.h"

#include "rules/lexer.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_line_outcome {
    BK_LINE_GOOD,
    BK_LINE_TOO_LONG, // It has no colours, and the state goes over it. Monaco does the same.
    BK_LINE_WRONG,    // The grammar has a mistake there.
    BK_LINE_SLOW,     // There were no steps left.
    BK_LINE_FULL,     // There was no room for a new state. `bk_lexer_keep_open` makes it.
} bk_line_outcome;

typedef struct bk_line_text {
    const uint8_t *text; // Valid UTF-8, without its line break.
    uint32_t size_bytes;
    bool has_newline;
} bk_line_text;

typedef struct bk_line_colours {
    blk_token *tokens;
    uint32_t tokens_max;
    uint32_t tokens_count;
    bool is_cut;    // There were more tokens than room for them.
    uint32_t state; // At the end. If the outcome is not good, the one before the line.
    bk_line_outcome outcome;
} bk_line_colours;

/// `colours` has the room for the tokens, and gets the rest. An empty line may have none.
void bk_lexer_colour(bk_lexer *lexer, uint32_t language, uint32_t state, const bk_line_text *line,
    bk_line_colours *colours);
