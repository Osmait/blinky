// Commands that change many lines that are close to each other, as an indent of all of them, for
// the models. Some of their edits also cut, join or delete lines, or touch the one before.
#pragma once

#include "blinky.h"
#include "test.h"
#include "text/document.h"

#include <stdint.h>

/// Writes up to `edits_max` edits of the text as it is now, in order, and answers how many: at
/// least one. The same `random` gives the same ones.
uint32_t line_edits(
    const bk_document *document, test_random *random, blk_edit *edits, uint32_t edits_max);
