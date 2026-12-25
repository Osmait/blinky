#include "view/decorations.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BK_PAINT_ALL <= UINT16_MAX, "it is kept in 16 bits");
_Static_assert(BK_DECORATION_FLAGS <= UINT8_MAX, "they are kept in 8 bits");
_Static_assert(sizeof(bk_decoration_entry) == 16, "docs/budgets/view.md says it");

static bk_decoration_entry entry_of(const bk_decoration *decoration) {
    BK_ASSERT(decoration->paint <= BK_PAINT_ALL);
    BK_ASSERT(decoration->flags <= BK_DECORATION_FLAGS);
    BK_ASSERT(decoration->lane <= UINT8_MAX);
    return (bk_decoration_entry){.look = decoration->look,
        .owner = decoration->owner,
        .order = decoration->order,
        .paint = (uint16_t)decoration->paint,
        .flags = (uint8_t)decoration->flags,
        .lane = (uint8_t)decoration->lane};
}

static bk_decoration decoration_of(const bk_decoration_entry *entry) {
    BK_ASSERT(entry->paint <= BK_PAINT_ALL);
    BK_ASSERT(entry->flags <= BK_DECORATION_FLAGS);
    return (bk_decoration){.look = entry->look,
        .owner = entry->owner,
        .order = entry->order,
        .paint = entry->paint,
        .flags = entry->flags,
        .lane = entry->lane};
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
    decorations->version += 1;
    BK_ASSERT(decorations->marks.count == 0);
}

static uint32_t whole_one(uint32_t flags) {
    BK_ASSERT((flags & ~BK_DECORATION_FLAGS) == 0);
    return (flags & BK_DECORATION_WHOLE_LINE) != 0 ? 1U : 0U;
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
    decorations->whole_count += whole_one(options->decoration.flags);
    decorations->version += 1;
    return BK_OK;
}

void bk_decorations_remove(bk_decorations *decorations, bk_mark decoration) {
    BK_ASSERT(bk_marks_is_used(&decorations->marks, decoration));
    BK_ASSERT(decorations->version < UINT64_MAX);
    bk_marks_remove(&decorations->marks, decoration);
    decorations->whole_count -= whole_one(decorations->entries[decoration.index].flags);
    BK_ASSERT(decorations->whole_count <= decorations->marks.count);
    decorations->version += 1;
}

void bk_decorations_change(
    bk_decorations *decorations, bk_mark decoration, const bk_decoration_options *options) {
    BK_ASSERT(bk_marks_is_used(&decorations->marks, decoration));
    BK_ASSERT(decorations->version < UINT64_MAX);
    const bk_mark_options mark = mark_options(options);
    bk_marks_change(&decorations->marks, decoration, &mark);
    decorations->whole_count -= whole_one(decorations->entries[decoration.index].flags);
    decorations->whole_count += whole_one(options->decoration.flags);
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

bool bk_decorations_next(
    const bk_decorations *decorations, bk_decorations_walk *walk, bk_decoration_found *found) {
    const bk_decorations_filter *filter = &walk->filter;
    bk_mark_found mark;
    while (bk_marks_next(&decorations->marks, &walk->marks, &mark)) {
        BK_ASSERT(mark.mark.index < decorations->marks.count_max);
        const bk_decoration_entry *entry = &decorations->entries[mark.mark.index];
        const bool is_of_another = filter->owner != 0 && entry->owner != 0 &&
                                   entry->owner != filter->owner;
        if (is_of_another) continue;
        if ((entry->paint & filter->paint) == 0) continue;
        if ((entry->flags & filter->without) != 0) continue;
        *found = (bk_decoration_found){
            .mark = mark.mark, .range = mark.range, .decoration = decoration_of(entry)};
        BK_ASSERT(found->range.start <= found->range.end);
        return true;
    }
    return false;
}
