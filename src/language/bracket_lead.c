#include "language/bracket_lead.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "language/bracket_tree.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

uint32_t bk_bracket_lead_line(const bk_reader *reader, bk_line_bytes line, uint32_t tab_size) {
    BK_ASSERT(line.start <= line.end);
    BK_ASSERT(tab_size > 0);
    uint32_t column = 0;
    uint32_t byte = line.start;
    while (byte < line.end) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){byte});
        BK_ASSERT(chunk.size_bytes > 0);
        uint32_t size = line.end - byte;
        if (size > chunk.size_bytes) size = chunk.size_bytes;
        for (uint32_t index = 0; index < size; index += 1) {
            const uint8_t letter = chunk.text[index];
            if (letter != ' ' && letter != '\t') return column;
            column = letter == ' ' ? column + 1U : ((column / tab_size) + 1U) * tab_size;
        }
        byte += size;
    }
    return BK_BRACKET_LEAD_NONE;
}

// Reads the lines that start between two keys.
static uint32_t lead_read(const bk_bracket_lead_text *text, uint32_t key_first, uint32_t key_last) {
    const bk_reader *reader = text->reader;
    BK_ASSERT(key_first > 0);
    const uint32_t end = bk_reader_end(reader).of[BK_SUM_BYTES];
    const uint32_t lines = bk_line_count(reader);
    if (key_first > key_last || key_first - 1U > end) return BK_BRACKET_LEAD_NONE;
    // The key after a bracket of several bytes is inside of it, and no bracket has a line break.
    uint32_t place = key_first - 1U;
    while (!bk_reader_is_place(reader, place)) place -= 1;
    uint32_t line = bk_reader_place(reader, (bk_byte){place}).of[BK_SUM_BREAKS];
    bk_line_bytes bytes = bk_reader_line(reader, (bk_line){line});
    uint32_t lead = BK_BRACKET_LEAD_NONE;
    BK_ASSERT(bytes.start < key_first);
    while (bytes.start < key_last) {
        if (bytes.start + 1U >= key_first) {
            const uint32_t own = bk_bracket_lead_line(reader, bytes, text->tab_size);
            if (own < lead) lead = own;
        }
        line += 1;
        if (line == lines) break;
        bytes = bk_reader_line_next(reader, (bk_line){line}, bytes);
    }
    return lead;
}

// A node on the way down, and the last key before it.
typedef struct lead_level {
    uint32_t node;
    uint32_t before;
    uint32_t size;
} lead_level;

// The node of a level, and all below it, know theirs after this.
static uint32_t lead_node(
    bk_bracket_tree *tree, const bk_bracket_lead_text *text, uint32_t level, lead_level top) {
    BK_ASSERT(level < tree->levels);
    lead_level levels[BK_BRACKET_LEVELS_MAX];
    levels[0] = top;
    uint32_t depth = 0;
    for (;;) {
        lead_level *own = &levels[depth];
        bk_bracket_node *node = &tree->nodes[own->node];
        if (node->lead == BK_BRACKET_LEAD_UNKNOWN && level + depth + 1U == tree->levels) {
            node->lead = lead_read(text, own->before + 1U, own->before + own->size);
        }
        if (node->lead != BK_BRACKET_LEAD_UNKNOWN) {
            if (depth == 0) return node->lead;
            depth -= 1;
            continue;
        }
        const bk_bracket_branch *branch = &node->of.branch;
        uint32_t before = own->before;
        uint32_t least = BK_BRACKET_LEAD_NONE;
        uint32_t child = 0;
        for (; child < node->count; child += 1) {
            const uint32_t lead = tree->nodes[branch->children[child]].lead;
            if (lead == BK_BRACKET_LEAD_UNKNOWN) break;
            if (lead < least) least = lead;
            before += branch->sizes[child];
        }
        if (child == node->count) {
            node->lead = least;
            continue;
        }
        depth += 1;
        BK_ASSERT(level + depth < tree->levels);
        levels[depth] = (lead_level){
            .node = branch->children[child], .before = before, .size = branch->sizes[child]};
    }
}

// The greatest node on the way to a key that has all its lines from this key on and none after the
// last one, and its level. If there is none, its last leaf, which may have more.
static uint32_t lead_fit(const bk_bracket_tree *tree, const bk_bracket_path *path, uint32_t key,
    uint32_t key_last, lead_level *found) {
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(key <= key_last);
    uint32_t level = 0;
    *found = (lead_level){.node = path->nodes[0], .before = 0, .size = tree->size};
    while (level + 1U < tree->levels &&
           (found->before + 1U < key || found->before + found->size > key_last)) {
        const bk_bracket_branch *branch = &tree->nodes[path->nodes[level]].of.branch;
        for (uint32_t child = 0; child < path->at[level]; child += 1) {
            found->before += branch->sizes[child];
        }
        found->size = branch->sizes[path->at[level]];
        level += 1;
        found->node = path->nodes[level];
    }
    return level;
}

uint32_t bk_bracket_lead_between(bk_bracket_tree *tree, const bk_bracket_lead_text *text,
    uint32_t key_first, uint32_t key_last) {
    BK_ASSERT(key_first > 0);
    BK_ASSERT(tree->levels > 0);
    uint32_t least = BK_BRACKET_LEAD_NONE;
    uint32_t key = key_first;
    while (key <= key_last) {
        const bk_bracket_path path = bk_bracket_tree_seek(tree, key);
        uint32_t lead = 0;
        uint32_t end = key_last;
        if (bk_bracket_path_is_end(tree, &path)) {
            lead = lead_read(text, key, key_last); // After the last bracket no node knows.
        } else {
            lead_level fit;
            const uint32_t level = lead_fit(tree, &path, key, key_last, &fit);
            const uint32_t fit_last = fit.before + fit.size;
            if (fit_last < key_last) end = fit_last;
            const bool is_whole = fit.before + 1U >= key && fit_last <= key_last;
            lead = is_whole ? lead_node(tree, text, level, fit) : lead_read(text, key, end);
        }
        BK_ASSERT(end >= key);
        if (lead < least) least = lead;
        key = end + 1U;
    }
    return least;
}
