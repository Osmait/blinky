#include "view/heights.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/sort.h"
#include "edit/rows.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_heights bk_heights_create(bk_arena *arena, uint32_t zones_max, uint32_t tall_max) {
    BK_ASSERT(zones_max <= BK_ZONES_MAX);
    BK_ASSERT(tall_max <= BK_MARKS_MAX);
    const uint64_t zones = zones_max;
    const uint64_t tall = tall_max;
    return (bk_heights){
        .zones = bk_marks_create(arena, zones_max),
        .tall = bk_marks_create(arena, tall_max),
        .entries = bk_arena_take(arena, sizeof(bk_zone_entry) * zones, alignof(bk_zone_entry)),
        .line_zones = bk_arena_take(arena, sizeof(bk_line_zone) * zones, alignof(bk_line_zone)),
        .line_tall = bk_arena_take(arena, sizeof(bk_tall_rows) * tall, alignof(bk_tall_rows)),
        // Each one that starts or ends cuts another in two.
        .line_parts = bk_arena_take(arena, sizeof(bk_tall_rows) * tall * 2U, alignof(bk_tall_rows)),
        .line_heap = bk_arena_take(arena, sizeof(uint32_t) * tall, alignof(uint32_t)),
    };
}

// What there is ----------------------------------------------------------------------------------

static void zones_width_add(bk_heights *heights, uint32_t width) {
    BK_ASSERT(width <= BK_HEIGHT_MAX);
    BK_ASSERT(heights->zones_width == 0 || heights->zones_widest > 0);
    if (width == 0 || width < heights->zones_width) return;
    if (width > heights->zones_width) heights->zones_widest = 0;
    heights->zones_width = width;
    heights->zones_widest += 1U;
}

bk_result bk_heights_zone_add(bk_heights *heights, const bk_zone_options *options, bk_mark *added) {
    BK_ASSERT(options->affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    BK_ASSERT(heights->turns < UINT64_MAX);
    if (options->height > (options->is_in_rows ? BK_ROW_PARTS_MAX : BK_HEIGHT_MAX)) {
        return BK_INVALID;
    }
    if (options->min_width > BK_HEIGHT_MAX) return BK_INVALID;
    // A zone at the end of a line stays there when the line grows, and is not of the new one.
    const bk_mark_options mark = {
        .range = {.start = options->place, .end = options->place}, .value = options->value};
    const bk_result result = bk_marks_add(&heights->zones, &mark, added);
    if (result != BK_OK) return result;
    heights->entries[added->index] = (bk_zone_entry){
        .turn = heights->turns,
        .height = options->height,
        .min_width = options->min_width,
        .ordinal = options->ordinal,
        .affinity = options->affinity,
        .is_in_rows = options->is_in_rows,
        .is_first = options->is_first,
        .is_in_hidden = options->is_in_hidden,
    };
    heights->turns += 1;
    if (options->is_first) heights->first_count += 1U;
    zones_width_add(heights, options->min_width);
    return BK_OK;
}

void bk_heights_zone_remove(bk_heights *heights, bk_mark zone) {
    BK_ASSERT(bk_marks_is_used(&heights->zones, zone));
    BK_ASSERT(heights->zones.count > 0);
    BK_ASSERT(!heights->entries[zone.index].is_first || heights->first_count > 0);
    if (heights->entries[zone.index].is_first) heights->first_count -= 1U;
    bk_marks_remove(&heights->zones, zone);
    const uint32_t own = heights->entries[zone.index].min_width;
    if (own == 0 || own < heights->zones_width) return;
    BK_ASSERT(heights->zones_widest > 0);
    heights->zones_widest -= 1U;
    if (heights->zones_widest > 0) return;
    // It was the widest one.
    heights->zones_width = 0;
    bk_marks_walk walk = bk_marks_search(&heights->zones, (bk_mark_range){.end = UINT32_MAX});
    bk_mark_found found;
    while (bk_marks_next(&heights->zones, &walk, &found)) {
        zones_width_add(heights, heights->entries[found.mark.index].min_width);
    }
}

bk_result bk_heights_tall_add(
    bk_heights *heights, bk_mark_range range, uint32_t parts, bk_mark *added) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(added != NULL);
    if (parts == 0 || parts > BK_ROW_PARTS_MAX) return BK_INVALID;
    const bk_mark_options mark = {.range = range, .value = parts};
    return bk_marks_add(&heights->tall, &mark, added);
}

uint32_t bk_heights_of_parts(uint32_t parts, uint32_t row_height) {
    BK_ASSERT(parts <= BK_ROW_PARTS_MAX);
    BK_ASSERT(row_height <= BK_HEIGHT_MAX);
    const uint64_t height = (((uint64_t)parts * row_height) + (BK_ROW_PARTS / 2U)) / BK_ROW_PARTS;
    return height < BK_HEIGHT_MAX ? (uint32_t)height : BK_HEIGHT_MAX;
}

uint32_t bk_heights_of_zone(const bk_heights *heights, uint32_t index, uint32_t row_height) {
    BK_ASSERT(index < heights->zones.count_max);
    const bk_zone_entry *entry = &heights->entries[index];
    BK_ASSERT(entry->is_in_rows || entry->height <= BK_HEIGHT_MAX);
    if (!entry->is_in_rows) return entry->height;
    return bk_heights_of_parts(entry->height, row_height);
}

void bk_heights_clear(bk_heights *heights) {
    heights->loaded.is_valid = false;
    bk_marks_clear(&heights->zones);
    bk_marks_clear(&heights->tall);
    heights->first_height = 0;
    heights->first_count = 0;
    heights->zones_width = 0;
    heights->zones_widest = 0;
    BK_ASSERT(heights->zones.count == 0);
    BK_ASSERT(heights->tall.count == 0);
}

// One line ---------------------------------------------------------------------------------------

void bk_heights_line_start(bk_heights *heights) {
    heights->loaded.is_valid = false;
    BK_ASSERT(heights->zones_count <= heights->zones.count_max);
    BK_ASSERT(heights->tall_count <= heights->tall.count_max);
    heights->zones_count = 0;
    heights->tall_count = 0;
    heights->parts_count = 0;
}

void bk_heights_line_zone(bk_heights *heights, const bk_line_zone *zone) {
    BK_ASSERT(heights->zones_count < heights->zones.count_max);
    BK_ASSERT(zone->height <= BK_HEIGHT_MAX);
    heights->line_zones[heights->zones_count] = *zone;
    heights->zones_count += 1;
}

void bk_heights_line_tall(bk_heights *heights, const bk_tall_rows *rows) {
    const uint32_t count = heights->tall_count;
    BK_ASSERT(count < heights->tall.count_max);
    BK_ASSERT(rows->first <= rows->last);
    BK_ASSERT(rows->height > 0);
    heights->line_tall[count] = *rows;
    heights->tall_count += 1;
}

static bool zone_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_heights *heights = context;
    const bk_line_zone *left = &heights->line_zones[a];
    const bk_line_zone *right = &heights->line_zones[b];
    BK_ASSERT(a < heights->zones_count);
    BK_ASSERT(b < heights->zones_count);
    if (left->row != right->row) return left->row > right->row;
    const bk_zone_entry *left_entry = &heights->entries[left->index];
    const bk_zone_entry *right_entry = &heights->entries[right->index];
    if (left_entry->ordinal != right_entry->ordinal) {
        return left_entry->ordinal > right_entry->ordinal;
    }
    return left_entry->turn > right_entry->turn;
}

static void zones_swap(void *context, uint32_t a, uint32_t b) {
    bk_heights *heights = context;
    BK_ASSERT(a < heights->zones_count);
    BK_ASSERT(b < heights->zones_count);
    const bk_line_zone kept = heights->line_zones[a];
    heights->line_zones[a] = heights->line_zones[b];
    heights->line_zones[b] = kept;
}

static bool tall_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_heights *heights = context;
    BK_ASSERT(a < heights->tall_count);
    BK_ASSERT(b < heights->tall_count);
    return heights->line_tall[a].first > heights->line_tall[b].first;
}

static void tall_swap(void *context, uint32_t a, uint32_t b) {
    bk_heights *heights = context;
    BK_ASSERT(a < heights->tall_count);
    BK_ASSERT(b < heights->tall_count);
    const bk_tall_rows kept = heights->line_tall[a];
    heights->line_tall[a] = heights->line_tall[b];
    heights->line_tall[b] = kept;
}

static uint32_t heap_height(const bk_heights *heights, uint32_t at) {
    BK_ASSERT(at < heights->tall_count);
    BK_ASSERT(heights->line_heap[at] < heights->tall_count);
    return heights->line_tall[heights->line_heap[at]].height;
}

static void heap_swap(bk_heights *heights, uint32_t a, uint32_t b) {
    BK_ASSERT(a != b);
    BK_ASSERT(a < heights->tall_count);
    const uint32_t kept = heights->line_heap[a];
    heights->line_heap[a] = heights->line_heap[b];
    heights->line_heap[b] = kept;
}

static void heap_add(bk_heights *heights, uint32_t count, uint32_t tall) {
    BK_ASSERT(count < heights->tall_count);
    BK_ASSERT(tall < heights->tall_count);
    heights->line_heap[count] = tall;
    uint32_t at = count;
    while (at > 0 && heap_height(heights, (at - 1U) / 2U) < heap_height(heights, at)) {
        heap_swap(heights, at, (at - 1U) / 2U);
        at = (at - 1U) / 2U;
    }
}

// Takes the highest one out. `count` is with it.
static void heap_remove(bk_heights *heights, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= heights->tall_count);
    const uint32_t left = count - 1U;
    heights->line_heap[0] = heights->line_heap[left];
    uint32_t at = 0;
    while ((at * 2U) + 1U < left) {
        uint32_t child = (at * 2U) + 1U;
        const bool has_two = child + 1U < left;
        if (has_two && heap_height(heights, child) < heap_height(heights, child + 1U)) child += 1;
        if (heap_height(heights, at) >= heap_height(heights, child)) break;
        heap_swap(heights, at, child);
        at = child;
    }
}

static void part_add(bk_heights *heights, const bk_tall_rows *part) {
    BK_ASSERT(part->first <= part->last);
    if (heights->parts_count > 0) {
        bk_tall_rows *before = &heights->line_parts[heights->parts_count - 1U];
        BK_ASSERT(before->last < part->first);
        if (before->last + 1U == part->first && before->height == part->height) {
            before->last = part->last;
            return;
        }
    }
    BK_ASSERT(heights->parts_count < heights->tall.count_max * 2U);
    heights->line_parts[heights->parts_count] = *part;
    heights->parts_count += 1;
}

void bk_heights_line_end(bk_heights *heights) {
    BK_ASSERT(heights->parts_count == 0);
    const bk_sort_by by = {.is_after = zone_is_after, .swap = zones_swap, .context = heights};
    bk_sort(&by, heights->zones_count);
    const bk_sort_by by_row = {.is_after = tall_is_after, .swap = tall_swap, .context = heights};
    bk_sort(&by_row, heights->tall_count);
    // The rows from the first to the last, with the ones that are open in a heap by height.
    uint32_t next = 0;
    uint32_t open = 0;
    uint32_t row = 0;
    while (next < heights->tall_count || open > 0) {
        if (open == 0 && heights->line_tall[next].first > row) row = heights->line_tall[next].first;
        while (next < heights->tall_count && heights->line_tall[next].first <= row) {
            heap_add(heights, open, next);
            open += 1;
            next += 1;
        }
        BK_ASSERT(open > 0);
        const bk_tall_rows *highest = &heights->line_tall[heights->line_heap[0]];
        if (highest->last < row) {
            heap_remove(heights, open);
            open -= 1;
            continue;
        }
        uint32_t last = highest->last;
        if (next < heights->tall_count && heights->line_tall[next].first <= last) {
            last = heights->line_tall[next].first - 1U;
        }
        part_add(heights, &(bk_tall_rows){.first = row, .last = last, .height = highest->height});
        row = last + 1U;
    }
    BK_ASSERT(next == heights->tall_count);
}

bk_tall_sum bk_heights_line_before(const bk_heights *heights, uint32_t row) {
    BK_ASSERT(heights->parts_count <= heights->tall.count_max * 2U);
    bk_tall_sum sum = {.rows = 0};
    for (uint32_t at = 0; at < heights->parts_count; at += 1) {
        const bk_tall_rows *part = &heights->line_parts[at];
        if (part->first >= row) break;
        const uint32_t end = part->last < row ? part->last + 1U : row;
        const uint32_t rows = end - part->first;
        sum.rows += rows;
        sum.height += (uint64_t)rows * part->height;
    }
    return sum;
}
