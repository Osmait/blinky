#include "text/history.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(bk_record) == 32, "two records in each cache line");
_Static_assert(BK_CONTENT_MAX >> 32U == UINT8_MAX, "what does not fit in the low part");

bk_history bk_history_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= UINT32_MAX / 2);
    bk_record *records = bk_arena_take(
        arena, (uint64_t)sizeof(bk_record) * count_max, alignof(bk_record));
    return (bk_history){.records = records, .count_max = count_max};
}

bk_record *bk_history_at(const bk_history *history, uint32_t index) {
    BK_ASSERT(index < history->count);
    BK_ASSERT(history->count <= history->count_max);
    uint32_t at = history->first + index;
    if (at >= history->count_max) at -= history->count_max;
    return &history->records[at];
}

static void history_group_forget(bk_history *history) {
    BK_ASSERT(history->group_size <= history->group_end);
    BK_ASSERT(history->group_trees <= history->group_size);
    history->group_end = 0;
    history->group_size = 0;
    history->group_trees = 0;
}

void bk_history_remove_first(bk_history *history) {
    BK_ASSERT(history->undo_count > 0);
    BK_ASSERT(history->redo_end >= history->undo_count);
    history->first += 1;
    if (history->first == history->count_max) history->first = 0;
    history->undo_count -= 1;
    history->redo_end -= 1;
    history->count -= 1;
    if (history->group_end > history->group_size) {
        history->group_end -= 1;
    } else {
        history_group_forget(history); // It was of that group.
    }
}

void bk_history_remove_last(bk_history *history) {
    BK_ASSERT(history->count > history->redo_end);
    BK_ASSERT(history->redo_end >= history->undo_count);
    history->count -= 1;
}

void bk_history_forget_redo(bk_history *history) {
    BK_ASSERT(history->redo_end >= history->undo_count);
    BK_ASSERT(history->redo_end <= history->count);
    history->redo_end = history->undo_count;
}

uint32_t bk_history_forget_redo_last(bk_history *history) {
    BK_ASSERT(history->redo_end > history->undo_count);
    BK_ASSERT(history->redo_end <= history->count);
    const uint32_t end = history->redo_end;
    while (history->redo_end > history->undo_count) {
        history->redo_end -= 1;
        const bk_record *record = bk_history_at(history, history->redo_end);
        if ((record->flags & BK_RECORD_OPENS) != 0) break;
    }
    return end - history->redo_end;
}

// `trees` is how many of its records have one.
static uint32_t history_group(const bk_history *history, uint32_t *trees) {
    BK_ASSERT(history->undo_count <= history->count);
    BK_ASSERT(history->group_end <= history->undo_count);
    *trees = 0;
    for (uint32_t size = 1; size <= history->undo_count; size += 1) {
        const bool is_known = history->group_size > 0 &&
                              history->group_end == history->undo_count + 1U - size;
        if (is_known) {
            *trees += history->group_trees;
            return history->group_size + size - 1U;
        }
        const bk_record *record = bk_history_at(history, history->undo_count - size);
        *trees += (record->flags & BK_RECORD_TREE) != 0 ? 1U : 0U;
        if ((record->flags & BK_RECORD_OPENS) != 0) return size;
    }
    BK_ASSERT(history->undo_count == 0);
    return 0;
}

// What is known of the last group, before another record goes after it. If a person undid
// something, nobody knows its size any more. It is counted once, and not again for each record.
static void history_group_know(bk_history *history) {
    BK_ASSERT(history->undo_count > 0);
    BK_ASSERT(history->group_end <= history->undo_count);
    uint32_t trees = 0;
    history->group_size = history_group(history, &trees);
    history->group_trees = trees;
    history->group_end = history->undo_count;
}

bk_record *bk_history_add(bk_history *history) {
    BK_ASSERT(history->redo_end == history->undo_count);
    BK_ASSERT(history->undo_count < history->count_max);
    const uint32_t index = history->undo_count;
    if (index > 0) history_group_know(history);
    if (history->count == index) history->count += 1;
    history->undo_count += 1;
    history->redo_end += 1;
    bk_record *record = bk_history_at(history, index);
    bk_memory_zero(record, sizeof(*record));
    return record;
}

void bk_history_go_back(bk_history *history) {
    BK_ASSERT(history->undo_count > 0);
    BK_ASSERT(history->group_size <= history->group_end);
    history->undo_count -= 1;
    if (history->group_end <= history->undo_count) return;
    history_group_forget(history); // Another record may take the place of this one.
}

void bk_history_go_on(bk_history *history) {
    BK_ASSERT(history->undo_count < history->redo_end);
    BK_ASSERT(history->group_end <= history->undo_count);
    history->undo_count += 1;
}

bool bk_history_has_undo(const bk_history *history) {
    BK_ASSERT(history->undo_count <= history->redo_end);
    BK_ASSERT(history->redo_end <= history->count);
    return history->undo_count > 0;
}

bool bk_history_has_redo(const bk_history *history) {
    BK_ASSERT(history->undo_count <= history->redo_end);
    BK_ASSERT(history->redo_end <= history->count);
    return history->redo_end > history->undo_count;
}

uint32_t bk_history_undo_group(const bk_history *history) {
    uint32_t trees = 0;
    const uint32_t size = history_group(history, &trees);
    BK_ASSERT(trees <= size);
    BK_ASSERT(size <= history->undo_count);
    return size;
}

bool bk_history_trees_are_last(const bk_history *history) {
    uint32_t trees = 0;
    const uint32_t size = history_group(history, &trees);
    BK_ASSERT(trees <= size);
    BK_ASSERT(trees <= history->trees);
    return trees == history->trees;
}

uint32_t bk_history_redo_group(const bk_history *history) {
    BK_ASSERT(history->undo_count <= history->redo_end);
    BK_ASSERT(history->redo_end <= history->count);
    if (history->undo_count == history->redo_end) return 0;
    uint32_t end = history->undo_count + 1U;
    while (end < history->redo_end) {
        if ((bk_history_at(history, end)->flags & BK_RECORD_OPENS) != 0) break;
        end += 1;
    }
    return end - history->undo_count;
}

uint32_t bk_history_group_after(const bk_history *history, bool is_redo, uint32_t passed) {
    const uint32_t most = is_redo ? history->redo_end - history->undo_count : history->undo_count;
    BK_ASSERT(history->undo_count <= history->redo_end);
    BK_ASSERT(passed <= most);
    uint32_t size = 0;
    while (passed + size < most) {
        const uint32_t next = passed + size;
        const uint32_t index = is_redo ? history->undo_count + next
                                       : history->undo_count - 1U - next;
        const bool opens = (bk_history_at(history, index)->flags & BK_RECORD_OPENS) != 0;
        if (is_redo && opens && size > 0) break; // The one after it.
        size += 1;
        if (!is_redo && opens) break;
    }
    return size;
}

void bk_history_tree_set(bk_history *history, bk_record *record, uint32_t tree) {
    BK_ASSERT((record->flags & (BK_RECORD_TREE | BK_RECORD_NEWLINE)) == 0);
    BK_ASSERT(tree != BK_TREE_NONE);
    record->flags |= BK_RECORD_TREE;
    record->slot = tree;
    history->trees += 1;
}

void bk_history_tree_clear(bk_history *history, bk_record *record) {
    if ((record->flags & BK_RECORD_TREE) == 0) return;
    BK_ASSERT(history->trees > 0);
    BK_ASSERT(record->slot != BK_TREE_NONE);
    record->flags = (uint8_t)((uint32_t)record->flags & ~BK_RECORD_TREE);
    record->slot = BK_TREE_NONE;
    history->trees -= 1;
}

uint64_t bk_record_content(const bk_record *record) {
    BK_ASSERT(record != NULL);
    return ((uint64_t)record->content_high << 32U) | record->content_low;
}

void bk_record_content_set(bk_record *record, uint64_t content) {
    BK_ASSERT(content <= BK_CONTENT_MAX);
    record->content_low = (uint32_t)content;
    record->content_high = (uint8_t)(content >> 32U);
    BK_ASSERT(bk_record_content(record) == content);
}

bk_tree_item bk_record_piece(const bk_record *record) {
    BK_ASSERT((record->flags & (BK_RECORD_TREE | BK_RECORD_NEWLINE)) == 0);
    BK_ASSERT(record->removed_bytes > 0);
    return (bk_tree_item){
        .slot = record->slot,
        .sums = {.of = {record->removed_bytes, record->breaks, record->points, record->units}},
    };
}

void bk_record_piece_set(bk_record *record, const bk_tree_item *piece) {
    BK_ASSERT(piece->sums.of[0] > 0);
    BK_ASSERT(piece->sums.of[3] <= UINT16_MAX);
    BK_ASSERT((record->flags & BK_RECORD_TREE) == 0);
    record->slot = piece->slot;
    record->removed_bytes = piece->sums.of[0];
    record->breaks = (uint16_t)piece->sums.of[1];
    record->points = (uint16_t)piece->sums.of[2];
    record->units = (uint16_t)piece->sums.of[3];
}
