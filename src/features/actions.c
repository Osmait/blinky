#include "features/actions.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/sort.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "rules/grammar.h"
#include "rules/pattern_set.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const uint8_t source_name[] = "source";
static const uint8_t fix_name[] = "quickfix";

// Monaco: `HierarchicalKind.contains`. `refactor` has `refactor.move`, and not `refactoring`. The
// empty one has them all.
static bool kind_has(blk_piece kind, blk_piece other) {
    BK_ASSERT(kind.text != NULL || kind.text_bytes == 0);
    BK_ASSERT(other.text != NULL || other.text_bytes == 0);
    if (kind.text_bytes == 0) return true;
    if (kind.text_bytes > other.text_bytes) return false;
    for (uint64_t at = 0; at < kind.text_bytes; at += 1) {
        if (kind.text[at] != other.text[at]) return false;
    }
    return kind.text_bytes == other.text_bytes || other.text[kind.text_bytes] == '.';
}

static bool kind_is_source(blk_piece kind) {
    const blk_piece source = {.text = source_name, .text_bytes = sizeof(source_name) - 1U};
    BK_ASSERT(source.text[source.text_bytes] == 0);
    BK_ASSERT(kind.text != NULL || kind.text_bytes == 0);
    return kind_has(source, kind);
}

static bool kind_is_fix(blk_piece kind) {
    const blk_piece fix = {.text = fix_name, .text_bytes = sizeof(fix_name) - 1U};
    BK_ASSERT(fix.text[fix.text_bytes] == 0);
    BK_ASSERT(kind.text_bytes > 0);
    return kind_has(fix, kind);
}

static bool filter_excludes(const blk_actions_filter *filter, blk_piece kind) {
    BK_ASSERT(filter->excludes != NULL || filter->excludes_count == 0);
    BK_ASSERT(filter->include.text != NULL || filter->include.text_bytes == 0);
    for (uint32_t index = 0; index < filter->excludes_count; index += 1) {
        const blk_piece exclude = filter->excludes[index];
        if (!kind_has(exclude, kind)) continue;
        // What was asked for is a part of what is left out, so it stays.
        if (filter->include.text != NULL && kind_has(exclude, filter->include)) continue;
        return true;
    }
    return false;
}

static bool filter_passes(const blk_actions_filter *filter, const blk_action *action) {
    BK_ASSERT(filter != NULL);
    BK_ASSERT(action->kind.text != NULL || action->kind.text_bytes == 0);
    const bool has_kind = action->kind.text_bytes > 0;
    if (filter->include.text != NULL) {
        if (!has_kind || !kind_has(filter->include, action->kind)) return false;
    }
    if (has_kind && filter_excludes(filter, action->kind)) return false;
    const bool is_source = has_kind && kind_is_source(action->kind);
    if (is_source && (filter->flags & BLK_ACTIONS_OF_SOURCE) == 0) return false;
    if ((filter->flags & BLK_ACTIONS_PREFERRED) == 0) return true;
    return (action->flags & BLK_ACTION_PREFERRED) != 0;
}

bool bk_actions_may_give(const blk_actions_filter *filter, blk_piece kind) {
    BK_ASSERT(filter != NULL);
    BK_ASSERT(kind.text != NULL || kind.text_bytes == 0);
    if (filter->include.text != NULL) {
        if (!kind_has(filter->include, kind) && !kind_has(kind, filter->include)) return false;
    }
    if (filter_excludes(filter, kind)) return false;
    return (filter->flags & BLK_ACTIONS_OF_SOURCE) != 0 || !kind_is_source(kind);
}

// ----------------------------------------------------------------------------------- Their order

typedef struct actions_sorted {
    blk_action *actions;
    uint32_t count;
} actions_sorted;

// The lower, the sooner: the ones of a machine go last, and the ones that solve a problem first.
static uint32_t action_rank(uint32_t flags) {
    BK_ASSERT(flags <= BLK_ACTION_FLAGS);
    const uint32_t rank = ((flags & BLK_ACTION_OF_AI) != 0 ? 4U : 0U) +
                          ((flags & BLK_ACTION_SOLVES) != 0 ? 0U : 2U) +
                          ((flags & BLK_ACTION_PREFERRED) != 0 ? 0U : 1U);
    BK_ASSERT(rank < 8U);
    return rank;
}

static bool actions_is_after(const void *context, uint32_t a, uint32_t b) {
    const actions_sorted *self = context;
    BK_ASSERT(a < self->count);
    BK_ASSERT(b < self->count);
    const blk_action *one = &self->actions[a];
    const blk_action *other = &self->actions[b];
    const uint32_t rank = action_rank(one->flags);
    const uint32_t rank_other = action_rank(other->flags);
    return rank == rank_other ? one->id > other->id : rank > rank_other;
}

static void actions_swap(void *context, uint32_t a, uint32_t b) {
    const actions_sorted *self = context;
    BK_ASSERT(a < self->count);
    BK_ASSERT(b < self->count);
    const blk_action kept = self->actions[a];
    self->actions[a] = self->actions[b];
    self->actions[b] = kept;
}

void bk_actions_choose(
    blk_action *actions, uint32_t count, const blk_actions_filter *filter, blk_actions_info *info) {
    BK_ASSERT(actions != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    blk_actions_info found = {.is_all_ai = 1};
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_action action = actions[index];
        if (!filter_passes(filter, &action)) continue;
        actions[found.count] = action;
        found.count += 1;
        if ((action.flags & BLK_ACTION_DISABLED) != 0) continue;
        found.good += 1;
        const bool is_fix = action.kind.text_bytes > 0 && kind_is_fix(action.kind);
        if (is_fix && (action.flags & BLK_ACTION_PREFERRED) != 0) found.has_fix = 1;
        if ((action.flags & BLK_ACTION_OF_AI) != 0) found.has_ai = 1;
        if ((action.flags & BLK_ACTION_OF_AI) == 0) found.is_all_ai = 0;
    }
    actions_sorted self = {.actions = actions, .count = found.count};
    bk_sort(&(bk_sort_by){.is_after = actions_is_after, .swap = actions_swap, .context = &self},
        found.count);
    BK_ASSERT(found.count <= count);
    BK_ASSERT(found.good <= found.count);
    *info = found;
}

bool bk_actions_is_on_code(const bk_reader *reader, const bk_selection *selection) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(selection != NULL);
    if (!bk_selection_is_empty(selection)) return true;
    const bk_line_bytes line = bk_reader_line(reader, selection->place.line);
    const bk_byte place = {line.start + selection->place.column};
    BK_ASSERT(place.at <= line.end);
    uint32_t point = 0;
    if (place.at < line.end) {
        bk_letters after = bk_letters_open(reader, place);
        if (bk_letters_next(&after, &point) && !bk_letter_is_space(point)) return true;
    }
    if (place.at == line.start) return false;
    bk_letters before = bk_letters_open(reader, place);
    return bk_letters_back(&before, &point) && !bk_letter_is_space(point);
}
