#include "text/history.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(ed_record) == 32, "two records in each cache line");

ed_history ed_history_create(ed_arena *arena, uint32_t count_max) {
    ED_ASSERT(count_max > 0);
    ED_ASSERT(count_max <= UINT32_MAX / 2);
    ed_record *records = ed_arena_take(
        arena, (uint64_t)sizeof(ed_record) * count_max, alignof(ed_record));
    return (ed_history){.records = records, .count_max = count_max};
}

ed_record *ed_history_at(const ed_history *history, uint32_t index) {
    ED_ASSERT(index < history->count);
    ED_ASSERT(history->count <= history->count_max);
    uint32_t at = history->first + index;
    if (at >= history->count_max) at -= history->count_max;
    return &history->records[at];
}

void ed_history_remove_first(ed_history *history) {
    ED_ASSERT(history->undo_count > 0);
    ED_ASSERT(history->redo_end >= history->undo_count);
    history->first += 1;
    if (history->first == history->count_max) history->first = 0;
    history->undo_count -= 1;
    history->redo_end -= 1;
    history->count -= 1;
}

void ed_history_remove_last(ed_history *history) {
    ED_ASSERT(history->count > history->redo_end);
    ED_ASSERT(history->redo_end >= history->undo_count);
    history->count -= 1;
}

void ed_history_forget_redo(ed_history *history) {
    ED_ASSERT(history->redo_end >= history->undo_count);
    ED_ASSERT(history->redo_end <= history->count);
    history->redo_end = history->undo_count;
}

uint32_t ed_history_forget_redo_last(ed_history *history) {
    ED_ASSERT(history->redo_end > history->undo_count);
    ED_ASSERT(history->redo_end <= history->count);
    const uint32_t end = history->redo_end;
    while (history->redo_end > history->undo_count) {
        history->redo_end -= 1;
        const ed_record *record = ed_history_at(history, history->redo_end);
        if ((record->flags & ED_RECORD_OPENS) != 0) break;
    }
    return end - history->redo_end;
}

ed_record *ed_history_add(ed_history *history) {
    ED_ASSERT(history->redo_end == history->undo_count);
    ED_ASSERT(history->undo_count < history->count_max);
    const uint32_t index = history->undo_count;
    if (history->count == index) history->count += 1;
    history->undo_count += 1;
    history->redo_end += 1;
    ed_record *record = ed_history_at(history, index);
    ed_memory_zero(record, sizeof(*record));
    return record;
}

uint32_t ed_history_undo_group(const ed_history *history) {
    ED_ASSERT(history->undo_count <= history->count);
    for (uint32_t size = 1; size <= history->undo_count; size += 1) {
        const ed_record *record = ed_history_at(history, history->undo_count - size);
        if ((record->flags & ED_RECORD_OPENS) != 0) return size;
    }
    ED_ASSERT(history->undo_count == 0);
    return 0;
}

uint32_t ed_history_redo_group(const ed_history *history) {
    ED_ASSERT(history->undo_count <= history->redo_end);
    ED_ASSERT(history->redo_end <= history->count);
    if (history->undo_count == history->redo_end) return 0;
    uint32_t end = history->undo_count + 1U;
    while (end < history->redo_end) {
        if ((ed_history_at(history, end)->flags & ED_RECORD_OPENS) != 0) break;
        end += 1;
    }
    return end - history->undo_count;
}

ed_tree_item ed_record_piece(const ed_record *record) {
    ED_ASSERT((record->flags & (ED_RECORD_TREE | ED_RECORD_NEWLINE)) == 0);
    ED_ASSERT(record->removed_bytes > 0);
    return (ed_tree_item){
        .slot = record->slot,
        .sums = {.of = {record->removed_bytes, record->breaks, record->points, record->units}},
    };
}

void ed_record_piece_set(ed_record *record, const ed_tree_item *piece) {
    ED_ASSERT(piece->sums.of[0] > 0);
    ED_ASSERT(piece->sums.of[3] <= UINT16_MAX);
    const uint32_t flags = record->flags;
    record->flags = (uint16_t)(flags & ~ED_RECORD_TREE);
    record->slot = piece->slot;
    record->removed_bytes = piece->sums.of[0];
    record->breaks = (uint16_t)piece->sums.of[1];
    record->points = (uint16_t)piece->sums.of[2];
    record->units = (uint16_t)piece->sums.of[3];
}
