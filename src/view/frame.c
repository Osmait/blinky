#include "view/frame.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/units.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/rows.h"
#include "edit/tokens.h"
#include "language/bracket_pairs.h"
#include "language/given_tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/bracket_looks.h"
#include "view/decorations.h"
#include "view/heights.h"
#include "view/layers.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/row_marks.h"
#include "view/row_order.h"
#include "view/row_pieces.h"
#include "view/row_text.h"
#include "view/scroll.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/widths.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NO_ROW UINT32_MAX
#define NEAR_LINES 64U // As many as may be hidden between two rows that are still looked for.
#define NO_LINE UINT32_MAX
// The times that the rows are made for one frame while some of them move.
#define TURNS_MAX 4U
#define NO_SHARE UINT32_MAX // Each row may take all that it wants.
#define SHARE_TURNS_MAX 8U

// The object -------------------------------------------------------------------------------------

static bk_frame frame_create(bk_arena *arena, const bk_frame_limits *limits) {
    BK_ASSERT(limits->rows_max > 0);
    BK_ASSERT(limits->text_max > 0);
    const uint64_t rows = limits->rows_max;
    const bk_frame_share share = {.most = {NO_SHARE, NO_SHARE, NO_SHARE}};
    const uint64_t selections = limits->selections_max;
    return (bk_frame){
        .rows = bk_arena_take(arena, rows * sizeof(bk_frame_row), alignof(bk_frame_row)),
        .text = bk_arena_take(arena, limits->text_max, 1),
        .pieces = bk_row_pieces_create(arena, &limits->pieces),
        .decorations = bk_arena_take(arena,
            (uint64_t)limits->decorations_max * sizeof(bk_row_decoration),
            alignof(bk_row_decoration)),
        .zones = bk_arena_take(
            arena, (uint64_t)limits->zones_max * sizeof(bk_frame_zone), alignof(bk_frame_zone)),
        .selections = bk_arena_take(
            arena, selections * sizeof(bk_frame_selection), alignof(bk_frame_selection)),
        .cursors = bk_arena_take(
            arena, selections * sizeof(bk_frame_cursor), alignof(bk_frame_cursor)),
        .share = share,
    };
}

bk_frames bk_frames_create(bk_arena *arena, const bk_frame_limits *limits) {
    BK_ASSERT(limits->tokens_max > 0);
    const uint64_t rows = limits->rows_max;
    const uint64_t tokens = limits->tokens_max;
    bk_frames frames = {.limits = *limits};
    for (uint32_t index = 0; index < 2; index += 1) {
        frames.frames[index] = frame_create(arena, limits);
        frames.memory[index] = bk_arena_take(
            arena, rows * sizeof(bk_frame_memory), alignof(bk_frame_memory));
    }
    frames.tokens = (bk_row_tokens){
        .ends = bk_arena_take(arena, tokens * sizeof(uint32_t), alignof(uint32_t)),
        .types = bk_arena_take(arena, tokens * sizeof(uint32_t), alignof(uint32_t)),
        .values = bk_arena_take(arena, tokens * sizeof(bk_given_values), alignof(bk_given_values)),
        .count_max = limits->tokens_max,
    };
    for (uint32_t index = 0; index < 2; index += 1) {
        frames.merged[index] = (bk_given_merged){
            .tokens = bk_arena_take(arena, tokens * sizeof(bk_token), alignof(bk_token)),
            .values = bk_arena_take(
                arena, tokens * sizeof(bk_given_values), alignof(bk_given_values)),
            .max = limits->tokens_max,
        };
    }
    const uint64_t selections = limits->selections_max;
    frames.selected = bk_arena_take(
        arena, selections * sizeof(bk_row_range), alignof(bk_row_range));
    frames.seen = bk_arena_take(arena, selections * sizeof(uint32_t), alignof(uint32_t));
    frames.brackets = bk_bracket_seen_create(arena);
    BK_ASSERT(frames.frames[0].rows_count == 0);
    return frames;
}

static void frames_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    (void)moves_all;
    BK_ASSERT(context != NULL);
    BK_ASSERT(reader != NULL);
    BK_ASSERT(change->start.of[BK_SUM_BREAKS] <= change->end_old.of[BK_SUM_BREAKS]);
}

// The rows of the lines that change are made again, and the ones below only move.
static void frames_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_frames *frames = context;
    BK_ASSERT(reader != NULL);
    const uint32_t first = change->start.of[BK_SUM_BREAKS];
    const uint32_t last_old = change->end_old.of[BK_SUM_BREAKS];
    const uint32_t last_new = change->end_new.of[BK_SUM_BREAKS];
    BK_ASSERT(first <= last_old);
    // It may be less than nothing, and then the sum goes around.
    const uint32_t bytes_more = change->end_new.of[BK_SUM_BYTES] - change->end_old.of[BK_SUM_BYTES];
    bk_frame_memory *memory = frames->memory[frames->current];
    // From the end, because most changes are above some rows or below all of them.
    for (uint32_t index = frames->frames[frames->current].rows_count; index > 0; index -= 1) {
        bk_frame_memory *row = &memory[index - 1U];
        if (row->line < first) break;
        if (row->line > last_old) {
            row->line = row->line - last_old + last_new;
            row->start += bytes_more;
            row->end += bytes_more;
            continue;
        }
        // The end of the last line is now in another one. What was in the middle is no more.
        row->line = row->line > first && row->line == last_old ? last_new : first;
        row->is_dirty = true;
    }
}

bk_result bk_frames_attach(
    bk_frames *frames, bk_document *document, const bk_frame_options *options) {
    BK_ASSERT(frames->document == NULL);
    BK_ASSERT(document != NULL);
    const bk_follower follower = {
        .context = frames, .leave = frames_leave, .follow = frames_follow};
    const bk_result result = bk_followers_add(document, &follower);
    if (result != BK_OK) return result;
    frames->document = document;
    frames->is_stale = true;
    frames->over = NULL;
    bk_frames_options_set(frames, options);
    return BK_OK;
}

void bk_frames_attach_over(
    bk_frames *frames, bk_projection *projection, const bk_frame_options *options) {
    BK_ASSERT(frames->document == NULL);
    BK_ASSERT(projection->document != NULL);
    const bk_follower follower = {
        .context = frames, .leave = frames_leave, .follow = frames_follow};
    bk_projection_over_add(projection, &follower);
    frames->document = projection->document;
    frames->is_stale = true;
    frames->over = projection;
    bk_frames_options_set(frames, options);
}

void bk_frames_detach(bk_frames *frames) {
    BK_ASSERT(frames->document != NULL);
    BK_ASSERT(frames->current < 2);
    if (frames->over == NULL) {
        bk_followers_remove(frames->document, frames);
    } else {
        bk_projection_over_remove(frames->over, frames);
    }
    frames->document = NULL;
    frames->is_stale = true;
}

static bool options_are_same(const bk_frame_options *one, const bk_frame_options *other) {
    BK_ASSERT(one != other);
    BK_ASSERT(other->row_bytes_max > 0);
    if (one->filter.owner != other->filter.owner) return false;
    if (one->filter.without != other->filter.without) return false;
    if (one->row_bytes_max != other->row_bytes_max) return false;
    if (one->colour_lines != other->colour_lines) return false;
    return one->blanks == other->blanks && one->is_control_shown == other->is_control_shown;
}

void bk_frames_options_set(bk_frames *frames, const bk_frame_options *options) {
    BK_ASSERT(options->row_bytes_max > 0);
    BK_ASSERT(options->blanks <= BK_BLANKS_ALL);
    if (options_are_same(&frames->options, options)) return;
    frames->options = *options;
    frames->options.filter.paint = BK_PAINT_ALL;
    frames->is_stale = true;
}

_Static_assert(BLK_GIVEN_LAYERS == BK_GIVEN_LAYERS, "the same number");

// One frame --------------------------------------------------------------------------------------

typedef struct frame_work {
    bk_frames *frames;
    const bk_frame_source *source;
    bk_projection *projection;
    const bk_frame *from; // The one that the app has.
    const bk_frame_memory *from_memory;
    bk_frame *to;
    bk_frame_memory *to_memory;
    uint32_t old;        // The next row of `from` that may be the same.
    bool has_stamps;     // Whether the types and the widths there are still the same ones.
    bool keeps;          // Whether rows may be taken from there.
    uint32_t lines_left; // To colour.
    uint32_t seen_count; // Selections in some of the rows.
    uint32_t seen_first; // The lines that they have.
    uint32_t seen_last;
    bool
        is_seen_sorted; // Each one ends before the next one starts, so a row looks only at its own.
    uint32_t tokens_line; // The line that `tokens` are of.
    uint32_t line_final;  // The last one of the text.
    bk_layers layers;     // What marks the text.
    bool has_brackets;    // With looks of their own.
    bool knows_brackets;  // The rows of `from` have the numbers of those looks.
    const bk_token *tokens;
    uint32_t tokens_count;
    bool is_line_full; // It had no room in the lexer, so it has no colours.
    uint64_t version;  // Of the rows, when the first one was made.
    bk_view_row last;  // The last row that was made or taken.
    bk_view_row whole; // The one that is being made, with what is after its cut.
    bool is_as_wide;   // The screen is, as for the rows of `from`.
    uint32_t span_end; // The row after the ones that are known to be together, or zero.
    uint32_t span_row; // The first one of them, which starts a line.
    uint32_t span_line;
    bool is_rough;      // The width of some row is not known.
    uint32_t left_rows; // How many rows there were when `left_at` was found, and that one, or zero.
    uint32_t left_at;   // The byte of the row where `left` of the share is.
} frame_work;

// The row of the last frame that was at the same place, or `NO_ROW`.
static uint32_t old_find(frame_work *work, uint32_t line, uint32_t row_in_line) {
    BK_ASSERT(work->old <= work->from->rows_count);
    BK_ASSERT(line != NO_LINE);
    for (; work->old < work->from->rows_count; work->old += 1) {
        const bk_frame_memory *memory = &work->from_memory[work->old];
        if (memory->line > line) break;
        if (memory->line < line || memory->row_in_line < row_in_line) continue;
        return memory->row_in_line == row_in_line ? work->old : NO_ROW;
    }
    return NO_ROW;
}

// Selections and cursors -------------------------------------------------------------------------

// Sorts the ones that are seen by their place, if they are not yet. The ones of an editor never
// touch each other but at their ends. If these do, each row looks at all of them.
typedef struct seen_order {
    const bk_selection *selections;
    uint32_t *seen;
} seen_order;

static bool seen_is_after(const void *context, uint32_t a, uint32_t b) {
    const seen_order *order = context;
    BK_ASSERT(a != b);
    BK_ASSERT(order->selections != NULL);
    const bk_selection *left = &order->selections[order->seen[a]];
    const bk_selection *right = &order->selections[order->seen[b]];
    const int32_t first = bk_spot_compare(bk_selection_first(left), bk_selection_first(right));
    if (first != 0) return first > 0;
    const int32_t last = bk_spot_compare(bk_selection_last(left), bk_selection_last(right));
    return last != 0 ? last > 0 : order->seen[a] > order->seen[b];
}

static void seen_swap(void *context, uint32_t a, uint32_t b) {
    const seen_order *order = context;
    BK_ASSERT(a != b);
    BK_ASSERT(order->seen[a] != order->seen[b]);
    const uint32_t kept = order->seen[a];
    order->seen[a] = order->seen[b];
    order->seen[b] = kept;
}

static void seen_sort(frame_work *work) {
    seen_order order = {.selections = work->source->selections, .seen = work->frames->seen};
    bool is_sorted = true;
    BK_ASSERT(work->seen_count <= work->frames->limits.selections_max);
    BK_ASSERT(!work->is_seen_sorted);
    for (uint32_t index = 1; index < work->seen_count && is_sorted; index += 1) {
        is_sorted = !seen_is_after(&order, index - 1U, index);
    }
    if (!is_sorted) {
        const bk_sort_by by = {.is_after = seen_is_after, .swap = seen_swap, .context = &order};
        bk_sort(&by, work->seen_count);
    }
    work->is_seen_sorted = true;
    for (uint32_t index = 1; index < work->seen_count && work->is_seen_sorted; index += 1) {
        const bk_selection *before = &order.selections[order.seen[index - 1U]];
        const bk_selection *after = &order.selections[order.seen[index]];
        work->is_seen_sorted = bk_spot_compare(
                                   bk_selection_last(before), bk_selection_first(after)) <= 0;
    }
}

// The first one that does not end before a place.
static uint32_t seen_find(const frame_work *work, bk_spot place) {
    uint32_t low = 0;
    uint32_t high = work->is_seen_sorted ? work->seen_count : 0;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const uint32_t which = work->frames->seen[middle];
        const bk_spot last = bk_selection_last(&work->source->selections[which]);
        if (bk_spot_compare(last, place) < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= work->seen_count);
    BK_ASSERT(low == high);
    return low;
}

// The ones that may have something in the rows from one line to another.
static void selections_open(frame_work *work, uint32_t line_first, uint32_t line_last) {
    const bk_frame_source *source = work->source;
    BK_ASSERT(line_first <= line_last);
    BK_ASSERT(source->selections != NULL || source->selections_count == 0);
    for (uint32_t index = 0; index < source->selections_count; index += 1) {
        const bk_selection *selection = &source->selections[index];
        if (bk_selection_last(selection).line.at < line_first) continue;
        if (bk_selection_first(selection).line.at > line_last) continue;
        if (work->seen_count == work->frames->limits.selections_max) {
            work->to->left_out += 1;
            continue;
        }
        work->frames->seen[work->seen_count] = index;
        work->seen_count += 1;
        const uint32_t first = bk_selection_first(selection).line.at;
        const uint32_t last = bk_selection_last(selection).line.at;
        if (first < work->seen_first) work->seen_first = first;
        if (last > work->seen_last) work->seen_last = last;
    }
    seen_sort(work);
}

static bool cursor_in_row(
    const frame_work *work, const bk_view_row *view, uint32_t selection, uint32_t *at) {
    const bk_spot place = work->source->selections[selection].place;
    const bk_projection_line *own = &work->projection->line;
    BK_ASSERT(own->line == view->line);
    if (place.line.at != view->line) return false;
    BK_ASSERT(place.column <= own->end - own->start);
    const uint32_t aside = work->source->asides == NULL ? 0 : work->source->asides[selection];
    if (aside != 0) {
        const bk_byte byte = {own->start + place.column};
        const bk_view_place found = bk_projection_place_aside(work->projection, byte, aside);
        BK_ASSERT(own->line == view->line);
        *at = found.at;
        return found.row == view->row;
    }
    const bk_affinity affinity = work->source->affinity;
    const uint32_t joined = bk_line_rows_join(&own->rows, place.column, affinity);
    const uint32_t end = view->joined + view->bytes;
    if (joined < view->joined || joined > end) return false;
    const bool is_left = affinity == BK_AFFINITY_LEFT;
    // Where two rows meet it is in one of them.
    if (is_left && joined == view->joined && view->row_in_line > 0) return false;
    if (!is_left && joined == end && !view->is_last) return false;
    *at = joined - view->joined;
    return true;
}

static bool range_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_row_range *ranges = context;
    BK_ASSERT(a != b);
    BK_ASSERT(ranges[a].start < ranges[a].end);
    return ranges[a].start > ranges[b].start;
}

static void range_swap(void *context, uint32_t a, uint32_t b) {
    bk_row_range *ranges = context;
    BK_ASSERT(a != b);
    BK_ASSERT(ranges[b].start < ranges[b].end);
    const bk_row_range kept = ranges[a];
    ranges[a] = ranges[b];
    ranges[b] = kept;
}

// Adds what the selections have in what is seen of a row, and gives how many ranges of its letters
// are selected.
static uint32_t row_selections_add(
    frame_work *work, const bk_view_row *view, const bk_view_row *seen) {
    bk_frame *to = work->to;
    const uint32_t count_max = work->frames->limits.selections_max;
    const uint32_t line_start = work->projection->line.start;
    const bk_line_rows *rows = &work->projection->line.rows;
    // Both ends count, so a cursor beside a hint is in one of the rows that have its byte.
    const bk_spot from = {.line = {view->line}, .column = bk_line_rows_split(rows, view->joined)};
    const bk_spot to_place = {
        .line = {view->line}, .column = bk_line_rows_split(rows, view->joined + view->bytes)};
    uint32_t selected = 0;
    for (uint32_t index = seen_find(work, from); index < work->seen_count; index += 1) {
        const uint32_t which = work->frames->seen[index];
        const bk_selection *selection = &work->source->selections[which];
        const bool is_after = bk_spot_compare(bk_selection_first(selection), to_place) > 0;
        if (is_after && work->is_seen_sorted) break;
        uint32_t at = 0;
        if (cursor_in_row(work, view, which, &at) && at <= seen->bytes) {
            BK_ASSERT(to->cursors_count < count_max);
            to->cursors[to->cursors_count] = (bk_frame_cursor){
                .selection = which, .row = to->rows_count, .at = at};
            to->cursors_count += 1;
        }
        if (bk_selection_is_empty(selection)) continue;
        const bk_spot first = bk_selection_first(selection);
        const bk_spot last = bk_selection_last(selection);
        if (first.line.at > view->line || last.line.at < view->line) continue;
        const bk_mark_range range = {
            .start = first.line.at == view->line ? line_start + first.column : 0,
            .end = last.line.at == view->line ? line_start + last.column : UINT32_MAX};
        bk_row_decoration found;
        if (!bk_row_range_of(work->projection, seen, range, &found)) continue;
        if (found.range.start < found.range.end) {
            work->frames->selected[selected] = found.range;
            selected += 1;
        }
        if (to->selections_count == count_max) {
            to->left_out += 1;
            continue;
        }
        to->selections[to->selections_count] = (bk_frame_selection){.selection = which,
            .row = to->rows_count,
            .range = found.range,
            .row_flags = found.row_flags};
        to->selections_count += 1;
    }
    const bk_sort_by by = {
        .is_after = range_is_after, .swap = range_swap, .context = work->frames->selected};
    bk_sort(&by, selected);
    return selected;
}

// Colours ----------------------------------------------------------------------------------------

// The tokens of a line stay for its other rows. False if they need more work than there is left.
static bool tokens_load(frame_work *work, uint32_t line) {
    static const bk_token plain = {.type = BK_INDEX_NONE};
    BK_ASSERT(line != NO_LINE);
    if (work->tokens_line == line) return true;
    bk_colours *colours = work->source->colours;
    work->is_line_full = false;
    if (colours == NULL) {
        work->tokens = &plain;
        work->tokens_count = 1;
    } else if (!bk_colours_show(
                   colours, line, &work->lines_left, &work->tokens, &work->tokens_count)) {
        return false;
    } else {
        // A line that is always plain does not go through the lexer.
        uint32_t state = BK_LEXER_NONE;
        (void)bk_colours_state(colours, line, &state);
        work->is_line_full = state != BK_LEXER_NONE && colours->lexer.was_full;
    }
    work->tokens_line = line;
    BK_ASSERT(work->tokens_count > 0);
    return true;
}

// The tokens of a row, with what each layer gave over them.
static bk_line_tokens row_tokens(
    const frame_work *work, const bk_view_row *view, uint32_t bytes, const bk_line_tokens *line) {
    bk_frames *frames = work->frames;
    BK_ASSERT(line->count > 0);
    BK_ASSERT(work->projection->line.line == view->line);
    bk_line_tokens made = *line;
    const bk_given *const *all = work->source->given;
    const bool has_first = all[0] != NULL && all[0]->shown.count > 0;
    const bool has_second = all[1] != NULL && all[1]->shown.count > 0;
    if (!has_first && !has_second) return made;
    const bk_row_range range = bk_row_text_range(work->projection, view, bytes);
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        const bk_given *given = work->source->given[layer];
        if (given == NULL || given->shown.count == 0) continue;
        const bk_given_line part = {.start = work->projection->line.start,
            .first = range.start,
            .end = range.end,
            .tokens = made.tokens,
            .values = made.values,
            .count = made.count};
        bk_given_merged *to = &frames->merged[layer];
        bk_given_merge(given, &part, layer, to);
        made = (bk_line_tokens){.tokens = to->tokens, .values = to->values, .count = to->count};
    }
    return made;
}

// The state of the colours of a row. If the right one needs more work than there is left, the one
// before the last edits is used, and the next frames try again.
static void row_state(frame_work *work, bk_frame_memory *memory) {
    bk_colours *colours = work->source->colours;
    BK_ASSERT(memory->state == 0);
    BK_ASSERT(!memory->is_painted);
    memory->is_painted = true;
    if (colours == NULL) return;
    bk_colours_sure sure = bk_colours_state(colours, memory->line, &memory->state);
    if (sure != BK_COLOURS_RIGHT) {
        memory->is_painted = tokens_load(work, memory->line);
        sure = bk_colours_state(colours, memory->line, &memory->state);
        BK_ASSERT(memory->is_painted == (sure != BK_COLOURS_UNKNOWN));
    }
    if (sure != BK_COLOURS_RIGHT) work->to->is_late = true;
}

// Whether every token that a range of the line touches is of one kind: `testTokensInRange`.
static bool tokens_are(const frame_work *work, uint32_t start, uint32_t end, uint32_t kind) {
    BK_ASSERT(start <= end);
    BK_ASSERT(work->tokens_count > 0);
    uint32_t low = 0; // The last one that starts at `start` or before.
    uint32_t high = work->tokens_count;
    while (high - low > 1U) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (work->tokens[middle].start <= start) {
            low = middle;
        } else {
            high = middle;
        }
    }
    for (uint32_t index = low; index < work->tokens_count; index += 1) {
        if (work->tokens[index].start > end) break;
        if (work->tokens[index].kind != kind) return false;
    }
    return true;
}

// Rows -------------------------------------------------------------------------------------------

// Which decorations of the row are not painted because of what is under them.
static void decorations_hide(frame_work *work, const bk_view_row *view, bk_row_decoration *found) {
    const bk_projection_line *own = &work->projection->line;
    const uint32_t flags = found->decoration.flags;
    BK_ASSERT(own->line == view->line);
    BK_ASSERT(work->tokens_line == view->line);
    const uint32_t start = bk_line_rows_split(&own->rows, view->joined + found->range.start);
    const uint32_t end = bk_line_rows_split(&own->rows, view->joined + found->range.end);
    const bool is_hidden = ((flags & BK_DECORATION_HIDE_IN_COMMENT) != 0 &&
                               tokens_are(work, start, end, BK_CODE_COMMENT)) ||
                           ((flags & BK_DECORATION_HIDE_IN_STRING) != 0 &&
                               tokens_are(work, start, end, BK_CODE_STRING));
    if (is_hidden) found->row_flags |= BK_ROW_IS_HIDDEN;
}

// What the decorations do to the letters of the row.
static void decoration_mark(bk_row_pieces *pieces, const bk_row_decoration *found, uint32_t bytes) {
    const uint32_t paint = found->decoration.paint;
    const bk_row_range range = found->range;
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT((paint & ~BK_PAINT_ALL) == 0);
    // What was cut has nothing.
    if ((found->row_flags & BK_ROW_IS_HIDDEN) != 0 || range.start > bytes) return;
    bk_row_mark mark = {.range = range,
        .look = found->decoration.look,
        .order = found->decoration.order,
        .kind = BK_ROW_MARK_TEXT};
    if (range.end > bytes) mark.range.end = bytes;
    if ((paint & BK_PAINT_TEXT) != 0) bk_row_pieces_mark(pieces, &mark);
    if ((paint & BK_PAINT_BEFORE) != 0 && (found->row_flags & BK_ROW_STARTS) != 0) {
        mark.kind = BK_ROW_MARK_BEFORE;
        mark.range.end = range.start;
        bk_row_pieces_mark(pieces, &mark);
    }
    if (range.end > bytes || (found->row_flags & BK_ROW_ENDS) == 0) return;
    if ((paint & BK_PAINT_AFTER) != 0) {
        mark.kind = BK_ROW_MARK_AFTER;
        mark.range = (bk_row_range){.start = range.end, .end = range.end};
        bk_row_pieces_mark(pieces, &mark);
    }
}

// The brackets of a row, if they have looks. The ones of the last frame are the same if nothing
// changed in the tree: most of the times nobody asks it.
static void row_brackets(
    frame_work *work, const bk_view_row *view, uint32_t old, bk_frame_memory *memory) {
    BK_ASSERT(memory->line == view->line);
    BK_ASSERT(memory->brackets == 0);
    if (!work->has_brackets) return;
    bk_bracket_seen *seen = &work->frames->brackets;
    memory->brackets_version = seen->looks.pairs->version;
    if (old != NO_ROW && work->keeps && work->knows_brackets) {
        const bk_frame_memory *before = &work->from_memory[old];
        if (!before->is_dirty && before->brackets_version == memory->brackets_version) {
            memory->brackets = before->brackets;
            return;
        }
    }
    const bk_bracket_row row = {.projection = work->projection, .row = view, .bytes = view->bytes};
    const uint32_t asks = seen->asks;
    memory->brackets = bk_bracket_seen_number(seen, &row);
    if (seen->asks != asks) work->tokens_line = NO_LINE;
}

// Its number is the one of what is painted. Between the first one and this one, the brackets may be
// others: a question gives colours to more lines.
static void row_brackets_mark(
    frame_work *work, const bk_view_row *view, uint32_t bytes, bk_frame_memory *memory) {
    BK_ASSERT(work->has_brackets);
    BK_ASSERT(bytes <= view->bytes);
    bk_bracket_seen *seen = &work->frames->brackets;
    const bk_bracket_row row = {.projection = work->projection, .row = view, .bytes = bytes};
    const uint32_t asks = seen->asks;
    memory->brackets = bk_bracket_seen_mark(seen, &row, &work->to->pieces);
    if (seen->asks != asks) work->tokens_line = NO_LINE;
}

// How many times a letter had no room for its width.
static uint64_t widths_left_out(const frame_work *work) {
    const bk_widths *widths = work->projection->rules.letter_widths;
    BK_ASSERT(work->projection->document != NULL);
    BK_ASSERT(widths == NULL || widths->letters_count <= widths->letters_max);
    return widths == NULL ? 0 : widths->left_out;
}

static uint32_t share_limit(uint32_t most, uint32_t share) {
    BK_ASSERT(most > 0);
    BK_ASSERT(share > 0);
    return share < most ? share : most;
}

// Whether there is so much room that one row may have all of its letters.
static bool main_is_whole(const bk_frames *frames) {
    BK_ASSERT(frames->limits.text_max > 0);
    BK_ASSERT(frames->options.row_bytes_max > 0);
    return frames->options.row_bytes_max <= frames->limits.text_max / 2U;
}

// The most bytes that a row may have if there is room.
static uint32_t row_text_most(const frame_work *work, const bk_frame_share *share, bool is_main) {
    const uint32_t most = work->frames->options.row_bytes_max;
    BK_ASSERT(most > 0);
    BK_ASSERT(!is_main || main_is_whole(work->frames));
    return is_main ? most : share_limit(most, share->most[BK_FRAME_TEXT]);
}

// The most bytes that the next row may have.
static uint32_t row_text_limit(const frame_work *work, bool is_main) {
    const uint32_t room = work->frames->limits.text_max - work->to->text_bytes;
    const uint32_t limit = row_text_most(work, &work->to->share, is_main);
    BK_ASSERT(room <= work->frames->limits.text_max);
    return room < limit ? room : limit;
}

// Whether a row has the main cursor, and there is room for all of its letters: a person writes
// there.
static bool row_is_main(const frame_work *work, const bk_view_row *view) {
    BK_ASSERT(work->projection->line.line == view->line);
    BK_ASSERT(work->source->selections != NULL || work->source->selections_count == 0);
    if (work->source->selections_count == 0 || !main_is_whole(work->frames)) return false;
    uint32_t at = 0;
    return cursor_in_row(work, view, 0, &at);
}

// Orders the row that is being made, with all of its letters and not only the ones of its share, so
// that it is as the one that a click finds. False if it is as the text says.
static bool row_order_open(frame_work *work) {
    bk_row_order *order = work->source->order;
    BK_ASSERT(work->projection->line.line == work->whole.line);
    if (order == NULL) return false;
    const uint32_t line = order->line;
    const bool is_ordered = bk_row_order_open(order, &work->whole, &work->is_rough);
    // It may have asked for the tokens of the line.
    if (order->line != line || !order->is_whole) work->tokens_line = NO_LINE;
    BK_ASSERT(!is_ordered || order->has_row);
    return is_ordered;
}

// Where the letters of a row in two directions are. True if it measured all the letters that are
// seen: who counts the widths without room needs each of them to be measured once.
static bool row_order_place(frame_work *work, bk_frame_row *row, bk_frame_memory *memory) {
    BK_ASSERT(memory->order == 0);
    BK_ASSERT((row->flags & BK_FRAME_ROW_IS_ORDERED) == 0);
    const bk_row_order *order = work->source->order;
    if (order == NULL) return false;
    const uint8_t *text = &work->to->text[row->text];
    const bool has_all = row->bytes == work->whole.bytes;
    if (has_all && bk_row_order_is_plain(order, &work->whole, text)) return false;
    if (!row_order_open(work)) return false;
    row->flags |= BK_FRAME_ROW_IS_ORDERED;
    if (bk_row_order_is_from_right(order)) row->flags |= BK_FRAME_ROW_FROM_RIGHT;
    row->start_width = order->left;
    row->width = order->right;
    memory->order = bk_row_order_number(order);
    return has_all && !order->was_there;
}

// What the decorations of the line say of its direction.
static int8_t row_asked(const frame_work *work) {
    const bk_decorations *decorations = work->source->decorations;
    BK_ASSERT(work->projection->line.is_valid);
    if (work->source->order == NULL || decorations == NULL) return 0;
    if (decorations->directed_count == 0) return 0;
    const int32_t asked = bk_row_order_asked(work->source->order);
    BK_ASSERT(work->source->order_rules->decorations == decorations);
    return (int8_t)((asked > 0 ? 1 : 0) - (asked < 0 ? 1 : 0));
}

// What a row adds to the width of the text.
static uint64_t row_extent(const bk_frame_row *row) {
    BK_ASSERT(row->start_width <= row->width);
    const bool is_from_right = (row->flags & BK_FRAME_ROW_FROM_RIGHT) != 0;
    BK_ASSERT(!is_from_right || (row->flags & BK_FRAME_ROW_IS_ORDERED) != 0);
    return is_from_right ? row->width - row->start_width : row->width;
}

// The byte of the next row where the part of the frame that may be on the screen starts. Its
// letters are copied where they are going to be.
//
// One in two directions has none: what is before the screen may be anywhere in it.
static uint32_t row_left(frame_work *work, const bk_view_row *view) {
    bk_frame *to = work->to;
    if (to->share.left == 0) return 0;
    if (work->left_rows == to->rows_count + 1U) return work->left_at;
    const bk_row_letters letters = {.projection = work->projection,
        .row = view,
        .text = &to->text[to->text_bytes],
        .bytes = bk_row_text_copy(work->projection, view, &to->text[to->text_bytes], view->bytes)};
    BK_ASSERT(letters.bytes == view->bytes);
    const uint32_t units = work->source->units > 0 ? work->source->units : 1U;
    const uint64_t width = (uint64_t)to->share.left * units;
    work->left_at = row_order_open(work) ? 0 : bk_row_at_width(&letters, width, &work->is_rough);
    work->left_rows = to->rows_count + 1U;
    BK_ASSERT(work->left_at <= view->bytes);
    return work->left_at;
}

// What did not fit until now.
typedef struct row_losses {
    uint32_t all;
    uint32_t looks;
} row_losses;

static row_losses row_losses_now(const frame_work *work) {
    const bk_frames *frames = work->frames;
    const bk_row_pieces *pieces = &work->to->pieces;
    BK_ASSERT(frames->tokens.count_max > 0);
    BK_ASSERT(pieces->left_out >= pieces->items_left_out);
    return (row_losses){.all = work->to->left_out + pieces->left_out + frames->tokens.left_out +
                               frames->merged[0].left_out + frames->merged[1].left_out,
        .looks = pieces->left_out - pieces->items_left_out};
}

static void row_losses_set(
    const frame_work *work, const row_losses *before, bk_frame_memory *memory) {
    const row_losses now = row_losses_now(work);
    BK_ASSERT(now.all >= before->all);
    BK_ASSERT(now.looks >= before->looks);
    memory->left_out = now.all - before->all;
    if (now.looks > before->looks) memory->is_lost = true;
}

// The pieces of the row, up to its share of them.
static uint32_t row_pieces_add(frame_work *work, const bk_row_text *text, bk_frame_memory *memory) {
    bk_row_pieces *pieces = &work->to->pieces;
    const uint32_t share = work->to->share.most[BK_FRAME_PIECES];
    const uint32_t most = pieces->items_max;
    const uint32_t room = most - pieces->items_count;
    const uint32_t left_out = pieces->items_left_out;
    BK_ASSERT(room <= most);
    BK_ASSERT(share > 0);
    if (share < room) pieces->items_max = pieces->items_count + share;
    const uint32_t count = bk_row_pieces_add(pieces, text);
    pieces->items_max = most;
    const uint32_t wanted = count + (pieces->items_left_out - left_out);
    memory->wanted[BK_FRAME_PIECES] = wanted;
    if (wanted > count && share > room) memory->is_lost = true;
    return count;
}

// A row without what is after its cut, which is not on the screen. The other rows of the frame need
// that room.
static bk_view_row row_seen(const frame_work *work, const bk_view_row *view, bool is_main) {
    bk_view_row seen = *view;
    seen.bytes = bk_row_text_fit(work->projection, view, row_text_limit(work, is_main));
    BK_ASSERT(seen.bytes <= view->bytes);
    BK_ASSERT(!view->is_cut_last);
    const bool is_cut = seen.bytes < view->bytes;
    seen.is_last = view->is_last && !is_cut;
    seen.is_cut_last = view->is_last && is_cut;
    return seen;
}

// Makes the letters and the pieces of what is seen of a row. Its decorations are the last ones of
// the frame.
static void row_make(frame_work *work, const bk_view_row *view, bk_frame_row *row,
    bk_frame_memory *memory, uint32_t selected) {
    bk_frame *to = work->to;
    const bk_frames *frames = work->frames;
    const uint32_t bytes_max = frames->options.row_bytes_max;
    const uint32_t limit = row_text_limit(work, memory->is_main);
    const row_losses before = row_losses_now(work);
    const bool is_cut = (row->flags & BK_FRAME_ROW_IS_CUT) != 0;
    row->bytes = bk_row_text_copy(work->projection, view, &to->text[to->text_bytes], limit);
    BK_ASSERT(row->bytes == view->bytes);
    if (is_cut && limit < bytes_max) to->left_out += 1;
    memory->is_lost = is_cut && limit < row_text_most(work, &to->share, memory->is_main);
    if (work->has_brackets) row_brackets_mark(work, view, row->bytes, memory);
    static const bk_token plain = {.type = BK_INDEX_NONE};
    const bool has_tokens = memory->is_painted;
    if (has_tokens) {
        const bool is_loaded = tokens_load(work, view->line);
        BK_ASSERT(is_loaded);
        if (work->is_line_full) to->left_out += 1;
        if (work->is_line_full) memory->is_lost = true;
    }
    if (!has_tokens) row->flags |= BK_FRAME_ROW_IS_LATE;
    bk_row_tokens *tokens = &work->frames->tokens;
    const bk_line_tokens line = {.tokens = has_tokens ? work->tokens : &plain,
        .count = has_tokens ? work->tokens_count : 1U};
    const bk_line_tokens over = row_tokens(work, view, row->bytes, &line);
    bk_row_text_tokens(work->projection, view, &over, row->bytes, tokens);
    memory->hints = bk_row_text_hints(work->projection, view, row->bytes, &to->pieces);
    for (uint32_t index = 0; index < row->decorations_count; index += 1) {
        bk_row_decoration *found = &to->decorations[row->decorations + index];
        if (has_tokens) decorations_hide(work, view, found);
        decoration_mark(&to->pieces, found, row->bytes);
        const bool moves = (found->decoration.flags & BK_DECORATION_MOVES_LETTERS) != 0;
        if (moves && (found->row_flags & BK_ROW_IS_HIDDEN) == 0) {
            row->flags |= BK_FRAME_ROW_MOVES_LETTERS;
        }
    }
    const bk_row_text text = {.text = &to->text[row->text],
        .bytes = row->bytes,
        .tokens = tokens->ends,
        .tokens_count = tokens->count,
        .selected = frames->selected,
        .selected_count = selected,
        .blanks = frames->options.blanks,
        .is_control_shown = frames->options.is_control_shown,
        .has_more = !view->is_last,
        .join_before = to->share.most[BK_FRAME_PIECES] == NO_SHARE ? 0 : row_left(work, view)};
    row->pieces_count = row_pieces_add(work, &text, memory);
    const bk_row_letters letters = {
        .projection = work->projection, .row = view, .text = text.text, .bytes = row->bytes};
    const uint64_t left_out = widths_left_out(work);
    if (!row_order_place(work, row, memory)) {
        const uint64_t width = bk_row_width(&letters, &work->is_rough);
        if ((row->flags & BK_FRAME_ROW_IS_ORDERED) == 0) row->width = width;
    }
    // Its letters are not as wide as the app has them, and only here somebody knows.
    const uint32_t widths = (uint32_t)(widths_left_out(work) - left_out);
    to->left_out += widths;
    to->widths_left_out += widths;
    row_losses_set(work, &before, memory);
    if (widths > 0) memory->is_lost = true; // It is made again, so nobody keeps how many there are.
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        bk_row_piece *piece = &to->pieces.items[row->pieces + index];
        const bool has_token = piece->token != BK_PIECE_NO_TOKEN;
        for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
            piece->given[layer] = has_token ? tokens->values[piece->token].of[layer]
                                            : BK_GIVEN_NONE;
        }
        if (has_token) piece->token = tokens->types[piece->token];
    }
}

static bool decorations_are_same(
    const bk_row_decoration *left, const bk_row_decoration *right, uint32_t count) {
    BK_ASSERT(count == 0 || left != NULL);
    BK_ASSERT(count == 0 || right != NULL);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_row_decoration *a = &left[index];
        const bk_row_decoration *b = &right[index];
        const uint32_t flags = a->row_flags ^ b->row_flags;
        if (a->range.start != b->range.start || a->range.end != b->range.end) return false;
        // Whether they are hidden comes from the colours.
        if ((flags & ~BK_ROW_IS_HIDDEN) != 0) return false;
        if (a->decoration.look != b->decoration.look) return false;
        if (a->decoration.owner != b->decoration.owner) return false;
        if (a->decoration.order != b->decoration.order) return false;
        if (a->decoration.paint != b->decoration.paint) return false;
        if (a->decoration.flags != b->decoration.flags) return false;
        if (a->decoration.lane != b->decoration.lane) return false;
    }
    return true;
}

// Whether a row of the last frame would have as many letters and pieces as it had. How much there
// is of one that is cut depends on the share of each row.
static bool row_fits(const frame_work *work, uint32_t old, bool is_main) {
    const bk_frame_row *row = &work->from->rows[old];
    const bk_frame_memory *memory = &work->from_memory[old];
    const bk_frame_share *share = &work->to->share;
    const bk_frame_share *before = &work->from->share;
    const uint32_t limit = row_text_limit(work, is_main);
    const uint32_t pieces = share->most[BK_FRAME_PIECES];
    BK_ASSERT(old < work->from->rows_count);
    BK_ASSERT(row->pieces_count <= memory->wanted[BK_FRAME_PIECES]);
    if (memory->is_lost || limit < row->bytes || pieces < row->pieces_count) return false;
    const bool is_cut = (row->flags & BK_FRAME_ROW_IS_CUT) != 0;
    if (is_cut && limit != row_text_most(work, before, memory->is_main)) return false;
    const bool is_short = memory->wanted[BK_FRAME_PIECES] > row->pieces_count;
    if (is_short && pieces != before->most[BK_FRAME_PIECES]) return false;
    // What is before the screen lost its colours.
    if (is_short && share->left != before->left) return false;
    return bk_row_pieces_has_room(
        &work->to->pieces, &work->from->pieces, row->pieces, row->pieces_count);
}

// Whether the row would be made as it was the last time.
static bool row_can_stay(const frame_work *work, const bk_view_row *view, const bk_frame_row *row,
    const bk_frame_memory *memory) {
    if (!work->keeps || work->old >= work->from->rows_count) return false;
    const bk_frame_row *old = &work->from->rows[work->old];
    const bk_frame_memory *old_memory = &work->from_memory[work->old];
    BK_ASSERT(old_memory->line == view->line);
    BK_ASSERT(old_memory->row_in_line == view->row_in_line);
    if (old_memory->is_dirty) return false;
    if (old_memory->asked != memory->asked) return false;
    // One from right to left is where the right side of the screen was.
    const bool is_from_right = (old->flags & BK_FRAME_ROW_FROM_RIGHT) != 0;
    if (is_from_right && !work->is_as_wide) return false;
    BK_ASSERT(old_memory->order != 0 || old->start_width == view->start_width);
    // A line without edits is cut at the same places, unless it is a long one with rows that were
    // a guess until now.
    if (old_memory->joined != view->joined) return false;
    // Its tabs may be wider when there is something else before it.
    if (old->width_before != view->width_before) return false;
    if ((old->flags & BK_FRAME_ROW_IS_LAST) != (row->flags & BK_FRAME_ROW_IS_LAST)) return false;
    if (old_memory->has_selection || memory->has_selection) return false;
    if (old_memory->is_painted != memory->is_painted) return false;
    if (old_memory->state != memory->state) return false;
    if (old_memory->brackets != memory->brackets) return false;
    // One that is cut is so at the same place, if there is still something after it.
    if ((old->flags & BK_FRAME_ROW_IS_CUT) != (row->flags & BK_FRAME_ROW_IS_CUT)) return false;
    if (old->bytes != view->bytes) return false;
    if (old->decorations_count != row->decorations_count) return false;
    if (!row_fits(work, work->old, memory->is_main)) return false;
    return decorations_are_same(&work->from->decorations[old->decorations],
        &work->to->decorations[row->decorations], row->decorations_count);
}

static void row_stay(const frame_work *work, bk_frame_row *row, bk_frame_memory *memory) {
    const bk_frame_row *old = &work->from->rows[work->old];
    const bk_frame_memory *old_memory = &work->from_memory[work->old];
    bk_frame *to = work->to;
    BK_ASSERT(old->decorations_count == row->decorations_count);
    BK_ASSERT(row->text == to->text_bytes);
    row->bytes = old->bytes;
    row->start_width = old->start_width;
    row->width = old->width;
    row->flags = old->flags & ~BK_FRAME_ROW_IS_FINAL;
    row->pieces_count = old->pieces_count;
    memory->wanted[BK_FRAME_PIECES] = old_memory->wanted[BK_FRAME_PIECES];
    memory->left_out = old_memory->left_out;
    memory->order = old_memory->order;
    memory->hints = old_memory->hints;
    to->left_out += old_memory->left_out;
    bk_memory_copy(&to->text[row->text], &work->from->text[old->text], old->bytes);
    bk_row_pieces_copy(&to->pieces, &work->from->pieces, old->pieces, old->pieces_count);
    for (uint32_t index = 0; index < old->decorations_count; index += 1) {
        to->decorations[row->decorations + index] =
            work->from->decorations[old->decorations + index];
    }
}

// Whether the last row of the frame looks as one of the last frame.
static bool row_is_same(const frame_work *work, const bk_frame_row *row, const bk_frame_row *old) {
    const bk_frame *to = work->to;
    const bk_frame *from = work->from;
    BK_ASSERT(row->text + row->bytes <= work->frames->limits.text_max);
    BK_ASSERT(old->text + old->bytes <= work->frames->limits.text_max);
    if (row->bytes != old->bytes || row->flags != old->flags) return false;
    if (row->height != old->height || row->start_width != old->start_width) return false;
    if (row->width_before != old->width_before || row->width != old->width) return false;
    if (row->pieces_count != old->pieces_count) return false;
    if (row->decorations_count != old->decorations_count) return false;
    if (!bk_memory_is_equal(&to->text[row->text], &from->text[old->text], row->bytes)) return false;
    if (!bk_row_pieces_are_same(&to->pieces, &from->pieces, old->pieces, old->pieces_count)) {
        return false;
    }
    const bk_row_decoration *left = &to->decorations[row->decorations];
    const bk_row_decoration *right = &from->decorations[old->decorations];
    for (uint32_t index = 0; index < row->decorations_count; index += 1) {
        if (left[index].row_flags != right[index].row_flags) return false;
    }
    return decorations_are_same(left, right, row->decorations_count);
}

static void row_decorations_add(
    frame_work *work, const bk_view_row *view, bk_frame_row *row, bk_frame_memory *memory) {
    bk_frame *to = work->to;
    const uint32_t room = work->frames->limits.decorations_max - to->decorations_count;
    BK_ASSERT(room <= work->frames->limits.decorations_max);
    row->decorations = to->decorations_count;
    if (work->layers.decorations == NULL && work->layers.count == 0) return;
    const uint32_t share = to->share.most[BK_FRAME_DECORATIONS];
    const uint32_t most = share < room ? share : room;
    bk_row_decoration *found = &to->decorations[to->decorations_count];
    const uint32_t wanted = bk_row_decorations_find(
        work->projection, view, &work->layers, 0, found, most);
    uint32_t count = wanted;
    // First the ones that somebody may be looking at.
    const uint32_t left = wanted > most ? row_left(work, view) : 0;
    if (left > 0) {
        count = bk_row_decorations_find(work->projection, view, &work->layers, left, found, most);
    }
    memory->wanted[BK_FRAME_DECORATIONS] = wanted;
    row->decorations_count = count < most ? count : most;
    to->decorations_count += row->decorations_count;
    to->left_out += wanted - row->decorations_count;
    BK_ASSERT(to->decorations_count <= work->frames->limits.decorations_max);
}

// Which line has a row, if that comes from the row before it and from the lines that are known to
// be together. Nothing is read from the text.
static bool row_is_next(frame_work *work, uint32_t number, uint32_t *line, uint32_t *row_in_line) {
    const bk_view_row *last = &work->last;
    if (work->to->rows_count == 0 || number != last->row + 1U) return false;
    // After a jump nothing of the last frame is near, and this would only take time.
    if (work->old >= work->from->rows_count) return false;
    if (work->from_memory[work->old].line > last->line + NEAR_LINES) return false;
    if (number >= work->span_end) {
        const bk_spans *spans = &work->projection->spans;
        if (number >= bk_spans_total(spans).rows) return false;
        const bk_span span = bk_spans_at_row(spans, number);
        if (!bk_span_is_known(&span)) return false;
        work->span_end = span.row + span.rows;
        work->span_row = span.row;
        work->span_line = span.line;
    }
    BK_ASSERT(number < work->span_end);
    BK_ASSERT(number >= work->span_row);
    *row_in_line = last->is_last ? 0 : last->row_in_line + 1U;
    *line = last->is_last ? last->line + 1U : last->line;
    // Some lines before it may be hidden.
    if (number == work->span_row) *line = work->span_line;
    return number != work->span_row || last->is_last;
}

// Whether nothing marks a line, without looking for where.
static bool line_is_unmarked(const frame_work *work, const bk_frame_memory *memory) {
    BK_ASSERT(memory->start <= memory->end);
    const bk_layers *layers = &work->layers;
    if (layers->decorations == NULL && layers->count == 0) return true;
    const bk_mark_range range = {.start = memory->start, .end = memory->end};
    BK_ASSERT(layers->count <= BK_LAYERS_MAX);
    bk_layers_walk walk = bk_layers_search(range, range, layers->filter.paint);
    bk_layers_found found;
    return !bk_layers_next(layers, &walk, &found);
}

// Whether a row of the last frame can be taken without looking at its line: most of them, in most
// of the frames.
static bool row_is_untouched(const frame_work *work, uint32_t old) {
    const bk_frame_memory *memory = &work->from_memory[old];
    const bk_frame_row *row = &work->from->rows[old];
    BK_ASSERT(work->keeps);
    BK_ASSERT(old < work->from->rows_count);
    if (memory->is_dirty || memory->is_long || memory->has_selection) return false;
    if (memory->line >= work->seen_first && memory->line <= work->seen_last) return false;
    // A decoration that paints nothing may turn it around.
    const bk_decorations *decorations = work->source->decorations;
    const bool is_directed = decorations != NULL && decorations->directed_count > 0;
    if (memory->asked != 0 || (is_directed && work->source->order != NULL)) return false;
    if (!work->is_as_wide && (row->flags & BK_FRAME_ROW_FROM_RIGHT) != 0) return false;
    if (row->decorations_count > 0 || !row_fits(work, old, false)) return false;
    // It may have looks that nobody asks for now.
    if (!work->has_brackets && memory->brackets != 0) return false;
    if (work->has_brackets) {
        if (!work->knows_brackets) return false;
        if (memory->brackets_version != work->source->brackets->pairs->version) return false;
    }
    return line_is_unmarked(work, memory);
}

// A row of the last frame as it was. False if it has to be looked at.
static bool row_take(frame_work *work, uint32_t number, bk_box box) {
    uint32_t line = 0;
    uint32_t row_in_line = 0;
    if (!work->keeps || !row_is_next(work, number, &line, &row_in_line)) return false;
    const uint32_t old = old_find(work, line, row_in_line);
    if (old == NO_ROW || !row_is_untouched(work, old)) return false;
    bk_frame_memory memory = work->from_memory[old];
    memory.state = 0;
    memory.is_painted = false;
    memory.is_main = false;
    memory.wanted[BK_FRAME_DECORATIONS] = 0;
    row_state(work, &memory);
    const bk_frame_memory *before = &work->from_memory[old];
    if (memory.state != before->state || memory.is_painted != before->is_painted) return false;
    // Its colours may have found other brackets.
    if (work->has_brackets && memory.brackets_version != work->source->brackets->pairs->version) {
        return false;
    }
    bk_frame *to = work->to;
    const bk_frame_row *from = &work->from->rows[old];
    bk_frame_row row = *from;
    row.top = box.top;
    row.height = box.height;
    row.row = number;
    row.line = line;
    row.text = to->text_bytes;
    row.pieces = to->pieces.items_count;
    row.decorations = to->decorations_count;
    row_stay(work, &row, &memory);
    if (memory.start == memory.end && line == work->line_final) row.flags |= BK_FRAME_ROW_IS_FINAL;
    if (row.flags != from->flags || row.height != from->height) {
        work->frames->stamps += 1;
        row.stamp = work->frames->stamps;
    }
    if (row_extent(&row) > to->widest) to->widest = row_extent(&row);
    to->text_bytes += row.bytes;
    work->to_memory[to->rows_count] = memory;
    to->rows[to->rows_count] = row;
    to->rows_count += 1;
    work->last = (bk_view_row){.row = number,
        .line = line,
        .row_in_line = row_in_line,
        .is_last = (row.flags & BK_FRAME_ROW_IS_LAST) != 0};
    return true;
}

static void row_add(frame_work *work, uint32_t number, bk_box box) {
    bk_frames *frames = work->frames;
    bk_frame *to = work->to;
    if (to->rows_count == frames->limits.rows_max) {
        to->left_out += 1;
        return;
    }
    if (row_take(work, number, box)) return;
    const bk_view_row view = bk_projection_row(work->projection, number);
    const uint32_t bytes_max = frames->options.row_bytes_max;
    // `bk_scroll_window_get` settled the first one, and each row says whether its line goes on. So
    // the next one is there, also where the rows after it are a guess.
    BK_ASSERT(view.row == number);
    bk_frame_row row = {.top = box.top,
        .height = box.height,
        .row = number,
        .line = view.line,
        .row_in_line = view.row_in_line,
        .start_width = view.start_width,
        .width_before = view.width_before,
        .text = to->text_bytes,
        .pieces = to->pieces.items_count,
        .flags = view.is_last ? BK_FRAME_ROW_IS_LAST : 0U};
    work->whole = view;
    const bool is_main = row_is_main(work, &view);
    const bk_view_row seen = row_seen(work, &view, is_main);
    if (seen.bytes < view.bytes) row.flags |= BK_FRAME_ROW_IS_CUT;
    const uint32_t selected = row_selections_add(work, &view, &seen);
    const uint32_t old = old_find(work, view.line, view.row_in_line);
    bk_frame_memory memory = {.line = view.line,
        .row_in_line = view.row_in_line,
        .joined = view.joined,
        .wanted = {[BK_FRAME_TEXT] = view.bytes < bytes_max ? view.bytes : bytes_max},
        .is_main = is_main,
        .has_selection = selected > 0 && frames->options.blanks == BK_BLANKS_SELECTED,
        .asked = row_asked(work)};
    // Before the decorations, which may ask for the order of the row: that needs its colours.
    row_state(work, &memory);
    row_decorations_add(work, &seen, &row, &memory);
    row_brackets(work, &seen, old, &memory);
    if (old != NO_ROW && row_can_stay(work, &seen, &row, &memory)) {
        row_stay(work, &row, &memory);
    } else {
        row_make(work, &seen, &row, &memory, selected);
    }
    const bk_projection_line *own = &work->projection->line;
    BK_ASSERT(own->line == view.line);
    memory.start = own->start;
    memory.end = own->end;
    memory.is_long = own->is_long;
    if (own->start == own->end && view.line == work->line_final) row.flags |= BK_FRAME_ROW_IS_FINAL;
    if (row_extent(&row) > to->widest) to->widest = row_extent(&row);
    to->text_bytes += row.bytes;
    const bool has_old = old != NO_ROW && work->has_stamps &&
                         memory.order == work->from_memory[old].order &&
                         memory.hints == work->from_memory[old].hints;
    if (has_old && row_is_same(work, &row, &work->from->rows[old])) {
        row.stamp = work->from->rows[old].stamp;
    } else {
        frames->stamps += 1;
        row.stamp = frames->stamps;
    }
    work->to_memory[to->rows_count] = memory;
    to->rows[to->rows_count] = row;
    to->rows_count += 1;
    work->last = view;
    work->span_end = 0; // What was measured may have changed them.
    BK_ASSERT(to->text_bytes <= frames->limits.text_max);
}

// The screen -------------------------------------------------------------------------------------

// With zones or tall rows, each thing says where the next one is.
static void screen_walk(frame_work *work) {
    const bk_scroll *scroll = work->source->scroll;
    const uint32_t space = scroll->options.space_top;
    bk_frame *to = work->to;
    const uint64_t bottom = to->window.top + scroll->options.height;
    const uint64_t height = bk_vertical_height(work->projection);
    uint64_t at = to->window.top > space ? to->window.top - space : 0;
    bk_span span = {.lines = 0};
    BK_ASSERT(height > 0);
    while (at < height && at + space < bottom) {
        const bk_vertical_spot spot = bk_vertical_at_near(work->projection, at, &span);
        const bk_box box = {.top = spot.box.top + space, .height = spot.box.height};
        if (spot.box.top + spot.box.height <= at) {
            // There are less rows than when it started, and all of them are made again.
            BK_ASSERT(bk_projection_seen_version(work->projection) != work->version);
            return;
        }
        at = spot.box.top + spot.box.height;
        if (spot.zone == BK_NO_ZONE) {
            row_add(work, spot.row, box);
        } else if (to->zones_count < work->frames->limits.zones_max) {
            const bk_marks *zones = &work->projection->heights.zones;
            const bk_mark zone = bk_marks_at(zones, spot.zone);
            to->zones[to->zones_count] = (bk_frame_zone){.zone = zone,
                .look = bk_marks_value(zones, zone),
                .height = box.height,
                .top = box.top};
            to->zones_count += 1;
        } else {
            to->left_out += 1;
        }
    }
}

static void picked_rows(frame_work *work) {
    const bk_frame_source *source = work->source;
    const bk_reader reader = bk_document_reader(work->frames->document);
    BK_ASSERT(source->picks != NULL);
    BK_ASSERT(source->picks_count > 0);
    for (uint32_t index = 0; index < source->picks_count; index += 1) {
        const bk_frame_pick *pick = &source->picks[index];
        BK_ASSERT(index == 0 || pick->line > source->picks[index - 1U].line);
        BK_ASSERT(bk_projection_is_seen(work->projection, (bk_line){pick->line}));
        BK_ASSERT(pick->height > 0);
        // Only now: with more long lines than are kept, the one before may have moved this one.
        const bk_byte start = {bk_reader_line(&reader, (bk_line){pick->line}).start};
        const uint32_t row = bk_projection_place_of(work->projection, start, BK_AFFINITY_NONE).row;
        // The start of everything is just over it, also if the rows moved since it was asked.
        const int64_t top = (int64_t)work->to->window.top + pick->top;
        const bk_box box = {.top = top > 0 ? (uint64_t)top : 0, .height = pick->height};
        row_add(work, row, box);
    }
}

static void screen_rows(frame_work *work) {
    const bk_scroll_window *window = &work->to->window;
    const bk_heights *heights = &work->projection->heights;
    const uint32_t height = work->projection->row_height;
    BK_ASSERT(window->first <= window->last);
    BK_ASSERT(height > 0);
    if (heights->zones.count > 0 || heights->tall.count > 0) {
        screen_walk(work);
        return;
    }
    const uint32_t space = work->source->scroll->options.space_top;
    for (uint32_t row = window->first; row <= window->last; row += 1) {
        // As above.
        if (row >= bk_projection_rows(work->projection)) return;
        const bk_box box = {.top = space + ((uint64_t)row * height), .height = height};
        row_add(work, row, box);
    }
}

static void frame_clear(bk_frame *frame) {
    BK_ASSERT(frame->rows != NULL);
    BK_ASSERT(frame->text != NULL);
    bk_row_pieces_clear(&frame->pieces);
    frame->rows_count = 0;
    frame->text_bytes = 0;
    frame->decorations_count = 0;
    frame->zones_count = 0;
    frame->selections_count = 0;
    frame->cursors_count = 0;
    frame->left_out = 0;
    frame->widths_left_out = 0;
    frame->widest = 0;
    frame->is_late = false;
}

// Whether the layers have what they had for the last frame, but for what the edits moved.
static bool given_is_same(const bk_frames *frames, const bk_frame_source *source) {
    BK_ASSERT(frames->document != NULL);
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        const bk_given *given = source->given[layer];
        if (given != frames->given[layer]) return false;
        if (given == NULL) continue;
        BK_ASSERT(given->document == frames->document);
        if (given->version != frames->given_versions[layer]) return false;
    }
    return true;
}

// What the numbers of the lexer mean: the types of the pieces, and the states of the rows.
typedef struct frame_numbers {
    uint64_t names;
    uint64_t states;
} frame_numbers;

static frame_numbers numbers_of(const bk_colours *colours) {
    if (colours == NULL) return (frame_numbers){.names = 0};
    BK_ASSERT(colours->lines_count > 0);
    BK_ASSERT(colours->lexer.names_version > 0);
    return (frame_numbers){
        .names = colours->lexer.names_version, .states = colours->lexer.states_version};
}

static bk_layers layers_of(const bk_frames *frames, const bk_frame_source *source) {
    BK_ASSERT(source->layers_count <= BK_LAYERS_MAX);
    BK_ASSERT(source->layers != NULL || source->layers_count == 0);
    bk_layers layers = {.decorations = source->decorations,
        .filter = frames->options.filter,
        .count = source->layers_count};
    for (uint32_t index = 0; index < layers.count; index += 1) {
        layers.layers[index] = source->layers[index];
    }
    return layers;
}

static bool bracket_looks_are_same(const bk_bracket_looks *left, const bk_bracket_looks *right) {
    BK_ASSERT(right != NULL);
    if (left == NULL || right->pairs != left->pairs) return false;
    BK_ASSERT(right->looks_count > 0);
    return left->look_first == right->look_first && left->looks_count == right->looks_count &&
           left->look_unexpected == right->look_unexpected && left->order == right->order &&
           left->by_kind == right->by_kind;
}

// Whether the rows that go to both sides are where they were, but for the width of the screen.
static bool order_is_same(const bk_frames *frames, const bk_frame_source *source) {
    BK_ASSERT(source->order == NULL || source->order_rules != NULL);
    BK_ASSERT(frames->direction <= BK_ROW_BY_TEXT);
    if (frames->has_order != (source->order != NULL)) return false;
    return source->order == NULL || frames->direction == source->order_rules->direction;
}

static void brackets_open(bk_frames *frames, const bk_bracket_looks *looks) {
    BK_ASSERT(looks->pairs != NULL);
    BK_ASSERT(looks->pairs->document == frames->document);
    bk_bracket_pairs_ready(looks->pairs);
    frames->brackets_version = looks->pairs->version;
    bk_bracket_seen_open(&frames->brackets, looks);
}

// The colours of a row may take brackets out of a comment, after the rows above were made. Then the
// next frame has the right ones.
static void brackets_close(const bk_frames *frames, bk_frame *to) {
    bk_bracket_pairs *pairs = frames->brackets.looks.pairs;
    BK_ASSERT(pairs != NULL);
    BK_ASSERT(pairs->version >= frames->brackets_version);
    bk_bracket_pairs_ready(pairs);
    if (pairs->version != frames->brackets_version) to->is_late = true;
}

typedef struct frame_lines {
    uint32_t first;
    uint32_t last;
} frame_lines;

// The lines from the first row to the last one.
static frame_lines frame_lines_of(const bk_frame_source *source, bk_scroll_window *window) {
    bk_projection *projection = source->scroll->projection;
    BK_ASSERT(window->first <= window->last);
    if (source->picks_count > 0) {
        const uint32_t last = source->picks[source->picks_count - 1U].line;
        return (frame_lines){.first = source->picks[0].line, .last = last};
    }
    const uint32_t first = bk_projection_row(projection, window->first).line;
    // There may be less rows now, and then the ones that there are not are not made.
    const uint32_t row_end = bk_projection_rows(projection) - 1U;
    if (window->last > row_end) window->last = row_end;
    if (window->first > row_end) window->first = row_end;
    const uint32_t after = bk_projection_row(projection, window->last).line;
    const uint32_t last = after > first ? after : first;
    bk_spans_keep(&projection->spans, first, last - first + 1U);
    BK_ASSERT(first <= last);
    return (frame_lines){.first = first, .last = last};
}

// Makes the next frame, without giving it. False if the width of some letter is missing. The rows
// are settled if none of them moved while it was made.
static bool frame_make(
    bk_frames *frames, const bk_frame_source *source, bool keeps, bool *is_settled) {
    bk_projection *projection = source->scroll->projection;
    BK_ASSERT(frames->document != NULL);
    BK_ASSERT(projection->document == frames->document);
    const bk_reader reader = bk_document_reader(frames->document);
    const uint32_t next = 1U - frames->current;
    bk_frame *to = &frames->frames[next];
    frame_clear(to);
    to->window = bk_scroll_window_get(source->scroll);
    const frame_lines lines = frame_lines_of(source, &to->window);
    const frame_numbers numbers = numbers_of(source->colours);
    const bool is_as_before = source->colours == frames->colours &&
                              numbers.names == frames->names_version && !frames->is_stale;
    frame_work work = {.frames = frames,
        .source = source,
        .projection = projection,
        .from = &frames->frames[frames->current],
        .from_memory = frames->memory[frames->current],
        .to = to,
        .to_memory = frames->memory[next],
        .has_stamps = is_as_before && projection->widths == frames->widths,
        .keeps = keeps && is_as_before && numbers.states == frames->states_version &&
                 given_is_same(frames, source) && order_is_same(frames, source) &&
                 projection->version == frames->version,
        .is_as_wide = source->order == NULL || source->order_rules->width == frames->order_width,
        .lines_left = frames->options.colour_lines - source->lines_spent,
        .tokens_line = NO_LINE,
        .seen_first = UINT32_MAX,
        .line_final = bk_line_count(&reader) - 1U,
        .layers = layers_of(frames, source),
        .has_brackets = source->brackets != NULL,
        .knows_brackets = bracket_looks_are_same(source->brackets, &frames->bracket_looks)};
    frames->tokens.left_out = 0;
    frames->merged[0].left_out = 0;
    frames->merged[1].left_out = 0;
    selections_open(&work, lines.first, lines.last);
    if (source->order != NULL) {
        bk_row_order_start(source->order, projection, source->order_rules);
    }
    work.version = bk_projection_seen_version(projection);
    if (work.has_brackets) brackets_open(frames, source->brackets);
    if (source->picks_count > 0) {
        picked_rows(&work);
    } else {
        screen_rows(&work);
    }
    if (work.has_brackets) brackets_close(frames, to);
    *is_settled = bk_projection_seen_version(projection) == work.version;
    to->left_out += to->pieces.left_out + frames->tokens.left_out;
    to->left_out += frames->merged[0].left_out + frames->merged[1].left_out;
    return !work.is_rough && !bk_projection_is_rough(projection);
}

// What the rows of a frame want of one part of it.
typedef struct share_ask {
    const bk_frame_memory *rows;
    uint32_t count;
    uint32_t room; // Without what the row of the main cursor takes.
    bk_frame_part part;
} share_ask;

// What one row wants of what is shared.
static uint32_t share_wanted(const share_ask *ask, uint32_t row) {
    const bk_frame_memory *memory = &ask->rows[row];
    BK_ASSERT(row < ask->count);
    BK_ASSERT((uint32_t)ask->part < BK_FRAME_PARTS);
    return ask->part == BK_FRAME_TEXT && memory->is_main ? 0 : memory->wanted[ask->part];
}

// The most that each row may take so that all of them fit: the room, without what is taken by the
// rows that want less, between the other ones.
static uint32_t share_find(const share_ask *ask) {
    uint32_t share = ask->count > 0 ? ask->room / ask->count : NO_SHARE;
    BK_ASSERT(ask->room > 0);
    for (uint32_t turn = 0; turn < SHARE_TURNS_MAX; turn += 1) {
        uint32_t left = ask->room;
        uint32_t cut = 0;
        for (uint32_t index = 0; index < ask->count; index += 1) {
            const uint32_t wanted = share_wanted(ask, index);
            if (wanted <= share) {
                BK_ASSERT(wanted <= left);
                left -= wanted;
            } else {
                cut += 1;
            }
        }
        if (cut == 0) return NO_SHARE;
        if (left / cut <= share) break;
        share = left / cut;
    }
    return share > 0 ? share : 1U;
}

// Whether the rows fit with the share that they had, and would not have much more with another one.
// If not, `*share` is that one. It leaves some room, so that a key does not change all the rows.
static bool share_is_good(const share_ask *ask, uint32_t *share) {
    uint64_t wanted = 0;
    uint64_t taken = 0;
    BK_ASSERT(*share > 0);
    for (uint32_t index = 0; index < ask->count; index += 1) {
        const uint32_t one = share_wanted(ask, index);
        wanted += one;
        taken += one < *share ? one : *share;
    }
    BK_ASSERT(taken <= wanted);
    if (taken <= ask->room && taken == wanted) return true;
    const uint32_t best = share_find(ask);
    if (taken <= ask->room && best != NO_SHARE && best <= *share + (best / 8U)) return true;
    const uint32_t before = *share;
    *share = best == NO_SHARE ? best : best - (best / 16U);
    return *share == before;
}

// The room of a part of the next frame for all the rows that share it.
static uint32_t share_room(const bk_frames *frames, bk_frame_part part) {
    if (part == BK_FRAME_PIECES) return frames->limits.pieces.items_max;
    if (part == BK_FRAME_DECORATIONS) return frames->limits.decorations_max;
    const bk_frame *to = &frames->frames[1U - frames->current];
    const bk_frame_memory *rows = frames->memory[1U - frames->current];
    uint32_t room = frames->limits.text_max;
    for (uint32_t index = 0; index < to->rows_count; index += 1) {
        if (!rows[index].is_main) continue;
        BK_ASSERT(main_is_whole(frames));
        BK_ASSERT(rows[index].wanted[part] < room);
        room -= rows[index].wanted[part];
        break; // Only one row has it.
    }
    return room;
}

// Whether the rows of the next frame took what they should. If not, they are made again with other
// shares, and the last time with the same for all, which always fits.
static bool frame_is_shared(bk_frames *frames, bool is_last) {
    bk_frame *to = &frames->frames[1U - frames->current];
    const uint32_t count = to->rows_count;
    bool is_good = true;
    bool has_text = true;
    for (uint32_t part = 0; part < BK_FRAME_PARTS; part += 1) {
        const share_ask ask = {.rows = frames->memory[1U - frames->current],
            .count = count,
            .room = share_room(frames, (bk_frame_part)part),
            .part = (bk_frame_part)part};
        uint32_t *share = &to->share.most[part];
        if (ask.room == 0) continue; // Of decorations that the app does not have.
        const bool is_part_good = share_is_good(&ask, share);
        is_good = is_good && is_part_good;
        if (part == BK_FRAME_TEXT) has_text = is_part_good;
        const uint32_t equal = count > 0 && count < ask.room ? ask.room / count : 1U;
        // Without its letters, nobody knows how much of the rest a row wants.
        const bool is_blind = part != BK_FRAME_TEXT && !has_text && equal < *share;
        if (is_blind || (is_last && !is_good)) *share = equal;
    }
    BK_ASSERT(is_good || count > 0);
    return is_good;
}

// What is before the screen, for the rows that do not fit: whole halves of a screen, and at least
// one of them stays.
static uint32_t left_of(const bk_scroll *scroll) {
    const uint32_t half = scroll->options.width / 2U;
    const uint32_t left = bk_scroll_left(scroll);
    if (half == 0 || left < 2U * half) return 0;
    const uint32_t halves = (left / half) - 1U;
    BK_ASSERT(halves > 0);
    BK_ASSERT(halves * half <= left);
    return halves * half;
}

// Finding a cursor may count a part of a long line that was a guess, and then the rows that are
// already made may not be the right ones. So all of them are made again. What is on the screen is
// counted by then, unless it has more long lines than are kept, and then a guess is what there is.
static bool frame_make_settled(bk_frames *frames, const bk_frame_source *source, bool keeps) {
    BK_ASSERT(frames->current <= 1);
    bk_bracket_seen_forget(&frames->brackets);
    bool is_settled = false;
    bool is_whole = true;
    bk_frame *to = &frames->frames[1U - frames->current];
    to->share = frames->frames[frames->current].share;
    to->share.left = left_of(source->scroll);
    for (uint32_t turn = 0; turn < TURNS_MAX && is_whole && !is_settled; turn += 1) {
        is_whole = frame_make(frames, source, keeps, &is_settled);
        if (!is_whole || turn + 1U == TURNS_MAX) break;
        const bool is_shared = frame_is_shared(frames, turn + 2U == TURNS_MAX);
        is_settled = is_settled && is_shared;
    }
    return is_whole;
}

// One screen has more names of types than there is room for, so no row has colours. `is_late` if
// there are lines without a state, whose names may be the ones that took the room.
static void frame_make_plain(bk_frames *frames, bk_frame_source *used, bool is_late) {
    BK_ASSERT(used->colours != NULL);
    used->colours = NULL;
    (void)frame_make_settled(frames, used, false);
    bk_frame *to = &frames->frames[1U - frames->current];
    to->left_out += 1;
    to->is_late = is_late;
    BK_ASSERT(to->rows_count <= frames->limits.rows_max);
    for (uint32_t row = 0; row < to->rows_count; row += 1) {
        to->rows[row].flags |= BK_FRAME_ROW_IS_LATE;
    }
}

static const bk_frame *frame_give(bk_frames *frames, const bk_frame_source *source, bool keeps) {
    BK_ASSERT(source->scroll != NULL);
    BK_ASSERT(source->scroll->projection != NULL);
    bk_frame_source used = *source;
    if (used.colours != NULL) bk_colours_follow(used.colours);
    const bool is_complete = used.colours == NULL || bk_colours_is_complete(used.colours);
    const frame_numbers before = numbers_of(used.colours);
    if (!frame_make_settled(frames, &used, keeps)) return NULL;
    const frame_numbers after = numbers_of(used.colours);
    if (after.names != before.names || after.states != before.states) {
        // The colours needed room, so the types of the first rows may be of others now, and so may
        // the states that the rows of the last frame had.
        // It looks at the same rows, so no width is missing, here and below.
        (void)frame_make_settled(frames, &used, false);
        if (numbers_of(used.colours).names != after.names) {
            frame_make_plain(frames, &used, !is_complete);
        }
    }
    frames->version = source->scroll->projection->version;
    frames->widths = source->scroll->projection->widths;
    frames->colours = used.colours;
    const frame_numbers numbers = numbers_of(used.colours);
    frames->names_version = numbers.names;
    frames->states_version = numbers.states;
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        frames->given[layer] = used.given[layer];
        frames->given_versions[layer] = used.given[layer] != NULL ? used.given[layer]->version : 0;
    }
    static const bk_bracket_looks no_looks = {.pairs = NULL};
    frames->bracket_looks = used.brackets != NULL ? *used.brackets : no_looks;
    frames->has_order = used.order != NULL;
    frames->direction = frames->has_order ? used.order_rules->direction : BK_ROW_FROM_LEFT;
    frames->order_width = frames->has_order ? used.order_rules->width : 0;
    frames->is_stale = false;
    frames->current = 1U - frames->current;
    return &frames->frames[frames->current];
}

const bk_frame *bk_frames_next(bk_frames *frames, const bk_frame_source *source) {
    BK_ASSERT(frames->document != NULL);
    BK_ASSERT(frames->current < 2);
    // A row stays while the state of its colours does, and its order comes from them.
    BK_ASSERT(source->order == NULL || source->order_rules->colours == source->colours);
    return frame_give(frames, source, true);
}
