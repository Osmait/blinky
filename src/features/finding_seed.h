// What the box of find takes from the selections when it opens: the text to search, and the parts
// of the text where it searches. In Monaco, `getSelectionSearchString` and `toggleSearchScope`.
#pragma once

#include "base/result.h"
#include "features/finding.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_editor bk_editor;

typedef struct bk_seed_options {
    bool is_multiple;   // Also a selection of several lines. False is `single`.
    bool is_only_taken; // Nothing for a cursor without a selection. Or else, the word there.
    bool is_regex;      // What a pattern reads in its own way is escaped.
} bk_seed_options;

/// Writes what to search for from the first selection and says how
/// long it is. `BK_NOTHING_TO_DO` if it gives nothing, and `BK_LIMIT_REACHED` if there is no room.
bk_result bk_finding_seed(bk_editor *editor, const bk_seed_options *options, uint8_t *text,
    uint32_t text_max, uint32_t *text_bytes);

/// Searches only in the selections, as `bk_finding_scopes_set`. `BK_NOTHING_TO_DO` if all of them
/// are empty. If `is_trimmed`, an empty one does not count, and one that ends where a line starts
/// ends with the line before: that is what the button does, and not what opening the box does.
bk_result bk_finding_scopes_take(bk_finding *self, bool is_trimmed, bool is_moving);
