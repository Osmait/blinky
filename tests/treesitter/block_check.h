// What only the tests of the block of tree-sitter need.
#pragma once

#include "treesitter/block.h"

/// Walks all of a block, and ends the test if something does not add up.
void block_check(const bk_ts_block *block);
