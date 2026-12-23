// What a branch of the tree of brackets did to the open brackets that it was read with, kept for
// the next question. A branch whose rest is too long or too deep to be played has only this
// (`bracket_rest.h`), and in a text where many brackets have no pair those are the ones near the
// root. `docs/budgets/brackets.md` says when it is still true.
#pragma once

#include "language/bracket_rest.h"
#include "language/bracket_tree.h"

#include <stdint.h>

/// What the branch `node` does after `depth` open brackets. The first time, or after others, it is
/// read. NULL if there is no room to keep it, or if it has too many kinds that close nothing.
const bk_bracket_state *bk_bracket_state_of(
    bk_bracket_tree *tree, bk_bracket_child branch, const bk_bracket_left *opens, uint32_t depth);
