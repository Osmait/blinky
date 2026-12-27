// `executeEdits`: the edits are one command of the first cursor, so that the executor finds the
// lines whose automatic indentation goes, as `_pushEditOperations` does, and the other cursors
// only say where they were.
#include "edit/edits.h"

#include "base/assert.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/links.h"
#include "edit/snippets.h"
#include "edit/spots.h"
#include "edit/typing.h"
#include "edit/undo.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"

#include "blinky.h"
#include "edit/tokens.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The edits, for the last command. False if a place is not one of the text.
static bool edits_put(bk_executor *executor, const bk_reader *reader, const bk_do *command) {
    BK_ASSERT(command->edits != NULL || command->edits_count == 0);
    BK_ASSERT(executor->commands_count > 0);
    for (uint32_t at = 0; at < command->edits_count; at += 1) {
        const blk_edit *one = &command->edits[at];
        const bool is_good = one->start <= one->end && bk_reader_is_place(reader, one->start) &&
                             bk_reader_is_place(reader, one->end);
        if (!is_good) return false;
        const bk_selection range = {
            .anchor = bk_spot_at(reader, one->start), .place = bk_spot_at(reader, one->end)};
        const uint32_t count = executor->operations_count;
        bk_executor_add(executor, reader, range, one->text, (uint32_t)one->text_bytes, false);
        // One that changes nothing is left out, and the one before it keeps its own flags.
        const bool is_added = executor->operations_count > count;
        const bool moves = (one->flags & BLK_EDIT_MOVES_ANCHORS) != 0;
        if (is_added && moves) bk_executor_moves_anchors(executor);
    }
    return true;
}

// As one command of the first cursor.
static bool edits_add(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_executor *executor = &editor->executor;
    bk_executor_start(executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(executor, selection, BK_AFTER_END);
        if (index == 0 && !edits_put(executor, &reader, command)) return false;
    }
    BK_ASSERT(executor->commands_count == editor->cursors.count);
    return true;
}

// The cursors after: the selections given, or where the anchors took them.
static void edits_next(bk_editor *editor, const bk_do *command, bool has_edited) {
    bk_cursors *cursors = &editor->cursors;
    const bk_reader reader = bk_document_reader(editor->document);
    BK_ASSERT(command->selections != NULL || command->selections_count == 0);
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < command->selections_count; index += 1) {
        bk_selection given = command->selections[index];
        given.anchor = bk_editor_spot_valid(editor, given.anchor);
        given.place = bk_editor_spot_valid(editor, given.place);
        bk_cursors_next_add(cursors, bk_cursor_of(given));
    }
    for (uint32_t index = 0; command->selections_count == 0 && index < cursors->count; index += 1) {
        const bk_selection followed = has_edited ? bk_editor_followed(editor, &reader, index)
                                                 : bk_cursor_selection(&cursors->cursors[index]);
        bk_cursors_next_add(cursors, bk_cursor_of(followed));
    }
    BK_ASSERT(cursors->next_count > 0);
}

bk_done bk_edits_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_EDITS);
    BK_ASSERT(editor->cursors.count > 0);
    if (!edits_add(editor, command)) return (bk_done){.result = BK_INVALID};
    if (command->is_apart) bk_document_group_close(editor->document);
    return bk_edits_run(editor, command);
}

bk_done bk_edits_replace(bk_editor *editor, const bk_do *command) {
    const bool is_one = command->kind == BK_DO_REPLACE_MATCH;
    BK_ASSERT(is_one || command->kind == BK_DO_REPLACE_MATCHES);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    bk_executor_start(&editor->executor);
    editor->executor.is_in_rounds = command->is_in_rounds;
    bk_executor_command(&editor->executor, primary, is_one ? BK_AFTER_END : BK_AFTER_TRACKED);
    if (!edits_put(&editor->executor, &reader, command)) return (bk_done){.result = BK_INVALID};
    // Between two rounds they would write by themselves, or end the step of undo.
    if (command->is_in_rounds) bk_links_end(editor);
    if (command->is_in_rounds) bk_snippets_end(editor);
    if (!command->is_continuing) bk_document_group_close(editor->document);
    // `executeCommand` takes the other cursors away.
    const uint32_t count = editor->cursors.count;
    editor->cursors.count = 1;
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    // Even if there is nothing to write.
    if (done.result != BK_OK && done.result != BK_NOTHING_TO_DO) editor->cursors.count = count;
    // Nobody took the cursors again, so the one added last may be one that went away.
    if (done.result == BK_NOTHING_TO_DO) bk_cursors_resize(&editor->cursors, 1);
    if (is_one) bk_document_group_close(editor->document);
    return done;
}

bk_done bk_edits_apply(bk_editor *editor, bk_edits_ran *ran) {
    BK_ASSERT(editor->executor.commands_count > 0);
    BK_ASSERT(editor->cursors.count > 0);
    *ran = (bk_edits_ran){.has_edited = false};
    bk_done done = {.result = BK_INVALID};
    const bool continues = bk_document_group_is_open(editor->document);
    const uint32_t content = editor->document->content;
    const uint64_t version = editor->document->version;
    editor->executor.is_trimming = editor->settings.is_trimming;
    done.result = bk_executor_run(
        &editor->executor, editor->document, &editor->cursors, continues, &done.answer);
    bk_tokens_follow(&editor->tokens);
    // Edits that overlap make the one command lose: Monaco throws, and nothing changes.
    if (editor->executor.commands[0].is_loser) done.result = BK_INVALID;
    if (done.result != BK_OK && done.result != BK_NOTHING_TO_DO) return done;
    if (editor->document->version != version) bk_links_look(editor);
    // Edits that take nothing out and write nothing are good, and change nothing.
    ran->has_edited = editor->document->version != version;
    // An open group of another editor keeps the selections that it saved, as in Monaco.
    ran->is_mine = ran->has_edited && (!continues || bk_undo_is_last(&editor->undo, content));
    if (ran->has_edited && !continues) {
        bk_undo_open(&editor->undo, content, editor->cursors.cursors, editor->cursors.count);
    }
    if (ran->is_mine) bk_undo_close_unknown(&editor->undo, editor->document->content);
    if (ran->has_edited) editor->last_edit = BK_EDIT_OTHER;
    return done;
}

void bk_edits_take(bk_editor *editor, const bk_edits_ran *ran, bk_done *done) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->next_count > 0);
    BK_ASSERT(done->result == BK_OK || done->result == BK_NOTHING_TO_DO);
    if (ran->is_mine) {
        bk_undo_close(&editor->undo, editor->document->content, cursors->next, cursors->next_count);
    }
    const bk_done taken = bk_editor_take(editor);
    done->cursors_left_out = taken.cursors_left_out;
}

bk_done bk_edits_run(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(editor->executor.commands_count == editor->cursors.count);
    BK_ASSERT(command->selections != NULL || command->selections_count == 0);
    bk_edits_ran ran;
    bk_done done = bk_edits_apply(editor, &ran);
    if (done.result != BK_OK && done.result != BK_NOTHING_TO_DO) return done;
    edits_next(editor, command, ran.has_edited);
    // Where the anchors go is not known to undo.
    if (command->selections_count == 0) ran.is_mine = false;
    bk_edits_take(editor, &ran, &done);
    return done;
}
