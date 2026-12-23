// The occurrences of a selection: `MultiCursorSelectionController` of Monaco, with the state of
// find that it reads and changes. `docs/budgets/edit.md` has its memory and its rules.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "edit/editor.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// The fields of find that a change gives.
#define BK_FIND_TEXT 1U
#define BK_FIND_REVEALED 2U
#define BK_FIND_REGEX 4U
#define BK_FIND_WHOLE_WORD 8U
#define BK_FIND_MATCHING_CASE 16U
#define BK_FIND_ALL 31U

typedef struct bk_find_change {
    uint32_t fields;
    bk_name text;
    bool is_revealed;
    bool is_regex;
    bool is_whole_word;
    bool is_matching_case;
} bk_find_change;

/// The room of both, from the arena. With `bytes_max` zero, there is none.
void bk_occurrences_create(bk_arena *arena, uint32_t cursors_max, uint32_t bytes_max, bk_find *find,
    bk_occurrences *occurrences);

/// `FindReplaceState.change` from the app: what it gives changes, and the overrides go.
/// BK_LIMIT_REACHED if the text is longer than `find_bytes_max`, and then nothing changes.
bk_result bk_editor_find(bk_editor *editor, const bk_find_change *change);

/// The options of find as they look, with the overrides of a session.
bool bk_find_is_regex(const bk_find *find);
bool bk_find_is_whole_word(const bk_find *find);
bool bk_find_is_matching_case(const bk_find *find);

/// Runs BK_DO_ADD_NEXT_MATCH, BK_DO_ADD_PREVIOUS_MATCH, BK_DO_MOVE_NEXT_MATCH,
/// BK_DO_MOVE_PREVIOUS_MATCH and BK_DO_SELECT_MATCHES. A text longer than `find_bytes_max`
/// answers BK_LIMIT_REACHED, and a regular expression of find BK_UNSUPPORTED until phase 5a.
bk_done bk_occurrences_do(bk_editor *editor, const bk_do *command);

/// What the occurrences of the selection are, for whoever marks them.
typedef struct bk_occurrences_sought {
    bk_name text; // Until the next command.
    bool is_whole_word;
    bool is_matching_case;
} bk_occurrences_sought;

/// What a session would search for now, or what the open one does: the first half of
/// `SelectionHighlighter._createState`. BK_NOTHING_TO_DO if nothing is selected, if the cursors do
/// not select the same text, if it is all blanks, or if find marks the same matches.
bk_result bk_occurrences_seek(bk_editor *editor, bk_occurrences_sought *sought);

/// After any other call that may move the cursors: the session ends if they are not the ones that
/// it set, as `onDidChangeCursorSelection` ends it.
void bk_occurrences_check(bk_editor *editor);

/// `_endSession`: find gets its options back.
void bk_occurrences_end(bk_editor *editor);

/// The editor gains or loses the focus: the session ends on losing it, and on gaining it when the
/// setting was not `findOptions` as it started.
void bk_occurrences_focus(bk_editor *editor, bool has_focus);
