// A set of letters while it is being made: ranges in any order, that end sorted and without holes
// between two that touch.
#pragma once

#include "base/arena.h"
#include "rules/pattern.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_set_draft {
    bk_pattern_range *ranges;
    uint32_t count;
    uint32_t count_max;
    bool is_full; // Something did not fit.
} bk_set_draft;

bk_set_draft bk_set_draft_create(bk_arena *arena, uint32_t count_max);

void bk_set_draft_clear(bk_set_draft *draft);
void bk_set_draft_add(bk_set_draft *draft, uint32_t first, uint32_t last);

/// Adds all the letters of another one, or all the ones that it does not have. The other one ends
/// sorted.
void bk_set_draft_join(bk_set_draft *draft, bk_set_draft *other, bool is_negated);

// Whether `\s` has that letter.
bool bk_letter_is_space(uint32_t letter);

// The classes `\d`, `\w` and `\s`, with the small letter.
void bk_set_draft_add_class(bk_set_draft *draft, uint32_t letter);

// A property of Unicode, as `L`, `Script=Greek` or `Math`: the ones of JavaScript, with the same
// names. False if there is none.
bool bk_set_draft_add_property(bk_set_draft *draft, const uint8_t *name, uint32_t name_bytes);

/// Adds the other cases of each letter. Without `is_unicode` there are less, as in JavaScript.
void bk_set_draft_add_cases(bk_set_draft *draft, bool is_unicode);

/// Whether two letters are the same one without looking at the case, by the same rule.
bool bk_set_letters_are_same(uint32_t left, uint32_t right, bool is_unicode);

/// Sorts it, and joins the ranges that touch.
void bk_set_draft_sort(bk_set_draft *draft);
