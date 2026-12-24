// What the files that read a pattern share.
#pragma once

#include "vim/patterns.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_VIM_PATTERN_DEPTH 48U

typedef enum bk_vim_token_kind {
    BK_VIM_TOKEN_END,
    BK_VIM_TOKEN_LETTER, // It is itself.
    BK_VIM_TOKEN_MAGIC,  // A sign with its special meaning.
    BK_VIM_TOKEN_ESCAPE, // A backslash and a letter or a digit.
} bk_vim_token_kind;

typedef struct bk_vim_token {
    bk_vim_token_kind kind;
    uint32_t letter;
} bk_vim_token;

typedef enum bk_vim_atom {
    BK_VIM_ATOM_NONE,  // At the start, or after something that ends.
    BK_VIM_ATOM_PLACE, // It takes no letters.
    BK_VIM_ATOM_LETTERS,
    BK_VIM_ATOM_REPEATED,
} bk_vim_atom;

/// A parenthesis that is open, or the whole pattern.
typedef struct bk_vim_level {
    uint32_t group; // Where it starts in what is written.
    uint32_t part;  // The same of the last concat: what an "and" ends.
} bk_vim_level;

typedef struct bk_vim_reading {
    const bk_vim_pattern_how *how;
    bk_vim_text source;
    uint32_t at;
    uint32_t magic; // `v`, `m`, `M` or `V`.
    bk_vim_build out;
    bk_vim_level levels[BK_VIM_PATTERN_DEPTH];
    uint32_t depth;
    uint32_t atom_first; // Where the last atom starts in what is written.
    bk_vim_atom atom;
    bool at_start; // Of a branch, where `^` is the start of a line, and `*` a letter.
    bool at_break; // After `\n`, where `^` is that too.
    bool folds;
    uint32_t groups;     // Of JavaScript.
    uint32_t groups_vim; // Of Vim.
    bk_vim_pattern_groups found;
    bk_vim_text error;
} bk_vim_reading;

/// Answers false, always.
bool bk_vim_reading_fail(bk_vim_reading *read, bk_vim_text error);

/// A letter, as it is written outside of a class and inside of one.
void bk_vim_reading_letter(bk_vim_build *out, uint32_t letter);
void bk_vim_reading_class_letter(bk_vim_build *out, uint32_t letter);

/// The class of a letter after a backslash, as the `s` of the blanks. False if there is no such
/// class. `has_break` takes the end of the line too.
bool bk_vim_reading_class(bk_vim_reading *read, uint32_t letter, bool has_break);

/// The start or the end of a word: `<` or `>` after a backslash.
void bk_vim_reading_word(bk_vim_reading *read, bool is_start);

/// After the `[`.
bool bk_vim_reading_collection(bk_vim_reading *read, bool has_break);

/// The number after `\%d`, `\%x`, `\%u`, `\%U` or `\%o`. BK_VIM_NOWHERE if it is of no letter.
uint32_t bk_vim_reading_code(bk_vim_reading *read, uint32_t kind);
