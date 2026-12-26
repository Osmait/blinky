// The part of `blinky.h` about references and actions, over `src/features/references.h` and
// `src/features/actions.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/actions.h"
#include "features/references.h"
#include "rules/grammar.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool kind_is_good(blk_piece piece) {
    return piece.text != NULL || piece.text_bytes == 0;
}

static blk_result references_check(const blk_reference *references, uint32_t count) {
    if ((references == NULL && count > 0) || count == BK_INDEX_NONE) return BLK_INVALID;
    BK_ASSERT(references != NULL || count == 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_reference *one = &references[index];
        if (!kind_is_good(one->file)) return BLK_INVALID;
        if (one->reserved != 0) return BLK_UNSUPPORTED;
        if (one->line_end < one->line) return BLK_INVALID;
        if (one->line_end == one->line && one->unit_end < one->unit) return BLK_INVALID;
    }
    BK_ASSERT(count < BK_INDEX_NONE);
    return BLK_OK;
}

blk_result blk_references_sort(blk_reference *references, uint32_t count, uint32_t *left) {
    BK_ASSERT(left != NULL);
    const blk_result known = references_check(references, count);
    if (known != BLK_OK) return known;
    *left = bk_references_sort(references, count);
    BK_ASSERT(*left <= count);
    return BLK_OK;
}

blk_result blk_references_nearest(const blk_reference *references, uint32_t count,
    const blk_reference *place, uint32_t *nearest) {
    BK_ASSERT(place != NULL);
    BK_ASSERT(nearest != NULL);
    blk_result known = references_check(references, count);
    if (known != BLK_OK) return known;
    const blk_reference cursor = {.file = place->file,
        .line = place->line,
        .unit = place->unit,
        .line_end = place->line,
        .unit_end = place->unit};
    known = references_check(&cursor, 1);
    if (known != BLK_OK) return known;
    *nearest = bk_references_nearest(references, count, &cursor);
    BK_ASSERT(*nearest < count || *nearest == BK_INDEX_NONE);
    return *nearest == BK_INDEX_NONE ? BLK_NOTHING_TO_DO : BLK_OK;
}

blk_result blk_references_next(const blk_reference *references, uint32_t count, uint32_t current,
    uint32_t is_next, uint32_t *next) {
    BK_ASSERT(next != NULL);
    if (references == NULL || count == BK_INDEX_NONE) return BLK_INVALID;
    if (current >= count) return BLK_INVALID;
    // Not all of them, which `blk_references_sort` read: going through a list takes a step for
    // each.
    blk_result known = references_check(&references[current], 1);
    if (known != BLK_OK) return known;
    const uint32_t found = bk_references_next(references, count, current, is_next != 0);
    BK_ASSERT(found < count);
    known = references_check(&references[found], 1);
    if (known == BLK_OK) *next = found;
    return known;
}

static blk_result filter_check(const blk_actions_filter *filter) {
    BK_ASSERT(filter != NULL);
    if (filter->reserved != 0) return BLK_UNSUPPORTED;
    if ((filter->flags & ~(BLK_ACTIONS_OF_SOURCE | BLK_ACTIONS_PREFERRED)) != 0)
        return BLK_UNSUPPORTED;
    if (!kind_is_good(filter->include)) return BLK_INVALID;
    if (filter->excludes == NULL && filter->excludes_count > 0) return BLK_INVALID;
    for (uint32_t index = 0; index < filter->excludes_count; index += 1) {
        BK_ASSERT(filter->excludes != NULL);
        if (!kind_is_good(filter->excludes[index])) return BLK_INVALID;
    }
    return BLK_OK;
}

blk_result blk_actions_choose(
    blk_action *actions, uint32_t count, const blk_actions_filter *filter, blk_actions_info *info) {
    BK_ASSERT(info != NULL);
    if ((actions == NULL && count > 0) || count == BK_INDEX_NONE) return BLK_INVALID;
    blk_actions_filter own;
    blk_result known = bk_app_actions_filter_read(&own, filter);
    if (known == BLK_OK) known = filter_check(&own);
    if (known != BLK_OK) return known;
    for (uint32_t index = 0; index < count; index += 1) {
        if (!kind_is_good(actions[index].kind)) return BLK_INVALID;
        if (actions[index].flags > BLK_ACTION_FLAGS) return BLK_UNSUPPORTED;
    }
    bk_actions_choose(actions, count, &own, info);
    BK_ASSERT(info->count <= count);
    BK_ASSERT(info->good <= info->count);
    return BLK_OK;
}

blk_result blk_actions_may_give(
    const blk_actions_filter *filter, const blk_piece *kind, uint32_t *may) {
    BK_ASSERT(kind != NULL);
    BK_ASSERT(may != NULL);
    blk_actions_filter own;
    blk_result known = bk_app_actions_filter_read(&own, filter);
    if (known == BLK_OK) known = filter_check(&own);
    if (known != BLK_OK) return known;
    if (!kind_is_good(*kind)) return BLK_INVALID;
    *may = bk_actions_may_give(&own, *kind) ? 1U : 0U;
    return BLK_OK;
}

blk_result blk_actions_on_code(blk_editor *editor, uint32_t *is_on_code) {
    BK_ASSERT(editor != NULL);
    BK_ASSERT(is_on_code != NULL);
    bk_editor *inside = bk_api_editor(editor);
    bk_editor_follow(inside);
    const bk_reader reader = bk_document_reader(inside->document);
    const bk_selection main = bk_cursor_selection(&inside->cursors.cursors[0]);
    *is_on_code = bk_actions_is_on_code(&reader, &main) ? 1U : 0U;
    return BLK_OK;
}
