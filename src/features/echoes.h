// The places of a text that are the same as what is selected, or as the word at the cursor, which
// an editor marks: `SelectionHighlighter` and `WordHighlighter` of Monaco.
//
// Each set of marks is one of these. An app has one for the selection and one for the word, whose
// places may come from the server of the language instead. Searching is done in parts.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "features/matches.h"
#include "features/query.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_editor bk_editor;
typedef struct bk_reveal bk_reveal;

typedef struct bk_echoes_limits {
    uint32_t text_bytes_max; // Of what is searched.
    uint32_t matches_max;    // Monaco marks the first 999.
} bk_echoes_limits;

/// `DocumentHighlightKind`.
typedef enum bk_echo_kind {
    BK_ECHO_TEXT,
    BK_ECHO_READ,
    BK_ECHO_WRITE,
} bk_echo_kind;

typedef struct bk_echo {
    bk_match match;
    bk_echo_kind kind;
} bk_echo;

typedef struct bk_echoes {
    bk_editor *editor; // NULL while it is closed.
    bk_echoes_limits limits;
    uint8_t *text;  // `text_bytes_max` of room.
    uint8_t *kinds; // One for each match, while `is_given`.
    bk_query query; // Its text is `text`.
    bk_matches matches;
    bk_reader reader;
    bk_query_run run;
    uint64_t version;            // Of the document, when the search started.
    uint64_t separators_version; // Of the editor, when `query` took what ends a word.
    bool is_asked;               // `query` is what the marks are of.
    bool is_running;
    bool is_given;
    bool is_apart; // The ones that are selected are not shown.
} bk_echoes;

bk_echoes bk_echoes_create(bk_arena *arena, const bk_echoes_limits *limits);

/// Over an editor, which has to live until `bk_echoes_close`. There are no marks yet.
bk_result bk_echoes_open(bk_echoes *self, bk_editor *editor);
void bk_echoes_close(bk_echoes *self);

typedef struct bk_echoes_options {
    uint32_t units_max; // `selectionHighlightMaxLength`, or zero for any.
    bool has_lines;     // `selectionHighlightMultiline`.
} bk_echoes_options;

/// Marks what is equal to the selection, after the cursors, the text or find change. If it is not
/// what was marked, the old marks go at once and a search starts; after an edit, they stay until
/// the new ones are ready. BK_LIMIT_REACHED if the text is too long, and nothing is marked.
bk_result bk_echoes_of_selection(bk_echoes *self, const bk_echoes_options *options);

/// Marks the word at the cursor, whole and with its case. While the cursor is on one of the marks
/// they stay. Monaco asks when a person moves the cursor, and takes the marks away with
/// `bk_echoes_clear` after an edit and when something else moves it.
bk_result bk_echoes_of_word(bk_echoes *self);

/// Marks these, which come from outside. BK_INVALID, and nothing changes, if a place is not one of
/// the text, or if they are not in order, both their starts and their ends.
bk_result bk_echoes_give(bk_echoes *self, const bk_echo *echoes, uint32_t count);

void bk_echoes_clear(bk_echoes *self);

/// Goes on searching, looking at so many bytes, more or less. False if there is nothing left.
bool bk_echoes_step(bk_echoes *self, uint32_t work);

/// Looks where the cursors are now, for the two below.
void bk_echoes_look(bk_echoes *self);
/// Whether a mark is seen: not if it is selected. `match` is where it is.
bool bk_echoes_shows(const bk_echoes *self, bk_match match);
bk_echo_kind bk_echoes_kind(const bk_echoes *self, uint32_t index);

/// The marks that touch a part of the text, in order. The editor cannot change meanwhile.
typedef struct bk_echoes_walk {
    const bk_echoes *echoes;
    uint32_t index;
    uint32_t end; // Of the text to look at.
    bool is_done;
} bk_echoes_walk;

bk_echoes_walk bk_echoes_walk_open(bk_echoes *self, bk_match part);
bool bk_echoes_walk_next(bk_echoes_walk *walk, bk_echo *echo);

/// `editor.action.wordHighlight.next` and `prev`: the cursor goes to the start of another mark,
/// going around. BK_NOTHING_TO_DO if there are none.
bk_result bk_echoes_go(bk_echoes *self, bool is_back, bk_reveal *reveal);
