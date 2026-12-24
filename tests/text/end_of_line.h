// `setEOL` of Monaco, for the recorded tests that use it. No call of the library does it: how the
// lines end changes with `bk_document_newline_set`, which can be undone.
#pragma once

#include "text/document.h"

#include <stdbool.h>

/// Without undo. The line endings that undo and redo would give back become this one too, so
/// neither changes it.
void end_of_line_set(bk_document *document, bool is_pair);
