#include "edit/snippets.h"

#include "base/assert.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "edit/snippet.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_session.h"
#include "text/edit.h"
#include "text/history.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_snippets_end(bk_editor *editor) {
    BK_ASSERT(editor->document != NULL);
    bk_snippet_session_end(editor);
    editor->snippets.is_open = false;
    editor->snippets.must_look = false;
    BK_ASSERT(editor->snippets.ones_count == 0);
}

// `_updateState`.
static void snippets_update(bk_editor *editor) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->is_open);
    BK_ASSERT(self->ones_count > 0);
    self->must_look = false;
    if (bk_document_is_taken_back(editor->document, &self->step) ||
        !bk_snippet_session_has_places(self)) {
        bk_snippets_end(editor);
        return;
    }
    if (bk_snippet_session_is_last(self) || !bk_snippet_session_is_within(editor)) {
        bk_document_group_close(editor->document);
        bk_snippets_end(editor);
        return;
    }
    self->set_count = editor->cursors.count;
    for (uint32_t index = 0; index < self->set_count; index += 1U) {
        self->set[index] = bk_cursor_selection(&editor->cursors.cursors[index]);
    }
}

void bk_snippets_check(bk_editor *editor) {
    const bk_snippets *self = &editor->snippets;
    BK_ASSERT(editor->cursors.count > 0);
    if (!self->is_open) return;
    BK_ASSERT(self->ones_count > 0);
    // Undo of the whole snippet ends it, also when the cursors stay where they were.
    const bool is_undone = bk_document_is_taken_back(editor->document, &self->step) ||
                           bk_snippet_session_look_back(editor);
    bool is_same = !is_undone && !self->must_look && self->set_count == editor->cursors.count;
    for (uint32_t index = 0; is_same && index < self->set_count; index += 1U) {
        const bk_selection now = bk_cursor_selection(&editor->cursors.cursors[index]);
        is_same = bk_spot_is_same(now.anchor, self->set[index].anchor) &&
                  bk_spot_is_same(now.place, self->set[index].place);
    }
    if (!is_same) snippets_update(editor);
}

static bk_done snippets_insert(bk_editor *editor, const bk_snippet_insert *insert) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(insert != NULL);
    BK_ASSERT(insert->values != NULL);
    if (self->room.markers == NULL) {
        return (bk_done){.result = BK_LIMIT_REACHED, .answer = {.limit = BK_LIMIT_SNIPPET_MARKERS}};
    }
    // Edits never go inside of another snippet.
    if (self->is_open && insert->edits != NULL) bk_snippets_end(editor);
    const uint64_t content = editor->document->content;
    bool is_in = false;
    const bk_done done = self->is_open ? bk_snippet_session_merge(editor, insert, &is_in)
                                       : bk_snippet_session_start(editor, insert, &is_in);
    if (!is_in) {
        // Monaco throws when two edits overlap, and then the snippet ends.
        if (done.result == BK_INVALID) bk_snippets_end(editor);
        return done;
    }
    if (!self->is_open) {
        self->step = bk_document_step(editor->document, content, BK_RECORD_SNIPPET);
    }
    self->is_open = true;
    self->must_look = true;
    if (!insert->is_joined_to_next) bk_document_group_close(editor->document);
    return done;
}

static bk_done snippets_leave(bk_editor *editor) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    bk_snippets_end(editor);
    BK_ASSERT(!editor->snippets.is_open);
    bk_cursors_next_start(cursors);
    bk_cursors_next_add(cursors, bk_cursor_of(bk_cursor_selection(&cursors->cursors[0])));
    return bk_editor_take(editor);
}

bk_done bk_snippets_do(bk_editor *editor, const bk_do *command) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(command->kind >= BK_DO_SNIPPET_NEXT);
    BK_ASSERT(command->kind <= BK_DO_SNIPPET);
    if (command->kind == BK_DO_SNIPPET) return snippets_insert(editor, command->snippet);
    if (!self->is_open) return (bk_done){.result = BK_NOTHING_TO_DO};
    if (command->kind == BK_DO_SNIPPET_LEAVE) return snippets_leave(editor);
    const bool is_finish = command->kind == BK_DO_SNIPPET_FINISH;
    bk_done done = {.result = BK_OK};
    // Each step goes to another number, and the last one ends it.
    const uint32_t steps_max = is_finish ? self->stops_count + 1U : 1U;
    for (uint32_t step = 0; self->is_open && step < steps_max; step += 1U) {
        if (is_finish) bk_snippet_session_skip(self);
        const bk_done moved = bk_snippet_session_move(
            editor, command->kind != BK_DO_SNIPPET_PREVIOUS);
        // What the steps before it forgot counts too.
        const uint32_t forgotten = done.answer.forgotten_records + moved.answer.forgotten_records;
        const bool is_almost_full = done.answer.is_almost_full || moved.answer.is_almost_full;
        BK_ASSERT(moved.result == BK_OK);
        done.answer.forgotten_records = forgotten;
        done.answer.is_almost_full = is_almost_full;
        done.transforms_left_out += moved.transforms_left_out;
        done.cursors_left_out = moved.cursors_left_out;
        if (moved.reveal.what != BK_REVEAL_NOTHING) done.reveal = moved.reveal;
        snippets_update(editor);
    }
    return done;
}

bk_snippet_state bk_snippets_state(const bk_editor *editor) {
    const bk_snippets *self = &editor->snippets;
    bk_snippet_state state = {.is_open = self->is_open, .choice = BK_MARKER_NONE};
    if (!self->is_open) return state;
    BK_ASSERT(self->ones_count > 0);
    BK_ASSERT(self->stops_count > 0);
    state.has_previous = !bk_snippet_session_is_first(self);
    state.has_next = !bk_snippet_session_is_last(self);
    state.choice = bk_snippet_session_choice(self);
    if (state.choice != BK_MARKER_NONE) {
        state.choice_range = bk_snippet_stop_range(
            editor->document, &self->stops[self->ones[0].active_from]);
    }
    return state;
}
