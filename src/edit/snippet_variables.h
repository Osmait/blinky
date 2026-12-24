// What the variables of a snippet are worth: `$TM_SELECTED_TEXT`, `$CURRENT_YEAR`, `$CLIPBOARD`, as
// `snippetVariables` of Monaco.
//
// The core knows the text and its cursors. The rest, such as the time or the name of the file,
// comes from the app, which gives it with the snippet.
//
// The texts that the user typed over, which Monaco uses when nothing is selected, come from the
// suggestions with the rest.
#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet.h"
#include "edit/snippet_parse.h"
#include "rules/names.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// The lines of the clipboard that have something on them, and the last one that a cursor took: the
/// next cursor wants one next to it.
typedef struct bk_snippet_clip {
    uint32_t count;
    uint32_t index;
    uint32_t start; // Of that line, in bytes.
    bool is_counted;
} bk_snippet_clip;

/// What only the app knows. A text that is NULL is not known, and then the variable is worth what
/// the snippet has inside of it.
typedef struct bk_snippet_values {
    bk_name path;          // `TM_FILEPATH`, and the names in it.
    bk_name relative_path; // `RELATIVE_FILEPATH`.
    bk_name workspace_name;
    bk_name workspace_folder;
    bk_name clipboard;
    bk_name timezone;       // `CURRENT_TIMEZONE_NAME`.
    int64_t time_ms;        // Since 1970, in UTC.
    uint64_t random[2];     // Of the app, any two. They change with each use.
    int32_t offset_minutes; // From the local time to UTC, as `getTimezoneOffset`.
    bool has_time;
    bool has_random;
    bool is_windows; // The path has `\` and letters of drives.
    // What each cursor typed over, for `TM_SELECTED_TEXT` without a selection. Of the suggestions.
    const bk_name *typed;
    uint32_t typed_count;
    bk_snippet_clip clip; // Zero before the first cursor of an insertion.
} bk_snippet_values;

/// The furthest from 1970 that a time of JavaScript goes, and more than any zone is from UTC.
#define BK_SNIPPET_TIME_MAX 8640000000000000
#define BK_SNIPPET_OFFSET_MAX 1440

/// Where a snippet goes.
typedef struct bk_snippet_place {
    bk_editor *editor;
    bk_snippet_values *values;
    bk_selection selection;
    uint32_t index; // Of its cursor, or of its edit.
    uint32_t count; // Of all of them.
} bk_snippet_place;

/// Text of the document, in the room. False if it does not fit.
bool bk_snippet_copy(
    bk_snippet_room *room, const bk_reader *reader, uint64_t start, uint64_t end, bk_slice *value);

/// Whether text of the document has its own line ends for a transform, which may be none. With the
/// flag `m` it has `\n`, so that `^` and `$` see each line once.
bool bk_snippet_is_pair(
    const bk_snippet_room *room, const bk_document *document, uint32_t transform);

/// Text of the document with the line breaks that it has outside, and something after each one.
bk_slice bk_snippet_indented(bk_snippet_room *room, bk_slice value, bk_slice more, bool is_pair);

/// Text from outside, with the line breaks of the inside.
bk_slice bk_snippet_clean(bk_snippet_room *room, bk_name text);

/// `resolveVariables`: the ones of a tree that were added since the marker `from`, with the line
/// breaks of the inside. One without a value stays. If one needs tokens that are not ready, the ask
/// of the editor has the need, and the rest wait. The ones of `front` are not read again.
void bk_snippet_variables(bk_snippet_room *room, const bk_snippet_place *place, uint32_t root,
    uint32_t from, const bk_snippet_front *front);
