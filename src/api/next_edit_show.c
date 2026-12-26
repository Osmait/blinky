// The part of `blinky.h` that says what to paint for an edit that a source suggests, over the view
// of its editor. `src/features/edit_look.h` has the ways, and `src/features/edit_boxes.h` the
// boxes.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/next_edit.h"
#include "api/objects.h"
#include "api/view.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/units.h"
#include "edit/editor.h"
#include "edit/rows.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "features/edit_boxes.h"
#include "features/edit_colours.h"
#include "features/edit_life.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_measure.h"
#include "features/edit_piece.h"
#include "features/far_boxes.h"
#include "rules/grammar.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/scroll.h"
#include "view/showing.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SHOW_ALL                                                                                   \
    (BLK_SHOW_KEEPS_ROWS | BLK_SHOW_KEEPS_LETTERS | BLK_SHOW_NOT_BESIDE | BLK_SHOW_MARKS |         \
        BLK_SHOW_NOT_FAR)
// The ones that decide the way.
#define SHOW_WAYS (BLK_SHOW_KEEPS_ROWS | BLK_SHOW_KEEPS_LETTERS | BLK_SHOW_NOT_BESIDE)

_Static_assert((uint32_t)BK_EDIT_LOOK_INSERTION + 1U == BLK_WAY_INSERTION, "in the same order");
_Static_assert((uint32_t)BK_EDIT_LOOK_BESIDE + 1U == BLK_WAY_BESIDE, "in the same order");
_Static_assert((uint32_t)BK_EDIT_LOOK_MARK + 1U == BLK_WAY_MARK, "in the same order");
_Static_assert((uint32_t)BK_EDIT_LOOK_LABEL + 1U == BLK_WAY_LABEL, "in the same order");
_Static_assert((uint32_t)BK_EDIT_BOX_OLD == BLK_BOX_OLD, "in the same order");
_Static_assert((uint32_t)BK_EDIT_BOX_TEXT == BLK_BOX_TEXT, "in the same order");
_Static_assert((uint32_t)BK_EDIT_BOX_FAR == BLK_BOX_FAR, "in the same order");
_Static_assert((uint32_t)BK_EDIT_BOX_TEXT_FROM_RIGHT == BLK_BOX_TEXT_FROM_RIGHT, "the same");
_Static_assert((uint32_t)BK_EDIT_BOX_ARROW_FROM_RIGHT == BLK_BOX_ARROW_FROM_RIGHT, "the same");

// What a call of `blk_next_edit_show` goes on with.
typedef struct next_showing {
    api_next_edit *owner;
    api_next_show *show;
    blk_view *view;
    api_view *inside;
    uint32_t flags;
    bk_reader reader;
    api_next_target target;
    bk_edit_measure measure;
    bk_edit_screen screen;
    bk_edit_look_question edit;
    bk_edit_boxes_question question;
    bool has_lines; // The new lines are there.
    bool is_jumped;
    uint32_t side; // BLK_SIDE_...
} next_showing;

static bool made_is_same(const api_next_made *made, uint64_t version, uint32_t times) {
    BK_ASSERT(made->times <= times);
    BK_ASSERT(made->version <= version);
    return made->times == times && made->version == version;
}

// The lines that change, if they are of another text or edit.
static bool show_lines(const api_next_edit *self, const bk_reader *reader, uint64_t version) {
    api_next_show *show = self->show;
    BK_ASSERT(self->life.is_there);
    BK_ASSERT(show != NULL);
    if (self->inside.count == 0) return false;
    if (!made_is_same(&show->lines_made, version, self->times)) {
        const bool fits = bk_edit_lines_set(
            &show->lines, reader, self->inside.pieces, self->inside.count);
        show->lines_made = (api_next_made){
            .version = version, .times = self->times, .is_done = fits};
        show->colours_made.is_done = false;
    }
    BK_ASSERT(show->lines_made.times > 0);
    return show->lines_made.is_done;
}

// Their colours, if the ones of the document are known up to there.
static void show_colours(
    const api_next_edit *self, const bk_editor *editor, const bk_reader *reader) {
    api_next_show *show = self->show;
    BK_ASSERT(show->lines_made.is_done);
    BK_ASSERT(show->lines_made.version == editor->document->version);
    const bool has_colours = editor->tokens.source == BK_TOKENS_COLOURS;
    if (!has_colours) {
        show->colours.lines = 0;
        show->colours_made.is_done = false;
        return;
    }
    bk_colours *colours = editor->tokens.colours;
    // `copy` is free: only setting an edit needs it.
    const bk_edit_before before = {.colours = colours,
        .reader = reader,
        .line = show->lines.first,
        .room = self->copy,
        .room_bytes = self->inside.limits.text_bytes};
    uint32_t state = 0;
    const bool is_known = bk_edit_colours_before(&before, &state);
    const bool is_same = show->colours_epoch == colours->epoch && show->colours_state == state;
    if (show->colours_made.is_done && is_known && is_same) return;
    show->colours.lines = 0;
    show->colours_made.is_done = is_known &&
                                 bk_edit_colours_set(&show->colours, colours, &show->lines, state);
    show->colours_epoch = colours->epoch;
    show->colours_state = state;
}

static bool cursor_is_covered(const bk_editor *editor, bk_edit_span lines) {
    BK_ASSERT(lines.start <= lines.end);
    BK_ASSERT(editor->cursors.count > 0);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const uint32_t line = editor->cursors.cursors[index].place.line.at;
        if (line >= lines.start && line < lines.end) return true;
    }
    return false;
}

// `_determineView`, for one that was not shown before.
static bk_edit_look look_choose(next_showing *self) {
    bk_edit_look_question *edit = &self->edit;
    BK_ASSERT(self->has_lines);
    edit->goes_beside = (self->flags & BLK_SHOW_NOT_BESIDE) == 0;
    bk_edit_look look = bk_edit_look_of(edit);
    if (look == BK_EDIT_LOOK_BESIDE && edit->goes_beside) {
        edit->goes_beside = bk_edit_boxes_fit(&self->measure, &self->question);
        look = bk_edit_look_of(edit);
    }
    BK_ASSERT(look <= BK_EDIT_LOOK_BESIDE);
    if (edit->shift == BK_EDIT_SHIFT_ALWAYS) return look;
    const bk_edit_span covers = bk_edit_look_covers(look, edit->lines);
    return cursor_is_covered(self->inside->editor, covers) ? BK_EDIT_LOOK_BESIDE : look;
}

// The one that it had, or another one.
static bk_edit_look look_keep(next_showing *self) {
    api_next_show *show = self->show;
    const uint32_t flags = self->flags & SHOW_WAYS;
    const uint32_t width = self->screen.width;
    BK_ASSERT(show->look <= BK_EDIT_LOOK_BESIDE);
    const bool had_width = show->look == BK_EDIT_LOOK_BESIDE || show->look == BK_EDIT_LOOK_LINES;
    const bool is_same = show->look_made.is_done && show->look_made.times == self->owner->times &&
                         show->look_flags == flags;
    const bool holds = is_same && (!had_width || show->look_width == width);
    if (holds && bk_edit_look_holds(show->look, &self->edit)) return show->look;
    show->look = look_choose(self);
    show->look_flags = flags;
    show->look_width = width;
    show->look_made = (api_next_made){.times = self->owner->times, .is_done = true};
    BK_ASSERT(show->look <= BK_EDIT_LOOK_BESIDE);
    return show->look;
}

// Which way it is, and its boxes in their place.
static bk_edit_look show_edit(next_showing *self, bool is_mark) {
    api_next_show *show = self->show;
    const uint32_t flags = self->owner->flags;
    BK_ASSERT(show->boxes.count == 0);
    if ((flags & BLK_OFFER_PLACE) != 0) {
        bk_edit_boxes_spot(
            &show->boxes, &self->measure, self->target.start, BK_EDIT_BOX_PLACE, false);
        return BK_EDIT_LOOK_PLACE;
    }
    if ((flags & BLK_OFFER_LABEL) != 0 && !self->is_jumped) {
        bk_edit_boxes_spot(
            &show->boxes, &self->measure, self->target.start, BK_EDIT_BOX_PLACE, false);
        return BK_EDIT_LOOK_LABEL;
    }
    BK_ASSERT(self->owner->inside.count > 0);
    if (is_mark || !self->has_lines) {
        bk_edit_boxes_spot(&show->boxes, &self->measure, self->owner->inside.pieces[0].edit.start,
            BK_EDIT_BOX_MARK, false);
        return BK_EDIT_LOOK_MARK;
    }
    self->question.look = look_keep(self);
    bk_edit_boxes_make(&show->boxes, &self->measure, &self->question);
    return self->question.look;
}

// Where it is, if some of it is not on the screen.
static uint32_t show_side(const next_showing *self) {
    const uint32_t line = self->target.line_first;
    BK_ASSERT(line <= self->target.line_last);
    if (bk_api_next_is_seen(self->view, &self->target)) return BLK_SIDE_SEEN;
    bk_projection *projection = &self->inside->projection;
    const bk_scroll_window window = bk_scroll_window_get(&self->inside->scroll);
    const uint32_t first = bk_projection_row(projection, window.first_whole).line;
    BK_ASSERT(window.first_whole <= window.last_whole);
    if (bk_projection_is_seen(projection, (bk_line){line})) {
        const uint32_t row =
            bk_projection_place_of(projection, self->target.start, BK_AFFINITY_NONE).row;
        return row < window.first_whole ? BLK_SIDE_ABOVE : BLK_SIDE_BELOW;
    }
    return line <= first ? BLK_SIDE_ABOVE : BLK_SIDE_BELOW;
}

// The small window beside the line where the cursor was, while that line is seen.
static void show_far(next_showing *self) {
    api_next_show *show = self->show;
    const bk_editor *editor = self->inside->editor;
    const uint64_t version = editor->document->version;
    BK_ASSERT(self->side != BLK_SIDE_SEEN);
    if (!show->far_made.is_done || !made_is_same(&show->far_made, version, self->owner->times)) {
        show->far_line = editor->cursors.cursors[0].place.line.at;
        show->far_made = (api_next_made){
            .version = version, .times = self->owner->times, .is_done = true};
    }
    const bool is_place = (self->owner->flags & BLK_OFFER_PLACE) != 0;
    if (!is_place && !self->has_lines) return;
    const bk_line line = {show->far_line};
    if (!bk_projection_is_seen(&self->inside->projection, line)) return;
    const bk_edit_rows rows = bk_edit_measure_line(&self->measure, line.at);
    BK_ASSERT(rows.top < rows.bottom);
    const uint64_t bottom = self->screen.top + self->screen.height;
    if (rows.top < self->screen.top || rows.top + rows.height > bottom) return;
    const bk_far_boxes_question far = {.edit = &self->question,
        .line = line.at,
        .place = self->target.start,
        .is_place = is_place};
    (void)bk_far_boxes_make(&show->boxes, &self->measure, &far);
}

static bk_edit_screen show_screen(api_view *view) {
    const blk_view_settings *settings = &view->settings;
    const uint32_t bar = settings->bar_width;
    BK_ASSERT(settings->height > 0);
    BK_ASSERT(settings->narrow > 0);
    return (bk_edit_screen){.top = bk_scroll_top(&view->scroll),
        .height = settings->height,
        .left = bk_scroll_left(&view->scroll),
        .width = settings->width > bar ? settings->width - bar : 0,
        .width_all = settings->width};
}

static bk_edit_shift shift_of(uint32_t flags) {
    BK_ASSERT((flags & ~SHOW_ALL) == 0);
    if ((flags & BLK_SHOW_KEEPS_LETTERS) != 0) return BK_EDIT_SHIFT_NEVER;
    return (flags & BLK_SHOW_KEEPS_ROWS) != 0 ? BK_EDIT_SHIFT_ASIDE : BK_EDIT_SHIFT_ALWAYS;
}

static blk_next_edit_shown shown_of(next_showing *self, bk_edit_look look) {
    api_next_show *show = self->show;
    bk_edit_boxes *boxes = &show->boxes;
    BK_ASSERT(boxes->count <= boxes->max);
    for (uint32_t index = 0; index < boxes->count && self->has_lines; index += 1) {
        bk_edit_box *box = &boxes->boxes[index];
        const bool is_new = box->kind == BLK_BOX_TEXT || box->kind == BLK_BOX_TEXT_FROM_RIGHT;
        if (!is_new || box->text_bytes == 0) continue;
        const bk_edit_span found = bk_edit_colours_get(
            &show->colours, &show->lines, box->text, box->text + box->text_bytes);
        box->colours_first = found.start;
        box->colours_count = found.end - found.start;
    }
    const uint32_t way = (uint32_t)look + 1U;
    BK_ASSERT(way <= BLK_WAY_LABEL);
    return (blk_next_edit_shown){.way = way,
        .room_place = boxes->room.place.at,
        .boxes = boxes->boxes,
        .text = show->lines.text,
        .colours = show->colours.colours,
        .boxes_count = boxes->count,
        .left_out = boxes->left_out,
        .room_line = boxes->room.line,
        .room_height = boxes->room.height,
        .room_width = boxes->room.width,
        .line = self->target.line_first,
        .side = self->side,
        .is_first = bk_edit_life_show(&self->owner->life, way) ? 1U : 0U};
}

// All of it, with the view as it is. False if some width is missing.
static bool show_run(next_showing *self, bool is_mark, bk_edit_look *look) {
    bk_projection *projection = &self->inside->projection;
    BK_ASSERT(self->measure.projection == projection);
    BK_ASSERT(self->question.edit == &self->edit);
    // Each row that is measured may move the ones that were before.
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        bk_edit_boxes_clear(&self->show->boxes);
        self->screen = show_screen(self->inside);
        self->measure.order = bk_api_view_order(self->inside);
        *look = show_edit(self, is_mark);
        self->side = show_side(self);
        const bool goes_far = (self->flags & BLK_SHOW_NOT_FAR) == 0 && !self->is_jumped;
        if (self->side != BLK_SIDE_SEEN && goes_far) show_far(self);
    }
    return !self->measure.is_rough && !bk_projection_is_rough(projection);
}

// Another name for something is in one line, whatever its source says.
static bool offer_is_rename(const api_next_edit *self, const bk_reader *reader) {
    if ((self->flags & BLK_OFFER_RENAME) == 0) return false;
    BK_ASSERT(self->inside.count <= self->inside.limits.pieces);
    for (uint32_t index = 0; index < self->inside.count; index += 1) {
        const bk_edit_piece *piece = &self->inside.pieces[index];
        const uint32_t first = bk_reader_place(reader, piece->edit.start).of[BK_SUM_BREAKS];
        const uint32_t last = bk_reader_place(reader, piece->edit.end).of[BK_SUM_BREAKS];
        BK_ASSERT(first <= last);
        if (first < last || bk_api_next_has_break(piece)) return false;
    }
    return true;
}

// Everything that it goes on with, but what depends on the screen.
static void showing_open(next_showing *self) {
    const api_next_edit *owner = self->owner;
    api_view *view = self->inside;
    const bk_editor *editor = view->editor;
    BK_ASSERT(owner->life.is_there);
    BK_ASSERT(editor->version == editor->document->version);
    self->show = owner->show;
    self->is_jumped = owner->life.is_jumped;
    self->reader = bk_document_reader(editor->document);
    self->target = bk_api_next_target(owner, &self->reader);
    self->has_lines = show_lines(owner, &self->reader, editor->document->version);
    if (self->has_lines) show_colours(owner, editor, &self->reader);
    self->measure = (bk_edit_measure){.projection = &view->projection,
        .row_text = view->row_text,
        .row_bytes_max = view->row_bytes_max,
        .units = view->settings.units,
        .space_top = view->settings.space_top};
    const uint64_t cursor = bk_spot_byte(&self->reader, editor->cursors.cursors[0].place);
    self->edit = (bk_edit_look_question){.reader = &self->reader,
        .pieces = owner->inside.pieces,
        .lines = &self->show->lines,
        .count = owner->inside.count,
        .cursor = {(uint32_t)cursor},
        .shift = shift_of(self->flags),
        .is_rename = offer_is_rename(owner, &self->reader)};
    self->question = (bk_edit_boxes_question){.edit = &self->edit,
        .screen = &self->screen,
        .narrow = bk_pixels_of(view->settings.narrow, view->settings.units),
        .tab = editor->settings.tab_size,
        .colours = &self->show->colours};
}

blk_result blk_next_edit_show(
    blk_next_edit *next_edit, uint32_t flags, blk_next_edit_shown *shown) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    BK_ASSERT(shown != NULL);
    const blk_result known = bk_app_next_edit_shown_fits(shown);
    if (known != BLK_OK) return known;
    if ((flags & ~SHOW_ALL) != 0) return BLK_UNSUPPORTED;
    blk_view *view = bk_api_editor_view(self->editor);
    if (self->show == NULL || view == NULL) return BLK_UNSUPPORTED;
    if (!self->life.is_there) {
        const blk_next_edit_shown none = {.way = BLK_WAY_HIDDEN, .room_line = BK_INDEX_NONE};
        bk_app_next_edit_shown_write(shown, &none);
        return BLK_OK;
    }
    api_view *inside = bk_api_view(view);
    BK_ASSERT(self->show->boxes.max > 0);
    if (!bk_api_view_settle(inside)) return BLK_NEEDS_WIDTHS;
    self->wants_mark = (flags & BLK_SHOW_MARKS) != 0;
    const bk_edit_key_question key = bk_api_next_key(self);
    bk_edit_life_look(&self->life, &key);
    const bool is_mark = bk_edit_life_is_mark(&self->life, &key);
    next_showing showing = {.owner = self, .view = view, .inside = inside, .flags = flags};
    showing_open(&showing);
    bk_edit_look look = BK_EDIT_LOOK_MARK;
    if (!show_run(&showing, is_mark, &look)) return BLK_NEEDS_WIDTHS;
    const blk_next_edit_shown own = shown_of(&showing, look);
    bk_app_next_edit_shown_write(shown, &own);
    return BLK_OK;
}
