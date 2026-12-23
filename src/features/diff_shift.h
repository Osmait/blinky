// A change that only adds or only takes away can often move: to add `foo, ` after `bar, ` is the
// same as to add `, foo` after `bar`. Here each one goes to the place that people expect, and two
// that can be together are one.
#pragma once

#include "features/diff_side.h"

void bk_diff_shift(const bk_diff_side *sides, bk_diff_list *list);
