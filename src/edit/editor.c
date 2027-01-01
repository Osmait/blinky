#include "edit/editor.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/brackets.h"
#include "edit/brackets_kept.h"
#include "edit/cases.h"
#include "edit/closing.h"
#include "edit/colours.h"
#include "edit/comments.h"
#include "edit/compose.h"
#include "edit/counted.h"
#include "edit/cursor.h"
#include "edit/cursor_lines.h"
#include "edit/cursor_undo.h"
#include "edit/cursors.h"
#include "edit/drop.h"
#include "edit/edits.h"
#include "edit/executor.h"
#include "edit/indentation.h"
#include "edit/lines.h"
#include "edit/links.h"
#include "edit/mark.h"
#include "edit/moves.h"
#include "edit/occurrences.h"
#include "edit/paste.h"
#include "edit/reveals.h"
#include "edit/rows.h"
#include "edit/shift.h"
#include "edit/snippet_session.h"
#include "edit/snippets.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "edit/trim.h"
#include "edit/typing.h"
#include "edit/undo.h"
#include "edit/value.h"
#include "edit/words.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "text/anchors.h"
#include "text/author.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/graphemes.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EDITOR_NO_ANCHOR UINT32_MAX

static void editor_track(bk_editor *editor);

bk_editor bk_editor_create(bk_arena *arena, const bk_editor_options *options) {
    BK_ASSERT(options->settings.tab_size > 0);
    BK_ASSERT(options->settings.cursors_limit > 0);
    BK_ASSERT(options->cursors_max < UINT32_MAX / 4U);
    const uint64_t anchors = 2U * (uint64_t)options->cursors_max;
    bk_editor editor = {
        .document = options->document,
        .settings = options->settings,
        .cursors = bk_cursors_create(arena, options->cursors_max),
        .executor = bk_executor_create(
            arena, options->cursors_max, options->edits_max, options->text_bytes_max),
        .anchors = bk_arena_take(arena, sizeof(bk_anchor) * anchors, alignof(bk_anchor)),
        .anchors_of = bk_arena_take(
            arena, sizeof(uint32_t) * (uint64_t)options->cursors_max, alignof(uint32_t)),
        .anchors_count = 0,
        .version = options->document->version,
        .content = options->document->content,
        .others = options->document->authorship.versions,
        .undo = bk_undo_create(arena, options->undo_groups_max, options->undo_selections_max),
        .languages = NULL,
        .language = BK_INDEX_NONE,
        .room = bk_pattern_room_create(
            arena, options->pattern_ways_max, options->pattern_marks_words),
        .lines = bk_arena_take(arena, 3U * (uint64_t)options->line_bytes_max, 1),
        .line_bytes_max = options->line_bytes_max,
        .brackets = bk_brackets_create(arena, options->line_bytes_max),
        .closed = bk_closed_create(arena, options->closed_max),
        .closing_ends = bk_arena_take(
            arena, sizeof(bk_spot) * (uint64_t)options->cursors_max, alignof(bk_spot)),
        .compose = bk_compose_create(arena, options->cursors_max, options->compose_bytes_max),
        // Without lines to sort, nothing: the arena takes no empty room.
        .sort_order = options->sort_lines_max == 0
                          ? NULL
                          : bk_arena_take(arena,
                                sizeof(uint32_t) * 2U * (uint64_t)options->sort_lines_max,
                                alignof(uint32_t)),
        .sort_starts = options->sort_lines_max == 0
                           ? NULL
                           : bk_arena_take(arena,
                                 sizeof(uint32_t) * ((uint64_t)options->sort_lines_max + 1U),
                                 alignof(uint32_t)),
        .sort_lines_max = options->sort_lines_max,
        .join_groups = bk_arena_take(
            arena, sizeof(bk_selection) * (uint64_t)options->cursors_max, alignof(bk_selection)),
        .cursor_order = bk_arena_take(
            arena, sizeof(uint32_t) * 2U * (uint64_t)options->cursors_max, alignof(uint32_t)),
        .cursor_undo = bk_cursor_stack_create(arena, options->cursor_undo_selections_max),
        .cursor_redo = bk_cursor_stack_create(arena, options->cursor_undo_selections_max),
        .cursor_before = bk_arena_take(
            arena, sizeof(bk_selection) * (uint64_t)options->cursors_max, alignof(bk_selection)),
        .cursor_before_count = 0,
        .cursor_version = options->document->version,
        .need_version = UINT64_MAX,
        .last_edit = BK_EDIT_OTHER,
        .has_focus = false,
        .has_text_focus = false,
        .has_column_select = false,
    };
    editor.links = bk_links_create(arena, options->links_max);
    editor.snippets = bk_snippets_create(arena, &options->snippets, options->cursors_max);
    bk_occurrences_create(
        arena, options->cursors_max, options->find_bytes_max, &editor.find, &editor.occurrences);
    // The cursor follows edits from its start, as the tracked range of a cursor of Monaco. Only
    // the measure of an arena has no document to place it in.
    if (!bk_arena_is_measuring(arena)) editor_track(&editor);
    return editor;
}

void bk_editor_settle(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    bk_closed_check(editor);
    editor_track(editor);
    BK_ASSERT(editor->anchors_count == 0 || editor->anchors_count == 2U * editor->cursors.count);
}

void bk_editor_rows_set(bk_editor *editor, const bk_rows *rows) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(rows == NULL || rows->context != NULL);
    editor->rows = rows;
}

static bk_moves editor_moves(const bk_editor *editor, const bk_reader *reader) {
    BK_ASSERT(editor->settings.tab_size > 0);
    BK_ASSERT(reader != NULL);
    return (bk_moves){
        .reader = reader,
        .tab_size = editor->settings.tab_size,
        .is_sticky_tab_stops = editor->settings.is_sticky_tab_stops,
    };
}

bk_spot bk_editor_spot_valid(const bk_editor *editor, bk_spot spot) {
    BK_ASSERT(editor->document != NULL);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = editor_moves(editor, &reader);
    const uint32_t count = bk_line_count(&reader);
    if (spot.line.at >= count) {
        const bk_line last = {count - 1U};
        return (bk_spot){.line = last, .column = bk_moves_line_bytes(&moves, last)};
    }
    const uint32_t bytes = bk_moves_line_bytes(&moves, spot.line);
    if (spot.column >= bytes) return (bk_spot){.line = spot.line, .column = bytes};
    const uint32_t start = bk_line_start(&reader, spot.line).of[BK_SUM_BYTES];
    // A letter of UTF-8 has at most four bytes, so its start is at most three before.
    while (!bk_reader_is_place(&reader, (uint64_t)start + spot.column)) spot.column -= 1;
    BK_ASSERT(spot.column < bytes);
    return spot;
}

bk_spot bk_editor_spot_whole(const bk_editor *editor, bk_spot spot) {
    BK_ASSERT(editor->document != NULL);
    if (spot.column == 0) return spot;
    const bk_reader reader = bk_document_reader(editor->document);
    const uint32_t line = bk_line_start(&reader, spot.line).of[BK_SUM_BYTES];
    const uint32_t start = bk_grapheme_start_near(&reader, (bk_byte){line + spot.column}).at;
    BK_ASSERT(start >= line); // A line break is always a letter by itself.
    BK_ASSERT(start - line <= spot.column);
    spot.column = start - line;
    return spot;
}

void bk_editor_letters_look(bk_editor *editor, uint32_t index, bk_selection selection) {
    BK_ASSERT(index < editor->cursors.count);
    BK_ASSERT(editor->cursors.is_gone != NULL);
    const bk_spot place = bk_editor_spot_whole(editor, selection.place);
    const bk_spot anchor = bk_selection_is_empty(&selection)
                               ? place
                               : bk_editor_spot_whole(editor, selection.anchor);
    const bool is_whole = bk_spot_is_same(place, selection.place) &&
                          bk_spot_is_same(anchor, selection.anchor);
    editor->cursors.is_gone[index] = (uint8_t)(is_whole ? 0U : 1U);
}

bk_selection bk_editor_letters_keep(
    const bk_editor *editor, uint32_t index, bk_selection selection) {
    BK_ASSERT(index < editor->cursors.count);
    BK_ASSERT(editor->cursors.is_gone[index] <= 1U);
    if (editor->cursors.is_gone[index] != 0) return selection;
    const bool is_empty = bk_selection_is_empty(&selection);
    selection.place = bk_editor_spot_whole(editor, selection.place);
    selection.anchor = is_empty ? selection.place : bk_editor_spot_whole(editor, selection.anchor);
    return selection;
}

bk_spot bk_editor_spot_of_units(const bk_editor *editor, bk_spot spot) {
    BK_ASSERT(editor->document != NULL);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = editor_moves(editor, &reader);
    const uint32_t count = bk_line_count(&reader);
    BK_ASSERT(count > 0);
    if (spot.line.at < count) {
        spot.column = bk_moves_column_of_units(&moves, spot.line, spot.column);
    } else {
        spot.line.at = count - 1U;
        spot.column = bk_moves_line_bytes(&moves, spot.line);
    }
    return spot;
}

bk_done bk_editor_take(bk_editor *editor) {
    BK_ASSERT(editor->cursors.next_count > 0);
    const uint32_t max = editor->cursors.count_max;
    const uint32_t limit = editor->settings.cursors_limit < max ? editor->settings.cursors_limit
                                                                : max;
    const bk_done done = {
        .cursors_left_out = bk_cursors_take(&editor->cursors, limit),
        .result = BK_OK,
    };
    if (editor->settings.is_merging_overlaps) bk_cursors_join(&editor->cursors);
    editor->has_column_select = false;
    BK_ASSERT(editor->cursors.count > 0);
    return done;
}

static bk_cursor editor_primary(const bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    return editor->cursors.cursors[0];
}

// A command that moves the cursors. It goes over the text, and by the rows of the view when Monaco
// does: without a view, both are the same.
typedef struct editor_moving {
    bk_moves text;
    bk_moves rows;
    bk_do command; // With places that are in the text.
} editor_moving;

// The cursor of the text at a place of the rows. Selecting keeps where it started.
static bk_cursor editor_to_row_spot(const editor_moving *moving, const bk_cursor *cursor,
    bool is_selecting, bk_spot spot, int32_t leftover) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moving->text.rows == NULL);
    const bk_cursor seen = bk_moves_to_rows(&moving->rows, cursor);
    const bk_cursor moved = bk_cursor_moved(&seen, is_selecting, spot, leftover);
    return bk_moves_to_text(&moving->rows, &moved);
}

// Where the mouse of the command is, in the rows.
static bk_spot editor_mouse(const editor_moving *moving) {
    const bk_do *command = &moving->command;
    BK_ASSERT(command->spot.line.at < bk_line_count(moving->text.reader));
    const bk_rows *rows = moving->rows.rows;
    if (rows == NULL) return command->spot;
    BK_ASSERT(rows->of_text != NULL);
    return rows->of_text(rows->context, command->spot, command->aside);
}

// Monaco: `CursorMoveCommands.line`. A whole line, or up to the line of the mouse.
static bk_cursor editor_line(
    const editor_moving *moving, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(cursor != NULL);
    const bk_spot spot = moving->command.spot;
    const uint32_t count = bk_line_count(moving->text.reader);
    BK_ASSERT(spot.line.at < count);
    if (!is_selecting) {
        bk_spot below = {.line = {spot.line.at + 1U}, .column = 0};
        if (below.line.at >= count) {
            below = (bk_spot){
                .line = spot.line, .column = bk_moves_line_bytes(&moving->text, spot.line)};
        }
        return (bk_cursor){
            .start_first = {.line = spot.line, .column = 0},
            .start_last = below,
            .place = below,
            .start_leftover = 0,
            .leftover = 0,
            .start_kind = BK_START_LINE,
        };
    }
    const bk_line entering = cursor->start_first.line;
    if (spot.line.at == entering.at) return bk_cursor_moved(cursor, true, cursor->start_last, 0);
    // From here on Monaco takes the row of the mouse, and not its line.
    bk_spot to = {.line = editor_mouse(moving).line, .column = 0};
    if (spot.line.at > entering.at) {
        if (to.line.at + 1U < bk_moves_line_count(&moving->rows)) {
            to.line.at += 1;
        } else {
            to.column = bk_moves_line_bytes(&moving->rows, to.line);
        }
    }
    const int32_t leftover = to.column == 0 ? bk_moves_first_leftover(&moving->rows, to.line, 0)
                                            : 0;
    return editor_to_row_spot(moving, cursor, true, to, leftover);
}

// Monaco: `CursorMoveCommands.moveTo`.
static bk_cursor editor_move_to(const bk_editor *editor, const editor_moving *moving,
    const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moving->command.spot.line.at < bk_line_count(moving->text.reader));
    if (is_selecting && cursor->start_kind == BK_START_LINE) {
        return editor_line(moving, cursor, true);
    }
    if (is_selecting && cursor->start_kind == BK_START_WORD) {
        const bk_word_classes words = bk_words_of(&moving->text, editor->settings.word_separators);
        return bk_words_select(&words, cursor, true, moving->command.spot);
    }
    return editor_to_row_spot(moving, cursor, is_selecting, editor_mouse(moving), 0);
}

static bk_spot editor_row_spot(const bk_moves *moves, bk_do_kind kind, bk_spot place) {
    BK_ASSERT(bk_moves_is_line(moves, place.line));
    const uint32_t bytes = bk_moves_line_bytes(moves, place.line);
    bk_spot spot = {.line = place.line, .column = 0};
    if (kind == BK_DO_ROW_FIRST_TEXT) {
        spot.column = bk_moves_first_text(moves, place.line);
    } else if (kind == BK_DO_ROW_CENTER) {
        const uint32_t units = bk_moves_units(
            moves, (bk_spot){.line = place.line, .column = bytes});
        spot.column = bk_moves_column_of_units(moves, place.line, (units / 2U) + (units % 2U));
        spot = bk_moves_whole_spot(moves, spot);
    } else if (kind == BK_DO_ROW_END || kind == BK_DO_LINE_END) {
        spot.column = bytes;
    } else if (kind == BK_DO_ROW_LAST_TEXT) {
        spot.column = bk_moves_last_text(moves, place.line);
    }
    BK_ASSERT(spot.column <= bytes);
    return spot;
}

// Half of a row, with the blanks before it, as Monaco counts how long it is.
static uint32_t editor_half_line(const bk_moves *moves, bk_line line) {
    BK_ASSERT(bk_moves_is_line(moves, line));
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    const uint32_t units = bk_moves_units(moves, (bk_spot){.line = line, .column = bytes}) +
                           bk_moves_blanks(moves, line);
    BK_ASSERT(units <= bytes || moves->rows != NULL);
    return (units / 2U) + (units % 2U);
}

// The commands that move each cursor by itself, over the lines of the text or over the rows.
static bk_cursor editor_each(const bk_moves *moves, const bk_cursor *cursor, const bk_do *command) {
    const bool is_selecting = command->is_selecting;
    const uint32_t count = command->count == 0 ? 1 : command->count;
    const bk_do_kind kind = command->kind;
    BK_ASSERT(cursor != NULL);
    if (kind == BK_DO_LEFT || kind == BK_DO_RIGHT) {
        // In a line from right to left what is at the left comes after. Monaco turns around only
        // these two.
        const bk_rows *rows = moves->rows;
        const bool is_turned = rows != NULL &&
                               rows->is_from_right(rows->context, cursor->place.line.at);
        if ((kind == BK_DO_LEFT) != is_turned) {
            return bk_moves_left(moves, cursor, is_selecting, count);
        }
        return bk_moves_right(moves, cursor, is_selecting, count);
    }
    if (kind == BK_DO_LEFT_HALF || kind == BK_DO_RIGHT_HALF) {
        const uint32_t half = editor_half_line(moves, cursor->place.line);
        if (kind == BK_DO_LEFT_HALF) return bk_moves_left(moves, cursor, is_selecting, half);
        return bk_moves_right(moves, cursor, is_selecting, half);
    }
    if (kind == BK_DO_UP) return bk_moves_up(moves, cursor, is_selecting, count);
    if (kind == BK_DO_DOWN) return bk_moves_down(moves, cursor, is_selecting, count);
    if (kind == BK_DO_BLANK_BEFORE) return bk_moves_blank_before(moves, cursor, is_selecting);
    if (kind == BK_DO_BLANK_AFTER) return bk_moves_blank_after(moves, cursor, is_selecting);
    if (kind == BK_DO_HOME) return bk_moves_home(moves, cursor, is_selecting);
    if (kind == BK_DO_END) return bk_moves_end(moves, cursor, is_selecting, command->is_sticky);
    if (kind == BK_DO_TOP) return bk_moves_top(moves, cursor, is_selecting);
    if (kind == BK_DO_BOTTOM) return bk_moves_bottom(moves, cursor, is_selecting);
    BK_ASSERT(kind >= BK_DO_ROW_START);
    BK_ASSERT(kind <= BK_DO_LINE_END);
    const bk_line line = cursor->place.line;
    const bool is_of_text = kind == BK_DO_ROW_FIRST_TEXT || kind == BK_DO_ROW_LAST_TEXT;
    if (is_of_text && bk_moves_first_text(moves, line) == UINT32_MAX) {
        const bk_spot first = {.line = line, .column = 0};
        return bk_cursor_moved(
            cursor, is_selecting, first, bk_moves_first_leftover(moves, line, 1));
    }
    return bk_cursor_moved(cursor, is_selecting, editor_row_spot(moves, kind, cursor->place), 0);
}

// Monaco: `_moveUpByFoldedLines` and `_moveDownByFoldedLines`. A folded range is one step. How
// many lines of the text that is, or zero to stay.
static uint32_t editor_fold_lines(
    const editor_moving *moving, const bk_cursor *cursor, bool is_up) {
    const bk_rows *rows = moving->rows.rows;
    const uint32_t count = moving->command.count == 0 ? 1 : moving->command.count;
    const uint32_t last = bk_line_count(moving->text.reader) - 1U;
    uint32_t line = cursor->place.line.at;
    if (bk_cursor_has_selection(cursor) && !moving->command.is_selecting) {
        const bk_selection selection = bk_cursor_selection(cursor);
        line = is_up ? bk_selection_first(&selection).line.at
                     : bk_selection_last(&selection).line.at;
    }
    const uint32_t from = line;
    BK_ASSERT(from <= last);
    for (uint32_t step = 0; step < count && line != (is_up ? 0 : last); step += 1) {
        uint32_t next = is_up ? line - 1U : line + 1U;
        if (rows != NULL) next = rows->line_seen(rows->context, next, is_up);
        if (next == UINT32_MAX) break;
        BK_ASSERT(next <= last);
        line = next;
    }
    return is_up ? from - line : line - from;
}

static bk_cursor editor_by_folds(const editor_moving *moving, const bk_cursor *cursor) {
    const bool is_up = moving->command.kind == BK_DO_UP;
    BK_ASSERT(is_up || moving->command.kind == BK_DO_DOWN);
    const uint32_t lines = editor_fold_lines(moving, cursor, is_up);
    if (lines == 0) {
        // It stays, but on the usual side.
        bk_cursor same = *cursor;
        same.first_aside = 0;
        same.last_aside = 0;
        same.aside = 0;
        return same;
    }
    BK_ASSERT(lines < bk_line_count(moving->text.reader));
    if (is_up) return bk_moves_up(&moving->text, cursor, moving->command.is_selecting, lines);
    return bk_moves_down(&moving->text, cursor, moving->command.is_selecting, lines);
}

// Whether home or end go over the line, and not only over the row. Monaco: `_moveToLineStart` and
// `_moveToLineEnd`, which compare the columns of the row and of the line.
static bool editor_is_by_line(
    const editor_moving *moving, const bk_cursor *cursor, const bk_cursor *seen, bool is_end) {
    if (moving->rows.rows == NULL) return true;
    const bk_moves *rows = &moving->rows;
    const uint32_t row_units = bk_moves_units(rows, seen->place) +
                               bk_moves_blanks(rows, seen->place.line);
    const uint32_t line_units = bk_moves_units(&moving->text, cursor->place);
    BK_ASSERT(bk_moves_is_line(rows, seen->place.line));
    if (!is_end) {
        const uint32_t first = bk_moves_first_text(rows, seen->place.line);
        return row_units == line_units || seen->place.column == first;
    }
    const uint32_t row_bytes = bk_moves_line_bytes(rows, seen->place.line);
    if (seen->place.column >= row_bytes) return true;
    const bk_spot row_end = {.line = seen->place.line, .column = row_bytes};
    const uint32_t line_bytes = bk_moves_line_bytes(&moving->text, cursor->place.line);
    const bk_spot line_end = {.line = cursor->place.line, .column = line_bytes};
    const uint32_t row_rest = bk_moves_units(rows, row_end) + bk_moves_blanks(rows, row_end.line) -
                              row_units;
    BK_ASSERT(cursor->place.column <= line_bytes);
    return row_rest == bk_moves_units(&moving->text, line_end) - line_units;
}

// One cursor, over what Monaco moves it.
static bk_cursor editor_each_one(const editor_moving *moving, const bk_cursor *cursor) {
    const bk_do *command = &moving->command;
    const bk_do_kind kind = command->kind;
    BK_ASSERT(kind < BK_DO_SELECT_ALL);
    const bool is_text = kind == BK_DO_TOP || kind == BK_DO_BOTTOM || kind == BK_DO_LINE_START ||
                         kind == BK_DO_LINE_END;
    const bool has_lines = kind == BK_DO_UP || kind == BK_DO_DOWN || kind == BK_DO_BLANK_BEFORE ||
                           kind == BK_DO_BLANK_AFTER;
    if ((kind == BK_DO_UP || kind == BK_DO_DOWN) && command->by == BK_BY_FOLD) {
        return editor_by_folds(moving, cursor);
    }
    if (is_text || (has_lines && command->by != BK_BY_ROW)) {
        return editor_each(&moving->text, cursor, command);
    }
    const bk_cursor seen = bk_moves_to_rows(&moving->rows, cursor);
    BK_ASSERT(seen.start_kind == cursor->start_kind);
    if ((kind == BK_DO_HOME || kind == BK_DO_END) &&
        editor_is_by_line(moving, cursor, &seen, kind == BK_DO_END)) {
        return editor_each(&moving->text, cursor, command);
    }
    const bk_cursor moved = editor_each(&moving->rows, &seen, command);
    return bk_moves_to_text(&moving->rows, &moved);
}

static bk_cursor editor_expand_line(const bk_moves *moves, const bk_cursor *cursor) {
    BK_ASSERT(cursor != NULL);
    const bk_selection selection = bk_cursor_selection(cursor);
    const bk_line first = bk_selection_first(&selection).line;
    const bk_line last_line = {bk_line_count(moves->reader) - 1U};
    bk_spot end = {.line = {bk_selection_last(&selection).line.at + 1U}, .column = 0};
    if (end.line.at > last_line.at) {
        end = (bk_spot){.line = last_line, .column = bk_moves_line_bytes(moves, last_line)};
    }
    BK_ASSERT(end.line.at >= first.at);
    const bk_spot start = {.line = first, .column = 0};
    return bk_cursor_of((bk_selection){.anchor = start, .place = end});
}

static bk_cursor editor_cancel(const editor_moving *moving, const bk_cursor *cursor) {
    BK_ASSERT(cursor->place.line.at < UINT32_MAX);
    BK_ASSERT(cursor != NULL);
    if (!bk_cursor_has_selection(cursor)) return *cursor;
    // Where the cursor is seen, which is another place if its line is hidden.
    const bk_spot place = bk_moves_to_rows(&moving->rows, cursor).place;
    const bk_cursor here = bk_cursor_of((bk_selection){.anchor = place, .place = place});
    return bk_moves_to_text(&moving->rows, &here);
}

// Monaco: `createCursor`. A cursor inside of a selection takes it away; otherwise one more.
static void editor_create_cursor(bk_editor *editor, const editor_moving *moving) {
    const bk_cursor primary = editor_primary(editor);
    const bk_cursor added = moving->command.is_whole_line
                                ? editor_line(moving, &primary, false)
                                : editor_move_to(editor, moving, &primary, false);
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->next_count == 0);
    uint32_t removed = UINT32_MAX;
    for (uint32_t index = 0; cursors->count > 1 && index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        const bool is_after = bk_spot_compare(bk_selection_first(&selection), added.place) <= 0;
        if (is_after && bk_spot_compare(added.place, bk_selection_last(&selection)) <= 0) {
            removed = index;
            break;
        }
    }
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        if (index != removed) bk_cursors_next_add(cursors, cursors->cursors[index]);
    }
    if (removed == UINT32_MAX) bk_cursors_next_add(cursors, added);
    BK_ASSERT(cursors->next_count > 0);
}

static void editor_add_cursors(bk_editor *editor, const editor_moving *moving) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->next_count == 0);
    const bool is_up = moving->command.kind == BK_DO_ADD_UP;
    const bk_moves *moves = moving->command.by == BK_BY_ROW ? &moving->rows : &moving->text;
    bk_cursors_order(cursors);
    bk_cursors_next_each(cursors, 2);
    for (uint32_t at = 0; at < cursors->count; at += 1) {
        const uint32_t index = cursors->order[at];
        bk_cursors_next_put(cursors, 2U * index, cursors->cursors[index]);
        const bk_cursor seen = bk_moves_to_rows(moves, &cursors->cursors[index]);
        const bk_cursor added = is_up ? bk_moves_translate_up(moves, &seen)
                                      : bk_moves_translate_down(moves, &seen);
        bk_cursors_next_put(cursors, (2U * index) + 1U, bk_moves_to_text(moves, &added));
    }
}

// Every cursor stays, and the one added last changes.
static void editor_last_added(bk_editor *editor, const editor_moving *moving) {
    const bk_do *command = &moving->command;
    bk_cursors *cursors = &editor->cursors;
    const uint32_t last = bk_cursors_last_added(cursors);
    BK_ASSERT(last < cursors->count);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        bk_cursor cursor = cursors->cursors[index];
        if (index == last && command->kind == BK_DO_LAST_MOVE_TO) {
            cursor = editor_move_to(editor, moving, &cursor, true);
        } else if (index == last && command->kind == BK_DO_LAST_WORD_SELECT) {
            const bk_word_classes words = bk_words_of(
                &moving->text, editor->settings.word_separators);
            const bool is_selecting = bk_cursor_has_selection(&cursor);
            cursor = bk_words_select(&words, &cursor, is_selecting, command->spot);
        } else if (index == last) {
            cursor = editor_line(moving, &cursor, command->is_selecting);
        }
        bk_cursors_next_add(cursors, cursor);
    }
    BK_ASSERT(command->kind == BK_DO_LAST_MOVE_TO || command->kind == BK_DO_LAST_LINE_SELECT ||
              command->kind == BK_DO_LAST_WORD_SELECT);
}

// The commands that go to another row. The view has only the last line that it read, so each step
// is for all the cursors: one after another they would go from a line to another and back.
static void editor_each_far(bk_cursors *cursors, const editor_moving *moving) {
    const uint32_t count = cursors->count;
    BK_ASSERT(cursors->next_count == count);
    BK_ASSERT(moving->rows.rows != NULL);
    bk_cursor *next = cursors->next;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t index = cursors->order[at];
        next[index] = bk_moves_to_rows(&moving->rows, &cursors->cursors[index]);
    }
    for (uint32_t at = 0; at < count; at += 1) {
        bk_cursor *cursor = &next[cursors->order[at]];
        *cursor = editor_each(&moving->rows, cursor, &moving->command);
    }
    for (uint32_t at = 0; at < count; at += 1) {
        bk_cursor *cursor = &next[cursors->order[at]];
        *cursor = bk_moves_to_text(&moving->rows, cursor);
    }
}

static void editor_each_all(bk_editor *editor, const editor_moving *moving) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->next_count == 0);
    // What is remembered of a line serves the next cursor there, so they go as the text does.
    bk_cursors_order(cursors);
    bk_cursors_next_each(cursors, 1);
    const bk_do_kind kind = moving->command.kind;
    const bool is_far = kind == BK_DO_UP || kind == BK_DO_DOWN || kind == BK_DO_BLANK_BEFORE ||
                        kind == BK_DO_BLANK_AFTER;
    if (is_far && moving->command.by == BK_BY_ROW && moving->rows.rows != NULL) {
        editor_each_far(cursors, moving);
        return;
    }
    for (uint32_t at = 0; at < cursors->count; at += 1) {
        const uint32_t index = cursors->order[at];
        const bk_cursor *cursor = &cursors->cursors[index];
        const bool is_expand = kind == BK_DO_EXPAND_LINE;
        bk_cursors_next_put(cursors, index,
            is_expand ? editor_expand_line(&moving->text, cursor)
                      : editor_each_one(moving, cursor));
    }
}

// The commands whose answer is only one cursor, made from the primary one.
static void editor_primary_only(bk_editor *editor, const editor_moving *moving) {
    const bk_do *command = &moving->command;
    const bk_moves *text = &moving->text;
    BK_ASSERT(editor->cursors.count > 0);
    const bk_cursor primary = editor_primary(editor);
    bk_cursor cursor = primary;
    if (command->kind == BK_DO_MOVE_TO) {
        cursor = editor_move_to(editor, moving, &primary, command->is_selecting);
    } else if (command->kind == BK_DO_LINE_SELECT) {
        cursor = editor_line(moving, &primary, command->is_selecting);
    } else if (command->kind == BK_DO_WORD_SELECT) {
        const bk_word_classes words = bk_words_of(text, editor->settings.word_separators);
        cursor = bk_words_select(&words, &primary, command->is_selecting, command->spot);
    } else if (command->kind == BK_DO_CANCEL) {
        cursor = editor_cancel(moving, &primary);
    } else if (command->kind == BK_DO_SELECT_ALL) {
        const bk_line last = {bk_line_count(text->reader) - 1U};
        const bk_spot end = {.line = last, .column = bk_moves_line_bytes(text, last)};
        cursor = bk_cursor_of((bk_selection){.anchor = {.line = {0}, .column = 0}, .place = end});
    }
    BK_ASSERT(command->kind <= BK_DO_ONE_CURSOR);
    bk_cursors_next_add(&editor->cursors, cursor);
}

// The screen -------------------------------------------------------------------------------------

// Monaco: `findPositionInViewportIfOutside`. The last row on the screen counts as outside of it.
static bk_cursor editor_screen_inside(
    const editor_moving *moving, const bk_cursor *cursor, bk_rows_screen screen) {
    const bk_cursor seen = bk_moves_to_rows(&moving->rows, cursor);
    const int64_t row = seen.place.line.at;
    const int64_t last = (int64_t)screen.last - 1;
    BK_ASSERT(screen.first <= screen.last);
    if (row >= (int64_t)screen.first && row <= last) return *cursor;
    const int64_t to = row > last ? last : (int64_t)screen.first;
    const bk_moves_vertical place = bk_moves_to_line(
        &moving->rows, seen.place, seen.leftover, to, false);
    BK_ASSERT(bk_moves_is_line(&moving->rows, place.spot.line));
    const bk_cursor moved = bk_cursor_moved(
        &seen, moving->command.is_selecting, place.spot, place.leftover);
    return bk_moves_to_text(&moving->rows, &moved);
}

// The line of the text where a command to the top, the center or the bottom of the screen goes.
static uint32_t editor_screen_line(const editor_moving *moving, bk_rows_screen screen) {
    const bk_do_kind kind = moving->command.kind;
    const uint32_t count = moving->command.count == 0 ? 1 : moving->command.count;
    uint32_t aside = 0;
    const bk_rows *rows = moving->rows.rows;
    const bk_spot top = rows->to_text(
        rows->context, (bk_spot){.line = {screen.first}, .column = 0}, &aside);
    const bk_spot bottom = {.line = {screen.last},
        .column = bk_moves_line_bytes(&moving->rows, (bk_line){screen.last})};
    const uint32_t last = rows->to_text(rows->context, bottom, &aside).line.at;
    BK_ASSERT(top.line.at <= last);
    BK_ASSERT(kind != BK_DO_SCREEN_INSIDE);
    if (kind == BK_DO_SCREEN_CENTER) return top.line.at + ((last - top.line.at + 1U) / 2U);
    // A line whose first row is not on the screen does not count.
    const uint32_t first = top.column > 0 ? top.line.at + 1U : top.line.at;
    if (kind == BK_DO_SCREEN_TOP) {
        return last - top.line.at < count - 1U || first + count - 1U > last ? last
                                                                            : first + count - 1U;
    }
    return last - top.line.at < count || last - (count - 1U) < first ? first : last - (count - 1U);
}

// Monaco: `CursorMoveCommands.viewportMove`. Without a view there is no screen.
static void editor_screen(bk_editor *editor, const editor_moving *moving) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->next_count == 0);
    const bk_rows *rows = moving->rows.rows;
    if (rows == NULL) {
        for (uint32_t at = 0; at < cursors->count; at += 1) {
            bk_cursors_next_add(cursors, cursors->cursors[at]);
        }
        return;
    }
    const bk_rows_screen screen = rows->screen(rows->context);
    if (moving->command.kind == BK_DO_SCREEN_INSIDE) {
        for (uint32_t at = 0; at < cursors->count; at += 1) {
            bk_cursors_next_add(
                cursors, editor_screen_inside(moving, &cursors->cursors[at], screen));
        }
        return;
    }
    uint32_t line = editor_screen_line(moving, screen);
    const uint32_t last = bk_line_count(moving->text.reader) - 1U;
    if (line > last) line = last;
    const uint32_t first = bk_moves_first_text(&moving->text, (bk_line){line});
    const bk_spot spot = {.line = {line}, .column = first == UINT32_MAX ? 0 : first};
    const bk_cursor primary = editor_primary(editor);
    BK_ASSERT(spot.line.at <= last);
    bk_cursors_next_add(cursors, bk_cursor_moved(&primary, moving->command.is_selecting, spot, 0));
}

// Column selection -------------------------------------------------------------------------------

// The same as `bk_column_select`, in rows.
typedef struct editor_columns_rows {
    bk_line from;
    bk_line to;
    uint32_t from_visible;
    uint32_t to_visible;
} editor_columns_rows;

// Monaco: `ColumnSelection.columnSelect`. A cursor on each row from one visible column to the
// other, leaving out the rows that are too short.
static void editor_columns(
    bk_editor *editor, const editor_moving *moving, const editor_columns_rows *select) {
    const bk_moves *moves = &moving->rows;
    BK_ASSERT(bk_moves_is_line(moves, select->from));
    BK_ASSERT(bk_moves_is_line(moves, select->to));
    bk_cursors *cursors = &editor->cursors;
    const bool is_reversed = select->from.at > select->to.at;
    const uint32_t lines = (is_reversed ? select->from.at - select->to.at
                                        : select->to.at - select->from.at) +
                           1U;
    const bool is_rtl = select->from_visible > select->to_visible;
    const bool is_ltr = select->from_visible < select->to_visible;
    for (uint32_t index = 0; index < lines; index += 1) {
        const bk_line line = {is_reversed ? select->from.at - index : select->from.at + index};
        const bk_spot start = {
            .line = line, .column = bk_moves_find(moves, line, select->from_visible)};
        const bk_spot end = {
            .line = line, .column = bk_moves_find(moves, line, select->to_visible)};
        const uint32_t start_visible = bk_moves_visible(moves, start);
        const uint32_t end_visible = bk_moves_visible(moves, end);
        if (is_ltr && (start_visible > select->to_visible || end_visible < select->from_visible)) {
            continue;
        }
        if (is_rtl && (end_visible > select->from_visible || start_visible < select->to_visible)) {
            continue;
        }
        const bk_cursor made = bk_cursor_of((bk_selection){.anchor = start, .place = end});
        bk_cursors_next_add(cursors, bk_moves_to_text(moves, &made));
    }
    if (cursors->next_count > 0) return;
    // Every row is too short: one cursor at the end of each.
    for (uint32_t index = 0; index < lines; index += 1) {
        const bk_line line = {is_reversed ? select->from.at - index : select->from.at + index};
        const bk_spot end = {.line = line, .column = bk_moves_line_bytes(moves, line)};
        const bk_cursor made = bk_cursor_of((bk_selection){.anchor = end, .place = end});
        bk_cursors_next_add(cursors, bk_moves_to_text(moves, &made));
    }
}

// Monaco: `getCursorColumnSelectData`. The last column selection, or the primary cursor.
static editor_columns_rows editor_column_last(
    const bk_editor *editor, const editor_moving *moving) {
    BK_ASSERT(editor->cursors.count > 0);
    const bk_moves *moves = &moving->rows;
    if (editor->has_column_select) {
        const bk_column_select *last = &editor->column_select;
        bk_cursor ends = bk_cursor_of((bk_selection){.anchor = last->from, .place = last->to});
        ends.first_aside = last->from_aside;
        ends.last_aside = last->from_aside;
        ends.aside = last->to_aside;
        const bk_cursor seen = bk_moves_to_rows(moves, &ends);
        return (editor_columns_rows){
            .from = seen.start_first.line,
            .to = seen.place.line,
            .from_visible = last->from_visible,
            .to_visible = last->to_visible,
        };
    }
    const bk_cursor primary = editor_primary(editor);
    const bk_cursor seen = bk_moves_to_rows(moves, &primary);
    BK_ASSERT(bk_moves_is_line(moves, seen.start_first.line));
    return (editor_columns_rows){
        .from = seen.start_first.line,
        .from_visible = bk_moves_visible(moves, seen.start_first),
        .to = seen.place.line,
        .to_visible = bk_moves_visible(moves, seen.place),
    };
}

static uint32_t editor_widest(const bk_moves *moves, bk_line first, bk_line last) {
    uint32_t widest = 0;
    BK_ASSERT(first.at <= last.at);
    for (uint32_t line = first.at; line <= last.at; line += 1) {
        const bk_line at = {line};
        const uint32_t end = bk_moves_visible(
            moves, (bk_spot){.line = at, .column = bk_moves_line_bytes(moves, at)});
        if (end > widest) widest = end;
    }
    BK_ASSERT(widest < UINT32_MAX);
    return widest;
}

// Where a row starts, in the text.
static bk_spot editor_row_start(const bk_moves *moves, bk_line row, uint32_t *aside) {
    BK_ASSERT(bk_moves_is_line(moves, row));
    const bk_rows *rows = moves->rows;
    *aside = 0;
    if (rows == NULL) return (bk_spot){.line = row, .column = 0};
    BK_ASSERT(rows->to_text != NULL);
    return rows->to_text(rows->context, (bk_spot){.line = row, .column = 0}, aside);
}

static bk_column_select editor_column_command(bk_editor *editor, const editor_moving *moving) {
    const bk_do *command = &moving->command;
    const bk_moves *moves = &moving->rows;
    BK_ASSERT(command->kind >= BK_DO_COLUMN_SELECT);
    editor_columns_rows select = editor_column_last(editor, moving);
    const uint32_t step = command->is_paged ? editor->settings.page_size : 1U;
    const uint32_t last = bk_moves_line_count(moves) - 1U;
    if (command->kind == BK_DO_COLUMN_SELECT) {
        const bk_line row = editor_mouse(moving).line;
        if (!command->is_continuing) {
            select.from = row;
            select.from_visible = command->visible;
        }
        select.to = row;
        select.to_visible = command->visible;
    } else if (command->kind == BK_DO_COLUMN_LEFT) {
        if (select.to_visible > 0) select.to_visible -= 1;
    } else if (command->kind == BK_DO_COLUMN_RIGHT) {
        const bk_line first = select.from.at < select.to.at ? select.from : select.to;
        const bk_line end = select.from.at < select.to.at ? select.to : select.from;
        if (select.to_visible < editor_widest(moves, first, end)) select.to_visible += 1;
    } else if (command->kind == BK_DO_COLUMN_UP) {
        select.to.at = select.to.at > step ? select.to.at - step : 0;
    } else {
        BK_ASSERT(command->kind == BK_DO_COLUMN_DOWN);
        select.to.at = last - select.to.at > step ? select.to.at + step : last;
    }
    editor_columns(editor, moving, &select);
    bk_column_select kept = {.from_visible = select.from_visible, .to_visible = select.to_visible};
    kept.from = editor_row_start(moves, select.from, &kept.from_aside);
    kept.to = editor_row_start(moves, select.to, &kept.to_aside);
    return kept;
}

// Moving -----------------------------------------------------------------------------------------

// Whether a command only moves the cursors.
static bool editor_is_move(bk_do_kind kind) {
    BK_ASSERT(kind <= BK_DO_REPLACE_MATCHES);
    _Static_assert(BK_DO_MOVE_TO == 0, "the moves go first");
    return kind <= BK_DO_ONE_CURSOR || (kind >= BK_DO_SCREEN_TOP && kind <= BK_DO_PREVIOUS_CURSOR);
}

// The cursors that a command makes, which nobody takes yet.
static void editor_moving_run(
    bk_editor *editor, const editor_moving *moving, bk_column_select *select) {
    const bk_do_kind kind = moving->command.kind;
    BK_ASSERT(editor_is_move(kind));
    BK_ASSERT(kind != BK_DO_WORD_LEFT);
    bk_cursors_next_start(&editor->cursors);
    if (kind == BK_DO_MOVE_TO || kind == BK_DO_LINE_SELECT || kind == BK_DO_WORD_SELECT ||
        kind == BK_DO_CANCEL || kind == BK_DO_SELECT_ALL || kind == BK_DO_ONE_CURSOR) {
        editor_primary_only(editor, moving);
    } else if (kind == BK_DO_LAST_MOVE_TO || kind == BK_DO_LAST_LINE_SELECT ||
               kind == BK_DO_LAST_WORD_SELECT) {
        editor_last_added(editor, moving);
    } else if (kind >= BK_DO_COLUMN_SELECT && kind <= BK_DO_COLUMN_DOWN) {
        *select = editor_column_command(editor, moving);
    } else if (kind == BK_DO_ADD_UP || kind == BK_DO_ADD_DOWN) {
        editor_add_cursors(editor, moving);
    } else if (kind == BK_DO_CREATE_CURSOR) {
        editor_create_cursor(editor, moving);
    } else if (kind >= BK_DO_SCREEN_TOP && kind <= BK_DO_SCREEN_INSIDE) {
        editor_screen(editor, moving);
    } else {
        editor_each_all(editor, moving);
    }
}

// Counts the rows around everything that a command starts from.
static void editor_measure(bk_editor *editor, const editor_moving *moving, uint32_t around) {
    const bk_rows *rows = moving->rows.rows;
    const bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(rows != NULL);
    BK_ASSERT(around > 0);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_cursor *cursor = &cursors->cursors[index];
        const uint32_t first = cursor->start_first.line.at;
        const uint32_t last = cursor->start_last.line.at;
        const uint32_t line = cursor->place.line.at;
        rows->measure(rows->context, line, around);
        if (first != line) rows->measure(rows->context, first, around);
        if (last != line && last != first) rows->measure(rows->context, last, around);
    }
    rows->measure(rows->context, moving->command.spot.line.at, around);
    if (editor->has_column_select) {
        rows->measure(rows->context, editor->column_select.from.line.at, around);
        rows->measure(rows->context, editor->column_select.to.line.at, around);
    }
}

// The lines of so many pages. No document has more than the most that it gives.
static uint32_t editor_pages(uint32_t count, uint32_t page_size) {
    BK_ASSERT(page_size > 0);
    const uint64_t lines = (uint64_t)(count == 0 ? 1U : count) * page_size;
    BK_ASSERT(lines >= page_size);
    return lines > UINT32_MAX ? UINT32_MAX : (uint32_t)lines;
}

// More than enough to look around any text, twice as far each time.
#define EDITOR_MEASURES_MAX 34U

static bk_done editor_move(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    editor_moving moving = {.text = editor_moves(editor, &reader), .command = *command};
    moving.rows = moving.text;
    moving.rows.rows = editor->rows;
    bk_moves_blocks blocks = {.of = {{.first = 0}}};
    bk_moves_blocks row_blocks = {.of = {{.first = 0}}};
    bk_counted_lines counted = {.last = {0}};
    bk_counted_lines row_counted = {.last = {0}};
    moving.text.blocks = &blocks;
    moving.rows.blocks = &row_blocks;
    moving.text.counted = &counted;
    moving.rows.counted = &row_counted;
    moving.command.spot = bk_editor_spot_valid(editor, command->spot);
    if (!bk_spot_is_same(moving.command.spot, command->spot)) moving.command.aside = 0;
    const bk_do_kind kind = command->kind;
    BK_ASSERT(editor_is_move(kind));
    if (command->is_paged && (kind == BK_DO_UP || kind == BK_DO_DOWN)) {
        moving.command.count = editor_pages(command->count, editor->settings.page_size);
    }
    if (kind == BK_DO_WORD_LEFT || kind == BK_DO_WORD_RIGHT) {
        bk_document_group_close(editor->document);
        return bk_words_move(editor, &moving.text, &moving.command);
    }
    if (kind >= BK_DO_ADD_LINE_ENDS && kind <= BK_DO_PREVIOUS_CURSOR) {
        // The ones that add cursors only call `setSelections`: what is typed next goes on with the
        // same group of undo.
        const bool is_other = kind == BK_DO_NEXT_CURSOR || kind == BK_DO_PREVIOUS_CURSOR;
        if (is_other) bk_document_group_close(editor->document);
        bk_cursors_next_start(&editor->cursors);
        bk_cursor_lines_do(&editor->cursors, &moving.text, kind);
        return bk_editor_take(editor);
    }
    bk_column_select select = {.from_visible = 0};
    const bk_rows *rows = editor->rows;
    if (rows == NULL) {
        editor_moving_run(editor, &moving, &select);
    } else {
        // Looking at a line for the first time changes the numbers of the rows after it. Then the
        // command runs again, with more lines around already counted.
        if (rows->version(rows->context) != editor->column_version) {
            editor->has_column_select = false;
        }
        const uint32_t lines = bk_line_count(&reader);
        uint32_t around = command->count < lines ? command->count + 1U : lines;
        for (uint32_t turn = 0; turn < EDITOR_MEASURES_MAX; turn += 1) {
            editor_measure(editor, &moving, around);
            // The rows have other numbers.
            row_blocks = (bk_moves_blocks){.of = {{.first = 0}}};
            row_counted = (bk_counted_lines){.last = {0}};
            const uint64_t measures = rows->measures(rows->context);
            editor_moving_run(editor, &moving, &select);
            if (rows->measures(rows->context) == measures) break;
            around = around < lines / 2U ? around * 2U : lines;
        }
        if (rows->is_rough(rows->context)) return (bk_done){.result = BK_NEEDS_WIDTHS};
    }
    // Every command that moves the cursors ends the group of undo, as `pushStackElement`.
    bk_document_group_close(editor->document);
    const bk_done done = bk_editor_take(editor);
    if (kind >= BK_DO_COLUMN_SELECT && kind <= BK_DO_COLUMN_DOWN) {
        editor->column_select = select;
        editor->has_column_select = true;
        editor->column_version = rows == NULL ? 0 : rows->version(rows->context);
    }
    return done;
}

// Anchors ----------------------------------------------------------------------------------------

static void editor_untrack(bk_editor *editor) {
    BK_ASSERT(editor->anchors_count <= 2U * editor->cursors.count_max);
    BK_ASSERT(editor->anchors_count % 2U == 0);
    // The last one that goes is the first one that comes again, so the next ones are in order too.
    for (uint32_t left = editor->anchors_count; left > 0; left -= 1) {
        const bk_anchor anchor = editor->anchors[left - 1U];
        if (anchor.index != EDITOR_NO_ANCHOR) bk_anchor_remove(editor->document, anchor);
    }
    editor->anchors_count = 0;
}

void bk_editor_leave(bk_editor *editor) {
    BK_ASSERT(editor->document != NULL);
    // A sequence that is still open ends where it is: the paste stays, without its indentation.
    if (editor->is_in_sequence) bk_document_unlock(editor->document);
    editor->is_in_sequence = false;
    BK_ASSERT(editor->closed.count <= editor->closed.count_max);
    bk_closed_clear(editor);
    bk_snippets_end(editor);
    bk_mark_end(editor);
    bk_links_end(editor);
    bk_brackets_kept_leave(&editor->brackets.kept);
    editor_untrack(editor);
    BK_ASSERT(editor->closed.count == 0);
    BK_ASSERT(editor->anchors_count == 0);
}

static bk_anchor editor_anchor(bk_editor *editor, const bk_reader *reader, bk_spot spot,
    bk_side side, bk_side side_of_others) {
    BK_ASSERT(side == BK_SIDE_BEFORE || side == BK_SIDE_AFTER);
    BK_ASSERT(bk_spot_is_same(bk_editor_spot_valid(editor, spot), spot));
    bk_anchor anchor = {.index = EDITOR_NO_ANCHOR};
    // Without room, that cursor keeps its place when somebody else edits.
    const bk_result result = bk_anchor_add_apart(
        editor->document, bk_spot_byte(reader, spot), side, side_of_others, &anchor);
    if (result != BK_OK) anchor.index = EDITOR_NO_ANCHOR;
    return anchor;
}

// Each selection grows when something is typed at its ends, as `AlwaysGrowsWhenTypingAtEdges`. In
// Monaco there are no other people. What they write there is not in the selection, or the next key
// would delete it, and a cursor stays before it: two words that are typed at once would mix.
// The main one is the first one, as there may not be room for all, and then come the others as they
// go in the text.
static void editor_track(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    editor_untrack(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_cursors_order(&editor->cursors);
    uint32_t index = 0;
    uint32_t next = 0; // Of the order.
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const uint32_t first = 2U * at;
        editor->anchors_of[index] = at;
        const bk_side others = bk_selection_is_empty(&selection) ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
        editor->anchors[first] = editor_anchor(
            editor, &reader, bk_selection_first(&selection), BK_SIDE_BEFORE, others);
        editor->anchors[first + 1U] = editor_anchor(
            editor, &reader, bk_selection_last(&selection), BK_SIDE_AFTER, BK_SIDE_BEFORE);
        if (at + 1U == editor->cursors.count) break;
        if (editor->cursors.order[next] == 0) next += 1;
        index = editor->cursors.order[next];
        next += 1;
    }
    editor->anchors_count = 2U * editor->cursors.count;
    editor->version = editor->document->version;
    editor->content = editor->document->content;
    editor->others = editor->document->authorship.versions;
}

static bk_spot editor_anchor_spot(
    const bk_editor *editor, const bk_reader *reader, uint32_t index, bk_spot old) {
    BK_ASSERT(index < editor->anchors_count);
    const bk_anchor anchor = editor->anchors[index];
    if (anchor.index == EDITOR_NO_ANCHOR) return bk_editor_spot_valid(editor, old);
    const bk_byte place = bk_anchor_place(editor->document, anchor);
    BK_ASSERT(bk_reader_is_place(reader, place.at));
    return bk_spot_at(reader, place.at);
}

// `readSelectionFromMarkers`: an empty selection stays empty, at the end of what it got.
static bk_selection editor_follow_one(
    const bk_editor *editor, const bk_reader *reader, uint32_t index) {
    BK_ASSERT(reader != NULL);
    const bk_selection old = bk_cursor_selection(&editor->cursors.cursors[index]);
    BK_ASSERT(index < editor->cursors.count);
    if (editor->anchors_count == 0) {
        const bk_spot place = bk_editor_spot_valid(editor, old.place);
        return (bk_selection){.anchor = bk_editor_spot_valid(editor, old.anchor), .place = place};
    }
    const uint32_t at = 2U * editor->anchors_of[index];
    bk_spot first = editor_anchor_spot(editor, reader, at, bk_selection_first(&old));
    const bk_spot last = editor_anchor_spot(editor, reader, at + 1U, bk_selection_last(&old));
    // Others may take out all that was selected, and write in its place. Then it is a cursor.
    const bool is_gone = bk_spot_compare(first, last) > 0;
    if (bk_selection_is_empty(&old) || is_gone) first = last;
    const bool is_forward = bk_spot_compare(old.anchor, old.place) <= 0;
    return is_forward ? (bk_selection){.anchor = first, .place = last}
                      : (bk_selection){.anchor = last, .place = first};
}

bk_selection bk_editor_followed(const bk_editor *editor, const bk_reader *reader, uint32_t index) {
    BK_ASSERT(index < editor->cursors.count);
    BK_ASSERT(editor->anchors_count == 0 || editor->anchors_count == 2U * editor->cursors.count);
    return editor_follow_one(editor, reader, index);
}

// Whether these selections, which are of undo, are the ones that it has.
static bool editor_has(const bk_editor *editor, const bk_selection *selections, uint32_t count) {
    BK_ASSERT(selections != NULL);
    BK_ASSERT(count > 0);
    bool is_same = count == editor->cursors.count;
    for (uint32_t index = 0; is_same && index < count; index += 1) {
        const bk_cursor cursor = bk_cursor_of(selections[index]);
        is_same = bk_cursor_is_same(&cursor, &editor->cursors.cursors[index]);
    }
    return is_same;
}

// An edit of the app, or another line ending, went into the last group of this editor: undo of it
// still gives back the selections before.
static void editor_group_follow(bk_editor *editor) {
    const uint64_t content = editor->document->content;
    BK_ASSERT(editor->version != editor->document->version);
    if (content == editor->content || !bk_undo_is_last(&editor->undo, editor->content)) return;
    uint64_t before = content;
    if (!bk_document_group_content(editor->document, &before)) return;
    BK_ASSERT(before != content);
    if (!bk_undo_is_opened_at(&editor->undo, before)) return;
    bk_undo_close_unknown(&editor->undo, content);
}

// The selections of a group of this editor, if one command changed the document and it was undo or
// redo of it. An author may need several to write one: `text/author.h`.
static const bk_selection *editor_saved(const bk_editor *editor, uint32_t *count) {
    const bk_document *document = editor->document;
    BK_ASSERT(count != NULL);
    BK_ASSERT(editor->version < document->version);
    const bool is_whole = bk_author_is_on(document) && document->changes_since == editor->version;
    if (!editor->has_focus) return NULL;
    if (document->version != editor->version + 1U && !is_whole) return NULL;
    return bk_undo_find(&editor->undo, editor->content, document->content, count);
}

void bk_editor_follow(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->anchors_count == 0 || editor->anchors_count == 2U * editor->cursors.count);
    if (editor->version == editor->document->version) return;
    const bk_reader reader = bk_document_reader(editor->document);
    bk_cursors_next_start(&editor->cursors);
    uint32_t count = 0;
    const bk_selection *saved = editor_saved(editor, &count);
    // What another person writes does not end the word that this one types.
    const uint64_t others = editor->document->authorship.versions - editor->others;
    const bool is_of_others = others == editor->document->version - editor->version;
    if (saved != NULL) {
        editor->is_restored = editor->is_restored || !editor_has(editor, saved, count);
        for (uint32_t index = 0; index < count; index += 1) {
            bk_cursors_next_add(&editor->cursors, bk_cursor_of(saved[index]));
        }
    } else {
        editor_group_follow(editor);
        for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
            const bk_selection followed = editor_follow_one(editor, &reader, index);
            bk_cursors_next_add(&editor->cursors, bk_cursor_of(followed));
        }
    }
    (void)bk_editor_take(editor);
    if (!is_of_others) editor->last_edit = BK_EDIT_OTHER;
    bk_editor_settle(editor);
    bk_snippets_check(editor);
    bk_links_check(editor);
}

// Commands ---------------------------------------------------------------------------------------

// After an edit of others, the selections that undo would give back are of another text. So the
// cursor goes to the end of what changed.
static void editor_go_to_change(bk_editor *editor) {
    const bk_document *document = editor->document;
    BK_ASSERT(document->changes_count > 0);
    BK_ASSERT(editor->version == document->version);
    // The last one that was done, so nothing moved its place.
    const bk_change *change = &document->changes[document->changes_count - 1U];
    const bk_reader reader = bk_document_reader(document);
    const bk_spot spot = bk_spot_at(&reader, change->end_new.of[BK_SUM_BYTES]);
    bk_cursors_next_start(&editor->cursors);
    bk_cursors_next_add(
        &editor->cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
    (void)bk_editor_take(editor);
    bk_editor_settle(editor);
}

static bk_done editor_undo(bk_editor *editor, bool is_redo) {
    BK_ASSERT(editor->anchors_count == 2U * editor->cursors.count);
    BK_ASSERT(editor->version == editor->document->version);
    bk_done done = {.result = BK_OK};
    done.result = is_redo ? bk_document_redo(editor->document, &done.answer)
                          : bk_document_undo(editor->document, &done.answer);
    bk_tokens_follow(&editor->tokens);
    if (done.result == BK_OK) bk_links_undone(editor);
    editor->is_restored = false;
    uint32_t count = 0;
    const bool is_lost = done.result == BK_OK && bk_author_is_on(editor->document) &&
                         editor->has_focus && editor->document->changes_count > 0 &&
                         editor_saved(editor, &count) == NULL;
    bk_editor_follow(editor);
    if (is_lost) {
        editor_go_to_change(editor);
        editor->is_restored = true;
    }
    if (editor->is_restored) done.reveal.what = BK_REVEAL_CURSORS;
    editor->is_restored = false;
    return done;
}

// `CursorUndoRedoController`, before a call that may change the cursors: an edit since the last
// call empties its stacks, and the selections now are kept.
static void editor_cursors_before(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    if (editor->document->version != editor->cursor_version) {
        bk_cursor_stack_clear(&editor->cursor_undo);
        bk_cursor_stack_clear(&editor->cursor_redo);
        editor->cursor_version = editor->document->version;
    }
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        editor->cursor_before[index] = bk_cursor_selection(&editor->cursors.cursors[index]);
    }
    editor->cursor_before_count = editor->cursors.count;
}

// Whether the selections are the ones of before that call.
static bool editor_cursors_are_same(const bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursor_before_count > 0);
    bool is_same = editor->cursors.count == editor->cursor_before_count;
    for (uint32_t index = 0; is_same && index < editor->cursors.count; index += 1) {
        const bk_selection now = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_selection *before = &editor->cursor_before[index];
        is_same = bk_spot_is_same(now.anchor, before->anchor) &&
                  bk_spot_is_same(now.place, before->place);
    }
    return is_same;
}

// After that call: if it edited, the stacks are emptied; else, if the selections changed, the ones
// before go on the stack of undo, unless they are on top already, and the stack of redo empties.
static void editor_cursors_after(bk_editor *editor, bool is_undoing, bool is_same) {
    BK_ASSERT(editor->cursor_before_count > 0);
    if (editor->document->version != editor->cursor_version) {
        bk_cursor_stack_clear(&editor->cursor_undo);
        bk_cursor_stack_clear(&editor->cursor_redo);
        editor->cursor_version = editor->document->version;
        return;
    }
    if (is_undoing) return;
    if (is_same) return;
    const uint32_t count = editor->cursor_before_count;
    if (bk_cursor_stack_top_is(&editor->cursor_undo, editor->cursor_before, count)) return;
    (void)bk_cursor_stack_push(&editor->cursor_undo, editor->cursor_before, count);
    bk_cursor_stack_clear(&editor->cursor_redo);
}

// `cursorUndo` and `cursorRedo`: the selections now go on the other stack, and the ones on top of
// this one come back.
static bk_done editor_cursor_undo(bk_editor *editor, bool is_redo) {
    bk_cursor_stack *from = is_redo ? &editor->cursor_redo : &editor->cursor_undo;
    bk_cursor_stack *to = is_redo ? &editor->cursor_undo : &editor->cursor_redo;
    BK_ASSERT(editor->cursors.count > 0);
    if (from->count == 0) return (bk_done){.result = BK_NOTHING_TO_DO};
    (void)bk_cursor_stack_push(to, editor->cursor_before, editor->cursor_before_count);
    // The selections that come back go through the room of joining lines, which is free now.
    const uint32_t count = bk_cursor_stack_pop(
        from, editor->join_groups, editor->cursors.count_max);
    BK_ASSERT(count > 0);
    bk_cursors_next_start(&editor->cursors);
    for (uint32_t index = 0; index < count; index += 1) {
        bk_cursors_next_add(&editor->cursors, bk_cursor_of(editor->join_groups[index]));
    }
    return bk_editor_take(editor);
}

// The small contributions, each one a command or a few.
static bk_done editor_small(bk_editor *editor, const bk_do *command) {
    const bk_do_kind kind = command->kind;
    BK_ASSERT(kind >= BK_DO_MARK_SET);
    BK_ASSERT(kind <= BK_DO_UNUSUAL_BREAKS);
    if (kind <= BK_DO_MARK_CANCEL) return bk_mark_do(editor, command);
    if (kind == BK_DO_DROP_NOTHING) return bk_drop_nothing(editor, command);
    if (kind == BK_DO_DROP) return bk_drop_do(editor, command);
    if (kind == BK_DO_FINAL_BREAK) return bk_trim_final_break(editor);
    if (kind == BK_DO_UNUSUAL_BREAKS) return bk_trim_unusual_breaks(editor);
    return bk_value_do(editor, command);
}

// The command itself, after the cursors follow what others did.
static bk_done editor_run(bk_editor *editor, const bk_do *command) {
    bk_done done = {.result = BK_OK};
    const bool is_cursor_undo = command->kind == BK_DO_CURSOR_UNDO ||
                                command->kind == BK_DO_CURSOR_REDO;
    const bool is_snippet = command->kind == BK_DO_SNIPPET ||
                            (command->kind >= BK_DO_SNIPPET_NEXT &&
                                command->kind <= BK_DO_SNIPPET_LEAVE);
    if (editor_is_move(command->kind)) {
        done = editor_move(editor, command);
    } else if (command->kind >= BK_DO_ADD_NEXT_MATCH && command->kind <= BK_DO_SELECT_MATCHES) {
        done = bk_occurrences_do(editor, command);
    } else if (is_snippet) {
        done = bk_snippets_do(editor, command);
    } else if (is_cursor_undo) {
        done = editor_cursor_undo(editor, command->kind == BK_DO_CURSOR_REDO);
    } else if (command->kind == BK_DO_UNDO || command->kind == BK_DO_REDO) {
        done = editor_undo(editor, command->kind == BK_DO_REDO);
    } else if ((command->kind >= BK_DO_COPY_LINES && command->kind <= BK_DO_TRANSPOSE_LETTERS) ||
               command->kind == BK_DO_LINE_BREAK) {
        // Some of these keep the cursors where their anchors go, so the anchors stay.
        done = bk_lines_do(editor, command);
    } else if (command->kind == BK_DO_CASE) {
        // The cursors go where their anchors go.
        done = bk_cases_do(editor, command);
    } else if (command->kind == BK_DO_LINE_COMMENT || command->kind == BK_DO_BLOCK_COMMENT) {
        done = bk_comments_do(editor, command);
    } else if (command->kind == BK_DO_EDITS) {
        // Without selections after, the cursors go where their anchors go.
        done = bk_edits_do(editor, command);
    } else if (command->kind > BK_DO_EDITS) {
        editor_untrack(editor);
        done = bk_edits_replace(editor, command);
    } else if (command->kind == BK_DO_TRIM_WHITESPACE) {
        // The cursor goes where its anchors go.
        done = bk_trim_do(editor, command);
    } else if (command->kind >= BK_DO_MARK_SET && command->kind <= BK_DO_UNUSUAL_BREAKS) {
        done = editor_small(editor, command);
    } else if ((command->kind >= BK_DO_INDENTATION_TO_SPACES &&
                   command->kind <= BK_DO_REINDENT_SELECTED) ||
               command->kind == BK_DO_INDENT_PASTED) {
        // The cursor goes where its anchors go.
        done = bk_indentation_do(editor, command);
    } else {
        // The anchors would follow every edit of the command for nothing.
        editor_untrack(editor);
        const bool is_paste = command->kind == BK_DO_PASTE || command->kind == BK_DO_CUT;
        const bool is_shift = command->kind == BK_DO_TAB || command->kind == BK_DO_OUTDENT ||
                              command->kind == BK_DO_INDENT;
        const bool is_compose = command->kind >= BK_DO_COMPOSE_START &&
                                command->kind <= BK_DO_COMPOSE_END;
        const bool is_words = command->kind >= BK_DO_WORD_DELETE_LEFT &&
                              command->kind <= BK_DO_DELETE_WORD;
        if (is_words) {
            done = bk_words_do(editor, command);
        } else if (is_compose) {
            done = bk_compose_do(editor, command);
        } else if (is_paste) {
            done = bk_paste_do(editor, command);
        } else if (is_shift) {
            done = bk_shift_do(editor, command);
        } else {
            done = bk_typing_do(editor, command);
        }
    }
    return done;
}

bk_group_before bk_editor_group_before(const bk_editor *editor) {
    BK_ASSERT(editor->document != NULL);
    BK_ASSERT(editor->last_edit <= BK_EDIT_TYPING_MORE_SPACE);
    return (bk_group_before){.content = editor->document->content,
        .last_edit = editor->last_edit,
        .is_open = bk_document_group_is_open(editor->document)};
}

void bk_editor_group_back(bk_editor *editor, const bk_group_before *before) {
    BK_ASSERT(editor->document != NULL);
    BK_ASSERT(before->last_edit <= BK_EDIT_TYPING_MORE_SPACE);
    if (editor->document->content != before->content) return;
    editor->last_edit = before->last_edit;
    if (before->is_open) bk_document_group_open(editor->document);
}

static void editor_cursors_give(bk_editor *editor, const bk_selection *saved, uint32_t count) {
    BK_ASSERT(saved != NULL);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= editor->cursors.count_max);
    bk_cursors_next_start(&editor->cursors);
    for (uint32_t index = 0; index < count; index += 1) {
        bk_cursors_next_add(&editor->cursors, bk_cursor_of(saved[index]));
    }
    (void)bk_editor_take(editor);
    bk_editor_settle(editor);
}

bk_undo_kept bk_editor_cursors_keep(bk_editor *editor) {
    BK_ASSERT(editor->version == editor->document->version);
    BK_ASSERT(editor->cursors.count > 0);
    return bk_undo_keep(&editor->undo, editor->cursors.cursors, editor->cursors.count);
}

void bk_editor_cursors_back(bk_editor *editor, const bk_undo_kept *kept) {
    BK_ASSERT(editor->version == editor->document->version);
    BK_ASSERT(kept->count <= editor->cursors.count_max);
    const bk_selection *saved = bk_undo_kept_get(&editor->undo, kept);
    if (kept->count > 1) BK_SEEN(REPLACE_CURSORS_BACK);
    if (saved != NULL) editor_cursors_give(editor, saved, kept->count);
}

static void editor_group_side(bk_editor *editor, uint64_t content_after, bool is_before) {
    uint32_t count = 0;
    BK_ASSERT(editor->version == editor->document->version);
    const bk_selection *saved = bk_undo_side(&editor->undo, content_after, is_before, &count);
    // Also without the focus, where an undo of somebody else moves no cursor: this one takes back
    // what the same editor did, so it is as if nobody had asked for it.
    if (!editor->has_focus) BK_SEEN(BACK_WITHOUT_FOCUS);
    if (saved != NULL) editor_cursors_give(editor, saved, count);
}

void bk_editor_group_undone(bk_editor *editor, uint64_t content_after) {
    BK_ASSERT(editor->document != NULL);
    BK_ASSERT(editor->document->content != content_after);
    editor_group_side(editor, content_after, true);
}

void bk_editor_group_redone(bk_editor *editor, uint64_t content_after) {
    const uint64_t content = editor->document->content;
    BK_ASSERT(content >= content_after);
    BK_ASSERT(editor->version == editor->document->version);
    editor_group_side(editor, content_after, false);
    // So the next undo of it knows its selections too.
    if (content != content_after) bk_undo_renumber(&editor->undo, content_after, content);
}

static bk_done editor_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind <= BK_DO_REPLACE_MATCHES);
    BK_ASSERT(command->kind != BK_DO_SEQUENCE_CONTINUE);
    BK_ASSERT(command->kind != BK_DO_SEQUENCE_CANCEL);
    BK_ASSERT(editor->cursors.count > 0);
    // `_executeCursorEdit`: a read-only editor does no command that may edit, not even undo.
    const bool is_cursor_undo = command->kind == BK_DO_CURSOR_UNDO ||
                                command->kind == BK_DO_CURSOR_REDO;
    const bool is_occurrences = command->kind >= BK_DO_ADD_NEXT_MATCH &&
                                command->kind <= BK_DO_SELECT_MATCHES;
    // Going to another place of a snippet moves the cursors, and only its transforms edit.
    const bool is_snippet_move = command->kind >= BK_DO_SNIPPET_NEXT &&
                                 command->kind <= BK_DO_SNIPPET_LEAVE;
    const bool is_mark = command->kind >= BK_DO_MARK_SET && command->kind <= BK_DO_DROP_NOTHING;
    // `FocusNextCursor` does nothing there either, and other moves do.
    const bool is_move = editor_is_move(command->kind) && command->kind != BK_DO_NEXT_CURSOR &&
                         command->kind != BK_DO_PREVIOUS_CURSOR;
    const bool may_edit = !is_move && !is_cursor_undo && !is_occurrences && !is_snippet_move &&
                          !is_mark;
    if (editor->settings.is_read_only && may_edit) {
        bk_compose_read_only(editor, command);
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    bk_editor_follow(editor);
    if (editor->anchors_count == 0) editor_track(editor);
    editor_cursors_before(editor);
    const bk_colours *colours = editor->tokens.colours;
    const bool has_colours = editor->tokens.source == BK_TOKENS_COLOURS;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens,
        .document = editor->document,
        .is_without_tokens = command->is_without_tokens,
        .lines = has_colours ? colours->limits.command_lines : 0};
    const uint64_t version = editor->document->version;
    const bk_group_before group = bk_editor_group_before(editor);
    bk_done done = editor_run(editor, command);
    // Most commands end the group before they know whether they fit.
    const bool is_refused = done.result != BK_OK && done.result != BK_NOTHING_TO_DO;
    if (is_refused) bk_editor_group_back(editor, &group);
    // A command that needs tokens stops before it changes anything.
    BK_ASSERT(editor->ask.has_need == (done.result == BK_NEEDS_TOKENS));
    if (editor->ask.has_need) {
        done.need = editor->ask.need;
        editor->need = done.need;
        editor->need_version = editor->document->version;
    }
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    bk_editor_settle(editor);
    const bool is_same = editor_cursors_are_same(editor);
    editor_cursors_after(editor, is_cursor_undo, is_same);
    // Undo, the occurrences and the snippets know what they show.
    const bool is_told = command->kind == BK_DO_UNDO || command->kind == BK_DO_REDO ||
                         command->kind == BK_DO_SNIPPET || is_occurrences || is_snippet_move;
    if (!is_told && done.result == BK_OK) {
        const bool is_changed = !is_same || editor->document->version != version;
        done.reveal = bk_reveal_after(editor, command, is_changed);
    }
    // The occurrences set their own selections; anything else that changes them ends their session.
    if (!is_occurrences) bk_occurrences_check(editor);
    bk_snippets_check(editor);
    return done;
}

// The indentation of what the paste wrote, the rest of a sequence. Without its tokens, the sequence
// stays open, and nothing changes the document until it ends.
static bk_done editor_sequence_go(bk_editor *editor, bool is_without_tokens) {
    BK_ASSERT(!editor->is_in_sequence);
    BK_ASSERT(!editor->document->is_locked);
    const bk_do indent = {.kind = BK_DO_INDENT_PASTED,
        .selections = &editor->sequence,
        .selections_count = 1,
        .is_without_tokens = is_without_tokens};
    bk_done done = editor_do(editor, &indent);
    editor->is_in_sequence = done.result == BK_NEEDS_TOKENS;
    if (editor->is_in_sequence) bk_document_lock(editor->document);
    done.is_open = editor->is_in_sequence;
    return done;
}

// `_paste` from the keyboard with `autoIndentOnPaste`: `onDidPaste` runs `trigger` on the range
// from the start of the main selection before the paste to its start after it.
static bk_done editor_paste_indented(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_PASTE);
    BK_ASSERT(editor->cursors.count > 0);
    // A line copied whole goes above, and then another line is there: the place is a column of it,
    // in the units of Monaco, or its end. A letter that it cuts counts as before it.
    const bk_selection before = bk_cursor_selection(&editor->cursors.cursors[0]);
    const bk_spot first = bk_selection_first(&before);
    bk_reader reader = bk_document_reader(editor->document);
    const uint32_t start = bk_line_start(&reader, first.line).of[BK_SUM_BYTES];
    const bk_tree_sums place = bk_reader_place(&reader, (bk_byte){start + first.column});
    const bk_range lead = {
        .start = {.line = first.line}, .end = bk_position_of(&reader, &place, BK_ENCODING_UTF16)};
    bk_done done = editor_do(editor, command);
    if (done.result != BK_OK) return done;
    reader = bk_document_reader(editor->document);
    const bk_places found = bk_range_find(&reader, &lead, BK_ENCODING_UTF16);
    const bk_selection after = bk_cursor_selection(&editor->cursors.cursors[0]);
    editor->sequence = (bk_selection){.anchor = bk_spot_at(&reader, found.end.of[BK_SUM_BYTES]),
        .place = bk_selection_first(&after)};
    const bk_done indented = editor_sequence_go(editor, command->is_without_tokens);
    // What the paste did, and what the memory says after both.
    done.result = indented.result == BK_NEEDS_TOKENS ? BK_NEEDS_TOKENS : BK_OK;
    done.need = indented.need;
    done.is_open = indented.is_open;
    if (indented.reveal.what != BK_REVEAL_NOTHING) done.reveal = indented.reveal;
    done.answer.forgotten_records += indented.answer.forgotten_records;
    done.answer.is_almost_full = indented.answer.is_almost_full;
    return done;
}

// The rest of a sequence, or undo of all of it. It started when the editor could be edited, so it
// ends also if it is read-only now: nobody could take its first part out of the text later.
static bk_done editor_sequence_end(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(editor->is_in_sequence);
    BK_ASSERT(editor->document->is_locked);
    bk_document_unlock(editor->document);
    editor->is_in_sequence = false;
    const bool is_read_only = editor->settings.is_read_only;
    editor->settings.is_read_only = false;
    bk_done done;
    if (command->kind == BK_DO_SEQUENCE_CONTINUE) {
        done = editor_sequence_go(editor, command->is_without_tokens);
        // As when it does not wait: the first part changed the text, whatever the rest did. So what
        // the rest had no room for is not missing.
        if (done.result != BK_NEEDS_TOKENS) {
            if (done.answer.limit != BK_LIMIT_NONE) BK_SEEN(SEQUENCE_FULL);
            done.result = BK_OK;
            done.answer.missing_bytes = 0;
            done.answer.limit = BK_LIMIT_NONE;
        }
    } else {
        const bk_do undo = {.kind = BK_DO_UNDO};
        const uint64_t content = editor->document->content;
        done = editor_do(editor, &undo);
        const bool is_back = done.result == BK_OK && editor->document->content != content;
        if (is_back) bk_editor_group_undone(editor, content);
    }
    editor->settings.is_read_only = is_read_only;
    return done;
}

static bk_done editor_command(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind <= BK_DO_REPLACE_MATCHES);
    BK_ASSERT(!editor->is_in_sequence || editor->document->is_locked);
    const bool is_end = command->kind == BK_DO_SEQUENCE_CONTINUE ||
                        command->kind == BK_DO_SEQUENCE_CANCEL;
    if (editor->is_in_sequence) {
        if (!is_end) return (bk_done){.result = BK_BUSY, .is_open = true};
        return editor_sequence_end(editor, command);
    }
    // The app may have changed the text, and what comes next reads the cursors.
    bk_editor_follow(editor);
    if (is_end) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bool is_indented = command->kind == BK_DO_PASTE && command->is_keyboard &&
                             editor->settings.is_indenting_pastes &&
                             editor->settings.auto_indent == BK_LEVEL_FULL;
    if (is_indented) return editor_paste_indented(editor, command);
    return editor_do(editor, command);
}

// Where what a command waits for is after the ranges that change together got their text: as far
// from the cursor as it was.
static bk_tokens_need editor_need_moved(bk_editor *editor, bk_tokens_need need, bk_spot before) {
    const bk_spot after = editor->cursors.cursors[0].place;
    BK_ASSERT(editor->cursors.count == 1);
    BK_ASSERT(need.letter != 0 || need.column == 0);
    const int64_t line = (int64_t)need.line + after.line.at - before.line.at;
    int64_t column = need.column;
    if (need.letter != 0 && need.line == before.line.at)
        column += (int64_t)after.column - before.column;
    const bk_spot moved = {
        .line = {line < 0 ? 0U : (uint32_t)line}, .column = column < 0 ? 0U : (uint32_t)column};
    const bk_spot valid = bk_editor_spot_valid(editor, moved);
    return (bk_tokens_need){.line = valid.line.at, .column = valid.column, .letter = need.letter};
}

// After a command or a selection: what was written in one of the ranges that change together goes
// to the others.
static void editor_links(bk_editor *editor, bk_done *done) {
    BK_ASSERT(editor->cursors.count > 0);
    const bk_spot before = editor->cursors.cursors[0].place;
    if (editor->is_in_sequence || !bk_links_follow(editor, &done->answer)) return;
    BK_ASSERT(editor->cursors.count == 1);
    bk_editor_settle(editor);
    bk_occurrences_check(editor);
    bk_snippets_check(editor);
    const bk_spot after = editor->cursors.cursors[0].place;
    done->lines_linked = (int64_t)after.line.at - before.line.at;
    done->columns_linked = (int64_t)after.column - before.column;
    // Some letters went in, and the next one waits. It asks about the text as it is now.
    if (done->result != BK_NEEDS_TOKENS) return;
    done->need = editor_need_moved(editor, done->need, before);
    editor->need = done->need;
    editor->need_version = editor->document->version;
}

bk_done bk_editor_do(bk_editor *editor, const bk_do *command) {
    // It may take several edits, and whoever asks what changed wants all of them.
    bk_document_gather(editor->document, true);
    editor->limit = BK_LIMIT_FIXED;
    bk_done done = editor_command(editor, command);
    if (done.result != BK_LIMIT_REACHED) {
        done.answer.limit = BK_LIMIT_NONE;
    } else if (done.answer.limit == BK_LIMIT_NONE) {
        done.answer.limit = editor->limit;
    }
    editor_links(editor, &done);
    bk_document_gather(editor->document, false);
    return done;
}

bk_done bk_editor_select(bk_editor *editor, const bk_selection *selections, uint32_t count) {
    BK_ASSERT(count > 0);
    if (editor->is_in_sequence) return (bk_done){.result = BK_BUSY, .is_open = true};
    bk_editor_follow(editor);
    editor_cursors_before(editor);
    bk_cursors_next_start(&editor->cursors);
    for (uint32_t index = 0; index < count; index += 1) {
        BK_ASSERT(bk_spot_is_same(
            bk_editor_spot_valid(editor, selections[index].place), selections[index].place));
        bk_cursors_next_add(&editor->cursors, bk_cursor_of(selections[index]));
    }
    bk_done done = bk_editor_take(editor);
    bk_editor_settle(editor);
    editor_cursors_after(editor, false, editor_cursors_are_same(editor));
    bk_occurrences_check(editor);
    bk_snippets_check(editor);
    editor_links(editor, &done);
    return done;
}

void bk_editor_focus(bk_editor *editor, bool has_focus) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->document != NULL);
    // `onDidFocusEditorText` and `onDidBlurEditorText` come only when it changes.
    if (editor->has_focus != has_focus) bk_occurrences_focus(editor, has_focus);
    editor->has_focus = has_focus;
}

void bk_editor_text_focus(bk_editor *editor, bool has_text_focus) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->document != NULL);
    editor->has_text_focus = has_text_focus;
}

void bk_editor_settings_set(bk_editor *editor, const bk_editor_settings *settings) {
    BK_ASSERT(settings->tab_size > 0);
    BK_ASSERT(settings->cursors_limit > 0);
    // `onDidChangeConfiguration` of `selectedTextMatchMode` ends the session of occurrences.
    if (editor->settings.match_mode != settings->match_mode) bk_occurrences_end(editor);
    // The text of the ones before is still there, but the next ones may take its place, so who goes
    // on later with some of them looks at the number, and not at where they are.
    const bk_name *before = &editor->settings.word_separators;
    const bk_name *now = &settings->word_separators;
    if (before->text != now->text || before->size != now->size) editor->separators_version += 1;
    editor->settings = *settings;
}

void bk_editor_language(bk_editor *editor, const bk_languages *languages, uint32_t language) {
    BK_ASSERT(languages != NULL || language == BK_INDEX_NONE);
    BK_ASSERT(languages == NULL || language == BK_INDEX_NONE || language < languages->count);
    editor->languages = languages;
    editor->language = language;
    bk_links_end(editor);
    bk_closed_clear(editor);
    bk_brackets_language(&editor->brackets, languages, language);
    // The languages of its tokens were numbers of the ones before.
    bk_tokens_forget(&editor->tokens);
}

uint32_t bk_editor_selections(bk_editor *editor, bk_selection *selections, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    bk_editor_follow(editor);
    const uint32_t count = editor->cursors.count < count_max ? editor->cursors.count : count_max;
    BK_ASSERT(editor->cursors.count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        selections[index] = bk_cursor_selection(&editor->cursors.cursors[index]);
    }
    return editor->cursors.count;
}
