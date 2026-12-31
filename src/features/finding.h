// The box of find and replace over an editor: what it searches, the matches that it shows and the
// commands of its buttons, as `FindModelBoundToEditorModel` of Monaco. `docs/budgets/finding.md`.
//
// Everything that looks at the text is done in parts by `bk_finding_step`. The app calls it until
// it says that there is nothing left, once in each frame.
#pragma once

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/undo.h"
#include "features/matches.h"
#include "features/query.h"
#include "features/replace.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_snapshot bk_snapshot;

typedef struct bk_finding_options {
    uint32_t text_bytes_max; // Of what is searched, and of what is written instead.
    uint32_t matches_max;    // Of each part of the text where it searches: `MATCHES_LIMIT`, 19,999.
    uint32_t shown_max;      // Of all of them. With one part, `matches_max` is enough.
    uint32_t scopes_max;
    uint32_t edits_max;         // Of one round of replacing all, and no more than the editor has.
    uint32_t written_bytes_max; // That one round writes, or one match.
    uint32_t selections_max;    // Of selecting all.
    uint32_t ways_max;          // Of the room of the patterns.
    uint32_t marks_words;
    bk_pattern_limits pattern;
} bk_finding_options;

/// What is written in the box, as `FindReplaceState`.
typedef struct bk_finding_asked {
    const uint8_t *text; // UTF-8, with `\n` in each line break.
    uint32_t text_bytes;
    uint32_t replacement_bytes;
    const uint8_t *replacement;
    bool is_regex;
    bool is_whole_word;
    bool is_matching_case;
    bool is_keeping_case; // `preserveCase`.
    bool is_looping;      // After the last match comes the first one.
} bk_finding_asked;

typedef enum bk_finding_command {
    BK_FINDING_SEARCH, // Again, some time after an edit: Monaco waits 100 ms.
    BK_FINDING_NEXT,
    BK_FINDING_PREVIOUS,
    BK_FINDING_GO, // To a match by its number, from zero.
    BK_FINDING_REPLACE,
    BK_FINDING_REPLACE_ALL,
    BK_FINDING_SELECT_ALL,
} bk_finding_command;

typedef enum bk_finding_job {
    BK_FINDING_IDLE,
    BK_FINDING_SEARCHING,
    BK_FINDING_HUNTING, // The next match, or the one before.
    BK_FINDING_REPLACING,
    BK_FINDING_SELECTING,
} bk_finding_job;

typedef struct bk_finding {
    bk_editor *editor; // NULL while it is closed.
    bk_finding_options options;
    // What is asked.
    uint8_t *text;
    uint8_t *replacement_text;
    bk_finding_asked asked; // It points to the two above.
    bk_pattern_workshop shop;
    bk_pattern_room room;
    bk_pattern pattern; // Of the workshop.
    bk_query query;
    bk_replacement replacement;
    // What is shown.
    bk_matches matches;
    uint32_t at; // The number of the match where the cursor is, from one, or zero.
    uint32_t count;
    uint32_t current;    // The one that is marked, or `BK_MATCHES_NONE`.
    uint32_t lines_left; // Where the pattern takes too long.
    bk_pattern_error error;
    bk_marks scopes; // Only there, if there is any.
    // The match that the editor selected and nobody has shown yet. Whoever shows it says so.
    bk_match reveal;
    bool is_revealing;
    // Where the next search while somebody writes starts. A column may not exist any more.
    bk_position start;
    bool is_moving;  // `cursorMoveOnType`: the cursor goes to the first match. True.
    bool is_cut;     // There are more than the ones that it shows.
    bool has_before; // One before the selection, and one after it, if it is not cut.
    bool has_after;
    // What is being done.
    bool is_open;   // The search of `area` has started.
    bool is_filled; // The search of now found more than the ones that fit.
    bool is_moving_after;
    bool is_stuck;    // Hunting.
    bool has_primary; // Selecting all.
    bk_finding_job job;
    bk_finding_command command;
    bk_result result;            // Of the last job.
    bk_answer answer;            // Of the document, in that job.
    uint64_t version;            // Of the document, when it started.
    uint64_t separators_version; // Of the editor, when `query` took what ends a word.
    bk_reader reader;
    bk_match *areas; // `scopes_max` of them, in order and apart.
    uint32_t areas_count;
    uint32_t area;
    uint32_t area_matches;
    bk_match last; // The one that was found before, in any area.
    bool has_last;
    bk_query_run run;
    // Hunting.
    bk_query_hunt hunt;
    bk_match_place place;
    // Replacing all: the places are the ones of the snapshot. If there is more than one round, it
    // counts all of them first, and nothing is written if they do not fit.
    bool is_counting;
    bk_room counted;
    bk_snapshot *snapshot;
    blk_edit *edits;
    uint8_t *written;
    uint32_t edits_count;
    uint32_t written_bytes;
    uint32_t rounds;
    uint64_t content;      // Of the document, before the first round.
    bk_group_before group; // Of undo, then.
    bk_undo_kept cursors;  // Where they were then, as the first round leaves only one.
    int64_t shift;         // Of the rounds before.
    // Selecting all. The first one is for the selection of now, if it is a match.
    bk_selection *selections;
    uint32_t selections_count;
    uint32_t left_out; // Matches that did not fit in `selections_max` or in the cursors.
} bk_finding;

bk_finding bk_finding_create(bk_arena *arena, const bk_finding_options *options);

/// Over an editor, which has to live until `bk_finding_close`. Nothing is searched yet.
bk_result bk_finding_open(bk_finding *self, bk_editor *editor);
void bk_finding_close(bk_finding *self);

/// What is written in the box. If it changes what is found it searches again, and then, if
/// `is_moving`, the cursor goes to the first match. `BK_LIMIT_REACHED` if a text is too long and
/// `BK_BUSY` while it replaces all, and nothing changes.
bk_result bk_finding_change(bk_finding *self, const bk_finding_asked *asked, bool is_moving);

/// Searches only in these parts, which are places of the text, or in all of it with none. One of
/// several lines takes them whole.
bk_result bk_finding_scopes_set(
    bk_finding *self, const bk_match *scopes, uint32_t count, bool is_moving);

/// Starts a command. `BK_BUSY` while there is something else to finish. `index` is of
/// `BK_FINDING_GO`.
bk_result bk_finding_do(bk_finding *self, bk_finding_command command, uint32_t index);

/// Whether there is a next match to go to, or one before, from where the cursor was the last time
/// that the box knew of it.
bool bk_finding_can_go(const bk_finding *self, bool is_back);

/// The cursor moved by itself, or the text changed: the next search while somebody writes starts
/// from there. The commands of the box do not count.
void bk_finding_moved(bk_finding *self);

/// Goes on for so many steps, more or less, as `bk_query_next` counts them. False if there is
/// nothing left, and then `result` says how it went.
bool bk_finding_step(bk_finding *self, uint32_t work);
