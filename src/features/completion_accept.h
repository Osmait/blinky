// What accepting a proposal does to the text: `SuggestController` of Monaco, with its other
// proposals (`suggestAlternatives.ts`) and its letters that accept (`suggestCommitCharacters.ts`).
#pragma once

#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "features/completion_list.h"
#include "features/completion_session.h"
#include "rules/names.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// One of `additionalTextEdits`, in the text as it was when the proposals were asked.
typedef struct bk_completion_edit {
    bk_completion_range range;
    bk_name text;
} bk_completion_edit;

typedef struct bk_completion_accept {
    uint32_t at;        // Of the ones that are seen.
    bool is_other_mode; // The mode that is not the one of `is_replacing`.
    bool has_others;    // `bk_completion_other` may put another one in its place.
    bool is_commit;     // A letter accepts it, and it is typed next.
    bool is_best;       // The task of `bk_completion_best_ask`.
    bool is_instead;    // In place of the last one, as `bk_completion_other` said.
    bool is_asking;     // Its command is `editor.action.triggerSuggest`.
    bool is_late;       // The app does not have its other edits yet: `bk_completion_late_edits`.
    const bk_completion_edit *edits;
    uint32_t edits_count;
    bk_snippet_values *values; // For the variables of a snippet.
} bk_completion_accept;

typedef struct bk_completion_accepted {
    bk_done done;
    uint32_t id; // Of the app.
    uint32_t source;
} bk_completion_accepted;

/// Accepts one. If something does not fit, `done` says what, and the text is as it was. The app
/// does not call `bk_completion_did` after it.
bk_completion_accepted bk_completion_accept_one(
    bk_completion *self, const bk_completion_accept *accept);

/// What accepting one would write over and write at the main cursor, without its other edits, to
/// show it before. Nothing changes. BK_LIMIT_REACHED if it does not fit, and `bytes` has what it
/// needs if it is only the room of the caller.
bk_result bk_completion_preview(bk_completion *self, const bk_completion_accept *accept,
    bk_selection *range, uint8_t *text, uint32_t text_bytes_max, uint32_t *bytes);

/// Before a text is typed. With `commits`, the letters that accept the one that is selected
/// (`commitCharacters`), it answers whether the app has to accept it first, with `is_commit`.
bool bk_completion_will_type(bk_completion *self, bk_name text, bk_name commits);

/// Whether another one may take the place of the last one that was accepted: there are others, and
/// nobody else wrote after it.
bool bk_completion_has_others(const bk_completion *self);

/// Which one takes the place of the last one that was accepted, or BK_INDEX_NONE if there are no
/// others. The app accepts it with `is_instead`.
uint32_t bk_completion_other(bk_completion *self, bool is_next);

/// The other edits of the last one, that came late. BK_NOTHING_TO_DO if they are of no use, as
/// something changed before the end of one of them.
bk_done bk_completion_late_edits(
    bk_completion *self, const bk_completion_edit *edits, uint32_t edits_count);

/// Before each change of the document, for the edits that come late and for what is after the
/// cursor.
void bk_completion_leave(void *context, const bk_reader *reader, const bk_change *change, bool all);
