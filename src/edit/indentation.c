#include "edit/indentation.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/edits.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/moves.h"
#include "edit/typing.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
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
            editor->executor.is_over = true;
        }
    }
}

// Reindent ---------------------------------------------------------------------------------------

// The lines of a selection that `ReindentSelectedLinesAction` reindents, from the line above it,
// whose indentation they follow. False if there are none.
static bool reindent_lines_of(bk_selection selection, uint32_t *first, uint32_t *last) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(last != NULL);
    const bk_spot start = bk_selection_first(&selection);
    const bk_spot end = bk_selection_last(&selection);
    *first = start.line.at;
    *last = end.line.at;
    if (*first != *last && end.column == 0) *last -= 1U;
    if (*first == 0) return *first != *last;
    *first -= 1U;
    BK_ASSERT(*first <= *last);
    return true;
}

// The edits are one command of the first cursor, as `executeEdits` has them.
static void reindent_add(bk_editor *editor, const bk_moves *moves, bool is_selected) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    bk_executor_start(&editor->executor);
    bk_executor_command(
        &editor->executor, bk_cursor_selection(&editor->cursors.cursors[0]), BK_AFTER_END);
    const uint32_t line_count = bk_line_count(moves->reader);
    if (!is_selected) (void)bk_indent_reindent(editor, moves, 0, line_count - 1U);
    for (uint32_t index = 0; is_selected && index < count && !editor->ask.has_need; index += 1) {
        uint32_t first = 0;
        uint32_t last = 0;
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!reindent_lines_of(selection, &first, &last)) continue;
        (void)bk_indent_reindent(editor, moves, first, last);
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

bk_done bk_indentation_do(bk_editor *editor, const bk_do *command) {
    if (command->kind == BK_DO_REINDENT || command->kind == BK_DO_REINDENT_SELECTED) {
        return reindent_do(editor, command);
    }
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
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}
