// A pattern of Vim, written as one of JavaScript, which is what Blinky runs. There is no other
// engine: `:help pattern` is read once, from left to right, and what each atom means goes out as
// another text.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// How the pattern is read. A `\c` in it wins over `ignores_case`, and a capital letter if
/// `is_smart`.
typedef struct bk_vim_pattern_how {
    const bk_vim_keywords *keywords;
    bk_vim_text last; // What `~` is: the last text of `:s`.
    bool is_magic;
    bool ignores_case;
    bool is_smart;
    bool ends_with_break; // The last line break of the text is the end of the last line.
} bk_vim_pattern_how;

typedef struct bk_vim_pattern {
    bk_vim_text source; // In the room of the key.
    bk_vim_pattern_groups groups;
    bool ignores_case;
    bk_vim_text error; // Without letters, there is none. One that ends in a blank wants the
                       // pattern after it.
} bk_vim_pattern;

bk_vim_pattern bk_vim_pattern_read(
    bk_vim_scratch *scratch, bk_vim_text source, const bk_vim_pattern_how *how);

/// Where a pattern that starts at `first` ends: at its sign, or at the end of the text. One with a
/// backslash, or inside of `[...]`, is a letter of it, and a `[` that nobody closes takes the rest.
uint32_t bk_vim_pattern_end(bk_vim_text text, uint32_t first, uint8_t sign, bool is_magic);

/// The pattern that was written between two signs. It keeps its backslashes, so in `:g.a\.b.` it
/// is `a\.b`. Only the `\?` of one between two `?` is that letter, for it could not be written
/// there without it. Inside of `[...]` it stays too.
bk_vim_text bk_vim_pattern_between(
    bk_vim_scratch *scratch, bk_vim_text written, uint8_t sign, bool is_magic);

/// Whether a pattern finds both cases of a letter.
bool bk_vim_pattern_folds(bk_vim_text source, bool ignores_case, bool is_smart);
