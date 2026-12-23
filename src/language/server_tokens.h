// The numbers that a language server answers for its semantic tokens, as tokens of
// `given_tokens.h`. `toMultilineTokens2` of Monaco, and the changes that it makes to the numbers of
// the answer before.
//
// Each token is five numbers: how many lines and columns it is after the one before, how many
// columns it has, its type, and one bit for each of its modifiers. What a server says may be wrong
// in any way, and then only the tokens that make no sense are left out.
#pragma once

#include "base/result.h"
#include "language/given_tokens.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdint.h>

#define BK_SERVER_TOKEN_NUMBERS 5U

/// The number that the app has for a type and its modifiers, or `BK_GIVEN_NONE` if it paints
/// nothing for them. Such a token is as if it had not come.
typedef uint32_t (*bk_server_value)(void *context, uint32_t type, uint32_t modifiers);

typedef struct bk_server_tokens {
    const uint32_t *numbers;
    uint32_t count;       // Of numbers. What is left after the last five says nothing.
    bk_encoding encoding; // Of the columns.
    bk_server_value value_of;
    void *context;
} bk_server_tokens;

/// Writes the tokens as they are in the text that the server saw, in order and without any over
/// another. There is room for one for each five numbers. Returns how many there are. `*wrong` is
/// how many made no sense: before the one that came before, over it, or without letters.
uint32_t bk_server_tokens_read(
    const bk_reader *reader, const bk_server_tokens *said, bk_given_token *tokens, uint32_t *wrong);

/// Some numbers instead of others, from one of the answer before: `SemanticTokensEdit`.
typedef struct bk_server_edit {
    uint32_t start;
    uint32_t removed;
    const uint32_t *numbers;
    uint32_t count;
    uint32_t reserved;
} bk_server_edit;

typedef struct bk_server_change {
    const uint32_t *numbers; // Of the answer before.
    uint32_t count;
    const bk_server_edit *edits; // In order, and none over another.
    uint32_t edits_count;
} bk_server_change;

/// Writes the numbers of the new answer. `BK_INVALID` if the edits are not of that answer, and
/// `BK_LIMIT_REACHED` if there are more than `max`: then it has to be asked for whole.
bk_result bk_server_tokens_change(
    const bk_server_change *change, uint32_t *numbers, uint32_t max, uint32_t *count);
