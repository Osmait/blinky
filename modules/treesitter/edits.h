// What a command did to a text, as tree-sitter has to know it.
#pragma once

#include "blinky.h"
#include "treesitter/parse.h"

/// Adds what the last command of a document changed. `before` is its text before that command. They
/// are lost if nobody knows what it changed, or if there are too many of them.
void bk_ts_edits_command(bk_ts_edits *edits, blk_document *document, const blk_text *before);
