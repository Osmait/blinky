#include "edit/paste.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/columns.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/lines.h"
#include "edit/moves.h"
#include "edit/typing.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Lines ------------------------------------------------------------------------------------------

bk_name bk_paste_line(const uint8_t *text, uint32_t text_bytes, uint32_t at, uint32_t *next) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    BK_ASSERT(at <= text_bytes);
    uint32_t end = at;
    while (end < text_bytes && text[end] != '\n' && text[end] != '\r') end += 1;
    const bool is_crlf = end + 1U < text_bytes && text[end] == '\r' && text[end + 1U] == '\n';
    *next = end + (is_crlf ? 2U : 1U);
    BK_ASSERT(*next > at);
    return (bk_name){.text = text == NULL ? NULL : &text[at], .size = end - at};
}

uint32_t bk_paste_lines(const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    uint32_t count = 0;
    uint32_t at = 0;
    while (at <= text_bytes) {
        uint32_t next = 0;
        (void)bk_paste_line(text, text_bytes, at, &next);
        count += 1;
        at = next;
    }
    BK_ASSERT(count > 0);
    return count;
}

// Paste ------------------------------------------------------------------------------------------

static bool paste_is_overtyping(const bk_editor *editor) {
    BK_ASSERT(editor->settings.multi_paste <= BK_PASTE_FULL);
    BK_ASSERT(editor->settings.tab_size > 0);
    return editor->settings.is_overtyping && editor->settings.is_overtyping_paste;
}

// `ReplaceCommand`, or `ReplaceOvertypeCommand` in overtype.
static void paste_replace(
    bk_editor *editor, const bk_moves *moves, bk_selection range, bk_name text, bool is_kept) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(editor->executor.commands_count > 0);
    if (paste_is_overtyping(editor) && text.size > 0) {
        range = bk_typing_overtype(moves, range, text.text, text.size);
    }
    if (is_kept) {
        bk_executor_add_kept(&editor->executor, moves->reader, range, text.text, text.size);
    } else {
        bk_executor_add(&editor->executor, moves->reader, range, text.text, text.size, false);
    }
}

// `_distributePasteToCursors`: whether each cursor gets a text of its own. Then `bytes` says how
// much of the text has their lines.
static bool paste_spreads(const bk_editor *editor, const bk_do *command, uint32_t *bytes) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    BK_ASSERT(command->texts != NULL || command->texts_count == 0);
    *bytes = command->text_bytes;
    if (count == 1) return false;
    if (command->texts != NULL && command->texts_count == count) return true;
    if (command->is_whole_line_text || editor->settings.multi_paste != BK_PASTE_SPREAD) {
        return false;
    }
    if (*bytes > 0 && command->text[*bytes - 1U] == '\n') *bytes -= 1U;
    if (*bytes > 0 && command->text[*bytes - 1U] == '\r') *bytes -= 1U;
    return bk_paste_lines(command->text, *bytes) == count;
}

// `_distributedPaste`: the selections from the first to the last, each with its text.
static void paste_spread(
    bk_editor *editor, const bk_moves *moves, const bk_do *command, uint32_t bytes) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 1);
    BK_ASSERT(bytes <= command->text_bytes);
    bk_cursors_order(cursors);
    const bool has_texts = command->texts != NULL && command->texts_count == cursors->count;
    uint32_t at = 0;
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(
            &cursors->cursors[cursors->order[index]]);
        bk_name text = has_texts ? command->texts[index] : (bk_name){.text = NULL, .size = 0};
        if (!has_texts) {
            uint32_t next = 0;
            text = bk_paste_line(command->text, bytes, at, &next);
            at = next;
        }
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        paste_replace(editor, moves, selection, text, false);
    }
}

// `text.indexOf('\n') === text.length - 1`: one line, and its line break at the end.
static bool paste_is_one_line(const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    uint32_t first = 0;
    while (first < text_bytes && text[first] != '\n') first += 1;
    if (text_bytes == 0) return true;
    BK_ASSERT(first <= text_bytes);
    return first == text_bytes - 1U;
}

// `_simplePaste`: each selection becomes the text. A line copied without a selection goes before
// the line of each empty cursor, while all the ones that were given before it are empty.
static void paste_simple(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(command->text != NULL || command->text_bytes == 0);
    const bk_name text = {.text = command->text, .size = command->text_bytes};
    const bk_cursors *cursors = &editor->cursors;
    uint32_t lines = 0; // How many of the first cursors have the line before theirs.
    if (command->is_whole_line_text && paste_is_one_line(text.text, text.size)) {
        for (; lines < cursors->count; lines += 1) {
            const bk_selection selection = bk_cursor_selection(&cursors->cursors[lines]);
            if (!bk_selection_is_empty(&selection)) break;
        }
    }
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < cursors->count; at += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[turns[at]]);
        if (turns[at] < lines) {
            const bk_spot start = {selection.place.line, 0};
            bk_executor_command(&editor->executor, selection, BK_AFTER_KEPT);
            const bk_selection range = {.anchor = start, .place = start};
            bk_executor_add(&editor->executor, moves->reader, range, text.text, text.size, false);
        } else {
            bk_executor_command(&editor->executor, selection, BK_AFTER_END);
            paste_replace(editor, moves, selection, text, false);
        }
    }
}

// Block paste ------------------------------------------------------------------------------------

typedef struct paste_block {
    uint32_t visible; // Where the block starts.
    uint32_t end;     // Where its widest line ends.
    uint32_t tab_size;
} paste_block;

static paste_block paste_block_of(
    const bk_editor *editor, const bk_moves *moves, bk_spot start, const bk_do *command) {
    BK_ASSERT(editor->settings.tab_size > 0);
    BK_ASSERT(command->text != NULL || command->text_bytes == 0);
    const uint32_t tab = editor->settings.tab_size;
    paste_block block = {.tab_size = tab};
    block.visible = bk_columns_visible(moves->reader, start.line, start.column, tab);
    block.end = block.visible;
    for (uint32_t at = 0; at <= command->text_bytes;) {
        uint32_t next = 0;
        const bk_name line = bk_paste_line(command->text, command->text_bytes, at, &next);
        const uint32_t end = bk_columns_visible_after(line.text, line.size, block.visible, tab);
        if (end > block.end) block.end = end;
        at = next;
    }
    return block;
}

static uint32_t paste_spaces(uint8_t *to, uint32_t count) {
    BK_ASSERT(to != NULL || count == 0);
    for (uint32_t at = 0; at < count; at += 1) to[at] = ' ';
    BK_ASSERT(count < UINT32_MAX);
    return count;
}

// The bytes of a line of the block: spaces before it, the line, and spaces up to the end of the
// block. NULL if the executor has no room.
static uint8_t *paste_block_text(
    bk_editor *editor, const paste_block *block, uint32_t before, bk_name line, uint8_t *to) {
    BK_ASSERT(line.text != NULL || line.size == 0);
    BK_ASSERT(to != NULL);
    const uint32_t padding = block->end - bk_columns_visible_after(line.text, line.size,
                                              block->visible, block->tab_size);
    uint32_t at = paste_spaces(to, before);
    for (uint32_t index = 0; index < line.size; index += 1) to[at + index] = line.text[index];
    at += line.size;
    at += paste_spaces(&to[at], padding);
    BK_ASSERT(editor->executor.text_used <= editor->executor.text_max);
    return &to[at];
}

static uint64_t paste_block_bytes(const paste_block *block, uint32_t before, bk_name line) {
    BK_ASSERT(block->tab_size > 0);
    const uint32_t end = bk_columns_visible_after(
        line.text, line.size, block->visible, block->tab_size);
    BK_ASSERT(end <= block->end);
    return (uint64_t)before + line.size + (block->end - end);
}

// The lines that go past the end of the text: each one on a new line, after the spaces of the
// start of the block.
static void paste_block_rest(bk_editor *editor, const bk_moves *moves, const bk_do *command,
    const paste_block *block, uint32_t from) {
    BK_ASSERT(from <= command->text_bytes);
    BK_ASSERT(editor->executor.commands_count > 0);
    uint64_t bytes = 0; // The lines by the widest one: a small text may want more than 4 GiB.
    for (uint32_t at = from; at <= command->text_bytes;) {
        uint32_t next = 0;
        const bk_name line = bk_paste_line(command->text, command->text_bytes, at, &next);
        bytes += 1U + paste_block_bytes(block, block->visible, line);
        at = next;
    }
    uint8_t *text = bk_executor_text(&editor->executor, bytes);
    if (text == NULL) return;
    uint8_t *to = text;
    for (uint32_t at = from; at <= command->text_bytes;) {
        uint32_t next = 0;
        const bk_name line = bk_paste_line(command->text, command->text_bytes, at, &next);
        to[0] = '\n';
        to = paste_block_text(editor, block, block->visible, line, &to[1]);
        at = next;
    }
    const bk_line last = {bk_line_count(moves->reader) - 1U};
    const bk_spot end = {last, bk_moves_line_bytes(moves, last)};
    const bk_selection range = {.anchor = end, .place = end};
    bk_executor_add_kept(&editor->executor, moves->reader, range, text, (uint32_t)bytes);
}

// One line of the block, at the visible column where it starts, or at the end of a shorter line
// after the spaces that reach that column.
static void paste_block_line(bk_editor *editor, const bk_moves *moves, const paste_block *block,
    bk_selection range, bk_name line) {
    BK_ASSERT(line.text != NULL || line.size == 0);
    BK_ASSERT(block->end >= block->visible);
    uint32_t before = 0;
    if (bk_selection_is_empty(&range) &&
        range.place.column == bk_moves_line_bytes(moves, range.place.line)) {
        const uint32_t shown = bk_columns_visible(
            moves->reader, range.place.line, range.place.column, block->tab_size);
        before = block->visible > shown ? block->visible - shown : 0;
    }
    const uint64_t bytes = paste_block_bytes(block, before, line);
    uint8_t *text = bk_executor_text(&editor->executor, bytes);
    if (text == NULL) return;
    (void)paste_block_text(editor, block, before, line, text);
    paste_replace(editor, moves, range, (bk_name){.text = text, .size = (uint32_t)bytes}, true);
}

// `ColumnSelectionPasteCommand`: each line of the text on a line of its own, from the visible
// column of the selection, as wide as the widest one.
static void paste_column(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    BK_ASSERT(editor->cursors.count == 1);
    BK_ASSERT(command->is_block);
    const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[0]);
    const paste_block block = paste_block_of(
        editor, moves, bk_selection_first(&selection), command);
    const bk_line end = bk_selection_last(&selection).line;
    const uint32_t lines = bk_line_count(moves->reader);
    bk_executor_command(&editor->executor, selection, BK_AFTER_LAST);
    uint32_t index = 0;
    for (uint32_t at = 0; at <= command->text_bytes; index += 1) {
        const bk_line number = {end.at + index};
        if (number.at >= lines) {
            paste_block_rest(editor, moves, command, &block, at);
            return;
        }
        uint32_t next = 0;
        const bk_name line = bk_paste_line(command->text, command->text_bytes, at, &next);
        bk_selection range = selection;
        if (index > 0) {
            const uint32_t column = bk_columns_find(
                moves->reader, number, block.visible, block.tab_size);
            const bk_spot place = {number, column};
            range = (bk_selection){.anchor = place, .place = place};
        }
        paste_block_line(editor, moves, &block, range, line);
        at = next;
    }
}

// Cut --------------------------------------------------------------------------------------------

// The selections in the order of the text, to say what each one copies and cuts. Monaco asks each
// one alone, so what it copies of a line that has a selection and an empty one is more than what it
// cuts.
typedef struct paste_walk {
    const bk_editor *editor;
    const uint32_t *order;
    uint32_t next;         // In `order`.
    uint32_t ahead;        // The first one with text that is not before `next`.
    bk_selection selected; // Of the ones with text before `next`, the one that ends last.
    bool has_selected;
} paste_walk;

static paste_walk paste_walk_open(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    return (paste_walk){.editor = editor, .order = bk_lines_cursors_in_order(editor)};
}

static bk_selection paste_walk_at(const paste_walk *walk, uint32_t at) {
    BK_ASSERT(at < walk->editor->cursors.count);
    BK_ASSERT(walk->order != NULL);
    return bk_cursor_selection(&walk->editor->cursors.cursors[walk->order[at]]);
}

// The next selection. For an empty one, answers whether another one has some text of its line: then
// its line stays, and `taker` is that one.
static bool paste_walk_next(paste_walk *walk, bk_selection *selection, bk_selection *taker) {
    const uint32_t count = walk->editor->cursors.count;
    BK_ASSERT(walk->next < count);
    BK_ASSERT(walk->ahead <= count);
    *selection = paste_walk_at(walk, walk->next);
    walk->next += 1U;
    if (!bk_selection_is_empty(selection)) {
        const bk_spot last = bk_selection_last(selection);
        if (!walk->has_selected || bk_spot_compare(bk_selection_last(&walk->selected), last) < 0) {
            walk->selected = *selection;
            walk->has_selected = true;
        }
        return false;
    }
    const bk_spot start = {selection->place.line, 0};
    if (walk->has_selected && bk_spot_compare(start, bk_selection_last(&walk->selected)) < 0) {
        *taker = walk->selected;
        return true;
    }
    if (walk->ahead < walk->next) walk->ahead = walk->next;
    for (; walk->ahead < count; walk->ahead += 1U) {
        *taker = paste_walk_at(walk, walk->ahead);
        if (!bk_selection_is_empty(taker)) break;
    }
    return walk->ahead < count && bk_selection_first(taker).line.at == start.line.at;
}

// What an empty selection cuts: its line and the line break after it, or the one before it on the
// last line, unless the cuts before, which end at `cut_end`, took that one.
static bk_selection paste_cut_line(const bk_moves *moves, bk_line line, bk_spot cut_end) {
    const uint32_t lines = bk_line_count(moves->reader);
    BK_ASSERT(line.at < lines);
    BK_ASSERT(moves->reader != NULL);
    const bk_spot start = {line, 0};
    if (line.at + 1U < lines) {
        const bk_spot end = {{line.at + 1U}, 0};
        return (bk_selection){.anchor = start, .place = end};
    }
    const bk_spot end = {line, bk_moves_line_bytes(moves, line)};
    if (line.at > 0 && bk_spot_compare(cut_end, start) < 0) {
        const bk_line before = {line.at - 1U};
        const bk_spot start_before = {before, bk_moves_line_bytes(moves, before)};
        return (bk_selection){.anchor = start_before, .place = end};
    }
    return (bk_selection){.anchor = start, .place = end};
}

// `DeleteOperations.cut`: the selections from the first to the last.
static void paste_cut(bk_editor *editor, const bk_moves *moves) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->executor.commands_count == 0);
    paste_walk walk = paste_walk_open(editor);
    bk_spot cut_end = {{0}, 0};
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        bk_selection selection;
        bk_selection taker;
        const bool is_taken = paste_walk_next(&walk, &selection, &taker);
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        bk_selection range = selection;
        if (bk_selection_is_empty(&selection)) {
            if (!editor->settings.is_cutting_lines) continue;
            // With the same edit as the one that has text there, one of both cursors goes away.
            range = is_taken ? taker : paste_cut_line(moves, selection.place.line, cut_end);
        }
        const bk_spot last = bk_selection_last(&range);
        if (!is_taken && bk_spot_compare(cut_end, last) < 0) cut_end = last;
        bk_executor_add(&editor->executor, moves->reader, range, NULL, 0, false);
    }
}

uint32_t bk_paste_copied(bk_editor *editor, bk_copied *copied, uint32_t copied_max) {
    BK_ASSERT(copied != NULL || copied_max == 0);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    paste_walk walk = paste_walk_open(editor);
    uint32_t count = 0;
    uint32_t line_before = UINT32_MAX; // The last one that an empty selection copied.
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        bk_selection selection;
        bk_selection taker;
        const bool is_taken = paste_walk_next(&walk, &selection, &taker);
        const bk_spot first = bk_selection_first(&selection);
        bk_selection range = {.anchor = first, .place = bk_selection_last(&selection)};
        const bool is_line = bk_selection_is_empty(&selection);
        if (is_line) {
            // Two empty ones copy their line once.
            if (is_taken || !editor->settings.is_cutting_lines || first.line.at == line_before) {
                continue;
            }
            line_before = first.line.at;
            range.anchor.column = 0;
            range.place.column = bk_moves_line_bytes(&moves, first.line);
        }
        if (count < copied_max) copied[count] = (bk_copied){.range = range, .is_line = is_line};
        count += 1;
    }
    BK_ASSERT(count <= editor->cursors.count);
    return count;
}

bk_done bk_paste_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_PASTE || command->kind == BK_DO_CUT);
    BK_ASSERT(command->text != NULL || command->text_bytes == 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    uint32_t bytes = 0;
    if (command->kind == BK_DO_CUT) {
        paste_cut(editor, &moves);
    } else if (command->is_block && editor->settings.multi_paste == BK_PASTE_SPREAD &&
               editor->cursors.count == 1) {
        paste_column(editor, &moves, command);
    } else if (paste_spreads(editor, command, &bytes)) {
        paste_spread(editor, &moves, command, bytes);
    } else {
        paste_simple(editor, &moves, command);
    }
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}
