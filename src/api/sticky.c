// The part of `blinky.h` about the lines that stay at the top of a view. `src/view/sticky.h` says
// which ones, and `src/view/frame.h` paints them as any other row.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "api/view.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/users.h"
#include "edit/rows.h"
#include "language/fold_ranges.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/frame.h"
#include "view/projection.h"
#include "view/row_pieces.h"
#include "view/scroll.h"
#include "view/sticky.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STICKY_USUAL 5U // `maxLineCount` of `stickyScroll`.
#define STICKY_PART 8U  // Of the things of a whole screen, how many there may be in these lines.

_Static_assert(BLK_STICKY_MAX == BK_STICKY_MAX, "the same number");

// Each turn measures lines that no turn measures again.
#define STICKY_TURNS_MAX 4U

// One block of the allocator of the app: this, then the memory of its frames.
typedef struct api_sticky {
    bk_frames frames;
    bk_sticky_line lines[BK_STICKY_MAX]; // Of the last frame.
    bk_frame_pick picks[BK_STICKY_MAX];
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_view *view;
    bk_users *used; // The one of `view`.
    uint32_t lines_max;
    uint32_t forgets; // Of the view, when the last frame was made.
} api_sticky;

static api_sticky *sticky_of(blk_sticky *sticky) {
    BK_ASSERT(sticky != NULL);
    api_sticky *same = (api_sticky *)sticky;
    BK_ASSERT(same->view != NULL);
    BK_ASSERT(same->frames.document != NULL);
    return same;
}

static bk_frame_limits sticky_limits(const api_view *view) {
    const bk_frame_limits *all = &view->frames.limits;
    const uint32_t pieces = (all->pieces.items_max / STICKY_PART) + BK_STICKY_MAX;
    const uint32_t text = (all->text_max / STICKY_PART) + view->row_bytes_max;
    BK_ASSERT(pieces >= BK_STICKY_MAX);
    BK_ASSERT(text >= view->row_bytes_max);
    return (bk_frame_limits){
        .pieces = {.items_max = pieces, .looks_max = pieces, .marks_max = pieces},
        .rows_max = BK_STICKY_MAX,
        .text_max = text < all->text_max ? text : all->text_max,
        .decorations_max = (all->decorations_max / STICKY_PART) + 1U,
        .zones_max = 1,
        .selections_max = 1,
        .tokens_max = all->tokens_max};
}

static api_sticky *sticky_layout(bk_arena *arena, const bk_frame_limits *limits) {
    BK_ASSERT(limits->rows_max == BK_STICKY_MAX);
    api_sticky *self = bk_arena_take(arena, sizeof(api_sticky), alignof(api_sticky));
    const bk_frames frames = bk_frames_create(arena, limits);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    if (self != NULL) self->frames = frames;
    return self;
}

blk_result blk_sticky_create(const blk_sticky_options *options, blk_sticky **sticky) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(sticky != NULL);
    blk_sticky_options own;
    const blk_result known = bk_app_sticky_options_read(&own, options);
    if (known != BLK_OK) return known;
    if (own.view == NULL) return BLK_INVALID;
    if (own.lines_max > BLK_STICKY_MAX) return BLK_INVALID;
    api_view *view = bk_api_view(own.view);
    const bk_frame_limits limits = sticky_limits(view);
    bk_arena arena = bk_arena_measure();
    (void)sticky_layout(&arena, &limits);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_sticky *self = sticky_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    const bk_result result = bk_frames_attach(
        &self->frames, view->editor->document, &view->frames.options);
    if (result != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    self->view = own.view;
    self->used = NULL;
    bk_users_use(&self->used, bk_api_view_users(own.view));
    self->lines_max = own.lines_max > 0 ? own.lines_max : STICKY_USUAL;
    self->forgets = view->forgets;
    *sticky = (blk_sticky *)self;
    return BLK_OK;
}

void blk_sticky_destroy(blk_sticky *sticky) {
    api_sticky *self = sticky_of(sticky);
    bk_frames_detach(&self->frames);
    bk_users_use(&self->used, NULL);
    BK_ASSERT(self->frames.document == NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

// The settings of the view may be others since the last frame.
static void sticky_settings_take(api_sticky *self, const api_view *view) {
    const bk_frame_options *now = &view->frames.options;
    BK_ASSERT(now->row_bytes_max > 0);
    BK_ASSERT(now->row_bytes_max <= view->row_bytes_max);
    bk_frames_options_set(&self->frames, now);
    if (self->forgets != view->forgets) self->frames.is_stale = true;
    self->forgets = view->forgets;
}

// Which lines, and where each one goes. Gives how many.
static uint32_t sticky_picks(api_sticky *self, api_view *view, const bk_fold_list *folds) {
    bk_projection *projection = &view->projection;
    const uint64_t scrolled = bk_scroll_window_get(&view->scroll).top;
    const uint32_t space = view->settings.space_top;
    const uint32_t lines_max = bk_sticky_max(
        self->lines_max, view->settings.height, projection->row_height);
    BK_ASSERT(lines_max <= BK_STICKY_MAX);
    // In the space that is over the text, nothing is above the screen yet.
    if (scrolled <= space) return 0;
    const bk_reader reader = bk_document_reader(projection->document);
    const uint32_t count = bk_sticky_find(
        projection, folds, scrolled - space, lines_max, self->lines);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_sticky_line *line = &self->lines[index];
        const bk_byte start = {bk_reader_line(&reader, (bk_line){line->line}).start};
        self->picks[index] = (bk_frame_pick){
            .top = line->top, .height = line->height, .line = line->line};
        // It is measured before the frame, as what is below it moves then.
        (void)bk_projection_place_of(projection, start, BK_AFFINITY_NONE);
    }
    BK_ASSERT(count <= lines_max);
    return count;
}

// The line where a block starts may be measured now, and then everything below it moves.
static uint32_t sticky_picks_settled(api_sticky *self, api_view *view, const bk_fold_list *folds) {
    uint32_t count = 0;
    bk_settling settling = {.turns = 0};
    while (settling.turns < STICKY_TURNS_MAX &&
           bk_projection_is_moving(&view->projection, &settling)) {
        count = sticky_picks(self, view, folds);
    }
    BK_ASSERT(count <= BK_STICKY_MAX);
    return count;
}

// `is_waiting` says that some brackets wait for their colours.
static blk_result sticky_give(
    api_sticky *self, bool is_waiting, blk_frame *frame, uint32_t *end_lines) {
    api_view *view = bk_api_view(self->view);
    BK_ASSERT(frame != NULL);
    if (!bk_api_view_settle(view)) return BLK_NEEDS_WIDTHS;
    sticky_settings_take(self, view);
    static const bk_frame nothing = {.rows_count = 0};
    const bk_scroll_state before = bk_scroll_state_get(&view->scroll);
    const blk_folds *folds = bk_api_editor_folds(view->owner);
    uint32_t count = 0;
    if (folds != NULL) count = sticky_picks_settled(self, view, bk_api_folds_shown(folds));
    if (bk_projection_is_rough(&view->projection)) {
        bk_scroll_state_set(&view->scroll, &before);
        return BLK_NEEDS_WIDTHS;
    }
    if (count == 0) {
        blk_frame own = bk_api_frame_of(view, &nothing);
        own.scroll_top = bk_scroll_window_get(&view->scroll).top;
        bk_app_frame_write(frame, &own);
        return BLK_OK;
    }
    api_frame_parts parts;
    bk_frame_source source = bk_api_frame_source(view, &parts);
    source.picks = self->picks;
    source.picks_count = count;
    const bk_frame *made = bk_frames_next(&self->frames, &source);
    if (made == NULL) {
        bk_scroll_state_set(&view->scroll, &before);
        return BLK_NEEDS_WIDTHS;
    }
    BK_ASSERT(made->rows_count == count);
    if (made->widths_left_out > 0) {
        view->shown.has_left_out = true;
        view->shown.widest =
            view->scroll.widest; // With the rows of the frame below, that had room.
    }
    blk_frame own = bk_api_frame_of(view, made);
    if (is_waiting || bk_api_view_pairs_are_old(view)) own.is_late = 1;
    bk_app_frame_write(frame, &own);
    for (uint32_t index = 0; end_lines != NULL && index < count; index += 1) {
        end_lines[index] = self->lines[index].end_line;
    }
    return BLK_OK;
}

blk_result blk_sticky_frame(blk_sticky *sticky, blk_frame *frame, uint32_t *end_lines) {
    api_sticky *self = sticky_of(sticky);
    const api_view *view = bk_api_view(self->view);
    BK_ASSERT(frame != NULL);
    const blk_result known = bk_app_frame_fits(frame);
    if (known != BLK_OK) return known;
    uint32_t lines = 0; // The frame of the view goes on with the colours.
    const bool is_waiting = bk_api_view_pairs_show(view, &lines);
    BK_ASSERT(lines == 0);
    const blk_result result = sticky_give(self, is_waiting, frame, end_lines);
    bk_api_view_pairs_shown(view);
    return result;
}
