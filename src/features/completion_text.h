// Two texts compared as JavaScript does, which is by units of UTF-16.
#pragma once

#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// Below zero if `a` goes first, and zero if they are the same.
int32_t bk_completion_text_compare(bk_name a, bk_name b);

/// The start of a text as a number. If the ones of two texts are not the same, the lower one goes
/// first; if they are, only the texts say it.
uint64_t bk_completion_text_key(bk_name text);

bool bk_completion_text_is_same(bk_name a, bk_name b);

/// Whether `compareIgnoreCase` of Monaco says that they are the same.
bool bk_completion_text_is_alike(bk_name a, bk_name b);

/// Writes a text in lower case, as `toLowerCase`, and says how many bytes it has. If it does not
/// fit in `to_max`, what is there is not of use.
uint32_t bk_completion_text_lower(bk_name text, uint8_t *to, uint32_t to_max);

/// Whether `Number` of JavaScript reads it as a number.
bool bk_completion_text_is_number(bk_name text);

/// How many units of UTF-16 it has.
uint32_t bk_completion_text_units(bk_name text);

/// The byte that is so many units before the end, or 0 if there are not so many. A letter is never
/// cut: the one with that unit is in.
uint32_t bk_completion_text_from_end(bk_name text, uint32_t units);

/// A number for a text, to find it soon in a table. Other texts may have the same one.
uint32_t bk_completion_text_hash(bk_name text);
