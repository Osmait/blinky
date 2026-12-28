// A snippet while its places are filled: `SnippetSession` of Monaco, with the `OneSnippet` of each
// cursor. `docs/budgets/snippets.md` says how the places are followed.
//
// These functions run inside of a command of the editor, whose cursors have to be right. Who calls
// says when the session ends: `edit/snippets.h`.
#pragma once

#include "base/arena.h"
#include "edit/editor.h"
#include "edit/snippet_insert.h"

#include <stdbool.h>
#include <stdint.h>

/// The room for snippets of an editor, from the arena, or none without markers.
bk_snippets bk_snippets_create(
    bk_arena *arena, const bk_snippet_limits *limits, uint32_t cursors_max);

/// `SnippetSession.insert`, when there is no session. With `is_in` false nothing changed, and there
/// is still none. With it true, an answer that is not BK_OK is about a transform that was left out.
bk_done bk_snippet_session_start(bk_editor *editor, const bk_snippet_insert *insert, bool *is_in);

/// `merge`: a template inside of the active places. The same if it does not fit.
bk_done bk_snippet_session_merge(bk_editor *editor, const bk_snippet_insert *insert, bool *is_in);

/// Undo took back a snippet that went inside, or several: their places go, and the ones that they
/// took the place of are there again. False if nothing changed.
bool bk_snippet_session_look_back(bk_editor *editor);

/// `next` and `prev`: the cursors go to the places of another number, or to the ones of this one if
/// there are no more. A transform that does not fit is left out, and the answer says why.
bk_done bk_snippet_session_move(bk_editor *editor, bool is_forward);

/// Goes to just before the next number with a transform, or the last one. On the way there, only
/// the cursors would move.
void bk_snippet_session_skip(bk_snippets *self);

/// The session ends, and the text stays.
void bk_snippet_session_end(bk_editor *editor);

bool bk_snippet_session_has_places(const bk_snippets *self);
bool bk_snippet_session_is_first(const bk_snippets *self);
bool bk_snippet_session_is_last(const bk_snippets *self);

/// `isSelectionWithinPlaceholders`: the selections are inside of the places of one number, one in
/// each.
bool bk_snippet_session_is_within(bk_editor *editor);

/// Where a stop is, in bytes.
typedef struct bk_snippet_range {
    uint32_t start;
    uint32_t end;
} bk_snippet_range;

bk_snippet_range bk_snippet_stop_range(const bk_document *document, const bk_snippet_stop *stop);

/// `activeChoice`: the choice of the first active place, or `BK_MARKER_NONE`.
uint32_t bk_snippet_session_choice(const bk_snippets *self);
