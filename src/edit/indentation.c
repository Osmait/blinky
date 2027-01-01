#include "edit/indentation.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/edits.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/lines.h"
#include "edit/moves.h"
#include "edit/tokens.h"
#include "edit/typing.h"
#include "rules/language.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define INDENTATION_CHUNK 64U

// The indentation of a line: up to its first byte that is not a space nor a tab, or the whole line.
typedef struct indentation {
    uint32_t bytes;
    bool has_tab;
    bool has_tab_of_spaces; // `tab_size` spaces in a row.
} indentation;

static indentation indentation_of(
    const bk_reader *reader, bk_line line, uint32_t line_bytes, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    const uint32_t start = bk_line_start(reader, line).of[BK_SUM_BYTES];
    uint8_t chunk[INDENTATION_CHUNK];
    indentation found = {.bytes = line_bytes};
    uint32_t spaces = 0;
    for (uint32_t at = 0; at < line_bytes; at += INDENTATION_CHUNK) {
        const uint32_t left = line_bytes - at;
        const uint32_t size = left < INDENTATION_CHUNK ? left : INDENTATION_CHUNK;
        const uint64_t copied = bk_reader_copy(reader, (bk_byte){start + at}, chunk, size);
        BK_ASSERT(copied == size);
        for (uint32_t index = 0; index < size; index += 1) {
            const uint8_t byte = chunk[index];
            if (byte != ' ' && byte != '\t') {
                found.bytes = at + index;
                return found;
            }
            spaces = byte == ' ' ? spaces + 1U : 0;
            found.has_tab = found.has_tab || byte == '\t';
            found.has_tab_of_spaces = found.has_tab_of_spaces || spaces >= tab_size;
        }
    }
    BK_ASSERT(found.bytes == line_bytes);
    return found;
}

// What is written of an indentation, as its bytes are read.
typedef struct indentation_writer {
    uint8_t *text;
    uint32_t written;
    uint32_t spaces; // In a row, not yet written.
    uint32_t tab_size;
    bool to_spaces;
} indentation_writer;

static void indentation_spaces(indentation_writer *self, uint32_t count) {
    BK_ASSERT(count <= self->tab_size);
    for (uint32_t space = 0; space < count; space += 1) self->text[self->written + space] = ' ';
    self->written += count;
}

// Each tab as `tab_size` spaces, or each run of `tab_size` spaces, from the left, as a tab.
static void indentation_byte(indentation_writer *self, uint8_t byte) {
    BK_ASSERT(byte == ' ' || byte == '\t');
    if (self->to_spaces) {
        indentation_spaces(self, byte == '\t' ? self->tab_size : 1U);
        return;
    }
    if (byte == ' ') {
        self->spaces += 1;
        if (self->spaces < self->tab_size) return;
        self->spaces = 0;
    } else {
        indentation_spaces(self, self->spaces);
        self->spaces = 0;
    }
    self->text[self->written] = '\t';
    self->written += 1;
    BK_ASSERT(self->spaces < self->tab_size);
}

// The new indentation of a line, in the room of the executor, and its edit. False if there is no
// room.
static bool indentation_line(
    bk_editor *editor, const bk_reader *reader, bk_line line, uint32_t bytes, bool to_spaces) {
    const uint32_t tab_size = editor->settings.tab_size;
    BK_ASSERT(tab_size > 0);
    // At most `tab_size` bytes for each byte, which only tabs to spaces takes.
    const uint64_t room = to_spaces ? (uint64_t)bytes * tab_size : bytes;
    if (room > UINT32_MAX) return false;
    indentation_writer self = {.text = bk_executor_text(&editor->executor, (uint32_t)room),
        .tab_size = tab_size,
        .to_spaces = to_spaces};
    if (self.text == NULL) return false;
    const uint32_t start = bk_line_start(reader, line).of[BK_SUM_BYTES];
    uint8_t chunk[INDENTATION_CHUNK];
    for (uint32_t at = 0; at < bytes; at += INDENTATION_CHUNK) {
        const uint32_t left = bytes - at;
        const uint32_t size = left < INDENTATION_CHUNK ? left : INDENTATION_CHUNK;
        const uint64_t copied = bk_reader_copy(reader, (bk_byte){start + at}, chunk, size);
        BK_ASSERT(copied == size);
        for (uint32_t index = 0; index < size; index += 1) indentation_byte(&self, chunk[index]);
    }
    indentation_spaces(&self, self.spaces);
    BK_ASSERT(self.written <= room);
    bk_executor_text_less(&editor->executor, (uint32_t)room - self.written);
    const bk_selection range = {
        .anchor = {.line = line, .column = 0}, .place = {.line = line, .column = bytes}};
    bk_executor_add(&editor->executor, reader, range, self.text, self.written, false);
    return true;
}

// `getIndentationEditOperations`: an edit for each line whose indentation changes.
static void indentation_lines(bk_editor *editor, const bk_moves *moves, bool to_spaces) {
    const bk_reader *reader = moves->reader;
    const uint32_t count = bk_line_count(reader);
    BK_ASSERT(count > 0);
    // An empty text has nothing to change.
    if (count == 1U && bk_moves_line_bytes(moves, (bk_line){0}) == 0) return;
    for (uint32_t index = 0; index < count && !editor->executor.is_over; index += 1) {
        const bk_line line = {index};
        const uint32_t line_bytes = bk_moves_line_bytes(moves, line);
        const indentation found = indentation_of(
            reader, line, line_bytes, editor->settings.tab_size);
        // Its edit would change nothing, and be left out.
        if (!(to_spaces ? found.has_tab : found.has_tab_of_spaces)) continue;
        BK_ASSERT(found.bytes > 0);
        if (!indentation_line(editor, reader, line, found.bytes, to_spaces)) {
            // If it was the room of the text, the executor knows it already.
            bk_executor_fail(&editor->executor, BK_LIMIT_FIXED);
        }
    }
}

// Reindent ---------------------------------------------------------------------------------------

// `ReindentSelectedLinesAction`: the lines of each selection, from the line above it, whose
// indentation they follow. Monaco writes a line once for each selection that has it, and here the
// ones that share a line are one.
static void reindent_selected(bk_editor *editor, const bk_moves *moves) {
    const uint32_t count = editor->cursors.count;
    const uint32_t *order = bk_lines_cursors_in_order(editor);
    BK_ASSERT(count > 0);
    for (uint32_t at = 0; at < count && !editor->ask.has_need;) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[order[at]]);
        const uint32_t first = bk_selection_first(&selection).line.at;
        uint32_t last = bk_lines_last_taken(selection);
        for (at += 1; at < count; at += 1) {
            const bk_selection next = bk_cursor_selection(&editor->cursors.cursors[order[at]]);
            if (bk_selection_first(&next).line.at > last) break;
            const uint32_t next_last = bk_lines_last_taken(next);
            if (next_last > last) last = next_last;
        }
        BK_ASSERT(first <= last);
        // Nothing is above the first line, and it stays as it is.
        (void)bk_indent_reindent(editor, moves, first > 0 ? first - 1U : 0, last);
    }
}

// The edits are one command of the first cursor, as `executeEdits` has them.
static void reindent_add(bk_editor *editor, const bk_moves *moves, bool is_selected) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    bk_executor_start(&editor->executor);
    bk_executor_command(
        &editor->executor, bk_cursor_selection(&editor->cursors.cursors[0]), BK_AFTER_END);
    const uint32_t line_count = bk_line_count(moves->reader);
    if (is_selected) {
        reindent_selected(editor, moves);
    } else {
        (void)bk_indent_reindent(editor, moves, 0, line_count - 1U);
    }
    BK_ASSERT(editor->executor.commands_count == 1U);
    for (uint32_t index = 1; index < count; index += 1) {
        bk_executor_command(
            &editor->executor, bk_cursor_selection(&editor->cursors.cursors[index]), BK_AFTER_END);
    }
}

// `ReindentLinesAction` and `ReindentSelectedLinesAction`: nothing without edits, and else one
// group of undo, as `pushUndoStop` before and after.
static bk_done reindent_do(bk_editor *editor, const bk_do *command) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    BK_ASSERT(command->kind == BK_DO_REINDENT || command->kind == BK_DO_REINDENT_SELECTED);
    reindent_add(editor, &moves, command->kind == BK_DO_REINDENT_SELECTED);
    BK_ASSERT(editor->executor.commands_count == editor->cursors.count);
    // Tokens that are not ready stop it before anything changes.
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    if (editor->executor.operations_count == 0 && !editor->executor.is_over) {
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    bk_document_group_close(editor->document);
    const bk_do edits = {.kind = BK_DO_EDITS};
    const bk_done done = bk_edits_run(editor, &edits);
    bk_document_group_close(editor->document);
    return done;
}

// Indentation of a paste -------------------------------------------------------------------------

// Whether the bytes of a line from `from` up to `to` are whitespace of JavaScript, as `trim`.
static bool pasted_is_blank(const bk_moves *moves, bk_line line, uint32_t from, uint32_t to) {
    BK_ASSERT(from <= to);
    BK_ASSERT(to <= bk_moves_line_bytes(moves, line));
    const uint32_t start = bk_line_start(moves->reader, line).of[BK_SUM_BYTES];
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){start + from});
    uint32_t point = 0;
    while (letters.place.at < start + to && bk_letters_next(&letters, &point)) {
        if (!bk_indent_is_space(point)) return false;
    }
    return true;
}

// `rangeContainsOnlyWhitespaceCharacters`. Between the first line and the last, only spaces and
// tabs, as `getLineFirstNonWhitespaceColumn`.
static bool pasted_is_whitespace(const bk_moves *moves, bk_spot first, bk_spot last) {
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    BK_ASSERT(last.line.at < bk_line_count(moves->reader));
    if (first.line.at == last.line.at) {
        return pasted_is_blank(moves, first.line, first.column, last.column);
    }
    if (!pasted_is_blank(moves, first.line, first.column, bk_moves_line_bytes(moves, first.line))) {
        return false;
    }
    for (uint32_t line = first.line.at + 1U; line < last.line.at; line += 1) {
        if (bk_moves_first_text(moves, (bk_line){line}) != UINT32_MAX) return false;
    }
    return pasted_is_blank(moves, last.line, 0, last.column);
}

// `getStandardTokenTypeAtPosition` is a string, at `spot`. False if the tokens are not ready.
static bool pasted_is_string(bk_editor *editor, bk_spot spot, bool *is_string) {
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, spot.line.at, &tokens, &count)) return false;
    BK_ASSERT(count > 0);
    uint32_t index = 0;
    while (index + 1U < count && tokens[index + 1U].start <= spot.column) index += 1;
    BK_ASSERT(tokens[index].start <= spot.column || index == 0);
    *is_string = tokens[index].kind == BK_CODE_STRING;
    return true;
}

// The edit of the indentation of a line, as `generateIndent` of `count`, if its text changes.
static void pasted_line(bk_editor *editor, const bk_moves *moves, uint32_t line, int64_t count) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(editor->executor.commands_count == 1U);
    const uint32_t lead = bk_moves_first_text(moves, (bk_line){line}) == UINT32_MAX
                              ? bk_moves_line_bytes(moves, (bk_line){line})
                              : bk_moves_first_text(moves, (bk_line){line});
    const uint32_t bytes = bk_indent_generate(&editor->settings, count, NULL);
    uint8_t *text = bk_executor_text(&editor->executor, bytes == 0 ? 1U : bytes);
    if (text == NULL) return;
    (void)bk_indent_generate(&editor->settings, count, text);
    const bk_selection range = {.anchor = {{line}, 0}, .place = {{line}, lead}};
    bk_executor_add(&editor->executor, moves->reader, range, text, bytes, false);
    if (bytes == 0) bk_executor_text_less(&editor->executor, 1U);
}

// The first line of a paste, when only whitespace is before it: the edit of its indentation by the
// rules, in `edits`. The view has its text after that edit. False if nothing more is done.
static bool pasted_first(bk_editor *editor, const bk_moves *moves, uint32_t line,
    bk_indent_view *view, uint32_t *edits) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(*edits == 0);
    const bk_indent_view same = {.line = UINT32_MAX, .shifted_first = 1, .shifted_last = 0};
    uint32_t good = 0;
    if (!bk_indent_good_moved(editor, moves, &same, editor->language, line, &good))
        return !editor->ask.has_need;
    const uint32_t old = bk_indent_count(editor, moves, line);
    if (good == old) {
        // The first line was right, and its rules say nothing of the lines after it.
        uint32_t indents = 0;
        (void)bk_indent_metadata(editor, moves, line, &indents);
        return indents != 0 && indents != BK_LINE_INDENTS_NEVER;
    }
    pasted_line(editor, moves, line, good);
    *edits = 1;
    // The line as it would be, for the rules of the next one.
    const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){line});
    const uint32_t first = bk_moves_first_text(moves, (bk_line){line});
    const uint32_t lead = first == UINT32_MAX ? bytes : first;
    const uint32_t indent = bk_indent_generate(&editor->settings, good, NULL);
    uint8_t *text = bk_executor_text(&editor->executor, indent + bytes - lead + 1U);
    if (text == NULL) return false;
    (void)bk_indent_generate(&editor->settings, good, text);
    const uint32_t start = bk_line_start(moves->reader, (bk_line){line}).of[BK_SUM_BYTES];
    (void)bk_reader_copy(moves->reader, (bk_byte){start + lead}, &text[indent], bytes - lead);
    *view = (bk_indent_view){.line = line,
        .source = line,
        .text = {.text = text, .size = indent + bytes - lead},
        .has_text = true,
        .shifted_first = 1,
        .shifted_last = 0};
    return true;
}

// The lines after the first one go as far as the rules move the first of them that is not blank.
static void pasted_rest(bk_editor *editor, const bk_moves *moves, uint32_t line, uint32_t last,
    const bk_indent_view *view) {
    BK_ASSERT(line <= last);
    BK_ASSERT(last < bk_line_count(moves->reader));
    while (line < last && pasted_is_blank(moves, (bk_line){line + 1U}, 0,
                              bk_moves_line_bytes(moves, (bk_line){line + 1U}))) {
        line += 1;
    }
    if (line == last) return;
    uint32_t good = 0;
    if (!bk_indent_good_moved(editor, moves, view, editor->language, line + 1U, &good)) return;
    const int64_t offset = (int64_t)good - bk_indent_count(editor, moves, line + 1U);
    if (offset == 0) return;
    for (uint32_t at = line + 1U; at <= last && !editor->executor.is_over; at += 1) {
        pasted_line(editor, moves, at, (int64_t)bk_indent_count(editor, moves, at) + offset);
    }
}

// `AutoIndentOnPaste.trigger`, of one cursor: the edits of the indentation of the lines of a range,
// as `AutoIndentOnPasteCommand`, in one group of undo.
static bk_done pasted_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->selections_count == 1U);
    BK_ASSERT(command->selections != NULL);
    if (editor->cursors.count > 1U) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bk_spot first = bk_selection_first(&command->selections[0]);
    const bk_spot last = bk_selection_last(&command->selections[0]);
    if (pasted_is_whitespace(&moves, first, last)) return (bk_done){.result = BK_NOTHING_TO_DO};
    // `isCheapToTokenize` of its first line: without tokens it does nothing.
    if (command->is_without_tokens || !bk_indent_has_rules(editor)) {
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    bool is_first_string = false;
    bool is_last_string = false;
    if (!editor->settings.is_indenting_pasted_strings) {
        if (!pasted_is_string(editor, first, &is_first_string)) {
            return (bk_done){.result = BK_NEEDS_TOKENS};
        }
        if (!pasted_is_string(editor, last, &is_last_string)) {
            return (bk_done){.result = BK_NEEDS_TOKENS};
        }
        if (is_first_string || is_last_string) return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, first.line.at, &tokens, &count)) {
        return (bk_done){.result = BK_NEEDS_TOKENS};
    }
    bk_executor_start(&editor->executor);
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    bk_executor_command(&editor->executor, primary, BK_AFTER_TRACKED);
    bk_indent_view view = {.line = UINT32_MAX, .shifted_first = 1, .shifted_last = 0};
    uint32_t edits = 0;
    bool goes_on = true;
    if (pasted_is_blank(&moves, first.line, 0, first.column)) {
        goes_on = pasted_first(editor, &moves, first.line.at, &view, &edits);
    }
    if (goes_on && !editor->ask.has_need)
        pasted_rest(editor, &moves, first.line.at, last.line.at, &view);
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    if (!goes_on) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bk_command *made = &editor->executor.commands[0];
    if (made->count == 0 && !editor->executor.is_over) return (bk_done){.result = BK_NOTHING_TO_DO};
    // One edit next to an empty selection keeps it on the side away from the edit.
    if (made->count == 1U && bk_spot_is_same(primary.anchor, primary.place)) {
        const bk_operation *operation = &editor->executor.operations[made->first];
        if (bk_spot_is_same(operation->first, primary.place)) {
            bk_executor_track_side(&editor->executor, BK_SIDE_BEFORE);
        } else if (bk_spot_is_same(operation->last, primary.place)) {
            bk_executor_track_side(&editor->executor, BK_SIDE_AFTER);
        }
    }
    bk_document_group_close(editor->document);
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}

bk_done bk_indentation_do(bk_editor *editor, const bk_do *command) {
    if (command->kind == BK_DO_REINDENT || command->kind == BK_DO_REINDENT_SELECTED) {
        return reindent_do(editor, command);
    }
    if (command->kind == BK_DO_INDENT_PASTED) return pasted_do(editor, command);
    const bool to_spaces = command->kind == BK_DO_INDENTATION_TO_SPACES;
    BK_ASSERT(to_spaces || command->kind == BK_DO_INDENTATION_TO_TABS);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    // One command, which tracks the first selection, as `editor.getSelection()`.
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    bk_executor_command(&editor->executor, primary, BK_AFTER_TRACKED);
    indentation_lines(editor, &moves, to_spaces);
    // Monaco leaves the other cursors in their columns, where there is another letter by now
    // (#839).
    for (uint32_t index = 1; index < editor->cursors.count; index += 1) {
        const bk_selection other = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(&editor->executor, other, BK_AFTER_TRACKED);
        bk_executor_follow(&editor->executor);
    }
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}
