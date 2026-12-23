#include "language/bracket_guides.h"

#include "base/assert.h"
#include "base/sort.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/columns.h"
#include "language/bracket_find.h"
#include "language/bracket_lead.h"
#include "language/bracket_pairs.h"
#include "language/bracket_tree.h"
#include "rules/grammar.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct guides_work {
    bk_bracket_pairs *pairs;
    const bk_bracket_guides_options *options;
    bk_bracket_found_guides *found;
    bk_reader reader;
} guides_work;

static void guides_add(guides_work *work, bk_bracket_guide guide) {
    bk_bracket_found_guides *found = work->found;
    BK_ASSERT(found->count <= found->max);
    BK_ASSERT(guide.line >= work->options->line_first);
    BK_ASSERT(guide.line <= work->options->line_last);
    if (found->count == found->max) {
        found->has_more = true;
        return;
    }
    guide.order = found->count;
    found->guides[found->count] = guide;
    found->count += 1;
}

static bool guides_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_bracket_found_guides *found = context;
    BK_ASSERT(a < found->count);
    BK_ASSERT(b < found->count);
    const bk_bracket_guide *one = &found->guides[a];
    const bk_bracket_guide *other = &found->guides[b];
    if (one->line != other->line) return one->line > other->line;
    if (one->visible != other->visible) return one->visible > other->visible;
    return one->order > other->order;
}

static void guides_swap(void *context, uint32_t a, uint32_t b) {
    const bk_bracket_found_guides *found = context;
    BK_ASSERT(a < found->count);
    BK_ASSERT(b < found->count);
    const bk_bracket_guide kept = found->guides[a];
    found->guides[a] = found->guides[b];
    found->guides[b] = kept;
}

// The least indentation of the lines after the one of the open bracket, up to the one of the
// other.
static uint32_t guides_lead(const guides_work *work, uint32_t line_first, uint32_t line_last) {
    BK_ASSERT(line_first <= line_last);
    BK_ASSERT(line_last < work->pairs->lines);
    const uint32_t first = bk_line_start(&work->reader, (bk_line){line_first}).of[BK_SUM_BYTES];
    const uint32_t last = bk_line_start(&work->reader, (bk_line){line_last}).of[BK_SUM_BYTES];
    const bk_bracket_lead_text text = {.reader = &work->reader, .tab_size = work->pairs->tab_size};
    return bk_bracket_lead_between(&work->pairs->tree, &text, first + 1U, last + 1U);
}

// The visible column of a place, from 1.
static uint32_t guides_visible(const guides_work *work, uint32_t line, uint32_t byte) {
    BK_ASSERT(line < work->pairs->lines);
    const uint32_t start = bk_line_start(&work->reader, (bk_line){line}).of[BK_SUM_BYTES];
    BK_ASSERT(byte >= start);
    return bk_columns_visible(&work->reader, (bk_line){line}, byte - start, work->pairs->tab_size) +
           1U;
}

// A pair whose brackets are in two lines.
static void guides_tall(
    guides_work *work, const bk_bracket_pair *pair, const bk_bracket_guide *model, bool is_across) {
    const uint32_t first = work->options->line_first;
    const uint32_t last = work->options->line_last;
    const uint32_t open = pair->open.start;
    const uint32_t close = pair->close.start;
    const uint32_t open_line = bk_reader_place(&work->reader, (bk_byte){open}).of[BK_SUM_BREAKS];
    const uint32_t close_line = bk_reader_place(&work->reader, (bk_byte){close}).of[BK_SUM_BREAKS];
    BK_ASSERT(open_line < close_line);
    BK_ASSERT(first <= last);
    const uint32_t open_visible = guides_visible(work, open_line, open);
    const uint32_t close_visible = guides_visible(work, close_line, close);
    const uint32_t lead = guides_lead(work, open_line + 1U, close_line);
    uint32_t visible = open_visible < close_visible ? open_visible : close_visible;
    if (lead < visible) visible = lead + 1U < visible ? lead + 1U : visible;
    // With text before the closing bracket, the guide goes to the bottom of its line.
    const bk_line_bytes bytes = bk_reader_line(&work->reader, (bk_line){close_line});
    const bk_line_bytes before = {.start = bytes.start, .end = close};
    const bool has_text = bk_bracket_lead_line(&work->reader, before, work->pairs->tab_size) !=
                          BK_BRACKET_LEAD_NONE;
    // If the pair goes on after the lines, the last one has no guide unless there is that text, as
    // in Monaco.
    const uint32_t end = (close_line < last ? close_line : last) + (has_text ? 1U : 0U);
    for (uint32_t line = open_line > first ? open_line : first; line < end; line += 1) {
        bk_bracket_guide down = *model;
        down.line = line;
        down.visible = visible;
        if (line == open_line) down.after = open;
        if (line == close_line) down.before = close;
        guides_add(work, down);
    }
    if (!is_across) return;
    bk_bracket_guide across = *model;
    across.visible = visible;
    across.is_across = true;
    if (open_line >= first && open_visible > visible) {
        across.line = open_line;
        across.to = open;
        guides_add(work, across);
    }
    if (close_line <= last && close_visible > visible) {
        across.line = close_line;
        across.to = close;
        across.is_top = !has_text;
        guides_add(work, across);
    }
}

static void guides_pair(guides_work *work, const bk_bracket_pair *pair, bool is_active) {
    const bk_bracket_guides_options *options = work->options;
    BK_ASSERT(pair->is_closed);
    BK_ASSERT(pair->open.start < pair->close.start);
    bool is_across = options->across == BK_BRACKET_ACROSS_ALL;
    if (options->across == BK_BRACKET_ACROSS_ACTIVE) is_across = is_active;
    bk_bracket_guide model = {.from = BK_INDEX_NONE,
        .to = BK_INDEX_NONE,
        .after = BK_INDEX_NONE,
        .before = BK_INDEX_NONE,
        .level = options->by_kind ? pair->level_same : pair->level,
        .is_active = is_active && options->highlights_active};
    model.line = bk_reader_place(&work->reader, (bk_byte){pair->open.start}).of[BK_SUM_BREAKS];
    const bk_line_bytes line = bk_reader_line(&work->reader, (bk_line){model.line});
    if (pair->close.start > line.end) {
        guides_tall(work, pair, &model, is_across);
        return;
    }
    if (!is_across) return;
    model.from = pair->open.end;
    model.to = pair->close.start;
    model.is_across = true;
    guides_add(work, model);
}

// The closest pair around a place, if it is closed. The start of its open bracket, or
// `BK_INDEX_NONE`.
static uint32_t guides_active(
    bk_bracket_pairs *pairs, uint32_t place, bk_bracket_range range, bk_bracket_found_pairs *room) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(room->count <= room->max);
    if (place < range.start || place > range.end || room->has_more) {
        bk_bracket_pair around = {.is_closed = false};
        const bool is_found = bk_bracket_find_around(pairs, place, &around);
        return is_found && around.is_closed ? around.open.start : BK_INDEX_NONE;
    }
    // Every pair around a place of the range is one of its pairs, and the closest one starts last.
    for (uint32_t index = room->count; index > 0; index -= 1) {
        const bk_bracket_pair *pair = &room->pairs[index - 1U];
        if (pair->open.start >= place || pair->end <= place) continue;
        return pair->is_closed ? pair->open.start : BK_INDEX_NONE;
    }
    return BK_INDEX_NONE;
}

void bk_bracket_guides(bk_bracket_pairs *pairs, const bk_bracket_guides_options *options,
    bk_bracket_found_pairs *room, bk_bracket_found_guides *found) {
    BK_ASSERT(options->line_first <= options->line_last);
    BK_ASSERT(options->line_last < pairs->lines);
    found->count = 0;
    found->has_more = false;
    if (pairs->language == BK_INDEX_NONE) return;
    guides_work work = {.pairs = pairs, .options = options, .found = found};
    work.reader = bk_document_reader(pairs->document);
    const bk_bracket_range range = {
        .start = bk_reader_line(&work.reader, (bk_line){options->line_first}).start,
        .end = bk_reader_line(&work.reader, (bk_line){options->line_last}).end};
    bk_bracket_find_pairs(pairs, range, room);
    uint32_t active = BK_INDEX_NONE;
    if (options->active != BK_INDEX_NONE) {
        active = guides_active(pairs, options->active, range, room);
    }
    for (uint32_t index = 0; index < room->count; index += 1) {
        const bk_bracket_pair *pair = &room->pairs[index];
        if (!pair->is_closed) continue;
        const bool is_active = active == pair->open.start;
        if (is_active || options->has_inactive) guides_pair(&work, pair, is_active);
    }
    if (room->has_more) found->has_more = true;
    BK_ASSERT(found->count <= found->max);
    const bk_sort_by by = {.is_after = guides_is_after, .swap = guides_swap, .context = found};
    bk_sort(&by, found->count);
}
