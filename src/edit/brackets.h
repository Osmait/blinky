// The pairs of brackets of a text, as the bracket tree of Monaco has them, for what typing asks.
// Whoever keeps the brackets of the document up to date answers (`bk_brackets_index`). Without it,
// or where it does not reach, each question reads the text from its start, with the stack that the
// parser of Monaco would have, and the tokens of each line it reads. The answer is the same.

#pragma once

#include "base/arena.h"
#include "edit/brackets_kept.h"
#include "edit/tokens.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BRACKETS_DEPTH_MAX 150U     // Monaco reads an open bracket deeper than that as text.
#define BK_BRACKETS_UNITS_MAX 5000000U // Of a text: `canBuildAST` of Monaco.
#define BK_BRACKETS_TEXTS_MAX 128U     // Of `brackets` of one language.

typedef struct bk_bracket_text {
    uint32_t name;
    bool is_close;
    bool is_word; // Only letters, digits, `_` and spaces: it needs a word boundary on each side.
} bk_bracket_text;

typedef struct bk_bracket_open {
    uint64_t start; // In bytes of the text.
    uint32_t kind;  // As `rules/bracket_kinds.h` numbers them.
} bk_bracket_open;

/// A question about a place of the text as it is now.
typedef struct bk_brackets_question {
    const bk_reader *reader;
    const bk_tokens *tokens; // Of the command, which says what the brackets are read with.
    uint32_t kind;           // The bracket that it is about.
    uint64_t place;
} bk_brackets_question;

typedef enum bk_brackets_answer {
    BK_BRACKETS_UNKNOWN, // Read the text.
    BK_BRACKETS_NO,
    BK_BRACKETS_YES,
} bk_brackets_answer;

/// What a layer above gives: the same answers as the two functions at the end of this file. Every
/// line up to the one of the place, or all of them for the second, has the tokens of now, unless
/// the command goes without them.
typedef struct bk_brackets_index {
    void *context;
    bk_brackets_answer (*open_of)(
        void *context, const bk_brackets_question *question, uint64_t *open);
    bk_brackets_answer (*unmatched_after)(void *context, const bk_brackets_question *question);
} bk_brackets_index;

typedef struct bk_brackets {
    const bk_languages *languages;
    uint32_t language;
    const bk_brackets_index *index; // NULL if there is none.
    // The texts of `brackets` alone, as `RichEditBrackets` has them for electric characters: by
    // group of pairs that share a text, each text once without looking at capitals, and closing
    // if the last group that has it closes with it. `bk_brackets_rich_of` says of which language.
    bk_bracket_text *rich;
    uint32_t rich_count;
    uint32_t rich_language;
    uint32_t *groups;       // Of each pair, while the language is set.
    bk_bracket_open *opens; // The stack while a question is read.
    uint8_t *line;          // A copy of each line.
    uint32_t line_bytes_max;
    bk_brackets_kept kept; // Used if `bk_brackets_kept_follow` was called with it.
} bk_brackets;

bk_brackets bk_brackets_create(bk_arena *arena, uint32_t line_bytes_max);

/// The language of the text. A token of another one has the brackets of its own.
void bk_brackets_language(bk_brackets *brackets, const bk_languages *languages, uint32_t language);

/// `rich` has the texts of this language from here on, which may be one inside of the one of the
/// text.
void bk_brackets_rich_of(bk_brackets *brackets, uint32_t language);

/// NULL for none. It lives until there is another one.
void bk_brackets_index_set(bk_brackets *brackets, const bk_brackets_index *index);

/// `findMatchingBracketUp`: the start of the open bracket that a closing text closes, of the last
/// pair that has `place` inside or at an end. False if there is none, or if the tokens of a line
/// up to its own are not ready: then the ask has the need. Only brackets in plain tokens count.
bool bk_brackets_open_of(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t close, uint64_t place, uint64_t *open);

/// `hasUnmatchedClosingBracketAfter`: whether a closing bracket that nothing opens, and that could
/// close `open`, starts at `place` or after. False until every line has its tokens, as Monaco.
/// `last` is of one command.
bool bk_brackets_unmatched_after(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t open, uint64_t place, bk_brackets_last *last);
