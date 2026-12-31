#include "edit/undo.h"

#include "base/arena.h"
#include "base/assert.h"
#include "edit/cursor.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_undo bk_undo_create(bk_arena *arena, uint32_t groups_max, uint32_t selections_max) {
    BK_ASSERT(groups_max > 0);
    BK_ASSERT(selections_max > 0);
    bk_undo undo = {.groups_max = groups_max, .selections_max = selections_max};
    undo.groups = bk_arena_take(
        arena, sizeof(bk_undo_group) * (uint64_t)groups_max, alignof(bk_undo_group));
    undo.selections = bk_arena_take(
        arena, sizeof(bk_selection) * (uint64_t)selections_max, alignof(bk_selection));
    return undo;
}

// Room for so many selections in a row, at the end of the ring or at its start. UINT64_MAX if
// they do not fit at all.
static uint64_t undo_write(bk_undo *undo, const bk_cursor *cursors, uint32_t count, uint32_t *at) {
    BK_ASSERT(cursors != NULL || count == 0);
    BK_ASSERT(undo->written_at < undo->selections_max);
    *at = 0;
    if (count > undo->selections_max) return UINT64_MAX;
    uint64_t start = undo->written;
    uint32_t first = undo->written_at;
    if (count > undo->selections_max - first) {
        start += undo->selections_max - first;
        first = 0;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        undo->selections[first + index] = bk_cursor_selection(&cursors[index]);
    }
    undo->written = start + count;
    undo->written_at = first + count == undo->selections_max ? 0U : first + count;
    *at = first;
    return start;
}

// Whether the selections that start there were not written over.
static bool undo_is_kept(const bk_undo *undo, uint64_t start) {
    BK_ASSERT(start <= undo->written);
    BK_ASSERT(undo->selections_max > 0);
    return undo->written - start <= undo->selections_max;
}

static bk_undo_group *undo_last(bk_undo *undo) {
    BK_ASSERT(undo->groups_count > 0);
    BK_ASSERT(undo->groups_last < undo->groups_max);
    return &undo->groups[undo->groups_last];
}

// Counted back from the last one.
static const bk_undo_group *undo_at(const bk_undo *undo, uint32_t age) {
    BK_ASSERT(age < undo->groups_count);
    BK_ASSERT(undo->groups_last < undo->groups_max);
    const uint32_t last = undo->groups_last;
    return &undo->groups[age <= last ? last - age : undo->groups_max - (age - last)];
}

// Nothing changed in it, so no undo goes through it.
static bool undo_is_nothing(const bk_undo_group *group) {
    BK_ASSERT(group != NULL);
    BK_ASSERT(group->before_count > 0);
    return group->content_before == group->content_after;
}

void bk_undo_open(
    bk_undo *undo, uint64_t content_before, const bk_cursor *cursors, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(undo->groups_max > 0);
    uint32_t at = 0;
    const uint64_t start = undo_write(undo, cursors, count, &at);
    // One in which nothing changed gives its place to this one, so the others stay in order.
    const bool is_next = undo->groups_count > 0 && !undo_is_nothing(undo_last(undo));
    if (is_next) {
        undo->groups_last = undo->groups_last + 1U == undo->groups_max ? 0 : undo->groups_last + 1U;
    }
    if (undo->groups_count == 0 || (is_next && undo->groups_count < undo->groups_max)) {
        undo->groups_count += 1;
    }
    *undo_last(undo) = (bk_undo_group){
        .before_start = start,
        .before_at = at,
        .before_count = count,
        .content_before = content_before,
        .content_after = content_before,
        .has_before = start != UINT64_MAX,
        .has_after = false,
    };
}

bool bk_undo_is_last(const bk_undo *undo, uint64_t content_after) {
    BK_ASSERT(undo->groups_count <= undo->groups_max);
    if (undo->groups_count == 0) return false;
    const bk_undo_group *last = &undo->groups[undo->groups_last];
    BK_ASSERT(last->before_count > 0);
    return last->content_after == content_after;
}

bool bk_undo_is_opened_at(const bk_undo *undo, uint64_t content_before) {
    BK_ASSERT(undo->groups_count <= undo->groups_max);
    if (undo->groups_count == 0) return false;
    const bk_undo_group *last = &undo->groups[undo->groups_last];
    BK_ASSERT(last->before_count > 0);
    return last->content_before == content_before;
}

void bk_undo_close(
    bk_undo *undo, uint64_t content_after, const bk_cursor *cursors, uint32_t count) {
    BK_ASSERT(undo->groups_count > 0);
    BK_ASSERT(cursors != NULL || count == 0);
    bk_undo_group *last = undo_last(undo);
    // Each letter of a word closes its group again, and nobody reads the ones of the letter before.
    // With fewer cursors than then, older ones that were written over would look as if they were
    // kept. The same with more than fit, since then nothing is written.
    const bool is_newest = last->has_after &&
                           last->after_start + last->after_count == undo->written;
    if (is_newest && count >= last->after_count && count <= undo->selections_max) {
        undo->written = last->after_start;
        undo->written_at = last->after_at;
    }
    uint32_t at = 0;
    const uint64_t start = undo_write(undo, cursors, count, &at);
    last->content_after = content_after;
    last->has_after = start != UINT64_MAX;
    last->after_start = start;
    last->after_at = at;
    last->after_count = count;
}

void bk_undo_close_unknown(bk_undo *undo, uint64_t content_after) {
    BK_ASSERT(undo->groups_count > 0);
    bk_undo_group *last = undo_last(undo);
    BK_ASSERT(last->before_count > 0);
    last->content_after = content_after;
    last->has_after = false;
    last->after_count = 0;
}

// The group that ends with a content, or NULL. A content is a number that only grows, so the groups
// go from the oldest one to the last one in the order of theirs.
static const bk_undo_group *undo_ends_at(const bk_undo *undo, uint64_t content) {
    BK_ASSERT(undo->groups_count <= undo->groups_max);
    if (undo->groups_count == 0) return NULL;
    uint32_t first = undo_is_nothing(undo_at(undo, 0)) ? 1U : 0U;
    uint32_t end = undo->groups_count;
    while (first < end) {
        const uint32_t middle = first + ((end - first) / 2U);
        const bk_undo_group *group = undo_at(undo, middle);
        BK_ASSERT(group->content_before < group->content_after);
        if (group->content_after == content) return group;
        if (group->content_after > content) first = middle + 1U;
        if (group->content_after < content) end = middle;
    }
    return NULL;
}

const bk_selection *bk_undo_side(
    const bk_undo *undo, uint64_t content_after, bool is_before, uint32_t *count) {
    BK_ASSERT(count != NULL);
    *count = 0;
    const bk_undo_group *group = undo_ends_at(undo, content_after);
    if (group == NULL || !(is_before ? group->has_before : group->has_after)) return NULL;
    const uint64_t start = is_before ? group->before_start : group->after_start;
    if (!undo_is_kept(undo, start)) return NULL;
    BK_ASSERT(start <= undo->written);
    *count = is_before ? group->before_count : group->after_count;
    return &undo->selections[is_before ? group->before_at : group->after_at];
}

bk_undo_kept bk_undo_keep(bk_undo *undo, const bk_cursor *cursors, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(undo->selections_max > 0);
    uint32_t at = 0;
    const uint64_t start = undo_write(undo, cursors, count, &at);
    return (bk_undo_kept){.start = start, .at = at, .count = start == UINT64_MAX ? 0 : count};
}

const bk_selection *bk_undo_kept_get(const bk_undo *undo, const bk_undo_kept *kept) {
    BK_ASSERT(kept->at < undo->selections_max);
    BK_ASSERT(kept->count <= undo->selections_max);
    if (kept->count == 0 || !undo_is_kept(undo, kept->start)) return NULL;
    return &undo->selections[kept->at];
}

void bk_undo_renumber(bk_undo *undo, uint64_t content_after, uint64_t content_now) {
    BK_ASSERT(undo->groups_count > 0);
    BK_ASSERT(content_now >= content_after);
    // One in which nothing changed may be after it.
    const bool is_nothing = undo_is_nothing(undo_last(undo));
    const uint32_t last = undo->groups_last;
    const uint32_t older = last == 0 ? undo->groups_max - 1U : last - 1U;
    if (is_nothing && undo->groups_count == 1U) return;
    bk_undo_group *group = &undo->groups[is_nothing ? older : last];
    BK_ASSERT(!undo_is_nothing(group));
    if (group->content_after == content_after) group->content_after = content_now;
}

const bk_selection *bk_undo_find(
    const bk_undo *undo, uint64_t content_from, uint64_t content_to, uint32_t *count) {
    BK_ASSERT(count != NULL);
    *count = 0;
    const bool is_undo = content_from > content_to;
    const uint64_t content_after = is_undo ? content_from : content_to;
    const bk_undo_group *group = undo_ends_at(undo, content_after);
    if (group == NULL) return NULL;
    BK_ASSERT(group->content_before < group->content_after);
    if (group->content_before != (is_undo ? content_to : content_from)) return NULL;
    return bk_undo_side(undo, content_after, is_undo, count);
}
