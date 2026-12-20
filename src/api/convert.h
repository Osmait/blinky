// What changes between the types of the app and the ones of the core.
#pragma once

#include "blinky.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// The numbers are the same, and this is checked when it compiles.
blk_result bk_api_result(bk_result result);

/// The same object, as each side calls it.
bk_document *bk_api_document(blk_document *document);
const bk_document *bk_api_document_const(const blk_document *document);
const bk_reader *bk_api_reader(const blk_text *text);

blk_place bk_api_place(const bk_tree_sums *sums);
