// `/`, `n`, `*` and `gn`.
#pragma once

#include "vim/matches.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include "blinky_vim.h"

#include <stdbool.h>
#include <stdint.h>

/// `searchit` of Vim: from where to look, and what counts as a match there.
typedef struct bk_vim_seek {
    bk_vim_place from;
    bool is_forward;
    bool wraps;
    bool takes_start; // Also one that starts just there.
    bool is_whole;    // From before the text, where also an empty match in an empty line counts.
    bool by_end;      // What has to be after or before the place is its last letter.
} bk_vim_seek;

/// Looks for the pattern that is ready. `has_wrapped` says that it went round the text.
bk_vim_found bk_vim_seek_find(
    bk_vim_window *window, const bk_vim_seek *seek, bk_vim_match *match, bool *has_wrapped);

/// Both ends of a match, as `searchit` leaves them: the first one is where it goes on from.
typedef struct bk_vim_search_ends {
    bk_vim_place place;
    bk_vim_place other;
    bool takes_end; // It goes over the end of the last line, and no place is after that one.
} bk_vim_search_ends;

/// With `by_end`, the first one is the last letter of the match, if it has any.
bk_vim_search_ends bk_vim_search_ends_of(
    const bk_vim_window *window, const bk_vim_match *match, bool by_end);

/// How many are left of `count` after one that starts at a place. When the search is back at the
/// first one, it does not go round the text again for nothing.
uint32_t bk_vim_seek_left(uint32_t count, uint32_t left, uint32_t place, uint32_t *first);

/// The one that `n` looks for. It goes in the history and in the register `"/`. The offset of the
/// last one stays, as after `:s` and `:g` of Vim.
bool bk_vim_search_keep(bk_vim_window *window, bk_vim_text pattern, bool is_forward);

/// The same for the one of a `:s`, which is not what `\\/` looks for.
bool bk_vim_search_keep_sub(bk_vim_window *window, bk_vim_text pattern, bool is_forward);

/// The one of `:let @/`. `n` goes forward from then on, and nobody looked for it, so it is not
/// among the ones that Up gives.
bool bk_vim_search_let(bk_vim_window *window, bk_vim_text pattern);

/// Says why a search has nothing. Always false.
bool bk_vim_search_missed(
    bk_vim_window *window, bk_vim_found found, bk_vim_text pattern, bool is_forward);

/// `n`, `N`, `*` and `#`.
bool bk_vim_search_find(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target);

/// The word where the cursor is or after it, as `*` finds it, or with `is_big` what is there
/// between blanks. False, with a message, if there is none.
bool bk_vim_search_under(bk_vim_window *window, bk_vim_place at, bool is_big, bk_vim_text *word);

/// The line of `/` or `?` was typed.
bool bk_vim_search_run(bk_vim_window *window, bk_vim_text line, bool is_forward, uint32_t count);

/// `gn` and `gN`.
bool bk_vim_search_select(bk_vim_window *window, bool is_back);

/// `'incsearch'`: the line so far. It says nothing if it makes no sense yet.
void bk_vim_search_type(bk_vim_window *window, bk_vim_text line, bool is_forward);

/// The app is told that the matches are others.
void bk_vim_search_tell(bk_vim_window *window);

/// What the app wants to draw.
typedef struct bk_vim_matches_asked {
    uint64_t start;
    uint64_t end;
    blk_vim_match *matches;
    uint32_t matches_max;
} bk_vim_matches_asked;

/// How many there are, which may be more than the ones that fit.
uint32_t bk_vim_search_matches(bk_vim_window *window, const bk_vim_matches_asked *asked);
