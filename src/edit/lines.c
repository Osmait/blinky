#include "edit/lines.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/links.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "edit/typing.h"
#include "edit/undo.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Lines
// --------------------------------------------------------------------------------------------

static bk_moves lines_moves(const bk_editor *editor, const bk_reader *reader) {
    BK_ASSERT(editor->settings.tab_size > 0);
    BK_ASSERT(reader != NULL);
    return (bk_moves){.reader = reader, .tab_size = editor->settings.tab_size};
}

static uint32_t lines_count(const bk_moves *moves) {
    BK_ASSERT(moves->reader != NULL);
    const uint32_t count = bk_line_count(moves->reader);
    BK_ASSERT(count > 0);
    return count;
}

static uint32_t lines_bytes(const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line < lines_count(moves));
    BK_ASSERT(moves->tab_size > 0);
    return bk_moves_line_bytes(moves, (bk_line){line});
}

static uint64_t lines_start(const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line < lines_count(moves));
    BK_ASSERT(moves->reader != NULL);
    return bk_spot_byte(moves->reader, (bk_spot){.line = {line}, .column = 0});
}

static bk_spot lines_end(const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line < lines_count(moves));
    BK_ASSERT(moves->reader != NULL);
    return (bk_spot){.line = {line}, .column = lines_bytes(moves, line)};
}

static bk_spot lines_spot(uint32_t line, uint32_t column) {
    BK_ASSERT(line < UINT32_MAX);
    BK_ASSERT(column < UINT32_MAX);
    return (bk_spot){.line = {line}, .column = column};
}

static bk_selection lines_range(bk_spot first, bk_spot last) {
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    BK_ASSERT(last.line.at < UINT32_MAX);
    return (bk_selection){.anchor = first, .place = last};
}

// Copies the bytes from `from` to `to` of the text into `text`.
static void lines_copy(const bk_moves *moves, uint64_t from, uint64_t to, uint8_t *text) {
    BK_ASSERT(from <= to);
    BK_ASSERT(from <= UINT32_MAX);
    const uint64_t copied = bk_reader_copy(
        moves->reader, (bk_byte){(uint32_t)from}, text, to - from);
    BK_ASSERT(copied == to - from);
}

// Writes line `line` to `text`. Answers its bytes.
static uint32_t lines_write(const bk_moves *moves, uint32_t line, uint8_t *text) {
    BK_ASSERT(line < lines_count(moves));
    const uint64_t start = lines_start(moves, line);
    const uint32_t bytes = lines_bytes(moves, line);
    lines_copy(moves, start, start + bytes, text);
    BK_ASSERT(text != NULL || bytes == 0);
    return bytes;
}

// The selection with its last end at `last`, in the same direction.
static bk_selection lines_with_last(bk_selection selection, bk_spot last) {
    const bool is_forward = bk_spot_compare(selection.anchor, selection.place) <= 0;
    const bk_spot first = bk_selection_first(&selection);
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    return is_forward ? (bk_selection){.anchor = first, .place = last}
                      : (bk_selection){.anchor = last, .place = first};
}

static bk_selection lines_cursor(const bk_editor *editor, uint32_t index) {
    BK_ASSERT(index < editor->cursors.count);
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    return bk_cursor_selection(&editor->cursors.cursors[index]);
}

// Sorting
// ------------------------------------------------------------------------------------------

typedef int32_t (*lines_order_by)(void *context, uint32_t a, uint32_t b);

// A stable merge sort of `count` numbers from the bottom up, with `room` for as many.
static void lines_sort(
    uint32_t *order, uint32_t *room, uint32_t count, lines_order_by compare, void *context) {
    BK_ASSERT(count <= UINT32_MAX / 4U);
    BK_ASSERT(order != NULL || count == 0);
    for (uint32_t width = 1; width < count; width *= 2U) {
        for (uint32_t low = 0; low < count; low += 2U * width) {
            const uint32_t middle = low + width < count ? low + width : count;
            const uint32_t high = low + (2U * width) < count ? low + (2U * width) : count;
            uint32_t left = low;
            uint32_t right = middle;
            for (uint32_t at = low; at < high; at += 1) {
                const bool is_right = left == middle ||
                                      (right < high &&
                                          compare(context, order[right], order[left]) < 0);
                room[at] = is_right ? order[right] : order[left];
                if (is_right) right += 1;
                if (!is_right) left += 1;
            }
        }
        for (uint32_t at = 0; at < count; at += 1) order[at] = room[at];
    }
}

// A line, without its break.
typedef struct lines_span {
    uint32_t start;
    uint32_t bytes;
} lines_span;

static lines_span lines_span_of(const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line < lines_count(moves));
    BK_ASSERT(lines_start(moves, line) <= UINT32_MAX);
    return (lines_span){
        .start = (uint32_t)lines_start(moves, line), .bytes = lines_bytes(moves, line)};
}

// The bytes of two lines, in the order of their code points: UTF-8 keeps it.
static int32_t lines_compare_bytes(const bk_moves *moves, lines_span a, lines_span b) {
    const uint32_t common = a.bytes < b.bytes ? a.bytes : b.bytes;
    BK_ASSERT(moves->reader != NULL);
    for (uint32_t at = 0; at < common; at += 32U) {
        const uint32_t size = common - at < 32U ? common - at : 32U;
        uint8_t a_text[32];
        uint8_t b_text[32];
        lines_copy(moves, (uint64_t)a.start + at, (uint64_t)a.start + at + size, a_text);
        lines_copy(moves, (uint64_t)b.start + at, (uint64_t)b.start + at + size, b_text);
        for (uint32_t index = 0; index < size; index += 1) {
            if (a_text[index] != b_text[index]) return a_text[index] < b_text[index] ? -1 : 1;
        }
    }
    BK_ASSERT(common == a.bytes || common == b.bytes);
    if (a.bytes == b.bytes) return 0;
    return a.bytes < b.bytes ? -1 : 1;
}

typedef struct lines_sorting {
    bk_editor *editor;
    const bk_moves *moves;
    uint32_t count;
    bool is_by_app; // With the compare of the app, which needs copies of the lines.
    bool is_over;   // A line was longer than `line_bytes_max` for a copy.
    // Which line each copy has, plus one. The next comparison nearly always has one of the two
    // again, and it may be a long one.
    uint32_t copied[2];
} lines_sorting;

// One of the lines that are sorted. Each one ends with a break, and so does the last one here.
static lines_span lines_sorting_span(const lines_sorting *sorting, uint32_t number) {
    const uint32_t *starts = sorting->editor->sort_starts;
    BK_ASSERT(number < sorting->count);
    BK_ASSERT(starts[number] < starts[number + 1U]);
    return (lines_span){
        .start = starts[number], .bytes = starts[number + 1U] - starts[number] - 1U};
}

// Line `number` in one of the two places for a copy.
static bk_name lines_sorting_copy(lines_sorting *sorting, uint32_t number, uint32_t place) {
    const lines_span line = lines_sorting_span(sorting, number);
    const uint32_t max = sorting->editor->line_bytes_max;
    uint8_t *text = &sorting->editor->lines[(uint64_t)place * max];
    BK_ASSERT(place < 2U);
    BK_ASSERT(line.bytes <= max);
    if (sorting->copied[place] != number + 1U) {
        lines_copy(sorting->moves, line.start, (uint64_t)line.start + line.bytes, text);
        sorting->copied[place] = number + 1U;
    }
    return (bk_name){.text = text, .size = line.bytes};
}

static int32_t lines_compare(void *context, uint32_t a, uint32_t b) {
    lines_sorting *sorting = context;
    BK_ASSERT(sorting->moves != NULL);
    const lines_span a_line = lines_sorting_span(sorting, a);
    const lines_span b_line = lines_sorting_span(sorting, b);
    if (!sorting->is_by_app) return lines_compare_bytes(sorting->moves, a_line, b_line);
    bk_editor *editor = sorting->editor;
    const uint32_t max = editor->line_bytes_max;
    if (a_line.bytes > max || b_line.bytes > max) {
        sorting->is_over = true;
        editor->limit = BK_LIMIT_LINE;
        return lines_compare_bytes(sorting->moves, a_line, b_line);
    }
    const bk_name a_name = lines_sorting_copy(sorting, a, 0);
    const bk_name b_name = lines_sorting_copy(sorting, b, 1);
    BK_ASSERT(editor->settings.compare != NULL);
    return editor->settings.compare(editor->settings.compare_context, a_name, b_name);
}

static bool lines_same(const bk_moves *moves, uint32_t a, uint32_t b) {
    BK_ASSERT(a < lines_count(moves));
    BK_ASSERT(b < lines_count(moves));
    if (a == b) return true;
    return lines_compare_bytes(moves, lines_span_of(moves, a), lines_span_of(moves, b)) == 0;
}

// Where lines `first` to `last` go when sorted, in `editor->sort_order`. False if they are too
// many, or if one was too long for the compare of the app.
static bool lines_sorted(
    bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last, bool is_by_app) {
    BK_ASSERT(first <= last);
    const uint32_t count = last - first + 1U;
    if (count > editor->sort_lines_max) {
        editor->limit = BK_LIMIT_SORT_LINES;
        return false;
    }
    uint32_t *order = editor->sort_order;
    // Finding them again for each comparison would be most of the time.
    for (uint32_t at = 0; at < count; at += 1) {
        order[at] = at;
        editor->sort_starts[at] = (uint32_t)lines_start(moves, first + at);
    }
    const lines_span end = lines_span_of(moves, last);
    editor->sort_starts[count] = end.start + end.bytes + 1U;
    lines_sorting sorting = {
        .editor = editor, .moves = moves, .count = count, .is_by_app = is_by_app};
    lines_sort(order, &order[editor->sort_lines_max], count, lines_compare, &sorting);
    BK_ASSERT(count <= editor->sort_lines_max);
    return !sorting.is_over;
}

// The selections in order of their starts, as `Range.compareRangesUsingStarts`, in
// `editor->cursor_order`.
static int32_t lines_compare_cursors(void *context, uint32_t a, uint32_t b) {
    const bk_editor *editor = context;
    BK_ASSERT(a < editor->cursors.count);
    BK_ASSERT(b < editor->cursors.count);
    const bk_selection a_selection = lines_cursor(editor, a);
    const bk_selection b_selection = lines_cursor(editor, b);
    const int32_t firsts = bk_spot_compare(
        bk_selection_first(&a_selection), bk_selection_first(&b_selection));
    if (firsts != 0) return firsts;
    return bk_spot_compare(bk_selection_last(&a_selection), bk_selection_last(&b_selection));
}

// The places of the cursors in order, line and then column.
static int32_t lines_compare_places(void *context, uint32_t a, uint32_t b) {
    const bk_editor *editor = context;
    BK_ASSERT(a < editor->cursors.count);
    BK_ASSERT(b < editor->cursors.count);
    return bk_spot_compare(lines_cursor(editor, a).place, lines_cursor(editor, b).place);
}

const uint32_t *bk_lines_places_in_order(bk_editor *editor) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    uint32_t *order = editor->cursor_order;
    for (uint32_t at = 0; at < count; at += 1) order[at] = at;
    lines_sort(order, &order[editor->cursors.count_max], count, lines_compare_places, editor);
    BK_ASSERT(order[0] < count);
    return order;
}

const uint32_t *bk_lines_cursors_in_order(bk_editor *editor) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    uint32_t *order = editor->cursor_order;
    for (uint32_t at = 0; at < count; at += 1) order[at] = at;
    lines_sort(order, &order[editor->cursors.count_max], count, lines_compare_cursors, editor);
    BK_ASSERT(order[0] < count);
    return order;
}

uint32_t bk_lines_last_taken(bk_selection selection) {
    const uint32_t first = bk_selection_first(&selection).line.at;
    const bk_spot last = bk_selection_last(&selection);
    BK_ASSERT(first <= last.line.at);
    if (first == last.line.at || last.column > 0) return last.line.at;
    BK_ASSERT(last.line.at > 0);
    return last.line.at - 1U;
}

// Running ----------------------------------------------------------------------------------------

void bk_lines_edits_start(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->anchors_count == 2U * editor->cursors.count);
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        bk_executor_command(&editor->executor, lines_cursor(editor, index), BK_AFTER_END);
    }
    bk_cursors_next_start(&editor->cursors);
}

// The new cursors, valid in the text after.
static void lines_valid_next(bk_editor *editor, bool is_units) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->next_count > 0);
    BK_ASSERT(cursors->next_count <= cursors->count_max);
    for (uint32_t index = 0; index < cursors->next_count; index += 1) {
        bk_selection selection = bk_cursor_selection(&cursors->next[index]);
        selection.anchor = is_units ? bk_editor_spot_of_units(editor, selection.anchor)
                                    : bk_editor_spot_valid(editor, selection.anchor);
        selection.place = is_units ? bk_editor_spot_of_units(editor, selection.place)
                                   : bk_editor_spot_valid(editor, selection.place);
        cursors->next[index] = bk_cursor_of(selection);
    }
}

bk_done bk_lines_edits_end(bk_editor *editor, bool is_units) {
    BK_ASSERT(editor->executor.commands_count == editor->cursors.count);
    BK_ASSERT(editor->executor.commands_count > 0);
    bk_done done = {.result = BK_OK};
    const uint64_t content = editor->document->content;
    editor->executor.is_trimming = editor->settings.is_trimming;
    done.result = bk_executor_run(
        &editor->executor, editor->document, &editor->cursors, false, &done.answer);
    bk_tokens_follow(&editor->tokens);
    // Every edit is of the last command: when two of them overlap it loses against itself, and
    // Monaco throws.
    const bk_command *edits = &editor->executor.commands[editor->executor.commands_count - 1U];
    if (edits->is_loser) done.result = BK_INVALID;
    if (done.result != BK_OK && done.result != BK_NOTHING_TO_DO) return done;
    bk_cursors *cursors = &editor->cursors;
    const bk_reader reader = bk_document_reader(editor->document);
    if (cursors->next_count == 0) {
        is_units = false;
        for (uint32_t index = 0; index < cursors->count; index += 1) {
            bk_cursors_next_add(cursors, bk_cursor_of(bk_editor_followed(editor, &reader, index)));
        }
    }
    BK_ASSERT(cursors->next_count <= cursors->count_max);
    lines_valid_next(editor, is_units);
    if (done.result == BK_OK) {
        bk_links_look(editor);
        bk_undo_open(&editor->undo, content, cursors->cursors, cursors->count);
        bk_undo_close(&editor->undo, editor->document->content, cursors->next, cursors->next_count);
    }
    const bk_done taken = bk_editor_take(editor);
    done.cursors_left_out = taken.cursors_left_out;
    bk_document_group_close(editor->document);
    editor->last_edit = BK_EDIT_OTHER;
    return done;
}

// `executeCommands` of the commands that the executor has, one for each cursor, between two
// stops of undo, or with only the first one.
static bk_done lines_commands_end(bk_editor *editor, bool has_last_stop) {
    BK_ASSERT(editor->executor.commands_count == editor->cursors.count);
    BK_ASSERT(editor->cursors.count > 0);
    // A command that needs tokens stops before it changes anything, the stop of undo too.
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    bk_document_group_close(editor->document);
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    if (has_last_stop) bk_document_group_close(editor->document);
    return done;
}

// The stop of undo before the commands comes at their end, once none needs tokens.
static void lines_commands_start(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->document != NULL);
    bk_executor_start(&editor->executor);
}

static void lines_add(bk_editor *editor, const bk_moves *moves, bk_selection range,
    const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    BK_ASSERT(bk_spot_compare(range.anchor, range.place) <= 0);
    bk_executor_add(&editor->executor, moves->reader, range, text, bytes, false);
}

// Lines from `first` to `last` of the text, with `\n` between them, in room of the executor.
// NULL without room.
static uint8_t *lines_text_of(
    bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last, uint32_t *bytes) {
    BK_ASSERT(first <= last);
    const uint64_t from = lines_start(moves, first);
    const uint64_t to = lines_start(moves, last) + lines_bytes(moves, last);
    BK_ASSERT(to - from <= UINT32_MAX);
    *bytes = (uint32_t)(to - from);
    uint8_t *text = bk_executor_text(&editor->executor, *bytes);
    if (text != NULL) lines_copy(moves, from, to, text);
    return text;
}

// Copying lines ----------------------------------------------------------------------------------

// The lines that are copied for one selection, or for all the ones that share some of them.
typedef struct lines_group {
    uint32_t first;
    uint32_t last;
    bool is_down;
} lines_group;

// The command of a selection whose lines are copied: it stays with the copy below. Answers its last
// line.
static uint32_t lines_copy_track(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, lines_group group) {
    bk_spot first = bk_selection_first(&selection);
    bk_spot last = bk_selection_last(&selection);
    bk_selection tracked = selection;
    uint32_t first_lines = 0;
    uint32_t last_lines = 0;
    if (first.line.at < last.line.at && last.column == 0) {
        last_lines = 1;
        last = lines_end(moves, last.line.at - 1U);
        tracked = lines_with_last(selection, last);
    }
    bk_executor_command(&editor->executor, selection, BK_AFTER_TRACKED);
    bk_executor_track(&editor->executor, tracked);
    BK_ASSERT(group.first <= first.line.at);
    BK_ASSERT(last.line.at <= group.last);
    // An empty selection stays before what goes where it is, if its line has nothing.
    const bool is_at_start = bk_spot_is_same(first, last) && first.line.at == group.first;
    if (is_at_start && group.is_down && lines_bytes(moves, group.first) == 0) {
        first_lines = group.last - group.first + 1U;
        last_lines += first_lines;
    }
    bk_executor_fix(&editor->executor, first_lines, last_lines, BK_EXECUTOR_NO_COLUMN);
    if (last_lines > 0) bk_executor_keep_direction(&editor->executor);
    return last.line.at;
}

// `CopyLinesCommand`: the lines of a group go above it or below it. With `is_noop` another
// selection of the group copies them. Monaco writes the break of the last line again for it, and
// with two of them only one cursor is left.
static void lines_copy_one(bk_editor *editor, const bk_moves *moves, bk_selection selection,
    lines_group group, bool is_noop) {
    const uint32_t last = lines_copy_track(editor, moves, selection, group);
    BK_ASSERT(last < lines_count(moves));
    if (is_noop) {
        bk_executor_follow(&editor->executor);
        return;
    }
    const uint64_t from = lines_start(moves, group.first);
    const uint64_t to = lines_start(moves, group.last) + lines_bytes(moves, group.last);
    BK_ASSERT(from <= to);
    BK_ASSERT(to - from < UINT32_MAX);
    const uint32_t bytes = (uint32_t)(to - from);
    uint8_t *text = bk_executor_text(&editor->executor, bytes + 1U);
    if (text == NULL) return;
    lines_copy(moves, from, to, &text[group.is_down ? 0 : 1U]);
    text[group.is_down ? bytes : 0] = '\n';
    const bk_spot spot = group.is_down ? lines_spot(group.first, 0) : lines_end(moves, group.last);
    lines_add(editor, moves, lines_range(spot, spot), text, bytes + 1U);
}

// `AbstractCopyLinesAction`: the selections that share a line copy their lines once, all together,
// and the one that was added first does it. Monaco forgets the lines of the others, and looks at
// the line of only one of them, so with another one above it copies a line for each selection.
static bk_done lines_copy_lines(bk_editor *editor, const bk_moves *moves, bool is_down) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= editor->cursors.count_max);
    const uint32_t *order = bk_lines_cursors_in_order(editor);
    lines_commands_start(editor);
    // The commands are in the order of the text, and the cursors after them too.
    for (uint32_t at = 0; at < count;) {
        const bk_selection selection = lines_cursor(editor, order[at]);
        lines_group group = {.first = bk_selection_first(&selection).line.at,
            .last = bk_lines_last_taken(selection),
            .is_down = is_down};
        uint32_t oldest = order[at];
        uint32_t end = at + 1U;
        for (; end < count; end += 1) {
            const bk_selection next = lines_cursor(editor, order[end]);
            if (bk_selection_first(&next).line.at > group.last) break;
            const uint32_t last = bk_lines_last_taken(next);
            if (last > group.last) group.last = last;
            if (order[end] < oldest) oldest = order[end];
        }
        for (; at < end; at += 1) {
            const bool is_noop = order[at] != oldest;
            lines_copy_one(editor, moves, lines_cursor(editor, order[at]), group, is_noop);
        }
    }
    return lines_commands_end(editor, true);
}

// `DuplicateSelectionAction`: an empty selection copies its line down, another one its text
// after it, selected. Monaco copies the line for each empty one that is in it, and here the first
// one does it for all.
static bk_done lines_duplicate(bk_editor *editor, const bk_moves *moves) {
    BK_ASSERT(editor->cursors.count > 0);
    lines_commands_start(editor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    uint32_t copied = UINT32_MAX; // The last line that was copied.
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const bk_selection selection = lines_cursor(editor, turns[at]);
        if (bk_selection_is_empty(&selection)) {
            const uint32_t line = selection.place.line.at;
            const lines_group group = {.first = line, .last = line, .is_down = true};
            if (line == copied) {
                (void)lines_copy_track(editor, moves, selection, group);
                bk_executor_follow(&editor->executor);
            } else {
                lines_copy_one(editor, moves, selection, group, false);
            }
            copied = line;
            continue;
        }
        const bk_spot last = bk_selection_last(&selection);
        bk_executor_command(&editor->executor, selection, BK_AFTER_SELECTS);
        const uint64_t from = bk_spot_byte(moves->reader, bk_selection_first(&selection));
        const uint64_t to = bk_spot_byte(moves->reader, last);
        BK_ASSERT(to - from <= UINT32_MAX);
        uint8_t *text = bk_executor_text(&editor->executor, (uint32_t)(to - from));
        if (text == NULL) continue;
        lines_copy(moves, from, to, text);
        lines_add(editor, moves, lines_range(last, last), text, (uint32_t)(to - from));
    }
    return lines_commands_end(editor, true);
}

// Moving lines -----------------------------------------------------------------------------------

// `MoveLinesCommand` on an empty line: the line next to it takes its place, if it has text.
static bk_selection lines_move_empty(
    bk_editor *editor, const bk_moves *moves, uint32_t line, bool is_down) {
    const uint32_t other = is_down ? line + 1U : line - 1U;
    BK_ASSERT(lines_bytes(moves, line) == 0);
    const uint32_t bytes = lines_bytes(moves, other);
    if (bytes > 0) {
        uint8_t *text = bk_executor_text(&editor->executor, bytes);
        if (text != NULL) {
            (void)lines_write(moves, other, text);
            const bk_spot spot = lines_spot(line, 0);
            lines_add(editor, moves, lines_range(spot, spot), text, bytes);
            lines_add(
                editor, moves, lines_range(lines_spot(other, 0), lines_end(moves, other)), NULL, 0);
        }
    } else {
        // Both are empty: an edit of nothing at the start of the text, so that the cursor moves.
        const bk_spot start = lines_spot(0, 0);
        bk_executor_add_kept(&editor->executor, moves->reader, lines_range(start, start), NULL, 0);
    }
    const bk_spot spot = lines_spot(other, 0);
    BK_ASSERT(other < lines_count(moves));
    return (bk_selection){.anchor = spot, .place = spot};
}

// `MoveLinesCommand` without the rules of indentation: the line below the selection goes above
// it, or the one above goes below it.
static void lines_move_plain(
    bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last, bool is_down) {
    BK_ASSERT(first <= last);
    BK_ASSERT(is_down ? last + 1U < lines_count(moves) : first > 0);
    const uint32_t moving = is_down ? last + 1U : first - 1U;
    const uint32_t bytes = lines_bytes(moves, moving);
    uint8_t *text = bk_executor_text(&editor->executor, bytes + 1U);
    if (text == NULL) return;
    if (is_down) {
        (void)lines_write(moves, moving, text);
        text[bytes] = '\n';
        lines_add(
            editor, moves, lines_range(lines_end(moves, last), lines_end(moves, moving)), NULL, 0);
        const bk_spot start = lines_spot(first, 0);
        lines_add(editor, moves, lines_range(start, start), text, bytes + 1U);
        return;
    }
    text[0] = '\n';
    (void)lines_write(moves, moving, &text[1]);
    lines_add(editor, moves, lines_range(lines_spot(moving, 0), lines_spot(first, 0)), NULL, 0);
    const bk_spot end = lines_end(moves, last);
    lines_add(editor, moves, lines_range(end, end), text, bytes + 1U);
}

// The bytes of spaces and tabs at the start of a line, as `getLeadingWhitespace`.
static uint32_t lines_lead(const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line < lines_count(moves));
    const uint32_t first = bk_moves_first_text(moves, (bk_line){line});
    const uint32_t bytes = lines_bytes(moves, line);
    BK_ASSERT(first == UINT32_MAX || first <= bytes);
    return first == UINT32_MAX ? bytes : first;
}

// Whether the text at `start` is `bytes` of `text`.
static bool lines_is_text(
    const bk_moves *moves, uint64_t start, const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    BK_ASSERT(start <= UINT32_MAX);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){(uint32_t)start});
    for (uint32_t at = 0; at < bytes; at += 1) {
        uint32_t point = 0;
        if (!bk_letters_next(&letters, &point) || point != text[at]) return false;
    }
    return true;
}

// `matchEnterRule` walks up from line `above` counted from 1: the first line with more than
// spaces and tabs, counted from 0. False if there is none.
static bool lines_valid_above(
    const bk_editor *editor, const bk_moves *moves, uint32_t above, uint32_t *valid) {
    BK_ASSERT(above <= lines_count(moves));
    BK_ASSERT(valid != NULL);
    const uint32_t line = bk_indent_text_above(editor, moves, above);
    if (line > 0) *valid = line - 1U;
    return line > 0;
}

// `getIndentEditsOfMovingBlock`: lines `first` to `last` change their indentation by `offset`.
// True if the last one loses all of it while the selection ended inside of it.
static bool lines_indent_block(
    bk_editor *editor, const bk_moves *moves, uint32_t first, bk_spot last, int32_t offset) {
    BK_ASSERT(first <= last.line.at);
    BK_ASSERT(offset != 0);
    bool is_shrunk = false;
    for (uint32_t line = first; line <= last.line.at; line += 1U) {
        const uint32_t lead = lines_lead(moves, line);
        const int64_t count = (int64_t)bk_indent_count(editor, moves, line) + offset;
        const uint32_t bytes = bk_indent_generate(&editor->settings, count, NULL);
        uint8_t *text = bk_executor_text(&editor->executor, bytes);
        if (text == NULL) return false;
        (void)bk_indent_generate(&editor->settings, count, text);
        if (bytes == lead && lines_is_text(moves, lines_start(moves, line), text, bytes)) {
            bk_executor_text_less(&editor->executor, bytes);
            continue;
        }
        lines_add(editor, moves, lines_range(lines_spot(line, 0), lines_spot(line, lead)),
            bytes == 0 ? NULL : text, bytes);
        if (line == last.line.at && last.column <= lead && bytes == 0) is_shrunk = true;
    }
    return is_shrunk;
}

// Writes line `moving` to the executor with `count` columns of indentation in place of its own,
// or as it is with `count` negative, and a line break after it, or before it if `is_down` is not.
static bk_name lines_reindented(
    bk_editor *editor, const bk_moves *moves, uint32_t moving, int64_t count, bool is_down) {
    BK_ASSERT(moving < lines_count(moves));
    const uint32_t bytes = lines_bytes(moves, moving);
    const uint64_t start = lines_start(moves, moving);
    uint32_t skip = 0;
    if (count >= 0) {
        // `trimStart`: the whitespace of JavaScript.
        bk_letters letters = bk_letters_open(moves->reader, (bk_byte){(uint32_t)start});
        uint32_t point = 0;
        while (skip < bytes && bk_letters_next(&letters, &point) && bk_indent_is_space(point)) {
            skip = letters.place.at - (uint32_t)start;
        }
    }
    const uint32_t indent = count < 0 ? 0U : bk_indent_generate(&editor->settings, count, NULL);
    const uint32_t size = indent + bytes - skip + 1U;
    BK_ASSERT(size > indent);
    uint8_t *text = bk_executor_text(&editor->executor, size);
    if (text == NULL) return (bk_name){.text = NULL, .size = 0};
    const uint32_t from = is_down ? 0U : 1U;
    if (count >= 0) (void)bk_indent_generate(&editor->settings, count, &text[from]);
    lines_copy(moves, start + skip, start + bytes, &text[from + indent]);
    text[is_down ? size - 1U : 0U] = '\n';
    BK_ASSERT(skip <= bytes);
    return (bk_name){.text = text, .size = size};
}

// The indentation of the line that moves down, in front of the selection: by the rules of Enter
// above it, or else by the rules of indentation with that line in its new place. -1 to keep it.
static int64_t lines_down_count(
    bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t moving) {
    BK_ASSERT(first < moving);
    BK_ASSERT(moving < lines_count(moves));
    uint32_t valid = 0;
    int32_t change = 0;
    if (lines_valid_above(editor, moves, first, &valid) &&
        bk_indent_enter_change(editor, moves, moving, valid, &change)) {
        const int64_t count = (int64_t)change + bk_indent_count(editor, moves, moving);
        return count < 0 ? 0 : count;
    }
    const bk_indent_view view = {
        .line = first, .source = moving, .shifted_first = 1, .shifted_last = 0};
    uint32_t good = 0;
    const uint32_t language = bk_indent_line_language(editor, moves, moving);
    if (!bk_indent_good_moved(editor, moves, &view, language, first, &good)) return -1;
    const uint32_t old = bk_indent_count(editor, moves, moving);
    return good == old ? -1 : (int64_t)good;
}

// What the moved block does by the rules after the line that went down above it: a change of
// its indentation, or zero.
static int32_t lines_down_block(bk_editor *editor, const bk_moves *moves, uint32_t first,
    uint32_t last, uint32_t moving, bk_name above) {
    uint32_t has_text = 0;
    for (uint32_t at = 0; at + 1U < above.size; at += 1) {
        if (above.text[at] != ' ' && above.text[at] != '\t') has_text = 1;
    }
    int32_t change = 0;
    uint32_t valid = moving;
    const bool has_valid = has_text != 0 || lines_valid_above(editor, moves, first, &valid);
    if (has_valid && bk_indent_enter_change(editor, moves, first, valid, &change)) return change;
    const bk_indent_view view = {.line = first,
        .source = moving,
        .text = {.text = above.text, .size = above.size - 1U},
        .has_text = true,
        .shifted_first = first + 1U,
        .shifted_last = last + 1U};
    uint32_t good = 0;
    const uint32_t language = bk_indent_line_language(editor, moves, moving);
    if (!bk_indent_good_moved(editor, moves, &view, language, first + 1U, &good)) return 0;
    const int64_t difference = (int64_t)good - bk_indent_count(editor, moves, first);
    BK_ASSERT(difference >= INT32_MIN);
    BK_ASSERT(difference <= INT32_MAX);
    return (int32_t)difference;
}

// `MoveLinesCommand` with the rules of indentation of the language. True if the last line of
// the selection lost its indentation, and the selection with it.
static bool lines_move_indented(
    bk_editor *editor, const bk_moves *moves, uint32_t first, bk_spot last, bool is_down) {
    BK_ASSERT(first <= last.line.at);
    const uint32_t moving = is_down ? last.line.at + 1U : first - 1U;
    BK_ASSERT(moving < lines_count(moves));
    int32_t change = 0;
    if (is_down) {
        lines_add(editor, moves,
            lines_range(lines_end(moves, last.line.at), lines_end(moves, moving)), NULL, 0);
        const bk_name above = lines_reindented(
            editor, moves, moving, lines_down_count(editor, moves, first, moving), true);
        if (above.text == NULL) return false;
        const bk_spot start = lines_spot(first, 0);
        lines_add(editor, moves, lines_range(start, start), above.text, above.size);
        change = lines_down_block(editor, moves, first, last.line.at, moving, above);
    } else {
        const bk_name below = lines_reindented(editor, moves, moving, -1, false);
        if (below.text == NULL) return false;
        lines_add(editor, moves, lines_range(lines_spot(moving, 0), lines_spot(first, 0)), NULL, 0);
        const bk_spot end = lines_end(moves, last.line.at);
        lines_add(editor, moves, lines_range(end, end), below.text, below.size);
        uint32_t valid = 0;
        if (!(first >= 1U && lines_valid_above(editor, moves, first - 1U, &valid) &&
                bk_indent_enter_change(editor, moves, first, valid, &change))) {
            const bk_indent_view view = {
                .line = moving, .source = first, .shifted_first = 1, .shifted_last = 0};
            uint32_t good = 0;
            change = 0;
            const uint32_t language = bk_indent_line_language(editor, moves, first);
            if (bk_indent_good_moved(editor, moves, &view, language, moving, &good)) {
                change = (int32_t)((int64_t)good - bk_indent_count(editor, moves, first));
            }
        }
    }
    if (change == 0) return false;
    return lines_indent_block(editor, moves, first, last, change);
}

// `shouldAutoIndent`: the rules of indentation are on in full, and the lines start and end in one
// language that has them.
static bool lines_is_auto_indented(
    bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last) {
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    BK_ASSERT(first <= last);
    if (editor->settings.auto_indent != BK_LEVEL_FULL) return false;
    if (editor->language == BK_INDEX_NONE) return false;
    const uint32_t language = bk_indent_line_language(editor, moves, first);
    if (language == BK_INDEX_NONE) return false;
    return first == last || bk_indent_line_language(editor, moves, last) == language;
}

// The bytes of the first letter after the indentation of a line, where `computeCursorState` puts
// the end of a selection that lost the indentation it ended in: column 2. 0 for no letter.
static uint32_t lines_first_letter(const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line < lines_count(moves));
    const uint32_t lead = lines_lead(moves, line);
    if (lead == lines_bytes(moves, line)) return 0;
    bk_letters letters = bk_letters_open(
        moves->reader, (bk_byte){(uint32_t)lines_start(moves, line) + lead});
    uint32_t point = 0;
    const bool has_letter = bk_letters_next(&letters, &point);
    BK_ASSERT(has_letter);
    BK_ASSERT(letters.place.at > (uint32_t)lines_start(moves, line) + lead);
    return letters.place.at - (uint32_t)lines_start(moves, line) - lead;
}

static void lines_move_one(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, bool is_down) {
    bk_executor_command(&editor->executor, selection, BK_AFTER_TRACKED);
    BK_ASSERT(editor->executor.commands_count > 0);
    bk_spot first = bk_selection_first(&selection);
    bk_spot last = bk_selection_last(&selection);
    const bool is_at_edge = is_down ? last.line.at + 1U == lines_count(moves) : first.line.at == 0;
    if (is_at_edge) return;
    bk_selection tracked = selection;
    uint32_t last_lines = 0;
    if (first.line.at < last.line.at && last.column == 0) {
        last_lines = 1;
        last = lines_end(moves, last.line.at - 1U);
        tracked = lines_with_last(selection, last);
    }
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    BK_ASSERT(last_lines <= 1U);
    const bool is_one_empty = first.line.at == last.line.at &&
                              lines_bytes(moves, first.line.at) == 0;
    bool is_shrunk = false;
    if (is_one_empty) {
        tracked = lines_move_empty(editor, moves, first.line.at, is_down);
    } else if (lines_is_auto_indented(editor, moves, first.line.at, last.line.at)) {
        is_shrunk = lines_move_indented(editor, moves, first.line.at, last, is_down);
    } else {
        lines_move_plain(editor, moves, first.line.at, last.line.at, is_down);
    }
    bk_executor_track(&editor->executor, tracked);
    const uint32_t column = is_shrunk && last_lines == 0 ? lines_first_letter(moves, last.line.at)
                                                         : BK_EXECUTOR_NO_COLUMN;
    bk_executor_fix(&editor->executor, 0, last_lines, column);
}

static bk_done lines_move_lines(bk_editor *editor, const bk_moves *of_text, bool is_down) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(of_text->reader != NULL);
    bk_moves_climbs climbs = {.of = {{.from = 0}}};
    bk_moves with = *of_text;
    with.climbs = &climbs;
    const bk_moves *moves = &with;
    lines_commands_start(editor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        lines_move_one(editor, moves, lines_cursor(editor, turns[at]), is_down);
    }
    return lines_commands_end(editor, true);
}

// Sorting lines ----------------------------------------------------------------------------------

// The lines that `getSortData` sorts: false if there are fewer than two.
static bool lines_to_sort(bk_selection selection, uint32_t *first, uint32_t *last) {
    const bk_spot start = bk_selection_first(&selection);
    const bk_spot end = bk_selection_last(&selection);
    *first = start.line.at;
    *last = end.line.at;
    if (end.column == 0 && *last > 0) *last -= 1U;
    BK_ASSERT(*first <= end.line.at);
    BK_ASSERT(*last <= end.line.at);
    return *first < *last;
}

static bk_selection lines_everything(const bk_moves *moves) {
    const uint32_t count = lines_count(moves);
    BK_ASSERT(count > 0);
    BK_ASSERT(moves->reader != NULL);
    return lines_range(lines_spot(0, 0), lines_end(moves, count - 1U));
}

// Number `at` of the sorted lines, descending or not.
static uint32_t lines_sorted_at(
    const bk_editor *editor, uint32_t count, uint32_t at, bool is_down) {
    BK_ASSERT(at < count);
    BK_ASSERT(count <= editor->sort_lines_max);
    return editor->sort_order[is_down ? count - 1U - at : at];
}

// The sorted lines, with `\n` between them, replace them.
static void lines_sort_one(bk_editor *editor, const bk_moves *moves, bk_selection selection,
    uint32_t first, uint32_t last, bool is_down) {
    BK_ASSERT(first < last);
    const uint32_t count = last - first + 1U;
    uint32_t bytes = 0;
    uint8_t *text = lines_text_of(editor, moves, first, last, &bytes);
    bk_executor_command(&editor->executor, selection, BK_AFTER_TRACKED);
    if (text == NULL) return;
    uint32_t at = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        if (index > 0) {
            text[at] = '\n';
            at += 1U;
        }
        at += lines_write(moves, first + lines_sorted_at(editor, count, index, is_down), &text[at]);
    }
    BK_ASSERT(at == bytes);
    lines_add(
        editor, moves, lines_range(lines_spot(first, 0), lines_end(moves, last)), text, bytes);
}

// Whether the selection sorts to another order of its lines: `SortLinesCommand.canRun`.
static bool lines_sort_changes(bk_editor *editor, const bk_moves *moves, bk_selection selection,
    bool is_down, bk_result *result) {
    BK_ASSERT(result != NULL);
    uint32_t first = 0;
    uint32_t last = 0;
    if (!lines_to_sort(selection, &first, &last)) return false;
    if (!lines_sorted(editor, moves, first, last, editor->settings.compare != NULL)) {
        *result = BK_LIMIT_REACHED;
        return false;
    }
    const uint32_t count = last - first + 1U;
    BK_ASSERT(count >= 2U);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t sorted = first + lines_sorted_at(editor, count, at, is_down);
        if (!lines_same(moves, first + at, sorted)) return true;
    }
    return false;
}

// `AbstractSortLinesAction`: one selection on one line sorts the whole text; nothing happens if
// a selection keeps its order.
static bk_done lines_sort_lines(bk_editor *editor, const bk_moves *moves, bool is_down) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    const bk_selection one = lines_cursor(editor, 0);
    const bool is_all = count == 1U && one.anchor.line.at == one.place.line.at;
    bk_done done = {.result = BK_NOTHING_TO_DO};
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_selection selection = is_all ? lines_everything(moves)
                                              : lines_cursor(editor, index);
        if (!lines_sort_changes(editor, moves, selection, is_down, &done.result)) {
            return (bk_done){.result = done.result};
        }
    }
    lines_commands_start(editor);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_selection selection = is_all ? lines_everything(moves)
                                              : lines_cursor(editor, index);
        uint32_t first = 0;
        uint32_t last = 0;
        const bool is_sorting = lines_to_sort(selection, &first, &last);
        BK_ASSERT(is_sorting);
        // With one selection, its order is the one that was just found.
        if (count > 1U) {
            (void)lines_sorted(editor, moves, first, last, editor->settings.compare != NULL);
        }
        lines_sort_one(editor, moves, selection, first, last, is_down);
    }
    return lines_commands_end(editor, true);
}

// The end, in `order`, of the cursors that share a line with the one at `at` or with another of
// them, and the last line of them all. The edits of an action on whole lines would overlap, and
// Monaco throws.
static uint32_t lines_sharing(
    const bk_editor *editor, const uint32_t *order, uint32_t at, uint32_t *last) {
    BK_ASSERT(at < editor->cursors.count);
    BK_ASSERT(order != NULL);
    uint32_t end = at + 1U;
    for (; end < editor->cursors.count; end += 1) {
        const bk_selection next = lines_cursor(editor, order[end]);
        if (bk_selection_first(&next).line.at > *last) break;
        const uint32_t next_last = bk_selection_last(&next).line.at;
        if (next_last > *last) *last = next_last;
    }
    return end;
}

// `DeleteDuplicateLinesAction` on lines `first` to `last`: the first of equal lines stays.
// Answers how many stay, and writes them to the executor, or false if they are too many.
static bool lines_unique(bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last,
    uint32_t *kept, uint32_t *last_units) {
    BK_ASSERT(first <= last);
    if (!lines_sorted(editor, moves, first, last, false)) return false;
    const uint32_t count = last - first + 1U;
    uint32_t *is_kept = &editor->sort_order[editor->sort_lines_max];
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t line = editor->sort_order[at];
        is_kept[line] = at == 0 ||
                        !lines_same(moves, first + line, first + editor->sort_order[at - 1U]);
    }
    uint32_t bytes = 0;
    uint8_t *text = lines_text_of(editor, moves, first, last, &bytes);
    if (text == NULL) {
        editor->limit = editor->executor.limit;
        return false;
    }
    uint32_t written = 0;
    *kept = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        if (is_kept[at] == 0) continue;
        if (*kept > 0) text[written++] = '\n';
        written += lines_write(moves, first + at, &text[written]);
        *last_units = bk_moves_units(moves, lines_end(moves, first + at));
        *kept += 1U;
    }
    BK_ASSERT(written <= bytes);
    BK_ASSERT(*kept > 0);
    bk_executor_text_less(&editor->executor, bytes - written);
    lines_add(editor, moves, lines_range(lines_spot(first, 0), lines_end(moves, last)),
        written == 0 ? NULL : text, written);
    return true;
}

static bk_done lines_delete_duplicates(bk_editor *editor, const bk_moves *moves) {
    if (lines_count(moves) == 1U && lines_bytes(moves, 0) == 0) {
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    bk_cursors *cursors = &editor->cursors;
    const uint32_t count = cursors->count;
    const bk_selection one = lines_cursor(editor, 0);
    const bool is_all = count == 1U && one.anchor.line.at == one.place.line.at;
    const uint32_t *order = bk_lines_cursors_in_order(editor);
    bk_lines_edits_start(editor);
    // Monaco goes in the order of the cursors, and then what the ones below delete moves the ones
    // above. Here each one goes back to its place in that order.
    for (uint32_t index = 0; index < count && !is_all; index += 1) {
        bk_cursors_next_add(cursors, cursors->cursors[index]);
    }
    uint32_t deleted = 0;
    for (uint32_t at = 0; at < count;) {
        const bk_selection selection = is_all ? lines_everything(moves)
                                              : lines_cursor(editor, order[at]);
        const uint32_t first = bk_selection_first(&selection).line.at;
        uint32_t last = bk_selection_last(&selection).line.at;
        const uint32_t end = lines_sharing(editor, order, at, &last);
        uint32_t kept = 0;
        uint32_t last_units = 0;
        if (!lines_unique(editor, moves, first, last, &kept, &last_units)) {
            return (bk_done){.result = BK_LIMIT_REACHED};
        }
        BK_ASSERT(kept > 0);
        BK_ASSERT(kept <= last - first + 1U);
        BK_ASSERT(deleted <= first);
        const uint32_t start = first - deleted;
        const bk_selection after = {
            .anchor = lines_spot(start, 0), .place = lines_spot(start + kept - 1U, last_units)};
        for (; at < end; at += 1) {
            if (!is_all) cursors->next[order[at]] = bk_cursor_of(after);
        }
        deleted += last - first + 1U - kept;
    }
    return bk_lines_edits_end(editor, true);
}

// Reversing lines --------------------------------------------------------------------------------

// The lines of `ReverseLinesAction`. The last empty line of the text stays where it is.
static void lines_to_reverse(
    const bk_moves *moves, bk_selection selection, uint32_t *first, uint32_t *last) {
    const bk_spot end = bk_selection_last(&selection);
    *first = bk_selection_first(&selection).line.at;
    *last = end.line.at;
    if (*first < *last && end.column == 0) *last -= 1U;
    const bool is_last_empty = *last + 1U == lines_count(moves) && *first < *last &&
                               lines_bytes(moves, *last) == 0;
    if (is_last_empty) *last -= 1U;
    BK_ASSERT(*first <= *last);
}

static bk_spot lines_reversed_spot(bk_spot spot, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    if (spot.line.at > last) return spot;
    BK_ASSERT(last - spot.line.at + first <= last || spot.line.at < first);
    return lines_spot(last - spot.line.at + first, spot.column);
}

// Lines `first` to `last` from the last one to the first, or false if they have no room.
static bool lines_reverse_group(
    bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    uint32_t bytes = 0;
    uint8_t *text = lines_text_of(editor, moves, first, last, &bytes);
    if (text == NULL) return false;
    uint32_t at = 0;
    for (uint32_t line = last + 1U; line > first; line -= 1U) {
        if (line <= last) text[at++] = '\n';
        at += lines_write(moves, line - 1U, &text[at]);
    }
    BK_ASSERT(at == bytes);
    lines_add(
        editor, moves, lines_range(lines_spot(first, 0), lines_end(moves, last)), text, bytes);
    return true;
}

static bk_done lines_reverse(bk_editor *editor, const bk_moves *moves) {
    bk_cursors *cursors = &editor->cursors;
    const uint32_t count = cursors->count;
    const bk_selection one = lines_cursor(editor, 0);
    const bool is_all = count == 1U && one.anchor.line.at == one.place.line.at;
    const uint32_t *order = bk_lines_cursors_in_order(editor);
    bk_lines_edits_start(editor);
    for (uint32_t index = 0; index < count; index += 1) {
        bk_cursors_next_add(cursors, cursors->cursors[index]);
    }
    for (uint32_t at = 0; at < count;) {
        const bk_selection selection = is_all ? lines_everything(moves)
                                              : lines_cursor(editor, order[at]);
        uint32_t first = 0;
        uint32_t last = 0;
        lines_to_reverse(moves, selection, &first, &last);
        uint32_t end = at + 1U;
        for (; end < count; end += 1) {
            uint32_t next_first = 0;
            uint32_t next_last = 0;
            lines_to_reverse(moves, lines_cursor(editor, order[end]), &next_first, &next_last);
            if (next_first > last) break;
            if (next_last > last) last = next_last;
        }
        if (!lines_reverse_group(editor, moves, first, last)) break;
        for (; at < end; at += 1) {
            const bk_selection original = lines_cursor(editor, order[at]);
            bk_selection after = {.anchor = lines_reversed_spot(original.anchor, first, last),
                .place = lines_reversed_spot(original.place, first, last)};
            if (bk_selection_is_empty(&original)) after.anchor = after.place;
            cursors->next[order[at]] = bk_cursor_of(after);
        }
    }
    return bk_lines_edits_end(editor, false);
}

// Deleting lines ---------------------------------------------------------------------------------

typedef struct lines_deleting {
    uint32_t first;
    uint32_t last;
    uint32_t units; // The column of the place of the cursor, in units of UTF-16.
} lines_deleting;

static lines_deleting lines_deleting_of(
    const bk_editor *editor, const bk_moves *moves, uint32_t index) {
    BK_ASSERT(index < editor->cursors.count);
    const bk_selection selection = lines_cursor(editor, index);
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    lines_deleting deleting = {.first = first.line.at,
        .last = last.line.at,
        .units = bk_moves_units(moves, selection.place)};
    if (first.line.at < last.line.at && last.column == 0) deleting.last -= 1U;
    BK_ASSERT(deleting.first <= deleting.last);
    return deleting;
}

static int32_t lines_compare_deleting(void *context, uint32_t a, uint32_t b) {
    const bk_editor *editor = context;
    BK_ASSERT(a < editor->cursors.count);
    BK_ASSERT(b < editor->cursors.count);
    const bk_selection a_selection = lines_cursor(editor, a);
    const bk_selection b_selection = lines_cursor(editor, b);
    const uint32_t a_first = bk_selection_first(&a_selection).line.at;
    const uint32_t b_first = bk_selection_first(&b_selection).line.at;
    if (a_first != b_first) return a_first < b_first ? -1 : 1;
    // Both the last lines, as `_getLinesToRemove` has them.
    const bk_spot a_last = bk_selection_last(&a_selection);
    const bk_spot b_last = bk_selection_last(&b_selection);
    const uint32_t a_end = a_last.line.at -
                           (a_first < a_last.line.at && a_last.column == 0 ? 1U : 0U);
    const uint32_t b_end = b_last.line.at -
                           (b_first < b_last.line.at && b_last.column == 0 ? 1U : 0U);
    if (a_end == b_end) return 0;
    return a_end < b_end ? -1 : 1;
}

// One merged group of lines goes, with the line break after it, or before it at the end.
static void lines_delete_group(
    bk_editor *editor, const bk_moves *moves, lines_deleting group, uint32_t *deleted) {
    BK_ASSERT(group.first <= group.last);
    BK_ASSERT(group.last < lines_count(moves));
    uint32_t first = group.first;
    uint32_t last = group.last;
    uint32_t first_column = 0;
    uint32_t last_column = lines_bytes(moves, last);
    if (last + 1U < lines_count(moves)) {
        last += 1U;
        last_column = 0;
    } else if (first > 0) {
        first -= 1U;
        first_column = lines_bytes(moves, first);
    }
    lines_add(editor, moves,
        lines_range(lines_spot(first, first_column), lines_spot(last, last_column)), NULL, 0);
    BK_ASSERT(*deleted <= first);
    const bk_spot spot = lines_spot(first - *deleted, group.units);
    bk_cursors_next_add(
        &editor->cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
    *deleted += group.last - group.first + 1U;
}

// `DeleteLinesAction`: the lines of the selections go, the cursors keep their columns.
static bk_done lines_delete_lines(bk_editor *editor, const bk_moves *moves) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= editor->cursors.count_max);
    uint32_t *order = editor->cursor_order;
    for (uint32_t at = 0; at < count; at += 1) order[at] = at;
    lines_sort(order, &order[editor->cursors.count_max], count, lines_compare_deleting, editor);
    if (lines_count(moves) == 1U && lines_bytes(moves, 0) == 0) {
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    bk_lines_edits_start(editor);
    uint32_t deleted = 0;
    lines_deleting group = lines_deleting_of(editor, moves, order[0]);
    for (uint32_t at = 1; at < count; at += 1) {
        const lines_deleting next = lines_deleting_of(editor, moves, order[at]);
        if (group.last + 1U >= next.first) {
            // One inside of another ends before it, and Monaco takes that end.
            if (next.last > group.last) group.last = next.last;
            continue;
        }
        lines_delete_group(editor, moves, group, &deleted);
        group = next;
    }
    lines_delete_group(editor, moves, group, &deleted);
    return bk_lines_edits_end(editor, true);
}

// Inserting lines --------------------------------------------------------------------------------

// `lineInsertBefore` and `lineInsertAfter`: Enter at the end of the line above, or of this one.
static bk_done lines_insert(bk_editor *editor, const bk_moves *of_text, bool is_after) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(of_text->reader != NULL);
    bk_moves_climbs climbs = {.of = {{.from = 0}}};
    bk_moves with = *of_text;
    with.climbs = &climbs;
    const bk_moves *moves = &with;
    lines_commands_start(editor);
    // All the cursors of a line ask the same, and the answer reads all of the line.
    bk_indent_plan plan = {.width = 0};
    uint32_t planned = BK_INDEX_NONE;
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t line = lines_cursor(editor, turns[at]).place.line.at;
        if (!is_after && line == 0) {
            static const uint8_t line_break[] = {'\n'};
            const bk_spot start = lines_spot(0, 0);
            bk_executor_command(&editor->executor, lines_range(start, start), BK_AFTER_START);
            lines_add(editor, moves, lines_range(start, start), line_break, 1);
            continue;
        }
        const bk_spot end = lines_end(moves, is_after ? line : line - 1U);
        const bk_selection range = lines_range(end, end);
        if (planned != line) plan = bk_indent_enter(editor, moves, range, false);
        planned = line;
        bk_typing_enter_as(editor, moves, range, &plan);
    }
    return lines_commands_end(editor, false);
}

// `EnterOperation.lineBreakInsert`: Enter, and each cursor stays where its selection started.
static bk_done lines_break(bk_editor *editor, const bk_moves *of_text) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(of_text->reader != NULL);
    bk_moves_climbs climbs = {.of = {{.from = 0}}};
    bk_moves moves = *of_text;
    moves.climbs = &climbs;
    const bool is_plain = bk_indent_is_costly(editor, &moves);
    lines_commands_start(editor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        bk_typing_enter_one(editor, &moves, lines_cursor(editor, turns[at]), is_plain);
        bk_executor_keep_place(&editor->executor);
    }
    return lines_commands_end(editor, false);
}

// Deleting to the edges --------------------------------------------------------------------------

// `Range.intersectRanges` is not null: two ranges that touch do meet.
static bool lines_meet(bk_selection a, bk_selection b) {
    const bk_spot a_first = bk_selection_first(&a);
    const bk_spot b_first = bk_selection_first(&b);
    const bk_spot first = bk_spot_compare(a_first, b_first) < 0 ? b_first : a_first;
    const bk_spot a_last = bk_selection_last(&a);
    const bk_spot b_last = bk_selection_last(&b);
    BK_ASSERT(bk_spot_compare(a_first, a_last) <= 0);
    BK_ASSERT(bk_spot_compare(b_first, b_last) <= 0);
    const bk_spot last = bk_spot_compare(a_last, b_last) < 0 ? a_last : b_last;
    return bk_spot_compare(first, last) <= 0;
}

static bk_selection lines_plus(bk_selection a, bk_selection b) {
    const bk_spot a_first = bk_selection_first(&a);
    const bk_spot b_first = bk_selection_first(&b);
    const bk_spot a_last = bk_selection_last(&a);
    const bk_spot b_last = bk_selection_last(&b);
    BK_ASSERT(bk_spot_compare(a_first, a_last) <= 0);
    BK_ASSERT(bk_spot_compare(b_first, b_last) <= 0);
    return lines_range(bk_spot_compare(a_first, b_first) < 0 ? a_first : b_first,
        bk_spot_compare(a_last, b_last) < 0 ? b_last : a_last);
}

// The range that `deleteAllLeft` or `deleteAllRight` takes from one selection.
static bk_selection lines_to_edge(const bk_moves *moves, bk_selection selection, bool is_right) {
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    BK_ASSERT(last.line.at < lines_count(moves));
    if (is_right) {
        if (!bk_selection_is_empty(&selection)) return lines_range(first, last);
        const uint32_t bytes = lines_bytes(moves, first.line.at);
        if (first.column < bytes) return lines_range(first, lines_end(moves, first.line.at));
        if (first.line.at + 1U == lines_count(moves)) return lines_range(first, first);
        return lines_range(first, lines_spot(first.line.at + 1U, 0));
    }
    if (!bk_selection_is_empty(&selection)) return lines_range(lines_spot(first.line.at, 0), last);
    if (first.column > 0) return lines_range(lines_spot(first.line.at, 0), first);
    if (first.line.at == 0) return lines_range(first, first);
    return lines_range(lines_end(moves, first.line.at - 1U), first);
}

static void lines_edge_cursor(bk_editor *editor, bk_spot spot, bool is_primary, bk_spot *primary) {
    BK_ASSERT(spot.line.at < UINT32_MAX);
    if (is_primary) {
        *primary = spot; // Its place waits already, so there may be no other one left.
        return;
    }
    BK_ASSERT(editor->cursors.next_count < editor->cursors.count_max);
    bk_cursors_next_add(
        &editor->cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
}

// What the ranges before took out: so many lines, and where the text after the last one of them, in
// `line` from `units`, is now.
typedef struct lines_gone {
    uint32_t lines;
    uint32_t line;
    uint32_t units;
    bk_spot place; // In units of UTF-16.
} lines_gone;

// Where a range starts in the text after, in units of UTF-16, and then it goes too. Monaco counts
// only the lines, and only to the left and for a range that ends where its line starts.
static bk_spot lines_edge_after(const bk_moves *moves, bk_selection range, lines_gone *gone) {
    const bk_spot first = bk_selection_first(&range);
    const bk_spot last = bk_selection_last(&range);
    BK_ASSERT(gone->lines <= first.line.at);
    bk_spot spot = lines_spot(first.line.at - gone->lines, bk_moves_units(moves, first));
    if (first.line.at == gone->line) {
        BK_ASSERT(spot.column >= gone->units);
        spot.column = gone->place.column + spot.column - gone->units;
    }
    gone->lines += last.line.at - first.line.at;
    gone->line = last.line.at;
    gone->units = bk_moves_units(moves, last);
    gone->place = spot;
    return spot;
}

// `AbstractDeleteAllToBoundaryAction`: the ranges to the edges, in order and merged where they
// meet, go; each cursor goes to the start of its range, the one of the primary cursor first.
static bk_done lines_delete_to_edge(bk_editor *editor, const bk_moves *moves, bool is_right) {
    const uint32_t count = editor->cursors.count;
    const uint32_t *order = bk_lines_cursors_in_order(editor);
    BK_ASSERT(count > 0);
    const bk_selection primary_before = lines_cursor(editor, 0);
    bk_lines_edits_start(editor);
    // The primary cursor goes first, so it waits in the first place of the new cursors.
    bk_cursors_next_add(&editor->cursors, editor->cursors.cursors[0]);
    bk_spot primary = {.line = {UINT32_MAX}, .column = 0};
    lines_gone gone = {.lines = 0, .line = UINT32_MAX};
    bk_selection range = lines_to_edge(moves, lines_cursor(editor, order[0]), is_right);
    for (uint32_t at = 1; at <= count; at += 1) {
        if (at < count) {
            const bk_selection next = lines_to_edge(
                moves, lines_cursor(editor, order[at]), is_right);
            if (lines_meet(range, next)) {
                range = lines_plus(range, next);
                continue;
            }
        }
        const bk_spot spot = lines_edge_after(moves, range, &gone);
        lines_edge_cursor(editor, spot, lines_meet(range, primary_before), &primary);
        lines_add(editor, moves, range, NULL, 0);
        if (at < count) range = lines_to_edge(moves, lines_cursor(editor, order[at]), is_right);
    }
    bk_cursors *cursors = &editor->cursors;
    if (primary.line.at != UINT32_MAX) {
        cursors->next[0] = bk_cursor_of((bk_selection){.anchor = primary, .place = primary});
    } else {
        // No primary: the others move up.
        for (uint32_t at = 1; at < cursors->next_count; at += 1)
            cursors->next[at - 1U] = cursors->next[at];
        cursors->next_count -= 1U;
    }
    BK_ASSERT(cursors->next_count > 0);
    return bk_lines_edits_end(editor, true);
}

// Joining lines ----------------------------------------------------------------------------------

// The last line that a group joins, as `JoinLinesAction` has it.
static uint32_t lines_join_last(const bk_moves *moves, bk_selection group) {
    const bk_spot first = bk_selection_first(&group);
    const bk_spot last = bk_selection_last(&group);
    BK_ASSERT(first.line.at <= last.line.at);
    BK_ASSERT(last.line.at < lines_count(moves));
    if (first.line.at != last.line.at) return last.line.at;
    return first.line.at + 1U < lines_count(moves) ? first.line.at + 1U : first.line.at;
}

// `selections.reduce` of `JoinLinesAction`: selections that touch the same lines join, and an
// empty one on the line where the next one starts gives way to it. Answers how many are left, in
// `editor->cursor_order` past the cursors, and moves the primary one along.
static uint32_t lines_join_groups(
    bk_editor *editor, const bk_moves *moves, bk_selection *primary, bk_selection *groups) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    const uint32_t *order = bk_lines_cursors_in_order(editor);
    uint32_t left = 0;
    bk_selection previous = lines_cursor(editor, order[0]);
    for (uint32_t at = 1; at < count; at += 1) {
        const bk_selection current = lines_cursor(editor, order[at]);
        const bk_spot previous_last = bk_selection_last(&previous);
        const uint32_t current_first = bk_selection_first(&current).line.at;
        const bool is_empty = bk_selection_is_empty(&previous);
        if (is_empty && previous_last.line.at == current_first) {
            const bool is_primary = bk_spot_is_same(primary->anchor, previous.anchor) &&
                                    bk_spot_is_same(primary->place, previous.place);
            if (is_primary) *primary = current;
            previous = current;
            continue;
        }
        // One on a single line joins the next one. Monaco forgets it here for one with text, and
        // throws when both write that line.
        if (current_first > lines_join_last(moves, previous)) {
            groups[left++] = previous;
            previous = current;
            continue;
        }
        // One inside of another ends before it, and Monaco takes that end.
        const bk_spot current_last = bk_selection_last(&current);
        const bool is_inside = bk_spot_compare(current_last, previous_last) < 0;
        previous = lines_range(
            bk_selection_first(&previous), is_inside ? previous_last : current_last);
    }
    groups[left++] = previous;
    BK_ASSERT(left <= count);
    return left;
}

// The last letter of `text`, from its end.
static uint32_t lines_last_letter(const uint8_t *text, uint32_t bytes, uint32_t *point) {
    BK_ASSERT(bytes > 0);
    uint32_t start = bytes - 1U;
    while (start > 0 && bk_utf8_is_tail(text[start])) start -= 1U;
    *point = bk_utf8_point(&text[start]);
    BK_ASSERT(start < bytes);
    return start;
}

// The lines from `first` to `last` joined, as `JoinLinesAction` writes them: each line without its
// indentation, after one space. Answers its bytes, and in `delta` those that the last line added.
static uint32_t lines_joined(bk_editor *editor, const bk_moves *moves, uint32_t first,
    uint32_t last, uint8_t *text, uint32_t *delta) {
    BK_ASSERT(first <= last);
    uint32_t bytes = lines_write(moves, first, text);
    *delta = 0;
    for (uint32_t line = first + 1U; line <= last; line += 1U) {
        const uint32_t indent = bk_moves_first_text(moves, (bk_line){line});
        if (indent == UINT32_MAX) {
            *delta = 0;
            continue;
        }
        bool has_space = bytes > 0;
        if (has_space && (text[bytes - 1U] == ' ' || text[bytes - 1U] == '\t')) {
            has_space = false;
            // `replace(/[\s\uFEFF\xA0]+$/g, ' ')`.
            uint32_t point = 0;
            while (bytes > 0) {
                const uint32_t start = lines_last_letter(text, bytes, &point);
                if (!bk_indent_is_space(point)) break;
                bytes = start;
            }
            text[bytes++] = ' ';
        }
        if (has_space) text[bytes++] = ' ';
        const uint64_t start = lines_start(moves, line) + indent;
        const uint32_t rest = lines_bytes(moves, line) - indent;
        lines_copy(moves, start, start + rest, &text[bytes]);
        bytes += rest;
        *delta = rest + (has_space ? 1U : 0U);
    }
    BK_ASSERT(editor->executor.text_used <= editor->executor.text_max);
    return bytes;
}

// The units of UTF-16 of some letters.
static uint32_t lines_text_units(const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    uint32_t units = 0;
    for (uint32_t at = 0; at < bytes; at += 1) {
        const uint32_t more = text[at] >= 0xF0U ? 2U : 1U;
        units += bk_utf8_is_tail(text[at]) ? 0U : more;
    }
    BK_ASSERT(units <= bytes);
    return units;
}

// One group of `JoinLinesAction`: its lines become one. Answers its selection after, in units of
// UTF-16 that may be outside of the line: with blanks that go away, its end may be before its
// start.
static bool lines_join_one(bk_editor *editor, const bk_moves *moves, bk_selection group,
    uint32_t offset, bk_selection *after) {
    const bk_spot first = bk_selection_first(&group);
    const bk_spot last = bk_selection_last(&group);
    const uint32_t end = lines_join_last(moves, group);
    BK_ASSERT(end >= first.line.at);
    BK_ASSERT(offset <= first.line.at);
    const bk_selection range = lines_range(lines_spot(first.line.at, 0), lines_end(moves, end));
    if (bk_selection_is_empty(&range)) {
        // The last line, which is empty: Monaco takes this cursor away.
        *after = (bk_selection){.anchor = lines_spot(first.line.at - offset, 0),
            .place = lines_spot(first.line.at - offset, 0)};
        return true;
    }
    uint32_t most = 0;
    for (uint32_t line = first.line.at; line <= end; line += 1U)
        most += lines_bytes(moves, line) + 1U;
    uint8_t *text = bk_executor_text(&editor->executor, most);
    if (text == NULL) return false;
    uint32_t delta = 0;
    const uint32_t bytes = lines_joined(editor, moves, first.line.at, end, text, &delta);
    BK_ASSERT(bytes <= most);
    bk_executor_text_less(&editor->executor, most - bytes);
    lines_add(editor, moves, range, bytes == 0 ? NULL : text, bytes);
    BK_ASSERT(delta <= bytes);
    const uint32_t line = first.line.at - offset;
    bk_spot start = lines_spot(line, bk_moves_units(moves, first));
    bk_spot place = lines_spot(line, bk_moves_units(moves, last));
    if (bk_selection_is_empty(&group)) {
        start.column = lines_text_units(text, bytes - delta);
        place = start;
    } else if (first.line.at != last.line.at) {
        // The end stays as far from the end of the text as it was from the end of its line.
        const uint32_t units = lines_text_units(text, bytes);
        const uint32_t from_end = bk_moves_units(moves, lines_end(moves, last.line.at)) -
                                  place.column;
        place.column = units > from_end ? units - from_end : 0U;
    }
    *after = (bk_selection){.anchor = start, .place = place};
    return true;
}

// `JoinLinesAction`.
static bk_done lines_join(bk_editor *editor, const bk_moves *moves) {
    bk_selection primary = lines_cursor(editor, 0);
    bk_cursors *cursors = &editor->cursors;
    bk_lines_edits_start(editor);
    const uint32_t count = lines_join_groups(editor, moves, &primary, editor->join_groups);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= cursors->count_max);
    bk_selection primary_units = primary;
    primary_units.anchor.column = bk_moves_units(moves, primary.anchor);
    primary_units.place.column = bk_moves_units(moves, primary.place);
    bk_cursors_next_add(cursors, bk_cursor_of(primary_units));
    uint32_t offset = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_selection group = editor->join_groups[index];
        bk_selection after;
        if (lines_join_one(editor, moves, group, offset, &after)) {
            const bk_selection range = lines_range(
                lines_spot(bk_selection_first(&group).line.at, 0),
                lines_end(moves, lines_join_last(moves, group)));
            if (lines_meet(range, primary)) {
                cursors->next[0] = bk_cursor_of(after);
            } else {
                bk_cursors_next_add(cursors, bk_cursor_of(after));
            }
        }
        offset += lines_join_last(moves, group) - bk_selection_first(&group).line.at;
    }
    return bk_lines_edits_end(editor, true);
}

// Moving letters ---------------------------------------------------------------------------------

// Writes the letters from `from` to `to` of the text in the opposite order. Answers their bytes.
static uint32_t lines_reversed(const bk_moves *moves, uint64_t from, uint64_t to, uint8_t *text) {
    BK_ASSERT(from <= to);
    BK_ASSERT(to - from <= 8U);
    uint8_t letters[8];
    const uint32_t bytes = (uint32_t)(to - from);
    lines_copy(moves, from, to, letters);
    uint32_t at = 0;
    while (at < bytes) {
        const uint32_t size = bk_utf8_letter_bytes(&letters[at], bytes - at);
        for (uint32_t index = 0; index < size; index += 1)
            text[bytes - at - size + index] = letters[at + index];
        at += size;
    }
    return bytes;
}

// The spot one letter to the left on its line, as one unit of UTF-16 is for Monaco.
static bk_spot lines_letter_left(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(spot.column > 0);
    const uint64_t byte = bk_spot_byte(moves->reader, spot);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){(uint32_t)byte});
    uint32_t point = 0;
    (void)bk_letters_back(&letters, &point);
    BK_ASSERT(letters.place.at < byte);
    return lines_spot(spot.line.at, spot.column - (uint32_t)(byte - letters.place.at));
}

static bk_spot lines_letter_right(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(spot.column < lines_bytes(moves, spot.line.at));
    const uint64_t byte = bk_spot_byte(moves->reader, spot);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){(uint32_t)byte});
    uint32_t point = 0;
    (void)bk_letters_next(&letters, &point);
    BK_ASSERT(letters.place.at > byte);
    return lines_spot(spot.line.at, spot.column + (uint32_t)(letters.place.at - byte));
}

// `TransposeAction` for an empty selection at `spot`: the letters around it change places, or
// the last one of the line with the line break.
static void lines_transpose_one(
    bk_editor *editor, const bk_moves *moves, bk_spot spot, bk_selection before) {
    BK_ASSERT(spot.line.at < lines_count(moves));
    const uint32_t bytes = lines_bytes(moves, spot.line.at);
    const bk_spot from = spot.column > 0 ? lines_letter_left(moves, spot) : spot;
    bk_spot to = lines_spot(spot.line.at + 1U, 0);
    if (spot.column < bytes) {
        to = lines_letter_right(moves, spot);
        bk_executor_command(&editor->executor, before, BK_AFTER_TRACKED);
        bk_executor_track(&editor->executor, lines_range(to, to));
    } else {
        bk_executor_command(&editor->executor, before, BK_AFTER_END);
    }
    const uint64_t start = bk_spot_byte(moves->reader, from);
    const uint64_t end = bk_spot_byte(moves->reader, to);
    BK_ASSERT(end > start);
    uint8_t *text = bk_executor_text(&editor->executor, (uint32_t)(end - start));
    if (text == NULL) return;
    const uint32_t written = lines_reversed(moves, start, end, text);
    lines_add(editor, moves, lines_range(from, to), text, written);
}

// The letters at the sides of `spot` change places, or the last two of its line.
static void lines_transpose_letters(
    bk_editor *editor, const bk_moves *moves, bk_spot spot, bk_selection before) {
    BK_ASSERT(spot.line.at < lines_count(moves));
    const bool is_end = spot.column == lines_bytes(moves, spot.line.at);
    const bk_spot end = is_end ? spot : bk_moves_right_spot(moves, spot);
    const bk_spot middle = bk_moves_left_spot(moves, end);
    const bk_spot begin = bk_moves_left_spot(moves, middle);
    bk_executor_command(&editor->executor, before, BK_AFTER_END);
    const uint64_t from = bk_spot_byte(moves->reader, begin);
    const uint64_t between = bk_spot_byte(moves->reader, middle);
    const uint64_t to = bk_spot_byte(moves->reader, end);
    BK_ASSERT(from < to);
    uint8_t *text = bk_executor_text(&editor->executor, (uint32_t)(to - from));
    if (text == NULL) return;
    lines_copy(moves, between, to, text);
    lines_copy(moves, from, between, &text[to - between]);
    lines_add(editor, moves, lines_range(begin, end), text, (uint32_t)(to - from));
}

// Whether there are not two letters to change at this cursor.
static bool lines_transposes_nothing(
    const bk_moves *moves, bk_selection selection, bool is_letters) {
    const bk_spot spot = selection.place;
    BK_ASSERT(spot.line.at < lines_count(moves));
    if (!bk_selection_is_empty(&selection)) return true;
    if (!is_letters) {
        return spot.column >= lines_bytes(moves, spot.line.at) &&
               spot.line.at + 1U == lines_count(moves);
    }
    if (spot.line.at > 0) return false;
    return spot.column == 0 ||
           (bk_moves_units(moves, spot) == 1U && bk_moves_units(moves, lines_end(moves, 0)) == 1U);
}

// `TransposeAction` and `TransposeLettersAction`. Monaco gives the commands to the first cursors,
// so when one of them has nothing to change the others go to the places of another one.
static bk_done lines_transpose(bk_editor *editor, const bk_moves *moves, bool is_letters) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    lines_commands_start(editor);
    uint32_t made = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_selection selection = lines_cursor(editor, index);
        if (lines_transposes_nothing(moves, selection, is_letters)) {
            bk_executor_command(&editor->executor, selection, BK_AFTER_TRACKED);
            bk_executor_track(&editor->executor, selection);
            bk_executor_follow(&editor->executor);
            continue;
        }
        made += 1;
        if (is_letters) lines_transpose_letters(editor, moves, selection.place, selection);
        if (!is_letters) lines_transpose_one(editor, moves, selection.place, selection);
    }
    BK_ASSERT(made <= count);
    // `TransposeLettersAction` does nothing at all without a command.
    if (is_letters && made == 0) return (bk_done){.result = BK_NOTHING_TO_DO};
    return lines_commands_end(editor, true);
}

// `MoveCaretCommand`: the text of a selection on one line changes places with the letter before
// it or after it, and stays selected.
static void lines_caret_one(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, bool is_left) {
    bk_executor_command(&editor->executor, selection, BK_AFTER_END);
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    if (first.line.at != last.line.at || bk_selection_is_empty(&selection)) return;
    if (is_left && first.column == 0) return;
    if (!is_left && last.column == lines_bytes(moves, last.line.at)) return;
    const bk_spot from = is_left ? lines_letter_left(moves, first) : last;
    const bk_spot to = is_left ? first : lines_letter_right(moves, last);
    BK_ASSERT(from.line.at == to.line.at);
    const uint32_t width = to.column - from.column;
    BK_ASSERT(width > 0);
    uint8_t *text = bk_executor_text(&editor->executor, width);
    if (text == NULL) return;
    lines_copy(moves, bk_spot_byte(moves->reader, from), bk_spot_byte(moves->reader, to), text);
    lines_add(editor, moves, lines_range(from, to), NULL, 0);
    const bk_spot target = is_left ? last : first;
    lines_add(editor, moves, lines_range(target, target), text, width);
    const bk_spot after_first = lines_spot(
        first.line.at, is_left ? first.column - width : first.column + width);
    const bk_spot after_last = lines_spot(
        last.line.at, is_left ? last.column - width : last.column + width);
    bk_executor_give(&editor->executor, lines_range(after_first, after_last));
}

static bk_done lines_caret(bk_editor *editor, const bk_moves *moves, bool is_left) {
    BK_ASSERT(editor->cursors.count > 0);
    lines_commands_start(editor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        lines_caret_one(editor, moves, lines_cursor(editor, turns[at]), is_left);
    }
    BK_ASSERT(editor->executor.commands_count == editor->cursors.count);
    return lines_commands_end(editor, true);
}

// Commands ---------------------------------------------------------------------------------------

bk_done bk_lines_do(bk_editor *editor, const bk_do *command) {
    const bool is_break = command->kind == BK_DO_LINE_BREAK;
    BK_ASSERT(is_break || command->kind >= BK_DO_COPY_LINES);
    BK_ASSERT(is_break || command->kind <= BK_DO_TRANSPOSE_LETTERS);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = lines_moves(editor, &reader);
    const bk_do_kind kind = command->kind;
    if (kind == BK_DO_COPY_LINES) return lines_copy_lines(editor, &moves, command->is_down);
    if (kind == BK_DO_DUPLICATE) return lines_duplicate(editor, &moves);
    if (kind == BK_DO_MOVE_LINES) return lines_move_lines(editor, &moves, command->is_down);
    if (kind == BK_DO_SORT_LINES) return lines_sort_lines(editor, &moves, command->is_down);
    if (kind == BK_DO_DELETE_DUPLICATES) return lines_delete_duplicates(editor, &moves);
    if (kind == BK_DO_REVERSE_LINES) return lines_reverse(editor, &moves);
    if (kind == BK_DO_DELETE_LINES) return lines_delete_lines(editor, &moves);
    if (kind == BK_DO_LINE_BEFORE) return lines_insert(editor, &moves, false);
    if (kind == BK_DO_LINE_AFTER) return lines_insert(editor, &moves, true);
    if (kind == BK_DO_LINE_BREAK) return lines_break(editor, &moves);
    if (kind == BK_DO_DELETE_ALL_LEFT) return lines_delete_to_edge(editor, &moves, false);
    if (kind == BK_DO_DELETE_ALL_RIGHT) return lines_delete_to_edge(editor, &moves, true);
    if (kind == BK_DO_JOIN_LINES) return lines_join(editor, &moves);
    if (kind == BK_DO_TRANSPOSE) return lines_transpose(editor, &moves, false);
    if (kind == BK_DO_CARET_LEFT) return lines_caret(editor, &moves, true);
    if (kind == BK_DO_CARET_RIGHT) return lines_caret(editor, &moves, false);
    if (kind == BK_DO_TRANSPOSE_LETTERS) return lines_transpose(editor, &moves, true);
    BK_ASSERT(false);
    return (bk_done){.result = BK_INVALID};
}
