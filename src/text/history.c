#include "text/history.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(blk_record) == 32, "two records in each cache line");

blk_history blk_history_create(blk_arena *arena, uint32_t count_max) {
    BLK_ASSERT(count_max > 0);
    BLK_ASSERT(count_max <= UINT32_MAX / 2);
    blk_record *records = blk_arena_take(
        arena, (uint64_t)sizeof(blk_record) * count_max, alignof(blk_record));
    return (blk_history){.records = records, .count_max = count_max};
}

blk_record *blk_history_at(const blk_history *history, uint32_t index) {
    BLK_ASSERT(index < history->count);
    BLK_ASSERT(history->count <= history->count_max);
    uint32_t at = history->first + index;
    if (at >= history->count_max) at -= history->count_max;
    return &history->records[at];
}

void blk_history_remove_first(blk_history *history) {
    BLK_ASSERT(history->undo_count > 0);
    BLK_ASSERT(history->redo_end >= history->undo_count);
    history->first += 1;
    if (history->first == history->count_max) history->first = 0;
    history->undo_count -= 1;
    history->redo_end -= 1;
    history->count -= 1;
}

void blk_history_remove_last(blk_history *history) {
    BLK_ASSERT(history->count > history->redo_end);
    BLK_ASSERT(history->redo_end >= history->undo_count);
    history->count -= 1;
}

void blk_history_forget_redo(blk_history *history) {
    BLK_ASSERT(history->redo_end >= history->undo_count);
    BLK_ASSERT(history->redo_end <= history->count);
    history->redo_end = history->undo_count;
}

uint32_t blk_history_forget_redo_last(blk_history *history) {
    BLK_ASSERT(history->redo_end > history->undo_count);
    BLK_ASSERT(history->redo_end <= history->count);
    const uint32_t end = history->redo_end;
    while (history->redo_end > history->undo_count) {
        history->redo_end -= 1;
        const blk_record *record = blk_history_at(history, history->redo_end);
        if ((record->flags & BLK_RECORD_OPENS) != 0) break;
    }
    return end - history->redo_end;
}

blk_record *blk_history_add(blk_history *history) {
    BLK_ASSERT(history->redo_end == history->undo_count);
    BLK_ASSERT(history->undo_count < history->count_max);
    const uint32_t index = history->undo_count;
    if (history->count == index) history->count += 1;
    history->undo_count += 1;
    history->redo_end += 1;
    blk_record *record = blk_history_at(history, index);
    blk_memory_zero(record, sizeof(*record));
    return record;
}

uint32_t blk_history_undo_group(const blk_history *history) {
    BLK_ASSERT(history->undo_count <= history->count);
    for (uint32_t size = 1; size <= history->undo_count; size += 1) {
        const blk_record *record = blk_history_at(history, history->undo_count - size);
        if ((record->flags & BLK_RECORD_OPENS) != 0) return size;
    }
    BLK_ASSERT(history->undo_count == 0);
    return 0;
}

uint32_t blk_history_redo_group(const blk_history *history) {
    BLK_ASSERT(history->undo_count <= history->redo_end);
    BLK_ASSERT(history->redo_end <= history->count);
    if (history->undo_count == history->redo_end) return 0;
    uint32_t end = history->undo_count + 1U;
    while (end < history->redo_end) {
        if ((blk_history_at(history, end)->flags & BLK_RECORD_OPENS) != 0) break;
        end += 1;
    }
    return end - history->undo_count;
}

blk_tree_item blk_record_piece(const blk_record *record) {
    BLK_ASSERT((record->flags & (BLK_RECORD_TREE | BLK_RECORD_NEWLINE)) == 0);
    BLK_ASSERT(record->removed_bytes > 0);
    return (blk_tree_item){
        .slot = record->slot,
        .sums = {.of = {record->removed_bytes, record->breaks, record->points, record->units}},
    };
}

void blk_record_piece_set(blk_record *record, const blk_tree_item *piece) {
    BLK_ASSERT(piece->sums.of[0] > 0);
    BLK_ASSERT(piece->sums.of[3] <= UINT16_MAX);
    const uint32_t flags = record->flags;
    record->flags = (uint16_t)(flags & ~BLK_RECORD_TREE);
    record->slot = piece->slot;
    record->removed_bytes = piece->sums.of[0];
    record->breaks = (uint16_t)piece->sums.of[1];
    record->points = (uint16_t)piece->sums.of[2];
    record->units = (uint16_t)piece->sums.of[3];
}
