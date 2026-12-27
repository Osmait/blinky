// The brackets of the languages: which texts open a pair and which ones close it, and where they
// are in a line, as `LanguageBracketsConfiguration` and `BracketTokens` of Monaco have them.
#pragma once

#include "base/arena.h"
#include "base/assert.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BRACKET_KINDS_MAX 128U // Of one language. More than that are not brackets here.
#define BK_BRACKET_NONE 0U        // Kinds go from 1 on.
#define BK_BRACKET_WORDS 2U       // Of 64 bits: one bit for each kind of a language.

typedef struct bk_language bk_language;
typedef struct bk_languages bk_languages;
typedef struct bk_pair bk_pair;

/// One text of brackets of one language. A text that opens and closes only closes, as in Monaco.
typedef struct bk_bracket_kind {
    uint64_t opens[BK_BRACKET_WORDS];   // Of one that closes: the kinds that it closes, by index.
    uint64_t colours[BK_BRACKET_WORDS]; // The ones of `colorizedBracketPairs` among those.
    uint32_t name;
    uint32_t language;
    uint32_t size;  // In bytes.
    uint16_t index; // Among the ones of its language.
    uint16_t same;  // The kind that its text without capitals has, or `BK_BRACKET_NONE`.
    bool is_close;
    bool is_bound_before; // `\b`: it starts with a letter, a digit, `_` or a space.
    bool is_bound_after;
    bool is_doubtful; // It opens, and something closes it without colours.
} bk_bracket_kind;

/// What a language has of them, from the greatest text to the smallest, as the alternatives of the
/// pattern of Monaco.
typedef struct bk_bracket_list {
    uint64_t starts[4]; // The bytes that start one, with capitals and without them.
    uint32_t first;
    uint32_t count;
    // Each one is only a sign, as `(`: whether a byte is a bracket depends on nothing beside it.
    bool are_signs;
} bk_bracket_list;

typedef struct bk_bracket_kinds {
    bk_bracket_kind *kinds; // The first one is not used.
    bk_bracket_list *lists; // One for each language.
    uint32_t count;         // With the first one.
} bk_bracket_kinds;

/// At most how many a language with these pairs has.
uint32_t bk_bracket_kinds_room(const bk_pair *pairs, uint32_t pairs_count);

/// While the languages are made: takes the room for so many, over an arena that may only measure.
bk_bracket_kinds bk_bracket_kinds_create(bk_arena *arena, uint32_t kinds, uint32_t languages);

/// Adds the ones of a language that is loaded. The languages go in order.
void bk_bracket_kinds_add(bk_bracket_kinds *kinds, const bk_names *names,
    const bk_language *language, uint32_t language_index);

const bk_bracket_kind *bk_bracket_kind_at(const bk_languages *languages, uint32_t kind);

/// The kind of a text of a language, with its capitals. `BK_BRACKET_NONE` if it is not a bracket.
uint32_t bk_bracket_kind_of(const bk_languages *languages, uint32_t language, uint32_t name);

/// Whether one kind closes the other: `closes`, and `closesColorized`. The first one is asked for
/// each open bracket around a closing one.
static inline bool bk_bracket_closes(const bk_bracket_kind *close, const bk_bracket_kind *open) {
    BK_ASSERT(close->is_close);
    BK_ASSERT(open->index < BK_BRACKET_KINDS_MAX);
    if (close->language != open->language) return false;
    return ((close->opens[open->index / 64U] >> (open->index % 64U)) & 1U) != 0;
}
bool bk_bracket_closes_coloured(const bk_bracket_kind *close, const bk_bracket_kind *open);

/// Whether two texts are the same as `toLowerCase` of JavaScript makes them. Only ASCII letters
/// have capitals here.
bool bk_brackets_is_same_text(bk_name one, bk_name other);

/// What is left to read of a token.
typedef struct bk_bracket_part {
    const uint8_t *line;
    uint32_t from;
    uint32_t end;
} bk_bracket_part;

/// The next bracket of a token of a language, as the tokenizer of the bracket tree finds it: its
/// kind and where it starts. The part goes on after it. `BK_BRACKET_NONE` if there are no more.
uint32_t bk_bracket_next(
    const bk_languages *languages, uint32_t language, bk_bracket_part *part, uint32_t *start);
