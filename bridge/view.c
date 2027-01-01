// The window of an editor: what is on the screen, and what is under the mouse.
#include "bridge.h"
#include "check.h"
#include "inside.h"

#include <blinky.h>

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTERS 64U        // Whose width is asked in one call to the app.
#define RUNS 16U           // Of one call.
#define TURNS_MAX 1024U    // Of asking for something that is missing.
#define FRAME_LINES 200U   // That a frame colours. `blk_bridge_editor_rest` goes on after it.
#define ORDER_BYTES 10000U // Of a line that is ordered whole. A longer one goes row by row.
#define PIXELS_MAX 65535.0
// A view would have to change a row a million times in each second for 139 years.
#define STAMP_BITS 52U
#define VIEWS_MAX (1U << 11U) // Then the numbers start again. The last bit is for the sign of Java.

// Letters -----------------------------------------------------------------------------------------

bool blk_bridge_widths_given(blk_bridge_view *self, blk_result result, uint32_t *turns) {
    if (result != BLK_NEEDS_WIDTHS || self == NULL) return false;
    if (self->measure == NULL || *turns == TURNS_MAX) return false;
    *turns += 1U;
    blk_letter_width letters[LETTERS];
    uint32_t count = blk_view_widths_missing(self->view, letters, LETTERS);
    if (count > LETTERS) count = LETTERS;
    const bool is_asked = count > 0 && !atomic_load(&self->is_left);
    const bool is_measured = is_asked && self->measure(self->context, letters, count);
    // Nobody will see what was left, maybe just now and by who measures, so any width is good: what
    // an editor was doing ends as if it was not there.
    if (is_asked && !is_measured && !atomic_load(&self->is_left)) return false;
    for (uint32_t index = 0; index < count && !is_measured; index += 1) {
        letters[index].width = BLK_BRIDGE_UNITS;
    }
    return count == 0 || blk_view_widths_set(self->view, letters, count) == BLK_OK;
}

static uint32_t units_of(double pixels) {
    const double units = pixels * BLK_BRIDGE_UNITS + 0.5;
    if (!(units >= 1)) return 1; // Also what is not a number.
    return units < PIXELS_MAX ? (uint32_t)units : (uint32_t)PIXELS_MAX;
}

blk_view_settings blk_bridge_look(uint32_t row_height, double letter_width) {
    blk_view_settings look = {.size = sizeof(look)};
    (void)blk_view_settings_usual(&look);
    look.width = 1;
    look.height = 1;
    look.colour_lines = FRAME_LINES;
    look.row_height = row_height == 0 ? 1U : row_height;
    if (!(letter_width > 0)) {
        look.units = 1;
        look.narrow = 1;
        look.wide = 2;
        look.control = 1;
        look.reveal_left = 0;
        look.reveal_right = 1;
        look.columns_after = 1;
        return look;
    }
    look.units = BLK_BRIDGE_UNITS;
    look.narrow = units_of(letter_width);
    look.wide = 2U * look.narrow;
    look.control = look.narrow;
    return look;
}

void blk_bridge_look_wrap(blk_view_settings *look, uint32_t column) {
    // Monaco leaves two pixels, which here would be columns.
    const bool is_terminal = look->units == 1U;
    const uint32_t width = look->width > 1U ? look->width - 1U : 1U;
    const uint32_t in_pixels = column == 0 ? BLK_WRAP_ON : BLK_WRAP_BOUNDED;
    look->wrap = is_terminal ? BLK_WRAP_COLUMN : in_pixels;
    look->wrap_column = is_terminal && (column == 0 || column > width) ? width : column;
}

// Making it ---------------------------------------------------------------------------------------

// A pair is painted by how deep it is, and the pair of the cursor has a box.
static blk_result brackets_look(blk_view *view) {
    const blk_bracket_looks looks = {.size = sizeof(looks),
        .shows = BLK_BRACKETS_SHOW_ALWAYS,
        .match = {.look = BLK_BRIDGE_LOOK_BRACKET_MATCH, .paint = BLK_PAINT_BACK},
        .look_first = BLK_BRIDGE_LOOK_BRACKET_FIRST,
        .looks_count = BLK_BRIDGE_LOOK_BRACKETS,
        .look_unexpected = BLK_BRIDGE_LOOK_BRACKET_ALONE};
    return blk_view_brackets_set(view, &looks);
}

static blk_view_settings settings_with(
    const blk_bridge_view *self, const blk_view_settings *settings) {
    blk_view_settings own = *settings;
    own.flags &= ~BLK_VIEW_MEASURES_LETTERS;
    if (self->measure != NULL) own.flags |= BLK_VIEW_MEASURES_LETTERS;
    return own;
}

blk_result blk_bridge_view_open(
    blk_bridge_editor *editor, const blk_bridge_view_options *options, blk_bridge_view **view) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(editor->owner));
    blk_bridge_view *self = blk_bridge_new(sizeof(*self));
    if (self == NULL) return BLK_OUT_OF_MEMORY;
    static atomic_uint_fast32_t views;
    self->number = atomic_fetch_add(&views, 1U) % VIEWS_MAX;
    self->owner = editor;
    self->measure = options->measure;
    self->context = options->context;
    const blk_view_settings settings = settings_with(self, options->settings);
    const blk_view_options made = {.size = sizeof(made),
        .allocator = blk_bridge_allocator,
        .editor = editor->editor,
        .settings = &settings,
        .bidi_bytes_max = ORDER_BYTES};
    blk_result result = blk_view_create(&made, &self->view);
    if (result != BLK_OK) {
        blk_bridge_give(self, sizeof(*self));
        return result;
    }
    result = blk_view_decorations_set(self->view, editor->owner->marks);
    if (result == BLK_OK) result = brackets_look(self->view);
    editor->view = self;
    if (result != BLK_OK) {
        blk_bridge_view_destroy(self);
        return result;
    }
    if (editor->is_finding) blk_view_finding_set(self->view, editor->finding);
    self->forget = options->forget; // Of one that does not open, the app has `context` as before.
    atomic_fetch_add(&editor->owner->uses, 1U);
    *view = self;
    return BLK_OK;
}

void blk_bridge_view_destroy(blk_bridge_view *self) {
    blk_view_finding_set(self->view, NULL);
    blk_view_destroy(self->view);
    self->owner->view = NULL;
    blk_bridge_bytes_free(&self->rows);
    if (self->forget != NULL) self->forget(self->context);
    blk_bridge_give(self, sizeof(*self));
}

void blk_bridge_view_close(blk_bridge_view *self) {
    blk_bridge_document *document = self->owner->owner;
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(document));
    blk_bridge_view_destroy(self);
    // The caller has the document too, so this is never the last one.
    blk_bridge_document_use_end(document);
}

void blk_bridge_view_leave(blk_bridge_view *self) {
    blk_bridge_document *document = self->owner->owner;
    atomic_store(&self->is_left, true); // From here on it may be gone.
    atomic_store(&document->has_left, true);
    blk_bridge_document_use_end(document);
}

blk_bridge_editor *blk_bridge_view_editor(const blk_bridge_view *self) {
    return self->owner;
}

blk_view *blk_bridge_view_raw(const blk_bridge_view *self) {
    return self->view;
}

void *blk_bridge_view_context(const blk_bridge_view *self) {
    return self->context;
}

// What is on the screen ---------------------------------------------------------------------------

static blk_result frame_make(blk_bridge_view *self, const blk_frame **frame) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner->owner));
    uint32_t turns = 0;
    bool has_cleared = false;
    for (;;) {
        blk_frame made = {.size = sizeof(made)};
        const blk_result result = blk_view_frame(self->view, &made);
        if (blk_bridge_widths_given(self, result, &turns)) continue;
        if (result != BLK_OK) return result;
        self->frame = made;
        *frame = &self->frame;
        if (made.widths_left_out == 0 || has_cleared) return BLK_OK;
        // There was no room for more: the letters that are not on the screen any more leave theirs.
        blk_view_widths_clear(self->view);
        has_cleared = true;
    }
}

static blk_bridge_row row_known(const blk_frame_row *row) {
    return (blk_bridge_row){.stamp = row->stamp,
        .width_before = row->width_before,
        .line = row->line,
        .row_in_line = row->row_in_line,
        .bytes = row->bytes};
}

blk_result blk_bridge_view_frame(blk_bridge_view *self, const blk_frame **frame) {
    const blk_result result = frame_make(self, frame);
    if (result != BLK_OK) return result;
    const uint32_t count = self->frame.rows_count;
    self->rows.used = 0;
    if (!blk_bridge_bytes_grow(&self->rows, count * sizeof(blk_bridge_row)))
        return BLK_OUT_OF_MEMORY;
    blk_bridge_row *rows = (blk_bridge_row *)(void *)self->rows.items;
    for (uint32_t at = 0; at < count; at += 1) rows[at] = row_known(&self->frame.rows[at]);
    self->rows.used = count * sizeof(blk_bridge_row);
    self->rows_version = blk_bridge_document_info(self->owner->owner).version;
    return BLK_OK;
}

blk_result blk_bridge_view_settings_set(blk_bridge_view *self, const blk_view_settings *settings) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner->owner));
    const blk_view_settings own = settings_with(self, settings);
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_settings_set(self->view, &own);
    } while (blk_bridge_widths_given(self, result, &turns));
    return result;
}

void blk_bridge_view_font_changed(blk_bridge_view *self) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner->owner));
    blk_view_widths_clear(self->view);
}

blk_result blk_bridge_view_info(blk_bridge_view *self, blk_view_info *info) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner->owner));
    uint32_t turns = 0;
    blk_result result;
    do {
        *info = (blk_view_info){.size = sizeof(*info)};
        result = blk_view_info_get(self->view, info);
    } while (blk_bridge_widths_given(self, result, &turns));
    return result;
}

blk_result blk_bridge_view_scroll(blk_bridge_view *self, uint64_t top, uint64_t left) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner->owner));
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_scroll_set(self->view, top, left);
    } while (blk_bridge_widths_given(self, result, &turns));
    return result;
}

blk_result blk_bridge_view_reveal(
    blk_bridge_view *self, uint64_t start, uint64_t end, uint32_t kind) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner->owner);
    blk_range range = {.start = 0};
    blk_result result = blk_bridge_text_range(&text, start, end, &range);
    if (result != BLK_OK) return result;
    uint32_t turns = 0;
    do {
        result = blk_view_reveal(self->view, range.start, range.end, kind, 0);
    } while (blk_bridge_widths_given(self, result, &turns));
    return result;
}

blk_result blk_bridge_view_hit(blk_bridge_view *self, int32_t x, int32_t y, blk_view_hit *hit) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner->owner);
    uint32_t turns = 0;
    blk_result result;
    do {
        *hit = (blk_view_hit){.size = sizeof(*hit)};
        result = blk_view_hit_get(self->view, x, y, hit);
    } while (blk_bridge_widths_given(self, result, &turns));
    return result == BLK_OK ? blk_bridge_text_count(&text, hit->place, &hit->place) : result;
}

blk_result blk_bridge_view_box(blk_bridge_view *self, uint64_t place, blk_view_box *box) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner->owner);
    uint64_t byte = 0;
    blk_result result = blk_bridge_text_byte(&text, place, &byte);
    if (result != BLK_OK) return result;
    uint32_t turns = 0;
    do {
        *box = (blk_view_box){.size = sizeof(*box)};
        result = blk_view_box_get(self->view, byte, 0, box);
    } while (blk_bridge_widths_given(self, result, &turns));
    return result;
}

// Rows --------------------------------------------------------------------------------------------

uint64_t blk_bridge_row_stamp(const blk_bridge_view *self, const blk_frame_row *row) {
    BLK_BRIDGE_CHECK(row->stamp >> STAMP_BITS == 0);
    return self->number << STAMP_BITS | row->stamp;
}

static bool has_same_letters(const blk_bridge_row *one, const blk_bridge_row *other) {
    return one->line == other->line && one->row_in_line == other->row_in_line &&
           one->bytes == other->bytes && one->width_before == other->width_before;
}

// The row of the last frame of the app with that number, if the text is still the one of then.
static const blk_bridge_row *row_given(const blk_bridge_view *self, uint64_t stamp) {
    const blk_bridge_row *rows = (const blk_bridge_row *)(const void *)self->rows.items;
    const uint64_t count = self->rows.used / sizeof(blk_bridge_row);
    if (blk_bridge_document_info(self->owner->owner).version != self->rows_version) return NULL;
    for (uint64_t index = 0; index < count; index += 1) {
        if (rows[index].stamp == stamp) return &rows[index];
    }
    return NULL;
}

// Where a row that the app has is now. Another frame costs little if nothing changed, and it says
// if the row is still there.
static blk_result row_find(blk_bridge_view *self, uint64_t number, uint32_t *row) {
    const blk_frame *frame = NULL;
    if (number >> STAMP_BITS != self->number) return BLK_BRIDGE_STALE;
    const uint64_t stamp = number & ((UINT64_C(1) << STAMP_BITS) - 1U);
    const blk_result result = frame_make(self, &frame);
    if (result != BLK_OK) return result;
    const blk_bridge_row *given = row_given(self, stamp);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        const blk_bridge_row now = row_known(&frame->rows[index]);
        if (now.stamp != stamp && (given == NULL || !has_same_letters(given, &now))) continue;
        *row = frame->rows[index].row;
        return BLK_OK;
    }
    return BLK_BRIDGE_STALE;
}

// Adds the letters of a row of now.
static blk_result letters_add(blk_bridge_view *self, uint32_t row, blk_bridge_bytes *letters) {
    uint32_t turns = 0;
    uint32_t room = LETTERS;
    uint32_t count = 0;
    for (;;) {
        if (!blk_bridge_bytes_grow(letters, room * sizeof(blk_row_letter))) {
            return BLK_OUT_OF_MEMORY;
        }
        blk_row_letter *found = (blk_row_letter *)(void *)&letters->items[letters->used];
        const blk_result result = blk_view_letters(self->view, row, 0, found, room, &count);
        if (blk_bridge_widths_given(self, result, &turns)) continue;
        if (result != BLK_OK) return result;
        if (count <= room) break;
        room = count;
    }
    letters->used += count * sizeof(blk_row_letter);
    return BLK_OK;
}

// Whether the letter of a byte of a row goes from right to left.
static blk_result goes_left(blk_bridge_view *self, uint32_t row, uint32_t byte, bool *is_left) {
    blk_row_run runs[RUNS];
    uint32_t turns = 0;
    uint32_t first = 0;
    uint32_t count = 0;
    *is_left = false;
    for (;;) {
        const blk_result result = blk_view_runs(self->view, row, first, runs, RUNS, &count);
        if (blk_bridge_widths_given(self, result, &turns)) continue;
        if (result != BLK_OK) return result;
        for (uint32_t at = 0; at < RUNS && first + at < count; at += 1) {
            if (byte < runs[at].range.start || byte >= runs[at].range.end) continue;
            *is_left = runs[at].level % 2U != 0;
            return BLK_OK;
        }
        first += RUNS;
        if (first >= count) return BLK_OK;
    }
}

blk_result blk_bridge_row_letters(
    blk_bridge_view *self, uint64_t stamp, blk_bridge_bytes *letters) {
    uint32_t row = 0;
    const blk_result result = row_find(self, stamp, &row);
    return result == BLK_OK ? letters_add(self, row, letters) : result;
}

// Where a cursor goes between two letters of a row, of which one may not be there. If they go to
// two sides there are two places, and it is the one at the left.
static blk_result between_letters(blk_bridge_view *self, uint32_t row, const blk_row_letter *before,
    const blk_row_letter *after, uint64_t *left) {
    bool is_before_left = false;
    bool is_after_left = false;
    blk_result result = BLK_OK;
    if (before != NULL) result = goes_left(self, row, before->range.start, &is_before_left);
    if (result == BLK_OK && after != NULL) {
        result = goes_left(self, row, after->range.start, &is_after_left);
    }
    if (result != BLK_OK) return result;
    const uint64_t end = before == NULL ? 0 : (is_before_left ? before->left : before->right);
    const uint64_t start = after == NULL ? end : (is_after_left ? after->right : after->left);
    const bool has_two = before != NULL && is_before_left != is_after_left;
    *left = has_two && end < start ? end : start;
    return BLK_OK;
}

blk_result blk_bridge_row_left(
    blk_bridge_view *self, uint64_t stamp, uint32_t byte, uint64_t *left) {
    blk_bridge_bytes letters = {.used = 0};
    uint32_t row = 0;
    blk_result result = row_find(self, stamp, &row);
    if (result == BLK_OK) result = letters_add(self, row, &letters);
    const blk_row_letter *found = (const blk_row_letter *)(const void *)letters.items;
    const uint64_t count = letters.used / sizeof(blk_row_letter);
    uint64_t index = 0;
    while (index < count && found[index].range.end <= byte) index += 1;
    if (result == BLK_OK) {
        result = between_letters(self, row, index > 0 ? &found[index - 1U] : NULL,
            index < count ? &found[index] : NULL, left);
    }
    blk_bridge_bytes_free(&letters);
    return result;
}
