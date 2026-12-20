#include "edit/executor.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "text/source.h"

#include "blinky.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EXECUTOR_NONE UINT32_MAX
#define EXECUTOR_DEPTH_MAX 32U // Of a heap of less than 2^32.

bk_executor bk_executor_create(
    bk_arena *arena, uint32_t commands_max, uint32_t operations_max, uint32_t text_bytes_max) {
    BK_ASSERT(commands_max > 0);
    BK_ASSERT(operations_max > 0);
    BK_ASSERT(operations_max < UINT32_MAX / 2U);
    const uint64_t count = operations_max;
    bk_executor executor = {
        .operations_max = operations_max,
        .commands_max = commands_max,
        .text_max = text_bytes_max,
    };
    executor.operations = bk_arena_take(arena, sizeof(bk_operation) * count, alignof(bk_operation));
    executor.edits = bk_arena_take(arena, sizeof(blk_edit) * count, alignof(blk_edit));
    executor.order = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t));
    executor.positions = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t));
    executor.before = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t));
    executor.after = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t));
    executor.commands = bk_arena_take(
        arena, sizeof(bk_command) * (uint64_t)commands_max, alignof(bk_command));
    executor.text = bk_arena_take(arena, text_bytes_max, 1);
    return executor;
}

void bk_executor_start(bk_executor *executor) {
    BK_ASSERT(executor->operations_count <= executor->operations_max);
    BK_ASSERT(executor->commands_count <= executor->commands_max);
    executor->operations_count = 0;
    executor->commands_count = 0;
    executor->text_used = 0;
    executor->is_over = false;
}

void bk_executor_command(bk_executor *executor, bk_after after) {
    BK_ASSERT(after <= BK_AFTER_SELECTS);
    BK_ASSERT(executor->commands_count < executor->commands_max);
    executor->commands[executor->commands_count] = (bk_command){
        .first = executor->operations_count,
        .count = 0,
        .after = after,
        .is_loser = false,
    };
    executor->commands_count += 1;
}

uint64_t bk_executor_byte(const bk_reader *reader, bk_spot spot) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(spot.line.at < UINT32_MAX);
    return (uint64_t)bk_line_start(reader, spot.line).of[BK_SUM_BYTES] + spot.column;
}

void bk_executor_add(bk_executor *executor, const bk_reader *reader, bk_selection range,
    const uint8_t *text, uint32_t text_bytes, bool is_auto_whitespace) {
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(text != NULL || text_bytes == 0);
    const bk_spot first = bk_selection_first(&range);
    const bk_spot last = bk_selection_last(&range);
    if (bk_spot_is_same(first, last) && text_bytes == 0) return;
    if (executor->operations_count == executor->operations_max) {
        executor->is_over = true;
        return;
    }
    bk_command *command = &executor->commands[executor->commands_count - 1U];
    BK_ASSERT(command->first + command->count == executor->operations_count);
    executor->operations[executor->operations_count] = (bk_operation){
        .start = bk_executor_byte(reader, first),
        .end = bk_executor_byte(reader, last),
        .text = text,
        .text_bytes = text_bytes,
        .command = executor->commands_count - 1U,
        .is_auto_whitespace = is_auto_whitespace,
    };
    executor->operations_count += 1;
    command->count += 1;
}

uint8_t *bk_executor_text(bk_executor *executor, uint32_t bytes) {
    BK_ASSERT(executor->text_used <= executor->text_max);
    if (bytes > executor->text_max - executor->text_used) {
        executor->is_over = true;
        return NULL;
    }
    uint8_t *room = &executor->text[executor->text_used];
    executor->text_used += bytes;
    BK_ASSERT(executor->text_used <= executor->text_max);
    return room;
}

// Sorting ----------------------------------------------------------------------------------------

// Whether operation `a` goes after `b`: by their ends, then by their starts, and then the one added
// later. Descending turns the first two around, and the last one stays, as a stable sort of
// JavaScript keeps them.
static bool executor_is_later(const bk_executor *executor, uint32_t a, uint32_t b, bool is_down) {
    BK_ASSERT(a < executor->operations_count);
    BK_ASSERT(b < executor->operations_count);
    const bk_operation *first = &executor->operations[a];
    const bk_operation *second = &executor->operations[b];
    if (first->end != second->end) return (first->end > second->end) != is_down;
    if (first->start != second->start) return (first->start > second->start) != is_down;
    return a > b;
}

static void executor_sift(bk_executor *executor, uint32_t root, uint32_t count, bool is_down) {
    BK_ASSERT(root < count);
    BK_ASSERT(count <= executor->operations_count);
    uint32_t *order = executor->order;
    for (uint32_t depth = 0; depth < EXECUTOR_DEPTH_MAX; depth += 1) {
        uint32_t child = (2U * root) + 1U;
        if (child >= count) return;
        if (child + 1U < count &&
            executor_is_later(executor, order[child + 1U], order[child], is_down)) {
            child += 1;
        }
        if (!executor_is_later(executor, order[child], order[root], is_down)) return;
        const uint32_t swapped = order[root];
        order[root] = order[child];
        order[child] = swapped;
        root = child;
    }
    BK_ASSERT(false);
}

// A heap sort: it needs no more room, and takes n log n with any order.
static void executor_sort(bk_executor *executor, uint32_t count, bool is_down) {
    BK_ASSERT(count <= executor->operations_count);
    BK_ASSERT(executor->order != NULL);
    if (count < 2) return;
    for (uint32_t root = count / 2U; root > 0; root -= 1) {
        executor_sift(executor, root - 1U, count, is_down);
    }
    for (uint32_t end = count; end > 1; end -= 1) {
        const uint32_t swapped = executor->order[0];
        executor->order[0] = executor->order[end - 1U];
        executor->order[end - 1U] = swapped;
        executor_sift(executor, 0, end - 1U, is_down);
    }
}

// Losers -----------------------------------------------------------------------------------------

static bool executor_is_gone(const bk_executor *executor, uint32_t position) {
    BK_ASSERT(position < executor->operations_count);
    const uint32_t command = executor->operations[executor->order[position]].command;
    BK_ASSERT(command < executor->commands_count);
    return executor->commands[command].is_loser;
}

static void executor_lose(bk_executor *executor, uint32_t loser) {
    BK_ASSERT(loser < executor->commands_count);
    BK_ASSERT(!executor->commands[loser].is_loser);
    bk_command *command = &executor->commands[loser];
    command->is_loser = true;
    for (uint32_t index = command->first; index < command->first + command->count; index += 1) {
        // A position that goes keeps its own links, so a walk from it reaches the ones left.
        const uint32_t position = executor->positions[index];
        const uint32_t before = executor->before[position];
        const uint32_t after = executor->after[position];
        if (before != EXECUTOR_NONE) executor->after[before] = after;
        if (after != EXECUTOR_NONE) executor->before[after] = before;
    }
}

// `_getLoserCursorMap`: from the last edit back, two neighbours that overlap make the later cursor
// lose all of its edits. Then the walk goes on from the closest edit that is left.
static void executor_losers(bk_executor *executor) {
    const uint32_t count = executor->operations_count;
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) executor->order[index] = index;
    executor_sort(executor, count, true);
    for (uint32_t position = 0; position < count; position += 1) {
        executor->positions[executor->order[position]] = position;
        executor->before[position] = position == 0 ? EXECUTOR_NONE : position - 1U;
        executor->after[position] = position + 1U == count ? EXECUTOR_NONE : position + 1U;
    }
    uint32_t current = count > 1 ? 1U : EXECUTOR_NONE;
    // Each step goes on, or takes at least one edit away.
    for (uint32_t step = 0; current != EXECUTOR_NONE; step += 1) {
        BK_ASSERT(step < 2U * count);
        const uint32_t before = executor->before[current];
        if (before == EXECUTOR_NONE) {
            current = executor->after[current];
            continue;
        }
        const bk_operation *previous = &executor->operations[executor->order[before]];
        const bk_operation *operation = &executor->operations[executor->order[current]];
        if (previous->start >= operation->end) {
            current = executor->after[current];
            continue;
        }
        const uint32_t loser = previous->command > operation->command ? previous->command
                                                                      : operation->command;
        executor_lose(executor, loser);
        while (current != EXECUTOR_NONE && executor_is_gone(executor, current)) {
            current = executor->after[current];
        }
    }
}

// Running ----------------------------------------------------------------------------------------

// The operations that are left, from the first place to the last, as edits of the document.
// EXECUTOR_NONE if two of them overlap, which Monaco does not allow either.
static uint32_t executor_batch(bk_executor *executor) {
    BK_ASSERT(executor->operations_count > 0);
    BK_ASSERT(!executor->commands[0].is_loser);
    uint32_t count = 0;
    for (uint32_t index = 0; index < executor->operations_count; index += 1) {
        const uint32_t command = executor->operations[index].command;
        if (executor->commands[command].is_loser) continue;
        executor->order[count] = index;
        count += 1;
    }
    executor_sort(executor, count, false);
    for (uint32_t position = 0; position < count; position += 1) {
        const bk_operation *operation = &executor->operations[executor->order[position]];
        if (position > 0 && operation->start < executor->edits[position - 1U].end) {
            return EXECUTOR_NONE;
        }
        executor->edits[position] = (blk_edit){
            .start = operation->start,
            .end = operation->end,
            .text = operation->text,
            .text_bytes = operation->text_bytes,
        };
    }
    return count;
}

bk_spot bk_executor_spot(const bk_reader *reader, uint64_t byte) {
    BK_ASSERT(byte <= UINT32_MAX);
    BK_ASSERT(bk_reader_is_place(reader, byte));
    const bk_tree_sums place = bk_reader_place(reader, (bk_byte){(uint32_t)byte});
    const bk_line line = {place.of[BK_SUM_BREAKS]};
    const uint32_t start = bk_line_start(reader, line).of[BK_SUM_BYTES];
    return (bk_spot){.line = line, .column = (uint32_t)byte - start};
}

// `_getInverseEditRanges`: where each edit is in the new text. The ones before it moved it.
static void executor_new_places(
    bk_executor *executor, const bk_document *document, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= executor->operations_count);
    const bk_reader reader = bk_document_reader(document);
    int64_t moved = 0;
    for (uint32_t position = 0; position < count; position += 1) {
        bk_operation *operation = &executor->operations[executor->order[position]];
        const bk_source source = bk_source_open(operation->text, operation->text_bytes);
        const uint64_t written = bk_source_count(&source);
        const uint64_t start = (uint64_t)((int64_t)operation->start + moved);
        operation->new_start = bk_executor_spot(&reader, start);
        operation->new_end = bk_executor_spot(&reader, start + written);
        moved += (int64_t)written - (int64_t)(operation->end - operation->start);
    }
}

bk_result bk_executor_run(
    bk_executor *executor, bk_document *document, bool continues, bk_answer *answer) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (executor->is_over) return BK_LIMIT_REACHED;
    if (executor->operations_count == 0) return BK_NOTHING_TO_DO;
    executor_losers(executor);
    if (executor->commands[0].is_loser) return BK_NOTHING_TO_DO;
    const uint32_t count = executor_batch(executor);
    if (count == EXECUTOR_NONE) return BK_INVALID;
    const bk_edit_batch batch = {
        .edits = executor->edits,
        .count = count,
        .continues = continues,
        .forgets = true,
    };
    const bk_result result = bk_document_edit(document, &batch, answer);
    if (result != BK_OK) return result;
    // When every edit lost but the first cursor has none, the losers still go, as in Monaco.
    if (count > 0) executor_new_places(executor, document, count);
    return BK_OK;
}

bk_selection bk_executor_selection(
    const bk_executor *executor, uint32_t command, bk_selection before) {
    BK_ASSERT(command < executor->commands_count);
    const bk_command *done = &executor->commands[command];
    BK_ASSERT(!done->is_loser);
    if (done->count == 0) return before;
    const bk_operation *first = &executor->operations[done->first];
    bk_selection selection = {.anchor = first->new_end, .place = first->new_end};
    if (done->after == BK_AFTER_START) {
        selection = (bk_selection){.anchor = first->new_start, .place = first->new_start};
    } else if (done->after == BK_AFTER_SELECTS) {
        selection = (bk_selection){.anchor = first->new_start, .place = first->new_end};
    }
    return selection;
}
