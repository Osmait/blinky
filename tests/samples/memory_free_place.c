// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// A place that nobody has is read, in the structure that the first letter of the argument says.
#include "base/arena.h"
#include "base/result.h"
#include "features/diff_walk.h"
#include "language/bracket_tree.h"
#include "language/given_tokens.h"
#include "language/indents.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/app.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[1U << 22U];

static int name_read(bk_arena *arena) {
    bk_names names = bk_names_create(arena, 4, 64, 0);
    bk_names_clear(&names);
    const bk_name letters = {.text = (const uint8_t *)"abcdefgh", .size = 8};
    const bk_name kept = bk_names_at(&names, bk_names_add(&names, letters));
    const uint64_t none = 0;
    bk_names_keep(&names, &none);
    return kept.text[0];
}

static int tokens_read(bk_arena *arena, bk_document *document) {
    bk_given given = bk_given_create(arena, 100, false);
    if (bk_given_attach(&given, document) != BK_OK) return 0;
    const bk_given_token token = {.start = 0, .end = 2, .value = 1};
    const bk_given_answer answer = {.version = document->version,
        .range = {.start = 0, .end = 3},
        .tokens = &token,
        .count = 1};
    uint32_t left_out = 0;
    if (bk_given_set(&given, &answer, &left_out) != BK_OK) return 0;
    const bk_given_block *kept = &given.blocks[given.shown.blocks[0]];
    bk_given_clear(&given);
    return (int)kept->items[0].bytes;
}

static int lines_read(bk_arena *arena, bk_document *document) {
    const bk_indents_limits limits = {.lines_max = 100,
        .line_bytes_max = BK_HEAD_BLANKS_MAX,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256};
    bk_indents indents = bk_indents_create(arena, &limits);
    bk_indents_rules rules = {.tab_size = 4, .language = BK_INDEX_NONE};
    if (bk_indents_attach(&indents, document, &rules) != BK_OK) return 0;
    if (!bk_indents_step(&indents)) return 0;
    const bk_heads heads = bk_indents_around(&indents, 0);
    rules.tab_size = 8;
    bk_indents_rules_set(&indents, &rules);
    return heads.of[0];
}

int main(int count, char **arguments) {
    if (count < 2) return 0;
    bk_arena arena = bk_arena_open(block, sizeof(block));
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    switch (arguments[1][0]) {
    case 'n':
        return name_read(&arena);
    case 't':
        return tokens_read(&arena, document);
    case 'l':
        return lines_read(&arena, document);
    case 'b': {
        const bk_languages languages = {.count = 0};
        bk_bracket_tree tree = bk_bracket_tree_create(&arena, &languages, 100);
        bk_bracket_tree_clear(&tree);
        return tree.nodes[tree.nodes_top].count;
    }
    case 's': {
        const bk_diff_walk walk = bk_diff_walk_create(&arena, 10, 10);
        return (int)walk.snakes[0].count;
    }
    default:
        return 0;
    }
}
