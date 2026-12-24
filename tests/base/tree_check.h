// Whether a tree is well made, for the tests of who has one.
#pragma once

#include "base/tree_nodes.h"

#include <stdint.h>

/// Goes over the whole tree, and stops the program if a sum, a level or a count is wrong.
void tree_check(const bk_tree_nodes *nodes, uint32_t root);
