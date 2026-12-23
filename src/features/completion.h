// The proposals of an editor, with everything that it needs: how much memory it asks for, and what
// it follows of the document. `docs/budgets/completion.md` has its numbers.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "edit/editor.h"
#include "features/completion_picks.h"
#include "features/completion_session.h"

#include <stdint.h>

typedef struct bk_completion_limits {
    uint32_t items_max;        // Proposals of a list.
    uint32_t text_bytes_max;   // Of all their texts.
    uint32_t near_max;         // Proposals with a distance (`suggest.localityBonus`), or none.
    uint32_t insert_bytes_max; // Of the text that one inserts.
    uint32_t edits_max;        // Other edits of one proposal.
    uint32_t typed_bytes_max;  // Of the texts that were typed over.
    uint32_t letters_max;      // Letters that open the proposals of a source.
} bk_completion_limits;

/// The usual ones for so many proposals, with 64 bytes of text for each one.
bk_completion_limits bk_completion_usual_limits(uint32_t items_max);

/// `*self` does not move while it is open: the document knows where it is. The picks are of the
/// app, and may serve for many editors. BK_LIMIT_REACHED if the document has too many followers.
bk_result bk_completion_create(bk_completion *self, bk_arena *arena,
    const bk_completion_limits *limits, bk_editor *editor, bk_completion_picks *picks);

/// Before the editor goes.
void bk_completion_close(bk_completion *self);
