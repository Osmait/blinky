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

void bk_undo_open(
    bk_undo *undo, uint32_t content_before, const bk_cursor *cursors, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(undo->groups_max > 0);
    uint32_t at = 0;
    const uint64_t start = undo_write(undo, cursors, count, &at);
    if (undo->groups_count > 0) {
        undo->groups_last = undo->groups_last + 1U == undo->groups_max ? 0 : undo->groups_last + 1U;
    }
    if (undo->groups_count < undo->groups_max) undo->groups_count += 1;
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

bool bk_undo_is_last(const bk_undo *undo, uint32_t content_after) {
    BK_ASSERT(undo->groups_count <= undo->groups_max);
    if (undo->groups_count == 0) return false;
    const bk_undo_group *last = &undo->groups[undo->groups_last];
    BK_ASSERT(last->before_count > 0);
    return last->content_after == content_after;
}

bool bk_undo_is_opened_at(const bk_undo *undo, uint32_t content_before) {
    BK_ASSERT(undo->groups_count <= undo->groups_max);
    if (undo->groups_count == 0) return false;
    const bk_undo_group *last = &undo->groups[undo->groups_last];
    BK_ASSERT(last->before_count > 0);
    return last->content_before == content_before;
}

void bk_undo_close(
    bk_undo *undo, uint32_t content_after, const bk_cursor *cursors, uint32_t count) {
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

void bk_undo_close_unknown(bk_undo *undo, uint32_t content_after) {
    BK_ASSERT(undo->groups_count > 0);
    bk_undo_group *last = undo_last(undo);
    BK_ASSERT(last->before_count > 0);
    last->content_after = content_after;
    last->has_after = false;
    last->after_count = 0;
}

const bk_selection *bk_undo_find(
    const bk_undo *undo, uint32_t content_from, uint32_t content_to, uint32_t *count) {
    BK_ASSERT(count != NULL);
    BK_ASSERT(undo->groups_count <= undo->groups_max);
    *count = 0;
    uint32_t index = undo->groups_last;
    for (uint32_t age = 0; age < undo->groups_count; age += 1) {
        const bk_undo_group *group = &undo->groups[index];
        index = index == 0 ? undo->groups_max - 1U : index - 1U;
        const bool is_undo = group->content_after == content_from &&
                             group->content_before == content_to && group->has_before;
        const bool is_redo = group->content_before == content_from &&
                             group->content_after == content_to && group->has_after;
        if (!is_undo && !is_redo) continue;
        const uint64_t start = is_undo ? group->before_start : group->after_start;
        if (!undo_is_kept(undo, start)) return NULL;
        *count = is_undo ? group->before_count : group->after_count;
        return &undo->selections[is_undo ? group->before_at : group->after_at];
    }
    return NULL;
}
