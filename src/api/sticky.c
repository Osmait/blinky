// The part of `blinky.h` about the lines that stay at the top of a view. `src/view/sticky.h` says
// which ones, and `src/view/frame.h` paints them as any other row.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "api/view.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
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
    const blk_allocator *allocator = &options->allocator;
    if (options->size != sizeof(*options) || options->view == NULL) return BLK_INVALID;
    if (allocator->allocate == NULL || allocator->release == NULL) return BLK_INVALID;
    if (options->lines_max > BLK_STICKY_MAX) return BLK_INVALID;
    api_view *view = bk_api_view(options->view);
    const bk_frame_limits limits = sticky_limits(view);
    bk_arena arena = bk_arena_measure();
    (void)sticky_layout(&arena, &limits);
    const uint64_t size_bytes = arena.used_bytes;
    if (size_bytes > SIZE_MAX) return BLK_OUT_OF_MEMORY;
    void *memory = allocator->allocate(
        allocator->context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size_bytes);
    api_sticky *self = sticky_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == memory);
    const bk_result result = bk_frames_attach(
        &self->frames, view->editor->document, &view->frames.options);
    if (result != BK_OK) {
        bk_memory_allow(memory, size_bytes);
        allocator->release(allocator->context, memory, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
        return bk_api_result(result);
    }
    self->allocator = *allocator;
    self->size_bytes = size_bytes;
    self->view = options->view;
    self->lines_max = options->lines_max > 0 ? options->lines_max : STICKY_USUAL;
    self->forgets = view->forgets;
    *sticky = (blk_sticky *)self;
    return BLK_OK;
}

void blk_sticky_destroy(blk_sticky *sticky) {
    api_sticky *self = sticky_of(sticky);
    const blk_allocator allocator = self->allocator;
    const uint64_t size_bytes = self->size_bytes;
    bk_frames_detach(&self->frames);
    BK_ASSERT(self->frames.document == NULL);
    BK_ASSERT(allocator.release != NULL);
    bk_memory_allow(self, size_bytes);
    allocator.release(allocator.context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

// The settings of the view may be others since the last frame.
static void sticky_settings_take(api_sticky *self, const api_view *view) {
    const bk_frame_options *now = &view->frames.options;
    const bk_frame_options *old = &self->frames.options;
    BK_ASSERT(now->row_bytes_max <= view->row_bytes_max);
    BK_ASSERT(old->row_bytes_max > 0);
    const bool is_same = self->forgets == view->forgets && old->filter.owner == now->filter.owner &&
                         old->filter.without == now->filter.without &&
                         old->row_bytes_max == now->row_bytes_max &&
                         old->colour_lines == now->colour_lines && old->blanks == now->blanks &&
                         old->is_control_shown == now->is_control_shown;
    if (is_same) return;
    bk_frames_options_set(&self->frames, now);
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
        // It goes up less than what is scrolled: the end of what it starts is under the top.
        BK_ASSERT((int64_t)scrolled + line->top >= 0);
        self->picks[index] = (bk_frame_pick){.top = (uint64_t)((int64_t)scrolled + line->top),
            .row = bk_projection_place_of(projection, start, BK_AFFINITY_NONE).row};
    }
    BK_ASSERT(count <= lines_max);
    return count;
}

// The line where a block starts may be measured now, and then everything below it moves.
static uint32_t sticky_picks_settled(api_sticky *self, api_view *view, const bk_fold_list *folds) {
    uint32_t count = 0;
    for (uint32_t turn = 0; turn < STICKY_TURNS_MAX; turn += 1) {
        const uint64_t top = bk_scroll_window_get(&view->scroll).top;
        count = sticky_picks(self, view, folds);
        if (bk_scroll_window_get(&view->scroll).top == top) break;
    }
    BK_ASSERT(count <= BK_STICKY_MAX);
    return count;
}

blk_result blk_sticky_frame(blk_sticky *sticky, blk_frame *frame, uint32_t *end_lines) {
    api_sticky *self = sticky_of(sticky);
    api_view *view = bk_api_view(self->view);
    BK_ASSERT(frame != NULL);
    if (frame->size != sizeof(*frame)) return BLK_INVALID;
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
        bk_api_frame_fill(view, &nothing, frame);
        frame->scroll_top = bk_scroll_window_get(&view->scroll).top;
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
    bk_api_frame_fill(view, made, frame);
    if (bk_api_view_pairs_are_old(view)) frame->is_late = 1;
    for (uint32_t index = 0; end_lines != NULL && index < count; index += 1) {
        end_lines[index] = self->lines[index].end_line;
    }
    return BLK_OK;
}
