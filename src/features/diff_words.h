// Changes of letters that end in the middle of a word are hard to read.
#pragma once

#include "features/diff_side.h"
#include "features/diff_slice.h"

#include <stdbool.h>

/// If most of a word changed, all of it did. With `is_part`, it is the parts of the words, as `foo`
/// in `fooBar`, and any change is enough. It writes the changes in `made`, which is not `list`, and
/// `extra` is only for its work. False if they are too many.
bool bk_diff_words(const bk_diff_slice *slices, const bk_diff_list *list, bool is_part,
    bk_diff_list *extra, bk_diff_list *made);

/// The last step. No change starts or ends in the middle of what a person sees as one letter, as in
/// Monaco, and what is between two of them is the same in both sides.
void bk_diff_words_whole(const bk_diff_slice *slices, bk_diff_list *list);
