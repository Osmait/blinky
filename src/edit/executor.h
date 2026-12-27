// Runs the edits of one command over several cursors, as `CommandExecutor` of Monaco: each cursor
// gives its edits, the cursors whose edits overlap lose, and the rest go to the document in one
// batch. `docs/budgets/edit.md` has its memory.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "text/anchors.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/room.h"

#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

/// Where a cursor goes after its edits, from the place of its first edit in the new text.
typedef enum bk_after {
    BK_AFTER_END,     // `ReplaceCommand`: after what it wrote.
    BK_AFTER_START,   // `ReplaceCommandWithoutChangingPosition`: before it.
    BK_AFTER_SELECTS, // `ReplaceCommandThatSelectsText`: selecting it.
    BK_AFTER_MOVED,   // `ReplaceCommandWithOffsetCursorState`: after it, and some lines and bytes.
    BK_AFTER_BETWEEN, // `SurroundSelectionCommand`: from after the first edit to the last one.
    BK_AFTER_LAST,    // `ColumnSelectionPasteCommand`: after its last edit.
    // `ReplaceCommandThatPreservesSelection` that moves markers: the selection before, as the
    // document carries it. The anchors at the ends of its edits go after them.
    BK_AFTER_KEPT,
    // `trackSelection` of `ShiftCommand`: the same, but its edits move no anchors.
    BK_AFTER_TRACKED,
    BK_AFTER_GIVEN, // The selection that `bk_executor_give` gave, in the text after.
} bk_after;

#define BK_EXECUTOR_NO_COLUMN UINT32_MAX

typedef struct bk_operation {
    uint64_t start; // Bytes of the text before.
    uint64_t end;
    bk_spot first; // The same places, as spots.
    bk_spot last;
    // The places that Monaco compares to find the cursors that lose, before it brings its ranges
    // into the text: twice the bytes and one, less one before the start of a line, or one more
    // past its end.
    uint64_t raw_start;
    uint64_t raw_end;
    const uint8_t *text; // Of the app, until the call returns, or of the executor.
    uint32_t text_bytes;
    uint32_t command;
    bk_spot new_start; // Where it is in the text after.
    bk_spot new_end;
    uint32_t old_at; // Of an auto whitespace edit, its line before, if it was blank.
    uint32_t old_bytes;
    bool is_auto_whitespace; // `insertsAutoWhitespace`: indentation that nobody typed.
    bool is_blank_before;
    bool moves_anchors; // The anchors at its ends go after it, as `forceMoveMarkers`.
} bk_operation;

typedef struct bk_command {
    bk_selection before;
    uint32_t first; // Its operations follow one another.
    uint32_t count;
    bk_after after;
    int32_t lines; // With BK_AFTER_MOVED.
    int32_t bytes;
    bool is_loser;     // Its edits overlapped the ones of another cursor.
    bk_anchor kept[2]; // With BK_AFTER_KEPT, while the document edits: the first end and the last.
    bk_selection tracked; // What BK_AFTER_KEPT and BK_AFTER_TRACKED follow: `before`, or another.
    bk_selection kept_after; // Also the one of BK_AFTER_GIVEN.
    bool is_start_kept;      // `_selectionStartColumnStaysPut`: the start goes no further right.
    bool is_direction_kept;  // `_selectionDirection`: as `before`, even if `tracked` is empty.
    // `trackPreviousOnEmpty` of `trackSelection`: the side of an empty selection, instead of after
    // the text unless it is at the end of its line.
    bool has_empty_side;
    bk_side empty_side;
    bool is_follower; // Without edits of its own, its selection goes with the ones of the others.
    // What `computeCursorState` of a few commands does to the selection that they track: its
    // first end goes so many lines down, to their start, and so does its last end. Then the
    // last end goes to `last_column` if it is not BK_EXECUTOR_NO_COLUMN, and the selection is
    // on more than one line.
    uint32_t first_lines;
    uint32_t last_lines;
    uint32_t last_column;
    uint32_t units; // Then both ends go so many units of UTF-16 right, as `_deltaColumn` does.
} bk_command;

/// A line that may lose its spaces at the next edit, and what it had before.
typedef struct bk_trim {
    uint32_t line;
    uint32_t old_at;
    uint32_t old_bytes;
} bk_trim;

typedef struct bk_executor {
    bk_operation *operations;
    blk_edit *edits;     // The batch for the document.
    uint32_t *order;     // Of operations, while they are sorted.
    uint32_t *positions; // Of each operation in `order`.
    uint32_t *before;    // The list of the ones that are left, while the losers go.
    uint32_t *after;
    bk_command *commands;
    bk_trim *candidates;  // Lines that the last edit indented, while it is checked.
    uint32_t *trim_lines; // `_trimAutoWhitespaceLines`, from the last line to the first.
    uint8_t *text;
    uint32_t operations_count;
    uint32_t operations_max;
    uint32_t commands_count;
    uint32_t last;         // The command that came last.
    const uint32_t *turns; // The cursor of each command as they come, or NULL if it is the same.
    uint32_t commands_max;
    uint32_t text_used;
    bk_reader_seen seen; // The line of the last operation. Only until the document changes.
    uint32_t text_max;
    uint32_t trim_count;
    uint32_t trim_max;
    uint64_t trim_version; // Of the document, after the edit that left those lines.
    bool is_trimming;      // `trimAutoWhitespace` of the model.
    bool is_in_rounds;     // More edits come with places of this same text, so nothing is trimmed.
    bool is_over;          // Something did not fit, so nothing is done.
    bk_limit limit;        // With `is_over`: the first one that was too small.
} bk_executor;

bk_executor bk_executor_create(
    bk_arena *arena, uint32_t commands_max, uint32_t operations_max, uint32_t text_bytes_max);

/// Forgets the last command.
void bk_executor_start(bk_executor *executor);

/// The command does not fit in a limit, so nothing of it is done.
void bk_executor_fail(bk_executor *executor, bk_limit limit);

/// After `bk_executor_start`: the commands come in the order of the text, one for each cursor, and
/// it answers the cursor of each one. An app gives its cursors in any order, and what a command
/// remembers of a line serves only the next one there. What they do does not change: which cursor
/// loses, and which text comes first in one place, goes by the numbers of the cursors.
const uint32_t *bk_executor_turns(bk_executor *executor, bk_cursors *cursors);

/// The next cursor, in the order of the cursors, with its selection. Its operations come after it.
void bk_executor_command(bk_executor *executor, bk_selection before, bk_after after);

/// `_selectionStartColumnStaysPut` for the last command: its kept selection does not start right
/// of where it started.
void bk_executor_keep_start(bk_executor *executor);

/// `_selectionDirection` of `CopyLinesCommand` for the last command, which tracks: its selection
/// goes forward or backward as the one before did, even if what it tracks is empty.
void bk_executor_keep_direction(bk_executor *executor);

/// The last cursor stays before its edit, whatever its command said.
void bk_executor_keep_place(bk_executor *executor);

/// The last cursor goes after its first edit, and so many lines and bytes from there.
/// For the last command, with BK_AFTER_SELECTS: the selection ends so many bytes before the end of
/// its edit.
void bk_executor_select_less(bk_executor *executor, uint32_t bytes);

void bk_executor_offset(bk_executor *executor, int32_t lines, int32_t bytes);

/// An edit of the last cursor, in places that are valid. One that changes nothing is left out, as
/// Monaco does.
void bk_executor_add(bk_executor *executor, const bk_reader *reader, bk_selection range,
    const uint8_t *text, uint32_t text_bytes, bool is_auto_whitespace);

/// The same, but kept when it changes nothing, as an edit whose text is `null` in Monaco: the
/// cursor can go after it.
void bk_executor_add_kept(bk_executor *executor, const bk_reader *reader, bk_selection range,
    const uint8_t *text, uint32_t text_bytes);

/// For the last command, which tracks its selection: the moves of `first_lines`, `last_lines`
/// and `last_column` of `bk_command`.
void bk_executor_fix(
    bk_executor *executor, uint32_t first_lines, uint32_t last_lines, uint32_t last_column);

/// The last edit was a range of Monaco with a column before the start of its line, -1, or past its
/// end, 1, at its start and at its end: only the cursors that lose see it.
void bk_executor_raw(bk_executor *executor, int32_t start_side, int32_t end_side);
/// For the last command, which tracks: after the moves of `bk_executor_fix`, both ends of its
/// selection go so many units of UTF-16 right, but not past their lines.
void bk_executor_units(bk_executor *executor, uint32_t units);

/// The anchors at the ends of the last edit go after it.
void bk_executor_moves_anchors(bk_executor *executor);
/// For the last command, which tracks: it follows `selection` and not its selection before.
void bk_executor_track(bk_executor *executor, bk_selection selection);

/// For the last command, which tracks its selection: the side that it keeps if it is empty.
void bk_executor_track_side(bk_executor *executor, bk_side side);

/// For the last command, which tracks its selection: another one does its edits. In Monaco the
/// cursor of a command without edits stays in the places of before, whatever moved its text.
void bk_executor_follow(bk_executor *executor);

/// Whether the cursor of a command goes to `bk_executor_selection`, and not where it was.
bool bk_executor_has_selection(const bk_executor *executor, uint32_t command);

/// The last command ends with `selection`, of the text after, if it edits.
void bk_executor_give(bk_executor *executor, bk_selection selection);

/// The last `bytes` of the room that `bk_executor_text` gave last go back unused.
void bk_executor_text_less(bk_executor *executor, uint32_t bytes);

/// Room for text that the command makes. NULL if there is none, and then nothing will be done.
uint8_t *bk_executor_text(bk_executor *executor, uint64_t bytes);

/// Edits the document, with the cursors as they are before. BK_NOTHING_TO_DO if there is nothing to
/// do, or if the first cursor lost, as Monaco ignores the whole command then. BK_LIMIT_REACHED if
/// something did not fit here, or what the document answers.
bk_result bk_executor_run(bk_executor *executor, bk_document *document, const bk_cursors *cursors,
    bool continues, bk_answer *answer);

/// After running: the selection of a command that did not lose and has edits. It may be outside of
/// the text.
bk_selection bk_executor_selection(const bk_executor *executor, uint32_t command);

/// After running: where the last edit of a cursor that did not lose ends, and false if it has none.
bool bk_executor_end(const bk_executor *executor, uint32_t command, bk_spot *end);
