// The least indentation of some lines, which says where the guide of a pair goes. The nodes of the
// tree of brackets keep it, so that a pair around the whole text does not read all of it.
#pragma once

#include "language/bracket_tree.h"
#include "text/reader.h"

#include <stdint.h>

typedef struct bk_bracket_lead_text {
    const bk_reader *reader;
    uint32_t tab_size;
} bk_bracket_lead_text;

/// The visible column, from 0, of the first letter of a line that is not a space or a tab, or
/// `BK_BRACKET_LEAD_NONE` if there is none.
uint32_t bk_bracket_lead_line(const bk_reader *reader, bk_line_bytes line, uint32_t tab_size);

/// The least of the lines that start between two keys, both included: the byte where a line starts
/// plus one. It reads the lines of the nodes that do not know theirs, and then they do.
uint32_t bk_bracket_lead_between(
    bk_bracket_tree *tree, const bk_bracket_lead_text *text, uint32_t key_first, uint32_t key_last);
