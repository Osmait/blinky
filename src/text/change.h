// What one change did to the text.
#pragma once

#include "base/tree_nodes.h"

/// In a list, the places of each change are the ones of its own moment.
typedef struct blk_change {
    blk_tree_sums start;
    blk_tree_sums end_old;
    blk_tree_sums end_new;
} blk_change;
