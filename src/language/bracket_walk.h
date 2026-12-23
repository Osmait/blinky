// Goes over the brackets of a text from its start, with the open ones on a stack as the parser of
// Monaco has them. It plays the rest of a node instead of its brackets when that is the same, so
// it gets to any place in a time that grows as a logarithm while few of them have no pair
// (`docs/budgets/brackets.md`).
#pragma once

#include "language/bracket_rest.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"

#include <stdbool.h>
#include <stdint.h>

/// What a closing bracket did not find: none of the first `clear` open ones is of its pairs. With
/// many that nothing closes, each one would look at all the stack again.
typedef struct bk_bracket_miss {
    uint32_t kind; // `BK_BRACKET_NONE` for none.
    uint32_t clear;
} bk_bracket_miss;

#define BK_BRACKET_MISSES 4U

typedef struct bk_bracket_walk {
    bk_bracket_tree *tree; // It only changes what it keeps for the next question.
    // Where an open one is stays in the rest of a node until somebody asks. Without a node,
    // `before` is its key.
    bk_bracket_left opens[BK_BRACKETS_DEPTH_MAX];
    uint32_t depth;
    bk_bracket_miss misses[BK_BRACKET_MISSES];
    uint32_t misses_next; // The one that the next new kind takes.
    bk_bracket_path path; // The next item.
    bool is_end;          // There are no more.
    uint32_t steps;       // How many items and nodes it looked at. The tests hold it.
} bk_bracket_walk;

/// Where a walk stops: before the first item that does one of these.
typedef struct bk_bracket_goal {
    uint32_t key;                      // It has this key, or a later one.
    uint32_t floor;                    // It leaves less than so many open. Zero for never.
    const bk_bracket_kind *unexpected; // It closes nothing, and could close this. NULL for never.
    bool is_paired;                    // It opens or closes a pair: it is not text, nor unexpected.
} bk_bracket_goal;

typedef enum bk_bracket_role {
    BK_BRACKET_TEXT, // No bracket, or one that opens where it is too deep.
    BK_BRACKET_OPENS,
    BK_BRACKET_CLOSES,
    BK_BRACKET_UNEXPECTED,
} bk_bracket_role;

/// An item, once a walk is before it.
typedef struct bk_bracket_step {
    bk_bracket_role role;
    uint32_t key;
    uint32_t kind;
    uint32_t closed; // Of one that closes: the place in the stack of what it closes.
} bk_bracket_step;

/// Before the first item. The tree does not change while it goes, and its rests are there.
bk_bracket_walk bk_bracket_walk_start(bk_bracket_tree *tree);

/// Before the first item with this key or a later one. While they are close, one question after
/// another starts where the one before did, and not at the start of the text.
bk_bracket_walk bk_bracket_walk_start_near(bk_bracket_tree *tree, uint32_t key);

/// Goes on up to the goal. False if it got to the end first.
bool bk_bracket_walk_to(bk_bracket_walk *walk, const bk_bracket_goal *goal);

/// What the next item is. There is one.
bk_bracket_step bk_bracket_walk_step(bk_bracket_walk *walk);

/// Goes over the next item, which is `step`.
void bk_bracket_walk_over(bk_bracket_walk *walk, const bk_bracket_step *step);

/// The key of an open bracket.
uint32_t bk_bracket_left_key(const bk_bracket_walk *walk, uint32_t index);
