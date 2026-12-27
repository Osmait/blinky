#include "large/history.h"

#include "base/arena.h"
#include "base/assert.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_large_history bk_large_history_create(bk_arena *arena, uint32_t records_max, uint32_t text_max) {
    BK_ASSERT(records_max > 0);
    BK_ASSERT(text_max > 0);
    return (bk_large_history){
        .records = bk_arena_take(
            arena, (uint64_t)records_max * sizeof(bk_large_record), alignof(bk_large_record)),
        .text = bk_arena_take(arena, text_max, 1),
        .records_max = records_max,
        .text_max = text_max,
    };
}

void bk_large_history_clear(bk_large_history *history) {
    BK_ASSERT(history->count <= history->records_max);
    history->first = 0;
    history->count = 0;
    history->done = 0;
    history->text_end = 0;
    history->is_saved = false;
    history->step_end = 0;
    history->step_records = 0;
    history->step_text = 0;
}

static uint32_t history_slot(const bk_large_history *history, uint32_t index) {
    const uint64_t slot = (uint64_t)history->first + index;
    BK_ASSERT(slot < 2U * (uint64_t)history->records_max);
    return (uint32_t)(slot < history->records_max ? slot : slot - history->records_max);
}

const bk_large_record *bk_large_history_at(const bk_large_history *history, uint32_t index) {
    BK_ASSERT(index < history->count);
    return &history->records[history_slot(history, index)];
}

void bk_large_history_cut(bk_large_history *history) {
    BK_ASSERT(history->done <= history->count);
    if (history->done == history->count) return;
    history->text_end = bk_large_history_at(history, history->done)->text_at;
    history->count = history->done;
}

// Where some bytes in a row fit, or `text_max` if they do not. The start of the oldest text is
// never touched, so an empty ring and a full one are not the same.
static uint32_t history_room(const bk_large_history *history, uint32_t bytes) {
    const uint32_t end = history->text_end;
    BK_ASSERT(end <= history->text_max);
    if (history->count == 0) return bytes < history->text_max ? 0 : history->text_max;
    const uint32_t start = bk_large_history_at(history, 0)->text_at;
    if (end < start) return bytes < start - end ? end : history->text_max;
    if (bytes < history->text_max - end) return end;
    return bytes < start ? 0 : history->text_max;
}

typedef struct history_step {
    uint32_t records;
    uint64_t text;
} history_step;

// What the last step that is done has.
static history_step history_last(const bk_large_history *history) {
    if (history->step_end == history->done) {
        return (history_step){.records = history->step_records, .text = history->step_text};
    }
    history_step step = {.records = 0};
    uint32_t index = history->done;
    bool is_start = false;
    while (index > 0 && !is_start) {
        index -= 1;
        const bk_large_record *record = bk_large_history_at(history, index);
        step.records += 1U;
        step.text += (uint64_t)record->old_bytes + record->new_bytes;
        is_start = (record->flags & BK_LARGE_RECORD_STARTS) != 0;
    }
    BK_ASSERT(step.records <= history->done);
    return step;
}

bool bk_large_history_add(
    bk_large_history *history, const bk_large_record *record, uint8_t **text) {
    BK_ASSERT(history->done == history->count);
    BK_ASSERT(text != NULL);
    if (history->count == history->records_max) return false;
    const uint32_t bytes = record->old_bytes + record->new_bytes;
    const uint32_t at = history_room(history, bytes);
    if (at == history->text_max) return false;
    bk_large_record *own = &history->records[history_slot(history, history->count)];
    *own = *record;
    own->text_at = at;
    if (history->count == 0) own->flags |= BK_LARGE_RECORD_STARTS;
    const bool is_start = (own->flags & BK_LARGE_RECORD_STARTS) != 0;
    const history_step before = is_start ? (history_step){.records = 0} : history_last(history);
    history->text_end = at + bytes;
    history->count += 1U;
    history->done = history->count;
    history->is_saved = false;
    history->step_end = history->done;
    history->step_records = before.records + 1U;
    history->step_text = before.text + bytes;
    *text = &history->text[at];
    return true;
}

// The first record of the step after the oldest one, or the count.
static uint32_t history_second(const bk_large_history *history) {
    BK_ASSERT(history->count > 0);
    uint32_t index = 1;
    while (index < history->count &&
           (bk_large_history_at(history, index)->flags & BK_LARGE_RECORD_STARTS) == 0) {
        index += 1;
    }
    return index;
}

bool bk_large_history_drop(bk_large_history *history) {
    if (history->count == 0) return false;
    const uint32_t second = history_second(history);
    BK_ASSERT(second <= history->count);
    if (second == history->count || second > history->done) return false;
    history->first = history_slot(history, second);
    history->count -= second;
    history->done -= second;
    if (history->step_end <= second) {
        history->step_end = 0;
        history->step_records = 0;
        history->step_text = 0;
    } else {
        history->step_end -= second;
    }
    return true;
}

bool bk_large_history_fits(
    const bk_large_history *history, uint32_t records, uint64_t text_bytes, bool goes_on) {
    BK_ASSERT(history->done <= history->count);
    const history_step step = goes_on ? history_last(history) : (history_step){.records = 0};
    // A text is all in a row, so the end of the ring may stay empty: half of it is always enough.
    return (uint64_t)step.records + records <= history->records_max &&
           step.text + text_bytes < history->text_max / 2U;
}

bool bk_large_history_takes(
    const bk_large_history *history, uint32_t records, uint64_t text_bytes, bool *goes_on) {
    BK_ASSERT(goes_on != NULL);
    BK_ASSERT(history->done <= history->count);
    if (bk_large_history_fits(history, records, text_bytes, *goes_on)) return true;
    if (!*goes_on || !history->is_saved) return false;
    *goes_on = false;
    return bk_large_history_fits(history, records, text_bytes, false);
}
