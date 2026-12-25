#include "view/decorations.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Where each thing is in the bits of an entry.
#define ENTRY_FLAGS 12U
#define ENTRY_LANE 24U
#define ENTRY_FLAGS_MAX ((1U << (ENTRY_LANE - ENTRY_FLAGS)) - 1U)
#define DIRECTIONS (BK_DECORATION_FROM_LEFT | BK_DECORATION_FROM_RIGHT)

_Static_assert(BK_PAINT_ALL < (1U << ENTRY_FLAGS), "the flags start after it");
_Static_assert(BK_DECORATION_FLAGS <= ENTRY_FLAGS_MAX, "the lane starts after them");
_Static_assert(sizeof(bk_decoration_entry) == 16, "docs/budgets/view.md says it");

static bk_decoration_entry entry_of(const bk_decoration *decoration) {
    BK_ASSERT(decoration->paint <= BK_PAINT_ALL);
    BK_ASSERT(decoration->flags <= BK_DECORATION_FLAGS);
    BK_ASSERT(decoration->lane <= UINT8_MAX);
    return (bk_decoration_entry){.look = decoration->look,
        .owner = decoration->owner,
        .order = decoration->order,
        .bits = decoration->paint | (decoration->flags << ENTRY_FLAGS) |
                (decoration->lane << ENTRY_LANE)};
}

static uint32_t entry_flags(const bk_decoration_entry *entry) {
    const uint32_t flags = (entry->bits >> ENTRY_FLAGS) & ENTRY_FLAGS_MAX;
    BK_ASSERT(flags <= BK_DECORATION_FLAGS);
    BK_ASSERT((entry->bits & BK_PAINT_ALL) == (entry->bits & ((1U << ENTRY_FLAGS) - 1U)));
    return flags;
}

static bk_decoration decoration_of(const bk_decoration_entry *entry) {
    BK_ASSERT(entry != NULL);
    BK_ASSERT(entry->bits >> ENTRY_LANE <= UINT8_MAX);
    return (bk_decoration){.look = entry->look,
        .owner = entry->owner,
        .order = entry->order,
        .paint = entry->bits & BK_PAINT_ALL,
        .flags = entry_flags(entry),
        .lane = entry->bits >> ENTRY_LANE};
}

bk_decorations bk_decorations_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(count_max <= BK_MARKS_MAX);
    return (bk_decorations){
        .marks = bk_marks_create(arena, count_max),
        .entries = bk_arena_take(
            arena, (uint64_t)count_max * sizeof(bk_decoration_entry), alignof(bk_decoration_entry)),
    };
}

bk_result bk_decorations_attach(bk_decorations *decorations, bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(decorations->marks.count == 0);
    return bk_marks_attach(&decorations->marks, document);
}

void bk_decorations_detach(bk_decorations *decorations, bk_document *document) {
    BK_ASSERT(document != NULL);
    bk_marks_detach(&decorations->marks, document);
    bk_marks_clear(&decorations->marks);
    decorations->whole_count = 0;
    decorations->directed_count = 0;
    decorations->version += 1;
    BK_ASSERT(decorations->marks.count == 0);
}

static uint32_t whole_one(uint32_t flags) {
    BK_ASSERT((flags & ~BK_DECORATION_FLAGS) == 0);
    return (flags & BK_DECORATION_WHOLE_LINE) != 0 ? 1U : 0U;
}

static uint32_t directed_one(uint32_t flags) {
    BK_ASSERT((flags & ~BK_DECORATION_FLAGS) == 0);
    return (flags & DIRECTIONS) != 0 ? 1U : 0U;
}

// Counts one that comes, or one that goes.
static void counts_move(bk_decorations *decorations, uint32_t flags, bool is_new) {
    BK_ASSERT(is_new || decorations->whole_count >= whole_one(flags));
    BK_ASSERT(is_new || decorations->directed_count >= directed_one(flags));
    if (is_new) {
        decorations->whole_count += whole_one(flags);
        decorations->directed_count += directed_one(flags);
        return;
    }
    decorations->whole_count -= whole_one(flags);
    decorations->directed_count -= directed_one(flags);
}

static bk_mark_options mark_options(const bk_decoration_options *options) {
    const bk_decoration *decoration = &options->decoration;
    BK_ASSERT((decoration->paint & ~BK_PAINT_ALL) == 0);
    BK_ASSERT((decoration->flags & ~BK_DECORATION_FLAGS) == 0);
    const uint32_t wide = whole_one(decoration->flags) != 0 ? BK_MARK_IS_WIDE : 0U;
    BK_ASSERT((options->marks & BK_MARK_IS_WIDE) == 0);
    return (bk_mark_options){.range = options->range, .flags = options->marks | wide};
}

bk_result bk_decorations_add(
    bk_decorations *decorations, const bk_decoration_options *options, bk_mark *added) {
    BK_ASSERT(added != NULL);
    const bk_mark_options mark = mark_options(options);
    const bk_result result = bk_marks_add(&decorations->marks, &mark, added);
    if (result != BK_OK) return result;
    BK_ASSERT(added->index < decorations->marks.count_max);
    decorations->entries[added->index] = entry_of(&options->decoration);
    counts_move(decorations, options->decoration.flags, true);
    decorations->version += 1;
    return BK_OK;
}

void bk_decorations_remove(bk_decorations *decorations, bk_mark decoration) {
    BK_ASSERT(bk_marks_is_used(&decorations->marks, decoration));
    BK_ASSERT(decorations->version < UINT64_MAX);
    bk_marks_remove(&decorations->marks, decoration);
    counts_move(decorations, entry_flags(&decorations->entries[decoration.index]), false);
    BK_ASSERT(decorations->whole_count <= decorations->marks.count);
    decorations->version += 1;
}

void bk_decorations_change(
    bk_decorations *decorations, bk_mark decoration, const bk_decoration_options *options) {
    BK_ASSERT(bk_marks_is_used(&decorations->marks, decoration));
    BK_ASSERT(decorations->version < UINT64_MAX);
    const bk_mark_options mark = mark_options(options);
    bk_marks_change(&decorations->marks, decoration, &mark);
    counts_move(decorations, entry_flags(&decorations->entries[decoration.index]), false);
    counts_move(decorations, options->decoration.flags, true);
    decorations->entries[decoration.index] = entry_of(&options->decoration);
    decorations->version += 1;
}

void bk_decorations_clear(bk_decorations *decorations, uint32_t owner) {
    bk_marks *marks = &decorations->marks;
    BK_ASSERT(marks->count_top <= marks->count_max);
    BK_ASSERT(decorations->version < UINT64_MAX);
    for (uint32_t index = 0; index < marks->count_top; index += 1) {
        const bk_mark mark = {.index = index, .age = marks->nodes[index].age};
        if (!bk_marks_is_used(marks, mark)) continue;
        if (decorations->entries[index].owner == owner) bk_decorations_remove(decorations, mark);
    }
    decorations->version += 1;
}

bk_decoration bk_decorations_get(const bk_decorations *decorations, bk_mark decoration) {
    BK_ASSERT(bk_marks_is_used(&decorations->marks, decoration));
    BK_ASSERT(decoration.index < decorations->marks.count_max);
    return decoration_of(&decorations->entries[decoration.index]);
}

bk_decorations_walk bk_decorations_search(
    const bk_decorations *decorations, bk_mark_range range, const bk_decorations_filter *filter) {
    BK_ASSERT((filter->paint & ~BK_PAINT_ALL) == 0);
    BK_ASSERT((filter->without & ~BK_DECORATION_FLAGS) == 0);
    return (bk_decorations_walk){
        .marks = bk_marks_search(&decorations->marks, range), .filter = *filter};
}

bk_decorations_walk bk_decorations_search_lines(
    const bk_decorations *decorations, bk_mark_range range, const bk_decorations_filter *filter) {
    bk_decorations_walk walk = bk_decorations_search(decorations, range, filter);
    walk.marks = bk_marks_search_wide(&decorations->marks, range);
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT((filter->without & BK_DECORATION_WHOLE_LINE) == 0);
    return walk;
}

static bool entry_is_of(const bk_decoration_entry *entry, const bk_decorations_filter *filter) {
    BK_ASSERT(entry != NULL);
    BK_ASSERT((filter->without & ~BK_DECORATION_FLAGS) == 0);
    const bool is_of_another = filter->owner != 0 && entry->owner != 0 &&
                               entry->owner != filter->owner;
    return !is_of_another && ((entry->bits >> ENTRY_FLAGS) & filter->without) == 0;
}

bool bk_decorations_next(
    const bk_decorations *decorations, bk_decorations_walk *walk, bk_decoration_found *found) {
    const bk_decorations_filter *filter = &walk->filter;
    bk_mark_found mark;
    while (bk_marks_next(&decorations->marks, &walk->marks, &mark)) {
        BK_ASSERT(mark.mark.index < decorations->marks.count_max);
        const bk_decoration_entry *entry = &decorations->entries[mark.mark.index];
        if ((entry->bits & filter->paint) == 0 || !entry_is_of(entry, filter)) continue;
        *found = (bk_decoration_found){
            .mark = mark.mark, .range = mark.range, .decoration = decoration_of(entry)};
        BK_ASSERT(found->range.start <= found->range.end);
        return true;
    }
    return false;
}

int32_t bk_decorations_direction(
    const bk_decorations *decorations, bk_mark_range line, const bk_decorations_filter *filter) {
    BK_ASSERT(line.start <= line.end);
    BK_ASSERT(decorations->directed_count <= decorations->marks.count);
    if (decorations->directed_count == 0) return 0;
    int32_t direction = 0;
    bk_mark_found mark;
    bk_marks_walk walk = bk_marks_search(&decorations->marks, line);
    while (bk_marks_next(&decorations->marks, &walk, &mark)) {
        const bk_decoration_entry *entry = &decorations->entries[mark.mark.index];
        if (!entry_is_of(entry, filter)) continue;
        const uint32_t flags = entry_flags(entry);
        if ((flags & BK_DECORATION_FROM_RIGHT) != 0) direction += 1;
        if ((flags & BK_DECORATION_FROM_LEFT) != 0) direction -= 1;
    }
    return direction;
}
