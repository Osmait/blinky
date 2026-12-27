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

#define BK_LEXER_PLACES 64U

/// Between two tokens of a line, where one can go on.
typedef struct bk_lexer_place {
    uint32_t at; // Zero for none.
    uint32_t stack;
    uint32_t type;  // Of the token before it.
    uint32_t reach; // The last byte that somebody looked at to get here.
    uint64_t steps_left;
} bk_lexer_place;

/// A rule that is only a repetition of one set, as the one of the blanks, and that matched from a
/// place of the line: every letter from `at` to `end` is of its set.
typedef struct bk_lexer_run {
    uint32_t rule;
    uint32_t at;
    uint32_t end; // Zero for none.
} bk_lexer_run;

/// Places of one line, each one the last known in its part of it. They are of no use after the
/// lexer forgets states.
typedef struct bk_lexer_places {
    bk_lexer_place items[BK_LEXER_PLACES];
    bk_lexer_run run; // The last long one: no place is inside of a token.
    uint32_t part_bytes;
} bk_lexer_places;

/// For another line, of so many bytes. There are no places.
void bk_lexer_places_open(bk_lexer_places *places, uint32_t size_bytes);

/// The type of the token that has a column, as with `bk_lexer_colour`, but what comes after that
/// token is not read, and may not be good. `places` are of a line with the same bytes before the
/// column: with them it does not start again from the start of the line. If the outcome is not
/// good, it has no colour.
bk_line_outcome bk_lexer_type_at(bk_lexer *lexer, uint32_t state, const bk_line_text *line,
    uint32_t column, bk_lexer_places *places, uint32_t *type);

/// How far to read a line, and the places between its tokens that are left on the way.
typedef struct bk_lexer_walk {
    bk_lexer_place from; // Where it goes on. Its `at` is zero for the start of the line.
    bk_lexer_place *places;
    uint32_t places_max;
    uint32_t count;
    uint32_t first; // Only the places from this byte on are left,
    uint32_t every; // and with so many bytes, or more, from one to the next one.
    uint32_t until; // It stops at the first place that is not before this byte, or without room.
} bk_lexer_walk;

/// The tokens of a line from a place on, as `bk_lexer_colour` gives them. There are no places
/// inside of another language, nor after it.
void bk_lexer_walk_line(bk_lexer *lexer, uint32_t state, const bk_line_text *line,
    bk_lexer_walk *walk, bk_line_colours *colours);
