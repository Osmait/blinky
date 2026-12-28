// What a command knows of the tokens of a line (D15): the kind of code of each one, as the
// `StandardTokenType` of Monaco, and its language. A command asks for the tokens of the text as it
// is now. When they are not there it changes nothing, and says what it needs.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "rules/language.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_colours bk_colours;

/// From here to the next one, or to the end of the line. The one of the app, whose arrays are read
/// where they are: another struct with the same fields would be another type for C. `language` is
/// as the languages number them, or `BK_INDEX_NONE` for the one of the text, or
/// `BLK_LANGUAGE_UNKNOWN` for one inside that nobody knows, which has no rules: `kind` is a
/// `bk_code_kind`. `type` is its name for the lexer, which says its colour, and commands do not
/// read it. `has_brackets` is `containsBalancedBrackets`: its brackets are brackets, if it is
/// plain.
typedef blk_code_token bk_token;

typedef enum bk_tokens_source {
    BK_TOKENS_NONE,    // A plain text: every token is plain.
    BK_TOKENS_GIVEN,   // The app gives them, or a recorded test.
    BK_TOKENS_COLOURS, // The line colours of the document colour them inside the command.
} bk_tokens_source;

/// What a command needs: the tokens of a line, or the kind of code that a letter would have if it
/// were inserted there, as `getTokenTypeIfInsertingCharacter`.
typedef struct bk_tokens_need {
    uint32_t line;
    uint32_t column; // With a letter: the byte of the line where it would go.
    uint32_t letter; // A code point, or 0 for the line as it is.
} bk_tokens_need;

/// The kind of code of a letter inserted somewhere.
typedef blk_code_inserted bk_tokens_inserted;

/// Given tokens are of one version of the document, and are not ready for any other. The arrays
/// are of the app, and live until it gives others or the document changes.
typedef struct bk_tokens {
    bk_tokens_source source;
    bk_colours *colours; // Of the document of the editor, with `BK_TOKENS_COLOURS`.
    uint64_t version;
    const bk_token *tokens;     // Of every line, one after another.
    const uint32_t *line_first; // `lines_count + 1`: line L has the ones from `line_first[L]`.
    uint32_t lines_count;       // The lines from here on are not ready.
    const bk_tokens_inserted *inserted;
    uint32_t inserted_count;
    // Every line has the tokens of the text as it is now, also the ones that a source colours
    // later. Until then, a closing bracket after a place is never unmatched, as in Monaco.
    bool is_complete;
    uint32_t lines_ready; // Given: every line before this one has its tokens.
} bk_tokens;

/// What given tokens have to fit in.
typedef struct bk_tokens_bounds {
    uint32_t tokens_count;    // Of the array.
    uint32_t languages_count; // Without any, a token has the language of the text.
    uint32_t lines;           // Of the text.
} bk_tokens_bounds;

/// Whether what an app says is right, so that nobody reads out of its arrays: it goes over all of
/// them. Then it finds which lines are ready, and until then nobody uses the tokens.
bool bk_tokens_check(bk_tokens *tokens, const bk_tokens_bounds *bounds);

/// After it: whether each token starts at a letter of its line or at its end. It goes over the text
/// of the lines once.
bool bk_tokens_are_placed(const bk_tokens *tokens, const bk_reader *reader);

/// No line is ready from now on, as when a given language is not the same one any more.
void bk_tokens_forget(bk_tokens *tokens);

/// A question of a command that reads tokens: where, and what it found missing.
typedef struct bk_tokens_ask {
    const bk_tokens *tokens;
    const bk_document *document;
    bool is_without_tokens; // A line that is not ready is one that Monaco would not colour.
    uint32_t lines;         // That the line colours may still colour in this command.
    bool has_need;          // Something was not ready, and the command changes nothing.
    bk_tokens_need need;    // The first thing.
} bk_tokens_ask;

/// The tokens of a line of the text as it is now, at least one: without a source of colours, one
/// plain token. False if they are not ready, as Monaco's `isCheapToTokenize`: then the ask has the
/// need, unless it goes without tokens, and what wanted them is left out, as in Monaco.
bool bk_tokens_ask_line(bk_tokens_ask *ask, uint32_t line, const bk_token **first, uint32_t *count);

/// Whether the tokens of a line are ready, as `bk_tokens_ask_line`, for a command that only goes
/// on when they are.
bool bk_tokens_ask_ready(bk_tokens_ask *ask, uint32_t line);

/// Monaco's default tokens of a line that is not coloured: one plain token with brackets.
const bk_token *bk_tokens_plain(void);

/// Whether the tokens of every line are those of the text as it is now: a text without a source
/// of colours always is.
bool bk_tokens_ask_complete(const bk_tokens_ask *ask);

/// The kind of code of a letter inserted, as `bk_tokens_ask_line` answers.
bool bk_tokens_ask_inserting(bk_tokens_ask *ask, bk_tokens_need need, uint32_t *kind);

/// After each change of the document: line colours that miss one start again from the first line.
void bk_tokens_follow(const bk_tokens *tokens);

/// The tokens of a line of a document of `version`. False if they are not ready: a given line with
/// no tokens is not coloured yet.
bool bk_tokens_line(const bk_tokens *tokens, uint64_t version, uint32_t line,
    const bk_token **first, uint32_t *count);

/// The token at a byte of a line, as `findTokenIndexAtOffset`: the last one that starts at it or
/// before. A byte before the line is in the first one. The line has one at least.
uint32_t bk_tokens_at(const bk_token *first, uint32_t count, int64_t byte);

/// The language of a token in a text of language `own`, or `BK_INDEX_NONE` for one that has no
/// rules: the null language of Monaco.
uint32_t bk_token_language(const bk_token *token, uint32_t own);

/// The kind of code of a letter inserted. False if nobody said.
bool bk_tokens_inserting(
    const bk_tokens *tokens, uint64_t version, const bk_tokens_need *need, uint32_t *kind);
