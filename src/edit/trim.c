#include "edit/trim.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/edits.h"
#include "edit/executor.h"
#include "edit/lines.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "edit/typing.h"
#include "edit/undo.h"
#include "rules/language.h"
#include "text/blocks.h"
#include "text/breaks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TRIM_CHUNK 64U

// `strings.lastNonWhitespaceIndex`: past the last byte of the line that is not a space nor a tab,
// read from its end. Zero for a line of blanks.
static uint32_t trim_kept_bytes(const bk_reader *reader, bk_line line, uint32_t line_bytes) {
    const uint32_t start = bk_line_start(reader, line).of[BK_SUM_BYTES];
    uint8_t chunk[TRIM_CHUNK];
    uint32_t end = line_bytes;
    while (end > 0) {
        const uint32_t size = end < TRIM_CHUNK ? end : TRIM_CHUNK;
        const uint64_t copied = bk_reader_copy(reader, (bk_byte){start + end - size}, chunk, size);
        BK_ASSERT(copied == size);
        for (uint32_t at = size; at > 0; at -= 1) {
            if (chunk[at - 1U] != ' ' && chunk[at - 1U] != '\t') return end - size + at;
        }
        end -= size;
    }
    BK_ASSERT(end == 0);
    return 0;
}

// Whether the blanks from `kept` on stay because they are in a string or a regex, or because nobody
// knows: without tokens, Monaco leaves the line as it is. It looks one letter past the first blank.
static bool trim_is_string(bk_editor *editor, bk_line line, uint32_t kept) {
    const bk_token *first = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, line.at, &first, &count)) return true;
    BK_ASSERT(count > 0);
    const uint32_t kind = first[bk_tokens_at(first, count, (int64_t)kept + 1)].kind;
    BK_ASSERT(kind <= BK_CODE_REGEX);
    return kind == BK_CODE_STRING || kind == BK_CODE_REGEX;
}

// `trimTrailingWhitespace`: a delete for each line with blanks at its end, from the last cursor
// on the line when it is right of them. A cursor at the end of its line keeps them.
static void trim_lines(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    const bool is_auto_save = command->is_auto_save;
    const bk_reader *reader = moves->reader;
    const uint32_t *order = is_auto_save ? bk_lines_places_in_order(editor) : NULL;
    const uint32_t cursors = is_auto_save ? editor->cursors.count : 0U;
    uint32_t next = 0;
    const uint32_t count = bk_line_count(reader);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count && !editor->executor.is_over; index += 1) {
        const bk_line line = {index};
        const uint32_t line_bytes = bk_moves_line_bytes(moves, line);
        uint32_t from = 0;
        bool has_cursor = false;
        while (next < cursors) {
            const bk_spot place = bk_cursor_selection(&editor->cursors.cursors[order[next]]).place;
            BK_ASSERT(place.line.at >= index);
            if (place.line.at != index) break;
            // The last one on the line counts.
            from = place.column;
            has_cursor = true;
            next += 1;
        }
        // A shortcut, as in Monaco: its delete would be empty, and left out.
        if (has_cursor && from == line_bytes) continue;
        if (line_bytes == 0) continue;
        const uint32_t kept = trim_kept_bytes(reader, line, line_bytes);
        if (kept == line_bytes) continue;
        if (command->is_keeping_strings && trim_is_string(editor, line, kept)) {
            if (editor->ask.has_need) return;
            continue;
        }
        if (kept > from) from = kept;
        const bk_selection range = {.anchor = {.line = line, .column = from},
            .place = {.line = line, .column = line_bytes}};
        bk_executor_add(&editor->executor, reader, range, NULL, 0, false);
    }
}

bk_done bk_trim_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_TRIM_WHITESPACE);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    bk_executor_start(&editor->executor);
    // One command, which tracks the first selection, as `editor.getSelection()`.
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    bk_executor_command(&editor->executor, primary, BK_AFTER_TRACKED);
    trim_lines(editor, &moves, command);
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    bk_document_group_close(editor->document);
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}

bk_done bk_trim_final_break(bk_editor *editor) {
    static const uint8_t line_break[] = {'\n'};
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    bk_executor_command(&editor->executor, primary, BK_AFTER_TRACKED);
    const bk_spot end = bk_spot_at(&reader, bk_reader_end(&reader).of[BK_SUM_BYTES]);
    const bk_selection place = {.anchor = end, .place = end};
    BK_ASSERT(end.line.at + 1U == bk_line_count(&reader));
    bk_executor_add(&editor->executor, &reader, place, line_break, sizeof(line_break), false);
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}

bk_done bk_trim_unusual_breaks(bk_editor *editor) {
    const bk_reader reader = bk_document_reader(editor->document);
    bk_executor *executor = &editor->executor;
    BK_ASSERT(editor->cursors.count > 0);
    bk_executor_start(executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(executor, selection, BK_AFTER_END);
        uint64_t at = 0;
        while (index == 0 && !executor->is_over && bk_breaks_next(&reader, &at)) {
            const uint64_t end = at + BK_BREAKS_UNUSUAL_BYTES;
            const bk_selection range = {
                .anchor = bk_spot_at(&reader, at), .place = bk_spot_at(&reader, end)};
            bk_executor_add(executor, &reader, range, NULL, 0, false);
            at = end;
        }
    }
    BK_ASSERT(executor->commands_count == editor->cursors.count);
    // In Monaco they go with what was typed before, and here too. But not with the step of somebody
    // else, as a rename of the app in several documents, which is undone by its tag (#804).
    const bool is_mine = bk_undo_is_last(&editor->undo, editor->document->content);
    const bool writes = executor->is_over || executor->commands[0].count > 0;
    if (writes && !is_mine && bk_document_group_is_open(editor->document)) {
        BK_SEEN(BREAKS_APART);
        bk_document_group_close(editor->document);
    }
    const bk_do edits = {.kind = BK_DO_EDITS};
    return bk_edits_run(editor, &edits);
}
