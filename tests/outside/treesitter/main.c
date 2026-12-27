// An app with a tree-sitter of its own beside the module of Blinky: what it includes is its own.
#define BLK_UNSTABLE
#include <blinky_treesitter.h>
#include <tree_sitter/api.h>

#include <stdio.h>

int main(void) {
#ifdef TREE_SITTER_OF_THE_APP
    // The one of Blinky is linked too.
    return blk_ts_grammar_json() != NULL ? 0 : 1;
#else
    (void)fputs("The header of tree-sitter is the one that Blinky keeps\n", stderr);
    return 1;
#endif
}
