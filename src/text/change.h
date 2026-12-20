// What one change did to the text.
#pragma once

#include "base/tree_nodes.h"

/// In a list, the places of each change are the ones of its own moment.
typedef struct ed_change {
    ed_tree_sums start;
    ed_tree_sums end_old;
    ed_tree_sums end_new;
} ed_change;
