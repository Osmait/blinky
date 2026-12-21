// When a snippet starts and ends: `SnippetController2` of Monaco.
#pragma once

#include "edit/editor.h"
#include "edit/snippet_session.h"

#include <stdbool.h>
#include <stdint.h>

/// Runs BK_DO_SNIPPET and the commands of snippets that come before it. BK_NOTHING_TO_DO if there
/// is no snippet to go on with.
bk_done bk_snippets_do(bk_editor *editor, const bk_do *command);

/// After any call that may move the cursors: the snippet ends if they left its places, if they got
/// to the last one, or if undo went back to before it.
void bk_snippets_check(bk_editor *editor);

/// `cancel`: the text and the cursors stay as they are.
void bk_snippets_end(bk_editor *editor);

/// The context keys of Monaco, `inSnippetMode`, `hasPrevTabstop`, `hasNextTabstop`, and the choice
/// at the active place.
typedef struct bk_snippet_state {
    bool is_open;
    bool has_previous;
    bool has_next;
    uint32_t choice; // A marker of the room, or `BK_MARKER_NONE`.
    bk_snippet_range choice_range;
} bk_snippet_state;

bk_snippet_state bk_snippets_state(const bk_editor *editor);
