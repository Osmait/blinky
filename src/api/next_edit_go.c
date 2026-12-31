// The part of `blinky.h` about what a person does with an edit that a source suggests: Tab, Escape,
// and what its source is told. `src/features/edit_life.h` has the rules.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/next_edit.h"
#include "api/objects.h"
#include "api/view.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/counted.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/reveals.h"
#include "edit/spots.h"
#include "features/edit_boxes.h"
#include "features/edit_life.h"
#include "features/edit_piece.h"
#include "features/next_edit.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/scroll.h"
#include "view/vertical.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

api_next_target bk_api_next_target(const api_next_edit *self, const bk_reader *reader) {
    api_next_target target = {.start = self->place, .end = self->place};
    BK_ASSERT(self->life.is_there);
    BK_ASSERT(self->place.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if ((self->flags & (BLK_OFFER_PLACE | BLK_OFFER_LABEL)) == 0) {
        const bk_next_edit *inside = &self->inside;
        BK_ASSERT(inside->count > 0);
        target.start = inside->pieces[0].edit.start;
        target.end = inside->pieces[inside->count - 1U].edit.end;
    }
    target.line_first = bk_reader_place(reader, target.start).of[BK_SUM_BREAKS];
    target.line_last = bk_reader_place(reader, target.end).of[BK_SUM_BREAKS];
    return target;
}

bk_edit_screen bk_api_next_screen(blk_view *view) {
    api_view *inside = bk_api_view(view);
    const blk_view_settings *settings = &inside->settings;
    const uint32_t bar = settings->bar_width;
    BK_ASSERT(settings->narrow > 0);
    BK_ASSERT(settings->row_height > 0);
    return (bk_edit_screen){.top = bk_scroll_top(&inside->scroll),
        .height = settings->height,
        .left = bk_scroll_left(&inside->scroll),
        .width = settings->width > bar ? settings->width - bar : 0,
        .width_all = settings->width};
}

bool bk_api_next_is_seen(blk_view *view, const api_next_target *target) {
    api_view *inside = bk_api_view(view);
    bk_projection *projection = &inside->projection;
    BK_ASSERT(target->start.at <= target->end.at);
    BK_ASSERT(target->line_first <= target->line_last);
    if (!bk_projection_is_seen(projection, (bk_line){target->line_first})) return false;
    if (!bk_projection_is_seen(projection, (bk_line){target->line_last})) return false;
    const uint32_t space = inside->settings.space_top;
    const bk_vertical_asked start = {.place = target->start};
    const bk_vertical_asked end = {.place = target->end};
    bool is_seen = false;
    // Each of them may count lines that were a guess, and then the rows of the others are of
    // nothing: it asks by their places again.
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        bk_box top = {.height = 0};
        bk_box bottom = {.height = 0};
        const uint32_t first = bk_vertical_place(projection, &start, &top).row;
        const uint32_t last = bk_vertical_place(projection, &end, &bottom).row;
        // By pixels: the rows of the window are not on the screen if a zone takes all of it.
        const bk_edit_screen screen = bk_api_next_screen(view);
        is_seen = first == last ? bk_edit_screen_has_row(&screen, top.top + space, top.height)
                                : bk_edit_screen_has_all(
                                      &screen, top.top + space, bottom.top + bottom.height + space);
    }
    return is_seen;
}

bool bk_api_next_is_seen_now(const api_next_edit *self) {
    blk_view *view = bk_api_editor_view(self->editor);
    BK_ASSERT(self->life.is_there);
    BK_ASSERT(self->editor != NULL);
    if (view == NULL) return false;
    api_view *inside = bk_api_view(view);
    if (inside->scroll.seen_changes != inside->projection.spans.changes) BK_SEEN(NEXT_EDIT_GUESSED);
    if (!bk_api_view_settle(inside)) return false;
    const bk_reader reader = bk_document_reader(bk_api_editor(self->editor)->document);
    const api_next_target target = bk_api_next_target(self, &reader);
    return bk_api_next_is_seen(view, &target);
}

// Whether all of its lines are in folds, and the cursor is not in any of them.
static bool target_is_hidden(
    const api_next_edit *self, const api_next_target *target, uint32_t line) {
    blk_view *view = bk_api_editor_view(self->editor);
    BK_ASSERT(target->line_first <= target->line_last);
    if (view == NULL || (line >= target->line_first && line <= target->line_last)) return false;
    const bk_projection *projection = bk_api_view_projection(view);
    BK_ASSERT(projection != NULL);
    return bk_projection_line_seen(projection, target->line_first, false) > target->line_last;
}

// `_tabShouldIndent`: Tab is for the text in a line without any, and with a selection of all the
// letters of a line, or of several lines.
static bool selection_indents(const bk_moves *moves, const bk_selection *selection) {
    const bk_spot first = bk_selection_first(selection);
    const bk_spot last = bk_selection_last(selection);
    const uint32_t bytes = bk_moves_line_bytes(moves, first.line);
    BK_ASSERT(first.line.at <= last.line.at);
    if (first.line.at != last.line.at) return true;
    if (first.column == last.column) return bytes == 0;
    const uint32_t text = bk_moves_first_text(moves, first.line);
    BK_ASSERT(last.column <= bytes);
    if (text == UINT32_MAX) return last.column == bytes;
    return first.column <= text && last.column >= bk_moves_last_text(moves, first.line);
}

// Whether any selection indents. In the order of the text, so that the blanks of a line are read
// once however many selections it has.
static bool editor_indents(bk_editor *editor, const bk_reader *reader) {
    bk_cursors *cursors = &editor->cursors;
    bk_counted_lines counted = {.last = {0}};
    const bk_moves moves = {
        .reader = reader, .tab_size = editor->settings.tab_size, .counted = &counted};
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(moves.rows == NULL);
    bk_cursors_order(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(
            &cursors->cursors[cursors->order[index]]);
        if (selection_indents(&moves, &selection)) return true;
    }
    return false;
}

bk_edit_key_question bk_api_next_key(const api_next_edit *self) {
    bk_editor *editor = bk_api_editor(self->editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const api_next_target target = bk_api_next_target(self, &reader);
    const uint32_t line = editor->cursors.cursors[0].place.line.at;
    BK_ASSERT(editor->version == editor->document->version);
    BK_ASSERT(editor->cursors.count > 0);
    const bool is_hidden = target_is_hidden(self, &target, line);
    const bool is_near = line + 1U >= target.line_first && line <= target.line_last + 1U;
    return (bk_edit_key_question){.version = editor->document->version,
        .is_indenting = editor_indents(editor, &reader),
        .is_place = (self->flags & BLK_OFFER_PLACE) != 0,
        .has_label = (self->flags & BLK_OFFER_LABEL) != 0,
        .wants_mark = self->wants_mark,
        .is_touched = self->inside.version_typed != editor->document->version,
        .is_hidden = is_hidden,
        .is_near = is_near && !is_hidden,
        .is_in_its_line = line == target.line_first};
}

uint32_t blk_next_edit_key(blk_next_edit *next_edit) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    _Static_assert((uint32_t)BK_EDIT_KEY_NONE == BLK_KEY_NONE, "the same numbers");
    _Static_assert((uint32_t)BK_EDIT_KEY_JUMP == BLK_KEY_JUMP, "the same numbers");
    _Static_assert((uint32_t)BK_EDIT_KEY_ACCEPT == BLK_KEY_ACCEPT, "the same numbers");
    if (!self->life.is_there) return BLK_KEY_NONE;
    bk_editor_follow(bk_api_editor(self->editor));
    const bk_edit_key_question question = bk_api_next_key(self);
    const bk_edit_key key = bk_edit_life_key(&self->life, &question);
    BK_ASSERT(key <= BK_EDIT_KEY_ACCEPT);
    BK_ASSERT(self->life.is_there);
    return (uint32_t)key;
}

bool bk_api_next_has_break(const bk_edit_piece *piece) {
    const bk_name text = piece->edit.text;
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(piece->edit.start.at <= piece->edit.end.at);
    for (uint32_t at = 0; at < text.size; at += 1) {
        if (text.text[at] == '\n') return true;
    }
    return false;
}

// Whether what changes is more than a part of a line.
static bool jump_has_lines(const api_next_edit *self, const api_next_target *target) {
    BK_ASSERT(target->line_first <= target->line_last);
    if ((self->flags & (BLK_OFFER_PLACE | BLK_OFFER_LABEL)) != 0) return false;
    BK_ASSERT(self->inside.count > 0);
    bool has_lines = target->line_first < target->line_last;
    for (uint32_t index = 0; index < self->inside.count && !has_lines; index += 1) {
        has_lines = bk_api_next_has_break(&self->inside.pieces[index]);
    }
    return has_lines;
}

// The person is at the label, which is not told any more: from here on it is as any other edit, and
// one more Tab is enough if all of it is on the screen.
static void jump_leave_label(api_next_edit *self, uint64_t version) {
    BK_ASSERT((self->flags & BLK_OFFER_LABEL) != 0);
    BK_ASSERT(self->inside.count > 0);
    self->flags &= ~BLK_OFFER_LABEL;
    self->place = (bk_byte){0};
    self->is_past_label = true;
    if (self->show != NULL) self->show->far_made.is_done = false; // The cursor is in another line.
    bk_edit_life_flow(&self->life, version);
    self->life.was_seen = bk_api_next_is_seen_now(self);
}

// What is seen after it: the place, or the lines around what changes if there are several.
static bk_selection jump_range(
    const api_next_edit *self, const bk_reader *reader, const api_next_target *target) {
    const uint32_t end = bk_reader_end(reader).of[BK_SUM_BREAKS];
    const uint32_t before = target->line_first > 0 ? target->line_first - 1U : 0;
    const uint32_t after = target->line_last < end ? target->line_last + 1U : end;
    const bool has_lines = jump_has_lines(self, target);
    const bk_spot start = bk_spot_at(reader, target->start.at);
    BK_ASSERT(before <= after);
    BK_ASSERT(target->line_last <= end);
    return (bk_selection){.anchor = has_lines ? (bk_spot){.line = {before}} : start,
        .place = has_lines ? (bk_spot){.line = {after}} : start};
}

blk_result blk_next_edit_jump(blk_next_edit *next_edit) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    bk_editor *editor = bk_api_editor(self->editor);
    BK_ASSERT(editor->cursors.count > 0);
    if (editor->is_in_sequence) return BLK_BUSY;
    if (!self->life.is_there) return BLK_NOTHING_TO_DO;
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const api_next_target target = bk_api_next_target(self, &reader);
    const bk_spot start = bk_spot_at(&reader, target.start.at);
    const bk_selection selection = {.anchor = start, .place = start};
    bk_done done = bk_editor_select(editor, &selection, 1);
    BK_ASSERT(done.result != BK_BUSY);
    done.reveal = (bk_reveal){.what = BK_REVEAL_RANGE, .range = jump_range(self, &reader, &target)};
    blk_view *view = bk_api_editor_view(self->editor);
    if (view != NULL) {
        const bk_scroll_state before = bk_api_view_before(view);
        bk_api_view_after(view, &before, &done);
    }
    if ((self->flags & BLK_OFFER_PLACE) != 0) {
        bk_edit_life_end(&self->life, BK_EDIT_ACCEPTED, false);
    } else if ((self->flags & BLK_OFFER_LABEL) != 0) {
        jump_leave_label(self, editor->document->version);
    } else {
        self->life.is_jumped = true;
    }
    bk_api_editor_did(self->editor, &done, false);
    return BLK_OK;
}

blk_result blk_next_edit_reject(blk_next_edit *next_edit) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    if (!self->life.is_there) return BLK_NOTHING_TO_DO;
    bk_edit_life_end(&self->life, BK_EDIT_REJECTED, false);
    bk_next_edit_clear(&self->inside);
    BK_ASSERT(!self->life.is_there);
    BK_ASSERT(self->inside.count == 0);
    return BLK_OK;
}

blk_result blk_next_edit_end_get(blk_next_edit *next_edit, blk_next_edit_end *end) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    BK_ASSERT(end != NULL);
    _Static_assert((uint32_t)BK_EDIT_IGNORED == BLK_END_IGNORED, "the same numbers");
    _Static_assert((uint32_t)BK_EDIT_ACCEPTED == BLK_END_ACCEPTED, "the same numbers");
    _Static_assert((uint32_t)BK_EDIT_REJECTED == BLK_END_REJECTED, "the same numbers");
    const blk_result known = bk_app_next_edit_end_fits(end);
    if (known != BLK_OK) return known;
    bk_edit_end told = {.id = 0};
    if (!bk_edit_life_told(&self->life, &told)) return BLK_NOTHING_TO_DO;
    const blk_next_edit_end own = {.id = told.id,
        .ending = (uint32_t)told.ending,
        .way = told.was_shown ? told.look : BLK_WAY_HIDDEN,
        .is_typed_over = told.was_typed_over ? 1U : 0U,
        .next = told.next,
        .lost = told.lost};
    BK_ASSERT(!told.was_shown || told.look != BLK_WAY_HIDDEN);
    bk_app_next_edit_end_write(end, &own);
    return BLK_OK;
}
