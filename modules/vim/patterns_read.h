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
    bk_vim_text written; // The letter with its marks. Only of a `BK_VIM_TOKEN_LETTER`.
} bk_vim_token;

typedef enum bk_vim_atom {
    BK_VIM_ATOM_NONE,  // At the start, or after something that ends.
    BK_VIM_ATOM_ONCE,  // It takes no letters, and no `*` goes after it, as after `\zs` and `\@=`.
    BK_VIM_ATOM_PLACE, // It takes no letters.
    BK_VIM_ATOM_LETTERS,
    BK_VIM_ATOM_REPEATED,
} bk_vim_atom;

/// A parenthesis that is open, or the whole pattern.
typedef struct bk_vim_level {
    uint32_t group;         // Where it starts in what is written.
    uint32_t part;          // The same of the last concat: what an "and" ends.
    uint32_t groups_before; // How many of JavaScript there were.
    uint32_t groups_part;   // The same where `part` starts.
    uint32_t number;        // The one of Vim, or zero.
    bool takes_some;        // The atoms of the last concat cannot all be of no letters.
    bool may_take_none;     // One of the branches before may.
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
    uint32_t atom_least; // How many times it goes, at least.
    bool atom_has_all;   // It goes as many times as it can.
    uint32_t break_last; // After the start of the last one that takes line breaks, or zero.
    bk_vim_atom atom;
    uint32_t atom_groups;  // How many of JavaScript there are in it.
    bool atom_may_be_none; // It may take no letters, as with a `*`, or a group with an empty side.
    uint32_t groups_none;  // A bit for each group of Vim that may take none.
    bool at_start;         // Of a branch, where `^` is the start of a line, and `*` a letter.
    bool at_break;         // After `\n`, where `^` is that too.
    bool folds;
    bool class_has_zero; // The letter 10 was in a range of the last `[...]`.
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

/// The `]` of a `[...]`, or the end of the text if nobody closed it: `skip_anyof` of Vim. `at` is
/// after the `[`. Who looks for the end of a pattern and who reads it have to agree.
uint32_t bk_vim_reading_closed(bk_vim_text text, uint32_t at);

/// The number after `\%d`, `\%x`, `\%u`, `\%U` or `\%o`. BK_VIM_NOWHERE if it is of no letter.
uint32_t bk_vim_reading_code(bk_vim_reading *read, uint32_t kind);
