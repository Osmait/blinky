#include "features/completion_accept.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_variables.h"
#include "edit/snippets.h"
#include "edit/spots.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_picks.h"
#include "features/completion_session.h"
#include "features/completion_typed.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/anchors.h"
#include "text/author.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/history.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint32_t accept_units(uint64_t units) {
    BK_ASSERT(units <= UINT32_MAX);
    BK_ASSERT(units == (uint32_t)units);
    return (uint32_t)units;
}

// Where the primary cursor is in its line, in units.
static uint32_t accept_column(const bk_completion *self) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    BK_ASSERT(self->editor->cursors.count > 0);
    BK_ASSERT(self->editor->cursors.cursors != NULL);
    return bk_spot_in_units(&reader, self->editor->cursors.cursors[0].place).column;
}

// `getOverwriteInfo`.
static void accept_range(const bk_completion *self, const bk_completion_accept *accept,
    const bk_completion_item *item, bk_snippet_insert *insert) {
    const bool is_replacing = self->settings.is_replacing != accept->is_other_mode;
    const int64_t end = is_replacing ? item->replace_end : item->insert_end;
    const int64_t before = (int64_t)accept_column(self) - item->start;
    const int64_t after = bk_completion_suffix_units(self, end - item->place);
    BK_ASSERT(item->start <= item->replace_end);
    BK_ASSERT(insert->edits == NULL);
    insert->units_before = before > 0 ? accept_units((uint64_t)before) : 0;
    insert->units_after = after > 0 ? accept_units((uint64_t)after) : 0;
}

// `SnippetParser.escape`: what is not a snippet is written as it is.
static bk_name accept_text(bk_completion *self, uint32_t item) {
    bk_name text = bk_completion_item_insert(&self->list, item);
    BK_ASSERT(text.size <= self->insert_bytes_max);
    BK_ASSERT(self->insert != NULL);
    if ((self->list.items[item].flags & BK_COMPLETION_IS_SNIPPET) != 0) return text;
    uint32_t size = 0;
    for (uint32_t at = 0; at < text.size; at += 1U) {
        const uint8_t byte = text.text[at];
        if (byte == '$' || byte == '}' || byte == '\\') {
            self->insert[size] = '\\';
            size += 1U;
        }
        self->insert[size] = byte;
        size += 1U;
    }
    BK_ASSERT(size <= self->insert_bytes_max * 2U);
    text = (bk_name){.text = self->insert, .size = size};
    return text;
}

// The other edits --------------------------------------------------------------------------------

// Where a column of an edit is. In the middle of a letter it is before it.
static uint64_t accept_place(const bk_completion *self, uint32_t line, int64_t column) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    BK_ASSERT(column <= UINT32_MAX);
    const bk_spot units = {.line = {line}, .column = column < 0 ? 0 : (uint32_t)column};
    const uint64_t byte = bk_spot_byte(&reader, bk_editor_spot_of_units(self->editor, units));
    BK_ASSERT(byte <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    return byte;
}

// Where an edit that is not empty ends. If it is in the middle of a letter, it takes all of it.
static uint64_t accept_end(const bk_completion *self, uint32_t line, int64_t column) {
    const uint64_t end = accept_place(self, line, column);
    const uint64_t next = accept_place(self, line, column + 1);
    BK_ASSERT(end <= next);
    BK_ASSERT(next - end <= BK_UTF8_LETTER_BYTES_MAX);
    // Before a whole letter, one column less is another place.
    const bool is_inside = column > 0 && accept_place(self, line, column - 1) == end;
    return is_inside ? next : end;
}

static bool accept_is_in(const bk_done *done) {
    BK_ASSERT(done != NULL);
    BK_ASSERT(done->result != BK_OK || done->answer.missing_bytes == 0);
    return done->result == BK_OK || done->result == BK_NOTHING_TO_DO;
}

// Runs them as one command, without changing the undo that is open. The ones after `item` in its
// line are as far as the cursor went since the proposals were asked.
static bk_done accept_edits(bk_completion *self, const bk_completion_edit *edits, uint32_t count,
    const bk_completion_item *item) {
    BK_ASSERT(count <= self->edits_max);
    BK_ASSERT(edits != NULL || count == 0);
    if (count == 0) return (bk_done){.result = BK_NOTHING_TO_DO};
    const uint32_t line = self->editor->cursors.cursors[0].place.line.at;
    const int64_t moved = item == NULL ? 0 : (int64_t)accept_column(self) - item->place;
    for (uint32_t index = 0; index < count; index += 1U) {
        const bk_completion_range *range = &edits[index].range;
        int64_t start = range->start;
        int64_t end = range->end;
        if (item != NULL && range->line == line && range->start > item->place) {
            start += moved;
            if (range->line_end == range->line) end += moved;
        }
        const bool is_empty = range->line == range->line_end && start >= end;
        const uint64_t first = accept_place(self, range->line, start);
        self->edits[index] = (blk_edit){.start = first,
            .end = is_empty ? first : accept_end(self, range->line_end, end),
            .text = edits[index].text.text,
            .text_bytes = edits[index].text.size,
            .flags = BLK_EDIT_MOVES_ANCHORS};
    }
    return bk_editor_do(
        self->editor, &(bk_do){.kind = BK_DO_EDITS, .edits = self->edits, .edits_count = count});
}

void bk_completion_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool all) {
    bk_completion *self = context;
    bk_completion_late *late = &self->late;
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_old.of[BK_SUM_BYTES]);
    BK_ASSERT(late->is_on || !late->has_typed);
    (void)all;
    bk_completion_suffix_leave(self, change);
    if (!late->is_on) return;
    // The text before the first start is the one that there was, and its places are the same ones.
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    const bk_byte start = {bk_reader_line(reader, (bk_line){line}).start};
    const uint32_t column = change->start.of[BK_SUM_UNITS] -
                            bk_reader_place(reader, start).of[BK_SUM_UNITS];
    const bool is_first = !late->has_place || line < late->line ||
                          (line == late->line && column < late->column);
    if (!is_first) return;
    late->has_place = true;
    late->line = line;
    late->column = column;
}

// Whether a place is after where the first change starts, so it may be another one now.
static bool late_is_after(const bk_completion_late *late, uint32_t line, uint32_t column) {
    BK_ASSERT(late->is_on);
    BK_ASSERT(late->has_place || late->line == 0);
    if (!late->has_place) return false;
    return line > late->line || (line == late->line && column > late->column);
}

/// Whether the last step of undo is the one of the proposal, or the one of before it if it wrote
/// nothing.
static bool late_has_last_step(const bk_completion *self, const bk_completion_late *late) {
    BK_ASSERT(late->is_on);
    BK_ASSERT(late->has_place || late->line == 0);
    if (!late->has_undo) return !late->has_place;
    return bk_document_is_last_step(self->editor->document, &late->step);
}

bk_done bk_completion_late_edits(
    bk_completion *self, const bk_completion_edit *edits, uint32_t edits_count) {
    bk_completion_late *late = &self->late;
    const bk_completion_late then = *late;
    BK_ASSERT(edits != NULL || edits_count == 0);
    BK_ASSERT(then.is_on || !then.has_typed);
    *late = (bk_completion_late){.item = BK_INDEX_NONE};
    if (!then.is_on || edits == NULL) return (bk_done){.result = BK_NOTHING_TO_DO};
    if (then.item != BK_INDEX_NONE) {
        self->list.items[then.item].flags |= (uint8_t)BK_COMPLETION_HAS_EDITS;
    }
    // Monaco writes them also if the person took the proposal back, and then there is no redo.
    const bool is_gone = then.has_undo &&
                         bk_document_is_taken_back(self->editor->document, &then.step);
    if (is_gone) return (bk_done){.result = BK_NOTHING_TO_DO};
    if (edits_count > self->edits_max) return (bk_done){.result = BK_LIMIT_REACHED};
    const bool has_others = bk_completion_has_others(self);
    for (uint32_t index = 0; index < edits_count; index += 1U) {
        const bk_completion_range *range = &edits[index].range;
        // Monaco looks only at the start, and writes over what somebody put inside.
        if (late_is_after(&then, range->line, range->start) ||
            late_is_after(&then, range->line_end, range->end)) {
            return (bk_done){.result = BK_NOTHING_TO_DO};
        }
    }
    // Only with the step of the proposal. The last one may be of the app now, with a tag of its
    // own.
    const bool is_of_other = !then.has_typed && !late_has_last_step(self, &then);
    const bool is_apart = then.has_typed || is_of_other;
    if (is_of_other) BK_SEEN(LATE_EDITS_APART);
    const bk_group_before group = bk_editor_group_before(self->editor);
    if (is_apart) bk_document_group_close(self->editor->document);
    const bk_done done = accept_edits(self, edits, edits_count, NULL);
    if (!accept_is_in(&done)) {
        bk_editor_group_back(self->editor, &group);
        *late = then; // The app may give them again.
        return done;
    }
    if (is_apart || then.has_stop) bk_document_group_close(self->editor->document);
    // They are of the same undo.
    if (has_others) self->others.after = self->editor->document->content;
    bk_completion_did(self, BK_COMPLETION_EVENT_OTHER);
    return done;
}

// The others -------------------------------------------------------------------------------------

// `_moveIndex`: the next one without other edits.
static uint32_t accept_next(const bk_completion *self, uint32_t at, bool is_next) {
    const uint32_t count = self->model.shown_count;
    BK_ASSERT(at < count);
    BK_ASSERT(count <= self->list.count);
    uint32_t to = at;
    for (uint32_t round = 0; round < count; round += 1U) {
        to = (to + (is_next ? 1U : count - 1U)) % count;
        if (to == at) break;
        const uint32_t item = bk_completion_model_item(&self->model, to);
        if ((self->list.items[item].flags & BK_COMPLETION_HAS_EDITS) == 0) break;
    }
    return to;
}

bool bk_completion_has_others(const bk_completion *self) {
    const uint64_t content = self->editor->document->content;
    BK_ASSERT(self->editor->cursors.count > 0);
    BK_ASSERT(!self->others.is_on || self->others.at < self->model.shown_count);
    // To put another one, the last undo is taken back: it has to be the one of the proposal, or the
    // person already did it.
    return self->others.is_on && (content == self->others.after || content == self->others.content);
}

uint32_t bk_completion_other(bk_completion *self, bool is_next) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(!self->others.is_on || self->others.at < self->model.shown_count);
    if (!bk_completion_has_others(self)) return BK_INDEX_NONE;
    self->others.at = accept_next(self, self->others.at, is_next);
    return self->others.at;
}

// Before typing ----------------------------------------------------------------------------------

bool bk_completion_will_type(bk_completion *self, bk_name text, bk_name commits) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->selected == BK_INDEX_NONE || self->seen >= BK_COMPLETION_OPEN);
    if (text.size == 0) return false;
    self->typed_point = bk_completion_last_letter(text);
    const bool may_accept = self->settings.has_commits && self->is_ready &&
                            self->selected != BK_INDEX_NONE && self->seen == BK_COMPLETION_OPEN &&
                            self->mode != BK_COMPLETION_IDLE;
    uint32_t at = 0;
    // Monaco compares units, and the last one of a letter with two is never the first of another.
    while (may_accept && at < commits.size && self->typed_point <= 0xFFFFU) {
        if (bk_utf8_point(&commits.text[at]) == self->typed_point) return true;
        at += bk_utf8_letter_bytes(&commits.text[at], commits.size - at);
    }
    if (self->late.is_on && !self->late.has_typed) {
        self->late.has_typed = true;
        // After a composition too, which a letter would go on with.
        if (self->late.has_stop) bk_document_group_close(self->editor->document);
    }
    bk_completion_typed_take(&self->typed, self->editor);
    return false;
}

// Accepting --------------------------------------------------------------------------------------

// The text of a proposal was refused after its edits went in: they go back, as if nobody had
// accepted it. False if there is no room even for that: they stay, and the person may still undo
// them.
static bool accept_back(bk_completion *self, uint64_t content) {
    bk_document *document = self->editor->document;
    const uint64_t edited = document->content;
    BK_ASSERT(edited != content);
    const bk_done undone = bk_editor_do(self->editor, &(bk_do){.kind = BK_DO_UNDO});
    // The text of before may have another number now: `bk_author_others_unseen`.
    const bool is_same = document->content == content;
    if (undone.result != BK_OK) {
        BK_ASSERT(!is_same);
        return false;
    }
    BK_ASSERT(is_same || bk_author_forgets(document, content));
    bk_document_redo_forget(document);
    bk_editor_group_undone(self->editor, edited);
    return true;
}

// The edits and the text of the proposal. If the text does not fit, the edits go back, and if that
// does not fit either, they stay.
static bk_done accept_run(
    bk_completion *self, const bk_completion_accept *accept, uint32_t item, bool *stays) {
    const bk_completion_item *one = &self->list.items[item];
    bk_snippet_values values = *accept->values;
    bk_snippet_insert insert = {.is_keeping_blanks = (one->flags & BK_COMPLETION_KEEPS_BLANKS) != 0,
        .is_joined_to_last = true,
        .is_joined_to_next = true,
        .values = &values};
    BK_ASSERT(item < self->list.count);
    BK_ASSERT(accept->edits_count <= self->edits_max);
    *stays = false;
    accept_range(self, accept, one, &insert);
    bk_document *document = self->editor->document;
    const uint64_t content = document->content;
    if (accept->edits != NULL) {
        const bk_done edited = accept_edits(self, accept->edits, accept->edits_count, one);
        if (!accept_is_in(&edited)) return edited;
        bk_completion_follow(self);
    }
    insert.text = accept_text(self, item);
    values.typed = self->typed.names;
    values.typed_count = self->typed.count;
    // The text may not make room by forgetting how to take the edits back.
    const bool has_edits = document->content != content;
    if (has_edits && !bk_document_group_is_open(document)) {
        // They ended a snippet that was open, which closes the step of undo. It goes on.
        BK_SEEN(ACCEPT_ENDS_SNIPPET);
        bk_document_group_open(document);
    }
    if (has_edits) bk_document_keep(document, true);
    const bk_done done = bk_editor_do(
        self->editor, &(bk_do){.kind = BK_DO_SNIPPET, .snippet = &insert});
    if (has_edits) bk_document_keep(document, false);
    accept->values->random[0] = values.random[0];
    accept->values->random[1] = values.random[1];
    if (!accept_is_in(&done) && has_edits) *stays = !accept_back(self, content);
    return done;
}

// What there was after the cursor when the first one was accepted.
static void accept_suffix_back(bk_completion *self) {
    BK_ASSERT(self->others.is_on);
    BK_ASSERT(self->suffix.is_on || !self->suffix.has_anchors);
    bk_completion_suffix_end(self);
    self->suffix = self->others.suffix;
    if (self->suffix.has_anchors) bk_completion_suffix_put(self, self->others.suffix_place);
}

static uint64_t accept_text_bytes(const bk_completion *self) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

// Goes back to before the last one that was accepted. BK_NOTHING_TO_DO if that is no longer
// possible, and then nothing changed.
static bk_done accept_undo(bk_completion *self) {
    bk_document *document = self->editor->document;
    bk_done done = {.result = BK_NOTHING_TO_DO};
    uint64_t content = 0;
    BK_ASSERT(self->others.is_on);
    BK_ASSERT(self->others.at < self->model.shown_count);
    if (!bk_completion_has_others(self)) return done;
    if (document->content == self->others.content) {
        done.result = BK_OK; // The person did it already.
    } else if (bk_document_group_content(document, &content)) {
        done = bk_editor_do(self->editor, &(bk_do){.kind = BK_DO_UNDO});
    }
    if (done.result != BK_OK) return done;
    if (bk_document_is_taken_back(document, &self->others.step)) accept_suffix_back(self);
    self->late.is_on = false;
    self->late.has_typed = false;
    return done;
}

// What comes after it: the next place of a snippet, more proposals, and the ones to put instead.
static void accept_after(bk_completion *self, const bk_completion_accept *accept,
    const bk_completion_others *others, bool is_choice) {
    const uint32_t typed_point = self->typed_point;
    const uint32_t opened = self->opened;
    BK_ASSERT(others->at < self->list.count);
    BK_ASSERT(self->editor->cursors.count > 0);
    bk_completion_did(
        self, accept->is_commit ? BK_COMPLETION_EVENT_COMMIT : BK_COMPLETION_EVENT_OTHER);
    if (is_choice) {
        const bk_snippet_state state = bk_snippets_state(self->editor);
        if (state.is_open && state.has_next) {
            (void)bk_editor_do(self->editor, &(bk_do){.kind = BK_DO_SNIPPET_NEXT});
            bk_completion_did(self, BK_COMPLETION_EVENT_OTHER);
        }
    }
    if (accept->is_asking && self->mode == BK_COMPLETION_IDLE) bk_completion_ask_again(self);
    // The options of a snippet may have taken the place of the list, also if they are no longer
    // seen.
    if (self->opened == opened) {
        BK_ASSERT(self->mode == BK_COMPLETION_IDLE || self->request.is_waiting);
        self->others = *others;
        self->others.after = self->editor->document->content;
    }
    if (accept->is_commit) {
        bk_completion_typed_take(&self->typed, self->editor);
        self->typed_point = typed_point;
    }
}

bk_result bk_completion_preview(bk_completion *self, const bk_completion_accept *accept,
    bk_selection *range, uint8_t *text, uint32_t text_bytes_max, uint32_t *bytes) {
    BK_ASSERT(accept->at < self->model.shown_count);
    const uint32_t item = bk_completion_model_item(&self->model, accept->at);
    const bk_completion_item *one = &self->list.items[item];
    *bytes = 0;
    if (one->insert_bytes > self->insert_bytes_max) return BK_LIMIT_REACHED;
    bk_snippet_insert insert = {
        .is_keeping_blanks = (one->flags & BK_COMPLETION_KEEPS_BLANKS) != 0};
    accept_range(self, accept, one, &insert);
    insert.text = accept_text(self, item);
    BK_ASSERT(insert.edits == NULL);
    return bk_snippet_preview(self->editor, &insert, range, text, text_bytes_max, bytes);
}

// What there was before accepting one.
typedef struct accept_before {
    const bk_completion *seen;
    bk_completion_suffix_place suffix; // The anchors of the text after the cursor, if it had them.
    bk_group_before group;             // With the number of the text.
    bool was_undone;                   // The last one went out, for this one to take its place.
} accept_before;

// The text is the one of before, and somebody else may have done something that is not seen in it.
// Then undo gave it another number, which is of the same text.
static void accept_text_is_back(bk_completion *self, bk_group_before *group) {
    const uint64_t content = self->editor->document->content;
    BK_ASSERT(
        content == group->content || bk_author_forgets(self->editor->document, group->content));
    if (content == group->content) return;
    BK_SEEN(ACCEPT_BACK_WITH_OTHERS);
    if (self->others.after == group->content) self->others.after = content;
    if (self->others.content == group->content) self->others.content = content;
    group->content = content;
}

// It was refused, and it is as if nobody had accepted it. `stays` if its edits did not go back.
static void accept_refused(bk_completion *self, const accept_before *before, bool stays) {
    bk_group_before group = before->group;
    bool is_back = !stays;
    BK_ASSERT(self->editor == before->seen->editor);
    BK_ASSERT(self->mode == BK_COMPLETION_IDLE);
    if (is_back && before->was_undone) {
        // If its edits went in and out, there is nothing to do again.
        is_back = bk_editor_do(self->editor, &(bk_do){.kind = BK_DO_REDO}).result == BK_OK;
        if (is_back) bk_editor_group_redone(self->editor, group.content);
    }
    const bk_completion_suffix now = self->suffix;
    bk_completion_follow(self);
    const bk_completion seen = *self;
    *self = *before->seen;
    self->last = seen.last;
    self->last_hash = seen.last_hash;
    self->last_state = seen.last_state;
    self->last_version = seen.last_version;
    if (is_back) accept_text_is_back(self, &group);
    bk_editor_group_back(self->editor, &group);
    // `accept_suffix_back` may have put another anchor in its place, also if the person had already
    // taken back the last one.
    const bk_completion_suffix *old = &before->seen->suffix;
    const bool is_same = now.has_anchors == old->has_anchors &&
                         now.after.index == old->after.index && now.after.age == old->after.age;
    if (!before->was_undone && !stays && is_same) return;
    // The anchor of the one that was there went away with it.
    BK_SEEN(ACCEPT_UNDONE);
    self->suffix = now;
    if (!is_back || !old->has_anchors) return;
    bk_completion_suffix_end(self);
    self->suffix = *old;
    bk_completion_suffix_put(self, before->suffix);
}

// Takes out the last one, for another one to go in its place. If that is not possible, it stays.
static bk_done accept_last_out(bk_completion *self, accept_before *before) {
    const uint64_t bytes = self->others.bytes;
    const uint64_t content = before->group.content;
    BK_ASSERT(self->editor == before->seen->editor);
    BK_ASSERT(self->editor->document->content == content);
    // If not, the person did it already.
    before->was_undone = self->others.is_on && content != self->others.content;
    bk_done done = accept_undo(self);
    if (done.result != BK_OK) return done;
    if (accept_text_bytes(self) == bytes) {
        if (before->was_undone) bk_editor_group_undone(self->editor, content);
        return done;
    }
    // Another person deleted a letter that the last one had taken out. It does not come back, so
    // what this one takes the place of would be other letters.
    BK_SEEN(OTHER_WITHOUT_LETTERS);
    bk_completion_end(self, false);
    accept_refused(self, before, false);
    self->others.is_on = false;
    done = (bk_done){.result = BK_NOTHING_TO_DO};
    return done;
}

// Its late edits are of the text that it leaves now. If somebody undoes it, they are of nothing.
static void accept_waits(bk_completion *self, uint64_t content_before) {
    bk_document *document = self->editor->document;
    BK_ASSERT(self->late.is_on);
    BK_ASSERT(!self->late.has_undo);
    if (document->content == content_before) return;
    self->late.step = bk_document_step(document, content_before, BK_RECORD_PROPOSAL);
    self->late.has_undo = true;
    bk_document_group_open(document); // They go in this step, also if the text ended a snippet.
}

bk_completion_accepted bk_completion_accept_one(
    bk_completion *self, const bk_completion_accept *accept) {
    bk_document *document = self->editor->document;
    const bk_completion seen = *self;
    accept_before before = {.seen = &seen,
        .suffix = bk_completion_suffix_at(self),
        .group = bk_editor_group_before(self->editor)};
    BK_ASSERT(accept->values != NULL);
    BK_ASSERT(accept->at < self->model.shown_count);
    const uint32_t item = bk_completion_model_item(&self->model, accept->at);
    const bk_completion_item one = self->list.items[item];
    bk_completion_accepted accepted = {.id = one.id, .source = one.source};
    // Nothing would go in, and then nobody picked it nor waits for its late edits.
    if (self->editor->settings.is_read_only) {
        BK_SEEN(ACCEPT_READ_ONLY);
        accepted.done.result = BK_NOTHING_TO_DO;
        return accepted;
    }
    if (one.insert_bytes > self->insert_bytes_max || accept->edits_count > self->edits_max) {
        accepted.done.result = BK_LIMIT_REACHED;
        return accepted;
    }
    self->task = BK_COMPLETION_TASK_NONE;
    const bool is_other_mode = accept->is_instead ? self->others.is_other_mode
                                                  : accept->is_other_mode;
    bk_completion_accept mine = *accept;
    mine.is_other_mode = is_other_mode;
    bk_completion_others others = {.at = accept->at,
        .is_other_mode = is_other_mode,
        .content = document->content,
        .bytes = accept_text_bytes(self),
        .suffix = self->suffix,
        .suffix_place = before.suffix};
    if (accept->is_instead) {
        accepted.done = accept_last_out(self, &before);
        if (accepted.done.result != BK_OK) return accepted;
        others = self->others;
        others.at = accept->at;
    } else {
        bk_document_group_close(document);
        others.is_on = (accept->has_others || accept->is_best) &&
                       accept_next(self, accept->at, true) != accept->at;
    }
    const bk_completion_pick_place place = bk_completion_pick_place_read(self);
    const bool is_joined = accept->is_commit || accept->is_best || accept->is_instead;
    const bool had_stop = self->late.is_on && self->late.has_stop && !self->late.has_typed;
    const bool is_late = accept->is_late && accept->edits == NULL;
    if (is_late) {
        self->late = (bk_completion_late){.item = item, .is_on = true, .has_stop = !is_joined};
    }
    bk_completion_end(self, false);
    if (accept->is_instead) bk_completion_follow(self);
    const uint64_t content_before = document->content;
    bool stays = false;
    accepted.done = accept_run(self, &mine, item, &stays);
    if (!accept_is_in(&accepted.done)) {
        accept_refused(self, &before, stays);
        return accepted;
    }
    others.step = bk_document_step(document, content_before, BK_RECORD_OTHERS);
    if (is_late) accept_waits(self, content_before);
    bk_completion_picks_add(self->picks, &place, &self->list, item);
    if (accept->is_commit && had_stop) {
        bk_document_group_close(document);
        if (!is_late) self->late.has_typed = true;
    }
    if (!is_joined && !is_late) bk_document_group_close(document);
    accept_after(self, accept, &others, one.source == BK_COMPLETION_SOURCE_CHOICES);
    return accepted;
}
