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

void bk_history_remove_first(bk_history *history) {
    BK_ASSERT(history->undo_count > 0);
    BK_ASSERT(history->redo_end >= history->undo_count);
    history->first += 1;
    if (history->first == history->count_max) history->first = 0;
    history->undo_count -= 1;
    history->redo_end -= 1;
    history->count -= 1;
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

bk_record *bk_history_add(bk_history *history) {
    BK_ASSERT(history->redo_end == history->undo_count);
    BK_ASSERT(history->undo_count < history->count_max);
    const uint32_t index = history->undo_count;
    if (history->count == index) history->count += 1;
    history->undo_count += 1;
    history->redo_end += 1;
    bk_record *record = bk_history_at(history, index);
    bk_memory_zero(record, sizeof(*record));
    return record;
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
    BK_ASSERT(history->undo_count <= history->count);
    for (uint32_t size = 1; size <= history->undo_count; size += 1) {
        const bk_record *record = bk_history_at(history, history->undo_count - size);
        if ((record->flags & BK_RECORD_OPENS) != 0) return size;
    }
    BK_ASSERT(history->undo_count == 0);
    return 0;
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
    const uint32_t flags = record->flags;
    record->flags = (uint16_t)(flags & ~BK_RECORD_TREE);
    record->slot = piece->slot;
    record->removed_bytes = piece->sums.of[0];
    record->breaks = (uint16_t)piece->sums.of[1];
    record->points = (uint16_t)piece->sums.of[2];
    record->units = (uint16_t)piece->sums.of[3];
}
