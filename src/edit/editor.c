#include "edit/editor.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/brackets.h"
#include "edit/cases.h"
#include "edit/closing.h"
#include "edit/colours.h"
#include "edit/columns.h"
#include "edit/comments.h"
#include "edit/compose.h"
#include "edit/cursor.h"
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
#include "edit/shift.h"
#include "edit/snippet_session.h"
#include "edit/snippets.h"
#include "edit/tokens.h"
#include "edit/trim.h"
#include "edit/typing.h"
#include "edit/undo.h"
#include "edit/value.h"
#include "edit/words.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/pattern_match.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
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
        .anchors_count = 0,
        .version = options->document->version,
        .content = options->document->content,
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
        .sort_lines_max = options->sort_lines_max,
        .join_groups = bk_arena_take(
            arena, sizeof(bk_selection) * (uint64_t)options->cursors_max, alignof(bk_selection)),
        .cursor_order = bk_arena_take(
            arena, sizeof(uint32_t) * 2U * (uint64_t)options->cursors_max, alignof(uint32_t)),
        .cursor_undo = bk_cursor_stack_create(arena, options->cursor_undo_selections_max),
        .cursor_redo = bk_cursor_stack_create(arena, options->cursor_undo_selections_max),
        .cursor_before = options->cursor_undo_selections_max == 0
                             ? NULL
                             : bk_arena_take(arena,
                                   sizeof(bk_selection) * (uint64_t)options->cursors_max,
                                   alignof(bk_selection)),
        .cursor_before_count = 0,
        .cursor_version = options->document->version,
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

// Monaco: `CursorMoveCommands.line`. A whole line, or up to the line of the mouse.
static bk_cursor editor_line(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, bk_spot spot) {
    BK_ASSERT(cursor != NULL);
    const uint32_t count = bk_line_count(moves->reader);
    BK_ASSERT(spot.line.at < count);
    bk_spot below = {.line = {spot.line.at + 1U}, .column = 0};
    if (below.line.at >= count) {
        below = (bk_spot){.line = spot.line, .column = bk_moves_line_bytes(moves, spot.line)};
    }
    if (!is_selecting) {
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
    if (spot.line.at < entering.at) {
        return bk_cursor_moved(cursor, true, (bk_spot){.line = spot.line, .column = 0}, 0);
    }
    if (spot.line.at > entering.at) return bk_cursor_moved(cursor, true, below, 0);
    return bk_cursor_moved(cursor, true, cursor->start_last, 0);
}

// Monaco: `CursorMoveCommands.moveTo`.
static bk_cursor editor_move_to(const bk_editor *editor, const bk_moves *moves,
    const bk_cursor *cursor, bool is_selecting, bk_spot spot) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(spot.line.at < bk_line_count(moves->reader));
    if (is_selecting && cursor->start_kind == BK_START_LINE) {
        return editor_line(moves, cursor, true, spot);
    }
    if (is_selecting && cursor->start_kind == BK_START_WORD) {
        const bk_word_classes words = bk_words_of(moves, editor->settings.word_separators);
        return bk_words_select(&words, cursor, true, spot);
    }
    return bk_cursor_moved(cursor, is_selecting, spot, 0);
}

static bk_spot editor_row_spot(const bk_moves *moves, bk_do_kind kind, bk_spot place) {
    BK_ASSERT(place.line.at < bk_line_count(moves->reader));
    const uint32_t bytes = bk_moves_line_bytes(moves, place.line);
    bk_spot spot = {.line = place.line, .column = 0};
    if (kind == BK_DO_ROW_FIRST_TEXT) {
        const uint32_t first = bk_moves_first_text(moves, place.line);
        spot.column = first == UINT32_MAX ? 0 : first;
    } else if (kind == BK_DO_ROW_CENTER) {
        const uint32_t units = bk_moves_units(
            moves, (bk_spot){.line = place.line, .column = bytes});
        spot.column = bk_moves_column_of_units(moves, place.line, (units / 2U) + (units % 2U));
    } else if (kind == BK_DO_ROW_END || kind == BK_DO_LINE_END) {
        spot.column = bytes;
    } else if (kind == BK_DO_ROW_LAST_TEXT) {
        const uint32_t last = bk_moves_last_text(moves, place.line);
        spot.column = last == UINT32_MAX ? 0 : last;
    }
    BK_ASSERT(spot.column <= bytes);
    return spot;
}

static uint32_t editor_half_line(const bk_moves *moves, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    const uint32_t units = bk_moves_units(moves, (bk_spot){.line = line, .column = bytes});
    BK_ASSERT(units <= bytes);
    return (units / 2U) + (units % 2U);
}

// The commands that move each cursor by itself.
static bk_cursor editor_each(const bk_moves *moves, const bk_cursor *cursor, const bk_do *command) {
    const bool is_selecting = command->is_selecting;
    const uint32_t count = command->count == 0 ? 1 : command->count;
    const bk_do_kind kind = command->kind;
    BK_ASSERT(cursor != NULL);
    if (kind == BK_DO_LEFT) return bk_moves_left(moves, cursor, is_selecting, count);
    if (kind == BK_DO_RIGHT) return bk_moves_right(moves, cursor, is_selecting, count);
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
    const bk_spot spot = editor_row_spot(moves, kind, cursor->place);
    return bk_cursor_moved(cursor, is_selecting, spot, 0);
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

static bk_cursor editor_cancel(const bk_cursor *cursor) {
    BK_ASSERT(cursor->place.line.at < UINT32_MAX);
    BK_ASSERT(cursor != NULL);
    if (!bk_cursor_has_selection(cursor)) return *cursor;
    const bk_selection here = {.anchor = cursor->place, .place = cursor->place};
    return bk_cursor_of(here);
}

// Monaco: `createCursor`. A cursor inside of a selection takes it away; otherwise one more.
static bk_done editor_create_cursor(
    bk_editor *editor, const bk_moves *moves, bk_spot spot, bool is_whole_line) {
    BK_ASSERT(spot.line.at < bk_line_count(moves->reader));
    const bk_cursor primary = editor_primary(editor);
    const bk_cursor added = is_whole_line ? editor_line(moves, &primary, false, spot)
                                          : editor_move_to(editor, moves, &primary, false, spot);
    bk_cursors *cursors = &editor->cursors;
    uint32_t removed = UINT32_MAX;
    for (uint32_t index = 0; cursors->count > 1 && index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        const bool is_after = bk_spot_compare(bk_selection_first(&selection), added.place) <= 0;
        if (is_after && bk_spot_compare(added.place, bk_selection_last(&selection)) <= 0) {
            removed = index;
            break;
        }
    }
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        if (index != removed) bk_cursors_next_add(cursors, cursors->cursors[index]);
    }
    if (removed == UINT32_MAX) bk_cursors_next_add(cursors, added);
    BK_ASSERT(cursors->next_count > 0);
    return bk_editor_take(editor);
}

static bk_done editor_add_cursors(bk_editor *editor, const bk_moves *moves, bool is_up) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_cursor *cursor = &cursors->cursors[index];
        bk_cursors_next_add(cursors, *cursor);
        bk_cursors_next_add(cursors,
            is_up ? bk_moves_translate_up(moves, cursor) : bk_moves_translate_down(moves, cursor));
    }
    BK_ASSERT(cursors->next_count > 0);
    return bk_editor_take(editor);
}

// Every cursor stays, and the one added last changes.
static bk_done editor_last_added(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    bk_cursors *cursors = &editor->cursors;
    const uint32_t last = bk_cursors_last_added(cursors);
    BK_ASSERT(last < cursors->count);
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        bk_cursor cursor = cursors->cursors[index];
        if (index == last && command->kind == BK_DO_LAST_MOVE_TO) {
            cursor = editor_move_to(editor, moves, &cursor, true, command->spot);
        } else if (index == last && command->kind == BK_DO_LAST_WORD_SELECT) {
            const bk_word_classes words = bk_words_of(moves, editor->settings.word_separators);
            const bool is_selecting = bk_cursor_has_selection(&cursor);
            cursor = bk_words_select(&words, &cursor, is_selecting, command->spot);
        } else if (index == last) {
            cursor = editor_line(moves, &cursor, command->is_selecting, command->spot);
        }
        bk_cursors_next_add(cursors, cursor);
    }
    BK_ASSERT(command->kind == BK_DO_LAST_MOVE_TO || command->kind == BK_DO_LAST_LINE_SELECT ||
              command->kind == BK_DO_LAST_WORD_SELECT);
    return bk_editor_take(editor);
}

static bk_done editor_each_all(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_cursor *cursor = &cursors->cursors[index];
        if (command->kind == BK_DO_LINE_START || command->kind == BK_DO_LINE_END) {
            const bk_spot spot = editor_row_spot(moves, command->kind, cursor->place);
            bk_cursors_next_add(cursors, bk_cursor_moved(cursor, command->is_selecting, spot, 0));
        } else if (command->kind == BK_DO_EXPAND_LINE) {
            bk_cursors_next_add(cursors, editor_expand_line(moves, cursor));
        } else {
            bk_cursors_next_add(cursors, editor_each(moves, cursor, command));
        }
    }
    BK_ASSERT(cursors->next_count > 0);
    return bk_editor_take(editor);
}

// The commands whose answer is only one cursor, made from the primary one.
static bk_done editor_primary_only(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    BK_ASSERT(editor->cursors.count > 0);
    const bk_cursor primary = editor_primary(editor);
    bk_cursor cursor = primary;
    if (command->kind == BK_DO_MOVE_TO) {
        cursor = editor_move_to(editor, moves, &primary, command->is_selecting, command->spot);
    } else if (command->kind == BK_DO_LINE_SELECT) {
        cursor = editor_line(moves, &primary, command->is_selecting, command->spot);
    } else if (command->kind == BK_DO_WORD_SELECT) {
        const bk_word_classes words = bk_words_of(moves, editor->settings.word_separators);
        cursor = bk_words_select(&words, &primary, command->is_selecting, command->spot);
    } else if (command->kind == BK_DO_CANCEL) {
        cursor = editor_cancel(&primary);
    } else if (command->kind == BK_DO_SELECT_ALL) {
        const bk_line last = {bk_line_count(moves->reader) - 1U};
        const bk_spot end = {.line = last, .column = bk_moves_line_bytes(moves, last)};
        cursor = bk_cursor_of((bk_selection){.anchor = {.line = {0}, .column = 0}, .place = end});
    }
    BK_ASSERT(command->kind <= BK_DO_ONE_CURSOR);
    bk_cursors_next_start(&editor->cursors);
    bk_cursors_next_add(&editor->cursors, cursor);
    return bk_editor_take(editor);
}

// Monaco: `ColumnSelection.columnSelect`. A cursor on each line from one visible column to the
// other, leaving out the lines that are too short.
static bk_done editor_columns(bk_editor *editor, const bk_moves *moves, bk_column_select select) {
    BK_ASSERT(select.from_line.at < bk_line_count(moves->reader));
    BK_ASSERT(select.to_line.at < bk_line_count(moves->reader));
    bk_cursors *cursors = &editor->cursors;
    const bool is_reversed = select.from_line.at > select.to_line.at;
    const uint32_t lines = (is_reversed ? select.from_line.at - select.to_line.at
                                        : select.to_line.at - select.from_line.at) +
                           1U;
    const bool is_rtl = select.from_visible > select.to_visible;
    const bool is_ltr = select.from_visible < select.to_visible;
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < lines; index += 1) {
        const bk_line line = {
            is_reversed ? select.from_line.at - index : select.from_line.at + index};
        const bk_spot start = {.line = line,
            .column = bk_columns_find(moves->reader, line, select.from_visible, moves->tab_size)};
        const bk_spot end = {.line = line,
            .column = bk_columns_find(moves->reader, line, select.to_visible, moves->tab_size)};
        const uint32_t start_visible = bk_columns_visible(
            moves->reader, line, start.column, moves->tab_size);
        const uint32_t end_visible = bk_columns_visible(
            moves->reader, line, end.column, moves->tab_size);
        if (is_ltr && (start_visible > select.to_visible || end_visible < select.from_visible)) {
            continue;
        }
        if (is_rtl && (end_visible > select.from_visible || start_visible < select.to_visible)) {
            continue;
        }
        bk_cursors_next_add(cursors, bk_cursor_of((bk_selection){.anchor = start, .place = end}));
    }
    for (uint32_t index = 0; cursors->next_count == 0 && index < lines; index += 1) {
        const bk_line line = {
            is_reversed ? select.from_line.at - index : select.from_line.at + index};
        const bk_spot end = {.line = line, .column = bk_moves_line_bytes(moves, line)};
        bk_cursors_next_add(cursors, bk_cursor_of((bk_selection){.anchor = end, .place = end}));
    }
    const bk_done done = bk_editor_take(editor);
    editor->column_select = select;
    editor->has_column_select = true;
    return done;
}

// Monaco: `getCursorColumnSelectData`. The last column selection, or the primary cursor.
static bk_column_select editor_column_last(const bk_editor *editor, const bk_moves *moves) {
    BK_ASSERT(editor->cursors.count > 0);
    if (editor->has_column_select) return editor->column_select;
    const bk_cursor primary = editor_primary(editor);
    const bk_spot from = primary.start_first;
    BK_ASSERT(from.line.at < bk_line_count(moves->reader));
    return (bk_column_select){
        .from_line = from.line,
        .from_visible = bk_columns_visible(moves->reader, from.line, from.column, moves->tab_size),
        .to_line = primary.place.line,
        .to_visible = bk_columns_visible(
            moves->reader, primary.place.line, primary.place.column, moves->tab_size),
    };
}

static uint32_t editor_widest(const bk_moves *moves, bk_line first, bk_line last) {
    uint32_t widest = 0;
    BK_ASSERT(first.at <= last.at);
    for (uint32_t line = first.at; line <= last.at; line += 1) {
        const bk_line at = {line};
        const uint32_t end = bk_columns_visible(
            moves->reader, at, bk_moves_line_bytes(moves, at), moves->tab_size);
        if (end > widest) widest = end;
    }
    BK_ASSERT(widest < UINT32_MAX);
    return widest;
}

static bk_done editor_column_command(
    bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    BK_ASSERT(command->kind >= BK_DO_COLUMN_SELECT);
    bk_column_select select = editor_column_last(editor, moves);
    const uint32_t step = command->is_paged ? editor->settings.page_size : 1U;
    const uint32_t last = bk_line_count(moves->reader) - 1U;
    if (command->kind == BK_DO_COLUMN_SELECT) {
        if (!command->is_continuing) {
            select.from_line = command->spot.line;
            select.from_visible = command->visible;
        }
        select.to_line = command->spot.line;
        select.to_visible = command->visible;
    } else if (command->kind == BK_DO_COLUMN_LEFT) {
        if (select.to_visible > 0) select.to_visible -= 1;
    } else if (command->kind == BK_DO_COLUMN_RIGHT) {
        const bk_line first = select.from_line.at < select.to_line.at ? select.from_line
                                                                      : select.to_line;
        const bk_line end = select.from_line.at < select.to_line.at ? select.to_line
                                                                    : select.from_line;
        if (select.to_visible < editor_widest(moves, first, end)) select.to_visible += 1;
    } else if (command->kind == BK_DO_COLUMN_UP) {
        select.to_line.at = select.to_line.at > step ? select.to_line.at - step : 0;
    } else {
        BK_ASSERT(command->kind == BK_DO_COLUMN_DOWN);
        select.to_line.at = last - select.to_line.at > step ? select.to_line.at + step : last;
    }
    return editor_columns(editor, moves, select);
}

static bk_done editor_move(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = editor_moves(editor, &reader);
    bk_do valid = *command;
    valid.spot = bk_editor_spot_valid(editor, command->spot);
    const bk_do_kind kind = command->kind;
    BK_ASSERT(kind <= BK_DO_ONE_CURSOR);
    // Every command that moves the cursors ends the group of undo, as `pushStackElement`.
    bk_document_group_close(editor->document);
    if (kind == BK_DO_MOVE_TO || kind == BK_DO_LINE_SELECT || kind == BK_DO_WORD_SELECT ||
        kind == BK_DO_CANCEL || kind == BK_DO_SELECT_ALL || kind == BK_DO_ONE_CURSOR) {
        return editor_primary_only(editor, &moves, &valid);
    }
    if (kind == BK_DO_LAST_MOVE_TO || kind == BK_DO_LAST_LINE_SELECT ||
        kind == BK_DO_LAST_WORD_SELECT) {
        return editor_last_added(editor, &moves, &valid);
    }
    if (kind == BK_DO_WORD_LEFT || kind == BK_DO_WORD_RIGHT) {
        return bk_words_move(editor, &moves, &valid);
    }
    if (kind >= BK_DO_COLUMN_SELECT && kind <= BK_DO_COLUMN_DOWN) {
        return editor_column_command(editor, &moves, &valid);
    }
    if (kind == BK_DO_ADD_UP || kind == BK_DO_ADD_DOWN) {
        return editor_add_cursors(editor, &moves, kind == BK_DO_ADD_UP);
    }
    if (kind == BK_DO_CREATE_CURSOR) {
        return editor_create_cursor(editor, &moves, valid.spot, command->is_whole_line);
    }
    return editor_each_all(editor, &moves, &valid);
}

// Anchors ----------------------------------------------------------------------------------------

static void editor_untrack(bk_editor *editor) {
    BK_ASSERT(editor->anchors_count <= 2U * editor->cursors.count_max);
    BK_ASSERT(editor->anchors_count % 2U == 0);
    for (uint32_t index = 0; index < editor->anchors_count; index += 1) {
        if (editor->anchors[index].index == EDITOR_NO_ANCHOR) continue;
        bk_anchor_remove(editor->document, editor->anchors[index]);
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
    editor_untrack(editor);
    BK_ASSERT(editor->closed.count == 0);
    BK_ASSERT(editor->anchors_count == 0);
}

static bk_anchor editor_anchor(
    bk_editor *editor, const bk_reader *reader, bk_spot spot, bk_side side) {
    BK_ASSERT(side == BK_SIDE_BEFORE || side == BK_SIDE_AFTER);
    BK_ASSERT(bk_spot_is_same(bk_editor_spot_valid(editor, spot), spot));
    bk_anchor anchor = {.index = EDITOR_NO_ANCHOR};
    // Without room, that cursor keeps its place when somebody else edits.
    const bk_result result = bk_anchor_add(
        editor->document, bk_executor_byte(reader, spot), side, &anchor);
    if (result != BK_OK) anchor.index = EDITOR_NO_ANCHOR;
    return anchor;
}

// Each selection grows when something is typed at its ends, as `AlwaysGrowsWhenTypingAtEdges`.
static void editor_track(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    editor_untrack(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const uint32_t first = 2U * index;
        editor->anchors[first] = editor_anchor(
            editor, &reader, bk_selection_first(&selection), BK_SIDE_BEFORE);
        editor->anchors[first + 1U] = editor_anchor(
            editor, &reader, bk_selection_last(&selection), BK_SIDE_AFTER);
    }
    editor->anchors_count = 2U * editor->cursors.count;
    editor->version = editor->document->version;
    editor->content = editor->document->content;
}

static bk_spot editor_anchor_spot(
    const bk_editor *editor, const bk_reader *reader, uint32_t index, bk_spot old) {
    BK_ASSERT(index < editor->anchors_count);
    const bk_anchor anchor = editor->anchors[index];
    if (anchor.index == EDITOR_NO_ANCHOR) return bk_editor_spot_valid(editor, old);
    const bk_byte place = bk_anchor_place(editor->document, anchor);
    BK_ASSERT(bk_reader_is_place(reader, place.at));
    return bk_executor_spot(reader, place.at);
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
    bk_spot first = editor_anchor_spot(editor, reader, 2U * index, bk_selection_first(&old));
    const bk_spot last = editor_anchor_spot(
        editor, reader, (2U * index) + 1U, bk_selection_last(&old));
    if (bk_selection_is_empty(&old)) first = last;
    const bool is_forward = bk_spot_compare(old.anchor, old.place) <= 0;
    return is_forward ? (bk_selection){.anchor = first, .place = last}
                      : (bk_selection){.anchor = last, .place = first};
}

bk_selection bk_editor_followed(const bk_editor *editor, const bk_reader *reader, uint32_t index) {
    BK_ASSERT(index < editor->cursors.count);
    BK_ASSERT(editor->anchors_count == 0 || editor->anchors_count == 2U * editor->cursors.count);
    return editor_follow_one(editor, reader, index);
}

void bk_editor_follow(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->anchors_count == 0 || editor->anchors_count == 2U * editor->cursors.count);
    if (editor->version == editor->document->version) return;
    const bk_reader reader = bk_document_reader(editor->document);
    bk_cursors_next_start(&editor->cursors);
    uint32_t count = 0;
    const bk_selection *saved = NULL;
    // One command changed the document: maybe undo or redo of a group of this editor.
    if (editor->has_focus && editor->document->version == editor->version + 1U) {
        saved = bk_undo_find(&editor->undo, editor->content, editor->document->content, &count);
    }
    if (saved != NULL) {
        for (uint32_t index = 0; index < count; index += 1) {
            bk_cursors_next_add(&editor->cursors, bk_cursor_of(saved[index]));
        }
    } else {
        for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
            const bk_selection followed = editor_follow_one(editor, &reader, index);
            bk_cursors_next_add(&editor->cursors, bk_cursor_of(followed));
        }
    }
    (void)bk_editor_take(editor);
    editor->last_edit = BK_EDIT_OTHER;
    bk_editor_settle(editor);
    bk_snippets_check(editor);
}

// Commands ---------------------------------------------------------------------------------------

static bk_done editor_undo(bk_editor *editor, bool is_redo) {
    BK_ASSERT(editor->anchors_count == 2U * editor->cursors.count);
    BK_ASSERT(editor->version == editor->document->version);
    bk_done done = {.result = BK_OK};
    done.result = is_redo ? bk_document_redo(editor->document, &done.answer)
                          : bk_document_undo(editor->document, &done.answer);
    bk_tokens_follow(&editor->tokens);
    if (done.result == BK_OK) bk_links_look(editor);
    bk_editor_follow(editor);
    return done;
}

// `CursorUndoRedoController`, before a call that may change the cursors: an edit since the last
// call empties its stacks, and the selections now are kept.
static void editor_cursors_before(bk_editor *editor) {
    if (editor->cursor_before == NULL) return;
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

// After that call: if it edited, the stacks are emptied; else, if the selections changed, the ones
// before go on the stack of undo, unless they are on top already, and the stack of redo empties.
static void editor_cursors_after(bk_editor *editor, bool is_undoing) {
    if (editor->cursor_before == NULL) return;
    BK_ASSERT(editor->cursor_before_count > 0);
    if (editor->document->version != editor->cursor_version) {
        bk_cursor_stack_clear(&editor->cursor_undo);
        bk_cursor_stack_clear(&editor->cursor_redo);
        editor->cursor_version = editor->document->version;
        return;
    }
    if (is_undoing) return;
    bool is_same = editor->cursors.count == editor->cursor_before_count;
    for (uint32_t index = 0; is_same && index < editor->cursors.count; index += 1) {
        const bk_selection now = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_selection *before = &editor->cursor_before[index];
        is_same = bk_spot_is_same(now.anchor, before->anchor) &&
                  bk_spot_is_same(now.place, before->place);
    }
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
    if (command->kind <= BK_DO_ONE_CURSOR) {
        done = editor_move(editor, command);
    } else if (command->kind >= BK_DO_ADD_NEXT_MATCH && command->kind <= BK_DO_SELECT_MATCHES) {
        done = bk_occurrences_do(editor, command);
    } else if (is_snippet) {
        done = bk_snippets_do(editor, command);
    } else if (is_cursor_undo) {
        done = editor_cursor_undo(editor, command->kind == BK_DO_CURSOR_REDO);
    } else if (command->kind == BK_DO_UNDO || command->kind == BK_DO_REDO) {
        done = editor_undo(editor, command->kind == BK_DO_REDO);
    } else if (command->kind >= BK_DO_COPY_LINES && command->kind <= BK_DO_TRANSPOSE_LETTERS) {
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

static bk_done editor_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind <= BK_DO_EDITS);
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
    const bool may_edit = command->kind >= BK_DO_TYPE && !is_cursor_undo && !is_occurrences &&
                          !is_snippet_move && !is_mark;
    if (editor->settings.is_read_only && may_edit) return (bk_done){.result = BK_NOTHING_TO_DO};
    bk_editor_follow(editor);
    if (editor->anchors_count == 0) editor_track(editor);
    editor_cursors_before(editor);
    const bk_colours *colours = editor->tokens.colours;
    const bool has_colours = editor->tokens.source == BK_TOKENS_COLOURS;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens,
        .document = editor->document,
        .is_without_tokens = command->is_without_tokens,
        .lines = has_colours ? colours->limits.command_lines : 0};
    bk_done done = editor_run(editor, command);
    // A command that needs tokens stops before it changes anything.
    BK_ASSERT(editor->ask.has_need == (done.result == BK_NEEDS_TOKENS));
    if (editor->ask.has_need) done.need = editor->ask.need;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    bk_editor_settle(editor);
    editor_cursors_after(editor, is_cursor_undo);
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
    editor->sequence = (bk_selection){
        .anchor = bk_executor_spot(&reader, found.end.of[BK_SUM_BYTES]),
        .place = bk_selection_first(&after)};
    const bk_done indented = editor_sequence_go(editor, command->is_without_tokens);
    // What the paste did, and what the memory says after both.
    done.result = indented.result == BK_NEEDS_TOKENS ? BK_NEEDS_TOKENS : BK_OK;
    done.need = indented.need;
    done.is_open = indented.is_open;
    done.answer.forgotten_records += indented.answer.forgotten_records;
    done.answer.is_almost_full = indented.answer.is_almost_full;
    return done;
}

static bk_done editor_command(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind <= BK_DO_EDITS);
    BK_ASSERT(!editor->is_in_sequence || editor->document->is_locked);
    const bool is_end = command->kind == BK_DO_SEQUENCE_CONTINUE ||
                        command->kind == BK_DO_SEQUENCE_CANCEL;
    if (editor->is_in_sequence) {
        if (!is_end) return (bk_done){.result = BK_BUSY, .is_open = true};
        bk_document_unlock(editor->document);
        editor->is_in_sequence = false;
        if (command->kind == BK_DO_SEQUENCE_CONTINUE) {
            bk_done done = editor_sequence_go(editor, command->is_without_tokens);
            // As when it does not wait: the first part changed the text, whatever the rest did.
            if (done.result != BK_NEEDS_TOKENS) done.result = BK_OK;
            return done;
        }
        const bk_do undo = {.kind = BK_DO_UNDO};
        return editor_do(editor, &undo);
    }
    if (is_end) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bool is_indented = command->kind == BK_DO_PASTE && command->is_keyboard &&
                             editor->settings.is_indenting_pastes &&
                             editor->settings.auto_indent == BK_LEVEL_FULL;
    if (is_indented) return editor_paste_indented(editor, command);
    return editor_do(editor, command);
}

// After a command or a selection: what was written in one of the ranges that change together goes
// to the others.
static void editor_links(bk_editor *editor, bk_answer *answer) {
    BK_ASSERT(editor->cursors.count > 0);
    if (editor->is_in_sequence || !bk_links_follow(editor, answer)) return;
    BK_ASSERT(editor->cursors.count == 1);
    bk_editor_settle(editor);
    bk_occurrences_check(editor);
    bk_snippets_check(editor);
}

bk_done bk_editor_do(bk_editor *editor, const bk_do *command) {
    bk_done done = editor_command(editor, command);
    editor_links(editor, &done.answer);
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
    editor_cursors_after(editor, false);
    bk_occurrences_check(editor);
    bk_snippets_check(editor);
    editor_links(editor, &done.answer);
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
