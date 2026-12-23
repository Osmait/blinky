// The edits of a formatter, made as small as they can be: `computeMoreMinimalEdits` of Monaco.
//
// A formatter often answers with the whole text again. With that, every mark and every cursor goes
// to its end, and undo keeps all of it. Here only the letters that change are left.
#pragma once

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/letter_diff.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_smaller_limits {
    // Of what goes out and of what comes in, in each edit. More than this stays as it is, as in
    // Monaco with 100,000 units.
    bk_letter_diff_limits letters;
    uint32_t edits_max;      // The ones that come in, and the ones that are left.
    uint32_t text_bytes_max; // That is left to write. An edit that does not fit stays as it is.
} bk_smaller_limits;

typedef struct bk_smaller {
    bk_smaller_limits limits;
    bk_letter_diff diff;
    blk_edit *given; // In order.
    uint32_t *order; // Where each one was, as two at the same place keep their order.
    blk_edit *edits; // The answer. The texts are here, or where the app has them.
    uint32_t count;
    uint8_t *raw; // The text of one edit, or of several that touch.
    uint32_t raw_bytes_max;
    uint8_t *text;
    uint32_t text_bytes;
    bool is_coarse; // Some edit stayed as it was, for want of memory or of work.
} bk_smaller;

bk_smaller bk_smaller_create(bk_arena *arena, const bk_smaller_limits *limits);

/// Reads the edits, in any order, and leaves smaller ones that make the same text, in order and
/// ready for a document. `steps_max` is how many letters it may look at in each edit.
///
/// `BK_INVALID` if a document would not take them, and `BK_LIMIT_REACHED` if they are too many.
bk_result bk_smaller_run(bk_smaller *self, const bk_document *document, const blk_edit *edits,
    uint32_t count, bool is_pretty, uint64_t steps_max);
