// The rest of some brackets: what is left when the pairs that close inside of them are taken out,
// so that playing it after any brackets leaves open what playing all of them would.
//
// A closing bracket goes to the nearest open one that it closes, and the ones above that one stay
// without closing. If there is none it changes nothing. So a pair leaves the rest only when there
// is no closing bracket between both that is still there: that one may close something from
// before, and take the open one with it.
#pragma once

#include "edit/brackets.h"
#include "language/bracket_tree.h"

#include <stdbool.h>
#include <stdint.h>

/// Makes again the rests that an edit left stale. Every question does it first.
void bk_bracket_rest_settle(bk_bracket_tree *tree);

/// How many entries a node has in its rest, which is there, and each one of them. The ones of a
/// leaf are items.
uint32_t bk_bracket_rest_count(const bk_bracket_node *node);
bk_bracket_run bk_bracket_rest_at(const bk_bracket_node *node, bool is_leaf, uint32_t entry);

/// An open bracket of the rest of a node.
typedef struct bk_bracket_left {
    uint32_t node;
    uint32_t before; // The last key before that node.
    uint16_t kind;
    uint8_t level; // Of the node: 0 for the root.
    uint8_t entry;
    uint8_t nth; // In its entry. The stack is not deeper than this counts.
} bk_bracket_left;

/// The key of one, whose node has its rest.
uint32_t bk_bracket_rest_key(const bk_bracket_tree *tree, bk_bracket_left open);
