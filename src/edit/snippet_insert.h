// What a snippet writes at each place, before anything changes:
// `createEditsAndSnippetsFromSelections` and `createEditsAndSnippetsFromEdits` of `SnippetSession`
// of Monaco.
#pragma once

#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// `keepWhitespace` of an edit.
typedef enum bk_snippet_blanks {
    BK_BLANKS_USUAL, // As the whole insertion says.
    BK_BLANKS_ADJUSTED,
    BK_BLANKS_KEPT,
} bk_snippet_blanks;

/// `ISnippetEdit`: a template in place of a range.
typedef struct bk_snippet_edit {
    bk_selection range;
    bk_name text;
    bk_snippet_blanks blanks;
} bk_snippet_edit;

/// One template for every cursor, or the edits of the app, which are one snippet together.
typedef struct bk_snippet_insert {
    bk_name text;
    const bk_snippet_edit *edits; // NULL for `text`.
    uint32_t edits_count;
    uint32_t units_before; // `overwriteBefore`, in units of UTF-16.
    uint32_t units_after;
    bool is_keeping_blanks;    // Not `adjustWhitespace`.
    bool is_joined_to_last;    // Not `undoStopBefore`.
    bool is_joined_to_next;    // Not `undoStopAfter`.
    bk_snippet_values *values; // What only the app knows. Its random numbers change.
} bk_snippet_insert;

/// One more snippet for each cursor, at the end of the ones of the editor, and its edits in the
/// executor, in the order of the cursors. If it does not answer BK_OK, the caller takes the room
/// back.
bk_result bk_snippet_from_cursors(
    bk_editor *editor, const bk_snippet_insert *insert, bool is_final_enforced);

/// One snippet for all the edits, which go to the executor from the first place to the last.
/// BK_INVALID if two of them overlap.
bk_result bk_snippet_from_edits(bk_editor *editor, const bk_snippet_insert *insert);

/// What it would write at the first cursor and what it would write over, and nothing changes. A
/// variable has only its text by default, as in what Monaco shows of a proposal. BK_LIMIT_REACHED
/// if there is no room, and `bytes` has what the text needs if it is only the one of the caller.
bk_result bk_snippet_preview(bk_editor *editor, const bk_snippet_insert *insert,
    bk_selection *range, uint8_t *text, uint32_t text_bytes_max, uint32_t *bytes);

/// `normalizeIndentation` of some whitespace of the room and a line, at the end of the text of the
/// room.
void bk_snippet_put_line(
    bk_snippet_room *room, const bk_editor_settings *settings, bk_name leading, bk_name line);
