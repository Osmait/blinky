#include "language/fold_ranges.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/sort.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define PARENT_NONE UINT16_MAX

bk_fold_list bk_fold_list_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= BK_FOLDS_MAX);
    const uint64_t count = count_max;
    return (bk_fold_list){
        .starts = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t)),
        .ends = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t)),
        .parents = bk_arena_take(arena, sizeof(uint16_t) * count, alignof(uint16_t)),
        .kinds = bk_arena_take(arena, count, 1),
        .flags = bk_arena_take(arena, count, 1),
        .count_max = count_max,
    };
}

bk_fold_range bk_fold_list_at(const bk_fold_list *list, uint32_t index) {
    BK_ASSERT(index < list->count);
    const uint32_t flags = list->flags[index];
    BK_ASSERT((flags & BK_FOLD_IS_MADE) == 0 || (flags & BK_FOLD_IS_RECOVERED) == 0);
    bk_fold_source source = BK_FOLD_FOUND;
    if ((flags & BK_FOLD_IS_MADE) != 0) source = BK_FOLD_MADE;
    if ((flags & BK_FOLD_IS_RECOVERED) != 0) source = BK_FOLD_RECOVERED;
    return (bk_fold_range){.start_line = list->starts[index],
        .end_line = list->ends[index],
        .kind = list->kinds[index],
        .source = source,
        .is_collapsed = (flags & BK_FOLD_IS_COLLAPSED) != 0};
}

void bk_fold_list_add(bk_fold_list *list, const bk_fold_range *fold) {
    const uint32_t index = list->count;
    BK_ASSERT(index < list->count_max);
    BK_ASSERT(index == 0 || list->starts[index - 1U] <= fold->start_line);
    BK_ASSERT(fold->kind <= UINT8_MAX);
    uint32_t flags = fold->is_collapsed ? BK_FOLD_IS_COLLAPSED : 0;
    if (fold->source == BK_FOLD_MADE) flags |= BK_FOLD_IS_MADE;
    if (fold->source == BK_FOLD_RECOVERED) flags |= BK_FOLD_IS_RECOVERED;
    list->starts[index] = fold->start_line;
    list->ends[index] = fold->end_line;
    list->parents[index] = PARENT_NONE;
    list->kinds[index] = (uint8_t)fold->kind;
    list->flags[index] = (uint8_t)flags;
    list->count += 1;
}

bool bk_fold_list_nest(bk_fold_list *list) {
    BK_ASSERT(list->count <= list->count_max);
    bool is_ordered = true;
    // Going up from the last one gives the ones that are open: each step leaves one for ever.
    uint32_t open = BK_FOLD_NONE;
    for (uint32_t index = 0; index < list->count; index += 1) {
        const uint32_t start = list->starts[index];
        const uint32_t end = list->ends[index];
        if (index > 0 && start <= list->starts[index - 1U]) is_ordered = false;
        while (open != BK_FOLD_NONE && (list->ends[open] < end || list->starts[open] > start)) {
            if (list->ends[open] > start) is_ordered = false;
            open = bk_fold_list_parent(list, open);
        }
        BK_ASSERT(open == BK_FOLD_NONE || open < index);
        list->parents[index] = open == BK_FOLD_NONE ? PARENT_NONE : (uint16_t)open;
        open = index;
    }
    return is_ordered;
}

bool bk_fold_list_is_next(const bk_fold_list *list, uint32_t index) {
    BK_ASSERT(index < list->count);
    const uint32_t start = list->starts[index];
    const uint32_t end = list->ends[index];
    if (index > 0 && start <= list->starts[index - 1U]) return false;
    uint32_t open = index == 0 ? BK_FOLD_NONE : index - 1U;
    while (open != BK_FOLD_NONE && list->ends[open] < end) {
        if (list->ends[open] > start) return false;
        open = bk_fold_list_parent(list, open);
    }
    BK_ASSERT(open == BK_FOLD_NONE || open < index);
    return open == bk_fold_list_parent(list, index);
}

bool bk_fold_list_is_sorted(const bk_fold_list *list) {
    BK_ASSERT(list->starts != NULL);
    BK_ASSERT(list->count <= list->count_max);
    for (uint32_t index = 1; index < list->count; index += 1) {
        if (list->starts[index] <= list->starts[index - 1U]) return false;
    }
    return true;
}

uint32_t bk_fold_list_parent(const bk_fold_list *list, uint32_t index) {
    BK_ASSERT(index < list->count);
    const uint32_t parent = list->parents[index];
    BK_ASSERT(parent == PARENT_NONE || parent < index);
    return parent == PARENT_NONE ? BK_FOLD_NONE : parent;
}

uint32_t bk_fold_list_from(const bk_fold_list *list, uint32_t line) {
    uint32_t low = 0;
    uint32_t high = list->count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (list->starts[middle] < line) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= list->count);
    BK_ASSERT(low == high);
    return low;
}

uint32_t bk_fold_list_find(const bk_fold_list *list, uint32_t line) {
    BK_ASSERT(line < UINT32_MAX);
    const uint32_t next = bk_fold_list_from(list, line + 1U);
    uint32_t index = next == 0 ? BK_FOLD_NONE : next - 1U;
    while (index != BK_FOLD_NONE && list->ends[index] < line) {
        index = bk_fold_list_parent(list, index);
    }
    BK_ASSERT(index == BK_FOLD_NONE || index < next);
    return index;
}

bool bk_fold_lines_have(const bk_fold_lines *lines, uint32_t first, uint32_t last) {
    uint32_t low = 0;
    uint32_t high = lines->count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (lines->of[middle] < first) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= lines->count);
    BK_ASSERT(low == high);
    return low < lines->count && lines->of[low] <= last;
}

bk_fold_share bk_fold_share_of(const uint32_t *counts, uint32_t levels, uint32_t limit) {
    BK_ASSERT(counts != NULL);
    BK_ASSERT(limit > 0);
    uint32_t taken = 0;
    uint32_t after = 0;
    for (uint32_t level = 0; level < levels; level += 1) {
        const uint32_t count = counts[level];
        if (count == 0) continue;
        if (count > limit - taken)
            return (bk_fold_share){.level = level, .of_level = limit - taken};
        taken += count;
        after = level + 1U;
    }
    return (bk_fold_share){.level = after, .of_level = limit - taken};
}

// Merging ----------------------------------------------------------------------------------------

typedef struct ranges_merge {
    const bk_fold_merge *of;
    bk_fold_list *merged;
    uint32_t found; // The next one of each list.
    uint32_t kept;
    uint32_t open; // The last one of `merged` that may have the next one inside.
    uint32_t left_out;
} ranges_merge;

static bool ranges_is_made(const bk_fold_list *list, uint32_t index) {
    BK_ASSERT(index < list->count);
    return (list->flags[index] & BK_FOLD_IS_MADE) != 0;
}

static bool kept_fold_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_fold_list *kept = context;
    BK_ASSERT(a < kept->count);
    BK_ASSERT(b < kept->count);
    if (kept->starts[a] != kept->starts[b]) return kept->starts[a] > kept->starts[b];
    return kept->parents[a] > kept->parents[b];
}

static void kept_fold_swap(void *context, uint32_t a, uint32_t b) {
    bk_fold_list *kept = context;
    BK_ASSERT(a < kept->count);
    BK_ASSERT(b < kept->count);
    const uint32_t start = kept->starts[a];
    const uint32_t end = kept->ends[a];
    const uint16_t parent = kept->parents[a];
    const uint8_t kind = kept->kinds[a];
    const uint8_t flags = kept->flags[a];
    kept->starts[a] = kept->starts[b];
    kept->ends[a] = kept->ends[b];
    kept->parents[a] = kept->parents[b];
    kept->kinds[a] = kept->kinds[b];
    kept->flags[a] = kept->flags[b];
    kept->starts[b] = start;
    kept->ends[b] = end;
    kept->parents[b] = parent;
    kept->kinds[b] = kind;
    kept->flags[b] = flags;
}

// Edits may leave what is kept out of order. Monaco goes over it as it is, and loses each one that
// starts before the last one.
static void merge_sort_kept(bk_fold_list *kept) {
    BK_ASSERT(kept->count <= kept->count_max);
    BK_ASSERT(kept->count <= BK_FOLDS_MAX);
    bool is_ordered = true;
    for (uint32_t index = 1; index < kept->count; index += 1) {
        if (kept->starts[index] < kept->starts[index - 1U]) is_ordered = false;
    }
    if (is_ordered) return;
    // The ones of the same line stay as they were: nobody needs the parents now, so they say it.
    for (uint32_t index = 0; index < kept->count; index += 1) {
        kept->parents[index] = (uint16_t)index;
    }
    const bk_sort_by by = {.is_after = kept_fold_is_after, .swap = kept_fold_swap, .context = kept};
    bk_sort(&by, kept->count);
}

// The parents of what is kept say which is the next one made by hand, from each one on.
static void merge_link_made(bk_fold_list *kept) {
    BK_ASSERT(kept->count <= kept->count_max);
    BK_ASSERT(kept->count <= BK_FOLDS_MAX);
    uint32_t next = PARENT_NONE;
    for (uint32_t index = kept->count; index > 0; index -= 1) {
        if (ranges_is_made(kept, index - 1U)) next = index - 1U;
        kept->parents[index - 1U] = (uint16_t)next;
    }
}

// Whether a range made by hand starts inside of a found one and ends after it. It wins.
static bool merge_is_crossed(const ranges_merge *merge, uint32_t found) {
    const bk_fold_list *kept = merge->of->kept;
    BK_ASSERT(found < merge->of->found->count);
    const uint32_t end = merge->of->found->ends[found];
    uint32_t next = merge->kept;
    while (next < kept->count) {
        next = kept->parents[next];
        if (next == PARENT_NONE || kept->starts[next] > end) return false;
        if (kept->ends[next] > end) return true;
        next += 1;
    }
    BK_ASSERT(next == kept->count);
    return false;
}

// Adds one that goes well with the ones before it.
static void merge_add(ranges_merge *merge, const bk_fold_range *fold) {
    bk_fold_list *merged = merge->merged;
    while (merge->open != BK_FOLD_NONE && merged->ends[merge->open] < fold->start_line) {
        merge->open = bk_fold_list_parent(merged, merge->open);
    }
    const uint32_t count = merged->count;
    if (fold->end_line <= fold->start_line || fold->end_line >= merge->of->lines) return;
    if (count > 0 && fold->start_line <= merged->starts[count - 1U]) return;
    if (merge->open != BK_FOLD_NONE && merged->ends[merge->open] < fold->end_line) return;
    if (count == merged->count_max) {
        merge->left_out += 1;
        return;
    }
    BK_ASSERT(merge->open == BK_FOLD_NONE || merge->open < count);
    bk_fold_list_add(merged, fold);
    if (merge->open != BK_FOLD_NONE) merged->parents[count] = (uint16_t)merge->open;
    merge->open = count;
}

// Both lists have one that starts at the same line.
static bk_fold_range merge_same(
    const ranges_merge *merge, const bk_fold_range *found, const bk_fold_range *kept) {
    BK_ASSERT(found->start_line == kept->start_line);
    if (kept->source == BK_FOLD_MADE) return *kept;
    bk_fold_range fold = *found;
    // One with other lines opens if something is selected inside of it, or just after it.
    const bool is_same = found->end_line == kept->end_line;
    fold.is_collapsed = kept->is_collapsed &&
                        (is_same || !bk_fold_lines_have(&merge->of->selected,
                                        found->start_line + 1U, found->end_line + 1U));
    fold.source = BK_FOLD_FOUND;
    BK_ASSERT(!fold.is_collapsed || kept->is_collapsed);
    return fold;
}

uint32_t bk_fold_list_merge(const bk_fold_merge *of, bk_fold_list *merged) {
    const bk_fold_list *found = of->found;
    BK_ASSERT(merged != found);
    BK_ASSERT(merged != of->kept);
    merged->count = 0;
    merge_sort_kept(of->kept);
    merge_link_made(of->kept);
    ranges_merge merge = {.of = of, .merged = merged, .open = BK_FOLD_NONE};
    while (merge.found < found->count || merge.kept < of->kept->count) {
        const bool has_found = merge.found < found->count;
        const bool has_kept = merge.kept < of->kept->count;
        const uint32_t found_line = has_found ? found->starts[merge.found] : UINT32_MAX;
        const uint32_t kept_line = has_kept ? of->kept->starts[merge.kept] : UINT32_MAX;
        bk_fold_range fold;
        if (kept_line > found_line) {
            fold = bk_fold_list_at(found, merge.found);
            const bool is_crossed = merge_is_crossed(&merge, merge.found);
            merge.found += 1;
            if (is_crossed) continue;
        } else {
            fold = bk_fold_list_at(of->kept, merge.kept);
            merge.kept += 1;
            if (found_line == kept_line) {
                const bk_fold_range same = bk_fold_list_at(found, merge.found);
                fold = merge_same(&merge, &same, &fold);
                merge.found += 1;
            } else if (fold.is_collapsed && fold.source == BK_FOLD_FOUND) {
                fold.source = BK_FOLD_RECOVERED;
            }
        }
        merge_add(&merge, &fold);
    }
    BK_ASSERT(merge.found == found->count);
    BK_ASSERT(merge.kept == of->kept->count);
    return merge.left_out;
}
