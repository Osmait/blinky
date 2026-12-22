// The pairs of brackets of a text, as the bracket tree of Monaco has them. Until the tree of phase
// 4, each question reads the text from its start, with the stack that its parser would have, and
// the tokens of each line it reads.

#pragma once

#include "base/arena.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BRACKETS_DEPTH_MAX 150U     // Monaco reads an open bracket deeper than that as text.
#define BK_BRACKETS_UNITS_MAX 5000000U // Of a text: `canBuildAST` of Monaco.
#define BK_BRACKETS_TEXTS_MAX 128U     // Of one language. More than that are not brackets here.

typedef struct bk_bracket_text {
    uint32_t name;
    bool is_close; // A text that opens and closes is a closing bracket, as in Monaco.
    bool is_word;  // Only letters, digits, `_` and spaces: it needs a word boundary on each side.
} bk_bracket_text;

typedef struct bk_bracket_open {
    uint64_t start; // In bytes of the text.
    uint32_t name;
} bk_bracket_open;

typedef struct bk_brackets {
    const bk_languages *languages;
    uint32_t language;
    bk_bracket_text *texts; // From the greatest to the smallest, as the alternatives of Monaco.
    uint32_t texts_count;
    // The texts of `brackets` alone, as `RichEditBrackets` has them for electric characters: by
    // group of pairs that share a text, each text once without looking at capitals, and closing
    // if the last group that has it closes with it.
    bk_bracket_text *rich;
    uint32_t rich_count;
    uint32_t *groups;       // Of each pair, while the language is set.
    bk_bracket_open *opens; // The stack while a question is read.
    uint8_t *line;          // A copy of each line.
    uint32_t line_bytes_max;
} bk_brackets;

bk_brackets bk_brackets_create(bk_arena *arena, uint32_t line_bytes_max);

/// The brackets of a language: the pairs of `brackets` and `colorizedBracketPairs`.
void bk_brackets_language(bk_brackets *brackets, const bk_languages *languages, uint32_t language);

/// Whether two texts are the same as `toLowerCase` of JavaScript makes them. Only ASCII letters
/// have capitals here.
bool bk_brackets_is_same_text(bk_name one, bk_name other);

/// `findMatchingBracketUp`: the start of the open bracket that a closing text closes, of the last
/// pair that has `place` inside or at an end. False if there is none, or if the tokens of a line
/// up to its own are not ready: then the ask has the need. Only brackets in plain tokens count.
bool bk_brackets_open_of(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t close, uint64_t place, uint64_t *open);

/// `hasUnmatchedClosingBracketAfter`: whether a closing bracket that nothing opens, and that could
/// close `open`, starts at `place` or after. False until every line has its tokens, as Monaco.
bool bk_brackets_unmatched_after(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t open, uint64_t place);
