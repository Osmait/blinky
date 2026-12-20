// Writes new text in the last blocks of a document, and makes pieces of it.
#pragma once

#include "text/document.h"
#include "text/source.h"

#include <stdint.h>

/// A text that fits in this, and not in the last block, goes whole to the next one.
#define BLK_APPEND_WHOLE_BYTES 64U

/// Copies all of the source, and answers the root of a new tree, or `BLK_TREE_NONE` if it is empty.
/// There has to be room for it.
uint32_t blk_append(blk_document *document, blk_source *source);

/// How many free blocks so many bytes may need, also if they come in many small texts.
uint32_t blk_append_blocks(const blk_document *document, uint64_t text_bytes);
