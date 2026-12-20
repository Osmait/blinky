// What one change did to the text.
#pragma once

#include "base/tree_nodes.h"

/// In a list, the places of each change are the ones of its own moment.
typedef struct bk_change {
    bk_tree_sums start;
    bk_tree_sums end_old;
    bk_tree_sums end_new;
} bk_change;
