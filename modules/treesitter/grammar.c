// The name of one grammar for the apps. It is compiled once for each one, with its name in
// `BLK_TS_LANGUAGE`.
#define BLK_UNSTABLE
#include "blinky_treesitter.h"

#define JOIN_NOW(first, second) first##second
#define JOIN(first, second) JOIN_NOW(first, second)

// The names of tree-sitter have a prefix, which `names.h` gives.
const blk_ts_grammar *JOIN(blk_tree_sitter_, BLK_TS_LANGUAGE)(void);

const blk_ts_grammar *JOIN(blk_ts_grammar_, BLK_TS_LANGUAGE)(void) {
    return JOIN(blk_tree_sitter_, BLK_TS_LANGUAGE)();
}
