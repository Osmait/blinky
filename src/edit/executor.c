#include "edit/executor.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "text/anchors.h"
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
    // An edit that inserts auto whitespace leaves at most three lines: before it, a new one and
    // its own. More than that are not trimmed.
    executor.trim_max = operations_max;
    executor.candidates = bk_arena_take(arena, sizeof(bk_trim) * count, alignof(bk_trim));
    executor.trim_lines = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t));
    executor.text = bk_arena_take(arena, text_bytes_max, 1);
    return executor;
}

// A command whose selection anchors keep through its edits.
static bool executor_is_kept(bk_after after) {
    BK_ASSERT(after <= BK_AFTER_GIVEN);
    return after == BK_AFTER_KEPT || after == BK_AFTER_TRACKED;
}

void bk_executor_start(bk_executor *executor) {
    BK_ASSERT(executor->operations_count <= executor->operations_max);
    BK_ASSERT(executor->commands_count <= executor->commands_max);
    executor->operations_count = 0;
    executor->commands_count = 0;
    executor->turns = NULL;
    executor->text_used = 0;
    executor->is_over = false;
    executor->is_in_rounds = false;
    executor->seen = (bk_reader_seen){.has_line = false};
}

void bk_executor_fail(bk_executor *executor, bk_limit limit) {
    BK_ASSERT(limit != BK_LIMIT_NONE);
    BK_ASSERT(executor->operations_count <= executor->operations_max);
    if (!executor->is_over) executor->limit = limit;
    executor->is_over = true;
}

void bk_executor_command(bk_executor *executor, bk_selection before, bk_after after) {
    BK_ASSERT(after <= BK_AFTER_GIVEN);
    BK_ASSERT(executor->commands_count < executor->commands_max);
    const uint32_t turn = executor->commands_count;
    executor->last = executor->turns == NULL ? turn : executor->turns[turn];
    BK_ASSERT(executor->last < executor->commands_max);
    executor->commands[executor->last] = (bk_command){
        .before = before,
        .tracked = before,
        .first = executor->operations_count,
        .count = 0,
        .after = after,
        .is_loser = false,
        .last_column = BK_EXECUTOR_NO_COLUMN,
    };
    executor->commands_count += 1;
}

const uint32_t *bk_executor_turns(bk_executor *executor, bk_cursors *cursors) {
    BK_ASSERT(executor->commands_count == 0);
    BK_ASSERT(cursors->count <= executor->commands_max);
    bk_cursors_order(cursors);
    executor->turns = cursors->order;
    return cursors->order;
}

void bk_executor_fix(
    bk_executor *executor, uint32_t first_lines, uint32_t last_lines, uint32_t last_column) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(command->after == BK_AFTER_TRACKED);
    command->first_lines = first_lines;
    command->last_lines = last_lines;
    command->last_column = last_column;
}

void bk_executor_units(bk_executor *executor, uint32_t units) {
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(units <= BK_MOVES_FAR);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(command->after == BK_AFTER_TRACKED);
    command->units = units;
}

void bk_executor_track(bk_executor *executor, bk_selection selection) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(executor_is_kept(command->after));
    command->tracked = selection;
}

void bk_executor_track_side(bk_executor *executor, bk_side side) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(executor_is_kept(command->after));
    command->has_empty_side = true;
    command->empty_side = side;
}

void bk_executor_follow(bk_executor *executor) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(executor_is_kept(command->after));
    command->is_follower = true;
}

bool bk_executor_has_selection(const bk_executor *executor, uint32_t command) {
    BK_ASSERT(command < executor->commands_max);
    BK_ASSERT(executor->commands_count <= executor->commands_max);
    if (command >= executor->commands_count) return false;
    const bk_command *done = &executor->commands[command];
    return done->count > 0 || done->is_follower;
}

void bk_executor_give(bk_executor *executor, bk_selection selection) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(command->after == BK_AFTER_END);
    command->after = BK_AFTER_GIVEN;
    command->kept_after = selection;
}

void bk_executor_text_less(bk_executor *executor, uint32_t bytes) {
    BK_ASSERT(bytes <= executor->text_used);
    BK_ASSERT(executor->text_used <= executor->text_max);
    executor->text_used -= bytes;
}

void bk_executor_keep_start(bk_executor *executor) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(executor_is_kept(command->after));
    command->is_start_kept = true;
}

void bk_executor_keep_place(bk_executor *executor) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(command->after == BK_AFTER_END || command->after == BK_AFTER_MOVED);
    command->after = BK_AFTER_START;
}

void bk_executor_keep_direction(bk_executor *executor) {
    BK_ASSERT(executor->commands_count > 0);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(command->after == BK_AFTER_TRACKED);
    command->is_direction_kept = true;
}

void bk_executor_select_less(bk_executor *executor, uint32_t bytes) {
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(bytes <= INT32_MAX);
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(command->after == BK_AFTER_SELECTS);
    command->bytes = -(int32_t)bytes;
}

void bk_executor_offset(bk_executor *executor, int32_t lines, int32_t bytes) {
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(lines <= 0);
    bk_command *command = &executor->commands[executor->last];
    command->after = BK_AFTER_MOVED;
    command->lines = lines;
    command->bytes = bytes;
}

static void executor_add(bk_executor *executor, const bk_reader *reader, bk_selection range,
    const uint8_t *text, uint32_t text_bytes, bool is_auto_whitespace) {
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(text != NULL || text_bytes == 0);
    const bk_spot first = bk_selection_first(&range);
    const bk_spot last = bk_selection_last(&range);
    if (executor->operations_count == executor->operations_max) {
        bk_executor_fail(executor, BK_LIMIT_EDITS);
        return;
    }
    bk_command *command = &executor->commands[executor->last];
    BK_ASSERT(command->first + command->count == executor->operations_count);
    // Most of them are in one line, and in the next one of the last that was added.
    const uint64_t start =
        (uint64_t)bk_reader_line_seen(reader, first.line, &executor->seen).start + first.column;
    const uint64_t end = (uint64_t)bk_reader_line_seen(reader, last.line, &executor->seen).start +
                         last.column;
    executor->operations[executor->operations_count] = (bk_operation){
        .start = start,
        .end = end,
        .first = first,
        .last = last,
        .raw_start = (2U * start) + 1U,
        .raw_end = (2U * end) + 1U,
        .text = text,
        .text_bytes = text_bytes,
        .command = executor->last,
        .is_auto_whitespace = is_auto_whitespace,
    };
    executor->operations_count += 1;
    command->count += 1;
}

void bk_executor_add(bk_executor *executor, const bk_reader *reader, bk_selection range,
    const uint8_t *text, uint32_t text_bytes, bool is_auto_whitespace) {
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(text != NULL || text_bytes == 0);
    if (bk_selection_is_empty(&range) && text_bytes == 0) return;
    executor_add(executor, reader, range, text, text_bytes, is_auto_whitespace);
}

void bk_executor_add_kept(bk_executor *executor, const bk_reader *reader, bk_selection range,
    const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(text != NULL || text_bytes == 0);
    executor_add(executor, reader, range, text, text_bytes, false);
}

void bk_executor_raw(bk_executor *executor, int32_t start_side, int32_t end_side) {
    BK_ASSERT(start_side >= -1);
    BK_ASSERT(start_side <= 1);
    BK_ASSERT(end_side >= -1);
    BK_ASSERT(end_side <= 1);
    if (executor->is_over) return; // It may be the one that did not fit.
    BK_ASSERT(executor->operations_count > 0);
    bk_operation *operation = &executor->operations[executor->operations_count - 1U];
    BK_ASSERT(operation->raw_start == (2U * operation->start) + 1U);
    BK_ASSERT(operation->raw_end == (2U * operation->end) + 1U);
    operation->raw_start = (uint64_t)((int64_t)operation->raw_start + start_side);
    operation->raw_end = (uint64_t)((int64_t)operation->raw_end + end_side);
}

void bk_executor_moves_anchors(bk_executor *executor) {
    BK_ASSERT(executor->operations_count <= executor->operations_max);
    BK_ASSERT(executor->commands_count > 0);
    if (executor->operations_count == 0) return; // It did not fit, or it changed nothing.
    executor->operations[executor->operations_count - 1U].moves_anchors = true;
}

uint8_t *bk_executor_text(bk_executor *executor, uint64_t bytes) {
    BK_ASSERT(executor->text_used <= executor->text_max);
    if (bytes > executor->text_max - executor->text_used) {
        bk_executor_fail(executor, BK_LIMIT_EDITS_TEXT);
        return NULL;
    }
    uint8_t *room = &executor->text[executor->text_used];
    executor->text_used += (uint32_t)bytes;
    BK_ASSERT(executor->text_used <= executor->text_max);
    return room;
}

// Sorting ----------------------------------------------------------------------------------------

// Whether operation `a` goes after `b`: by their ends, then by their starts, and then the one added
// later. Descending turns the first two around, and the last one stays, as a stable sort of
// JavaScript keeps them. Descending is for the losers, so it compares the places of Monaco before
// they are in the text.
static bool executor_is_later(const bk_executor *executor, uint32_t a, uint32_t b, bool is_down) {
    BK_ASSERT(a < executor->operations_count);
    BK_ASSERT(b < executor->operations_count);
    const bk_operation *first = &executor->operations[a];
    const bk_operation *second = &executor->operations[b];
    const uint64_t first_end = is_down ? first->raw_end : first->end;
    const uint64_t second_end = is_down ? second->raw_end : second->end;
    const uint64_t first_start = is_down ? first->raw_start : first->start;
    const uint64_t second_start = is_down ? second->raw_start : second->start;
    if (first_end != second_end) return (first_end > second_end) != is_down;
    if (first_start != second_start) return (first_start > second_start) != is_down;
    // The edits of a cursor come one after another, and the ones without a command after all.
    if (first->command != second->command) return first->command > second->command;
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

// The cursors are in order, so their edits nearly always are, or all of them the other way around.
// It turns those around, and answers whether nothing is left to sort.
static bool executor_was_sorted(bk_executor *executor, uint32_t count, bool is_down) {
    BK_ASSERT(count > 1);
    BK_ASSERT(count <= executor->operations_count);
    uint32_t *order = executor->order;
    const bool is_reversed = executor_is_later(executor, order[0], order[1], is_down);
    for (uint32_t at = 2; at < count; at += 1) {
        const bool is_down_here = executor_is_later(executor, order[at - 1U], order[at], is_down);
        if (is_down_here != is_reversed) return false;
    }
    if (!is_reversed) return true;
    for (uint32_t low = 0, high = count - 1U; low < high; low += 1, high -= 1) {
        const uint32_t swapped = order[low];
        order[low] = order[high];
        order[high] = swapped;
    }
    return true;
}

// A heap sort: it needs no more room, and takes n log n with any order.
static void executor_sort(bk_executor *executor, uint32_t count, bool is_down) {
    BK_ASSERT(count <= executor->operations_count);
    BK_ASSERT(executor->order != NULL);
    if (count < 2) return;
    if (executor_was_sorted(executor, count, is_down)) return;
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
        if (previous->raw_start >= operation->raw_end) {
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
        if (command != EXECUTOR_NONE && executor->commands[command].is_loser) continue;
        executor->order[count] = index;
        count += 1;
    }
    executor_sort(executor, count, false);
    for (uint32_t position = 0; position < count; position += 1) {
        const bk_operation *operation = &executor->operations[executor->order[position]];
        if (position > 0 && operation->start < executor->edits[position - 1U].end) {
            return EXECUTOR_NONE;
        }
        const uint32_t command = operation->command;
        const bool moves = operation->moves_anchors ||
                           (command != EXECUTOR_NONE &&
                               executor->commands[command].after == BK_AFTER_KEPT);
        executor->edits[position] = (blk_edit){
            .start = operation->start,
            .end = operation->end,
            .text = operation->text,
            .text_bytes = operation->text_bytes,
            .flags = moves ? BLK_EDIT_MOVES_ANCHORS : 0U,
        };
    }
    return count;
}

// `_getInverseEditRanges`: where each edit is in the new text. The ones before it moved it.
static void executor_new_places(
    bk_executor *executor, const bk_document *document, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= executor->operations_count);
    const bk_reader reader = bk_document_reader(document);
    bk_spots_walk walk = {.byte = 0};
    int64_t moved = 0;
    for (uint32_t position = 0; position < count; position += 1) {
        bk_operation *operation = &executor->operations[executor->order[position]];
        operation->text_bytes = (uint32_t)executor->edits[position].text_bytes;
        const bk_source source = bk_source_open(operation->text, operation->text_bytes);
        const uint64_t written = bk_source_count(&source);
        const uint64_t start = (uint64_t)((int64_t)operation->start + moved);
        operation->new_start = bk_spot_next(&reader, start, &walk);
        operation->new_end = bk_spot_next(&reader, start + written, &walk);
        moved += (int64_t)written - (int64_t)(operation->end - operation->start);
    }
}

// Trimming auto whitespace -----------------------------------------------------------------------

// The first of the sorted edits whose last line is not before `line`, or `count`. The lines of
// sorted edits that do not overlap only go up.
static uint32_t executor_first_reaching(
    const bk_executor *executor, uint32_t count, uint32_t line) {
    BK_ASSERT(count <= executor->operations_count);
    BK_ASSERT(executor->order != NULL);
    uint32_t low = 0;
    uint32_t high = count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (executor->operations[executor->order[middle]].last.line.at < line) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

// `editsAreNearCursors`: every cursor has an edit on one of its lines.
static bool executor_is_near(
    const bk_executor *executor, const bk_cursors *cursors, uint32_t count) {
    BK_ASSERT(count <= executor->operations_count);
    BK_ASSERT(cursors->count > 0);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection before = bk_cursor_selection(&cursors->cursors[index]);
        const uint32_t top = bk_selection_first(&before).line.at;
        const uint32_t bottom = bk_selection_last(&before).line.at;
        const uint32_t found = executor_first_reaching(executor, count, top);
        if (found == count) return false;
        if (executor->operations[executor->order[found]].first.line.at > bottom) return false;
    }
    return true;
}

// `allowTrimLine`: no edit touches the line, unless it only puts a line break after it or
// before it.
static bool executor_may_trim(
    const bk_executor *executor, const bk_moves *moves, uint32_t count, uint32_t line) {
    BK_ASSERT(count <= executor->operations_count);
    BK_ASSERT(moves->reader != NULL);
    const uint32_t line_bytes = bk_moves_line_bytes(moves, (bk_line){line});
    for (uint32_t at = executor_first_reaching(executor, count, line); at < count; at += 1) {
        const bk_operation *edit = &executor->operations[executor->order[at]];
        if (edit->first.line.at > line) break;
        const bool is_insert = edit->start == edit->end && edit->text_bytes > 0;
        const bool is_on_it = edit->first.line.at == line && is_insert;
        if (is_on_it && edit->first.column == line_bytes && edit->text[0] == '\n') continue;
        if (is_on_it && edit->first.column == 0 && edit->text[edit->text_bytes - 1U] == '\n') {
            continue;
        }
        return false;
    }
    return true;
}

// The lines that the last edit indented lose their spaces now, if this edit is near the cursors
// and does not touch them. Answers how many edits there are then.
static uint32_t executor_trim(
    bk_executor *executor, const bk_cursors *cursors, const bk_reader *reader, uint32_t count) {
    BK_ASSERT(executor->trim_count <= executor->trim_max);
    BK_ASSERT(count != EXECUTOR_NONE);
    if (!executor_is_near(executor, cursors, count)) return count;
    const bk_moves moves = {.reader = reader};
    const uint32_t commands_end = executor->operations_count;
    for (uint32_t index = 0; index < executor->trim_count; index += 1) {
        const bk_line line = {executor->trim_lines[index]};
        if (!executor_may_trim(executor, &moves, count, line.at)) continue;
        // Nobody asked for this, so the edits of the person go on without the ones that do not fit.
        if (executor->operations_count == executor->operations_max) break;
        const bk_spot first = {.line = line, .column = 0};
        const bk_spot last = {.line = line, .column = bk_moves_line_bytes(&moves, line)};
        executor->operations[executor->operations_count] = (bk_operation){
            .start = bk_spot_byte(reader, first),
            .end = bk_spot_byte(reader, last),
            .first = first,
            .last = last,
            .command = EXECUTOR_NONE,
        };
        executor->operations_count += 1;
    }
    return executor->operations_count == commands_end ? count : executor_batch(executor);
}

// Before the edit: the line where each edit of auto whitespace goes, if it is blank.
static void executor_old_lines(bk_executor *executor, const bk_reader *reader, uint32_t count) {
    BK_ASSERT(count <= executor->operations_count);
    BK_ASSERT(reader != NULL);
    const bk_moves moves = {.reader = reader};
    for (uint32_t position = 0; position < count; position += 1) {
        bk_operation *operation = &executor->operations[executor->order[position]];
        operation->is_blank_before = false;
        if (!operation->is_auto_whitespace || operation->start != operation->end) continue;
        const bk_line line = operation->first.line;
        if (bk_moves_first_text(&moves, line) != UINT32_MAX) continue;
        const uint32_t bytes = bk_moves_line_bytes(&moves, line);
        uint8_t *old = bk_executor_text(executor, bytes);
        if (old == NULL) return;
        const bk_byte start = {bk_line_start(reader, line).of[BK_SUM_BYTES]};
        (void)bk_reader_copy(reader, start, old, bytes);
        operation->is_blank_before = true;
        operation->old_at = (uint32_t)(old - executor->text);
        operation->old_bytes = bytes;
    }
}

// Whether a line is now the same as it was.
static bool executor_is_same(
    bk_executor *executor, const bk_moves *moves, const bk_trim *candidate, uint32_t bytes) {
    BK_ASSERT(candidate->old_at <= executor->text_used);
    BK_ASSERT(moves->reader != NULL);
    if (bytes != candidate->old_bytes) return false;
    const uint32_t used = executor->text_used;
    uint8_t *now = bk_executor_text(executor, bytes);
    if (now == NULL) {
        executor->is_over = false; // It was only to compare.
        return false;
    }
    const bk_byte start = {
        bk_line_start(moves->reader, (bk_line){candidate->line}).of[BK_SUM_BYTES]};
    (void)bk_reader_copy(moves->reader, start, now, bytes);
    bool is_same = true;
    for (uint32_t at = 0; at < bytes; at += 1) {
        is_same = is_same && now[at] == executor->text[candidate->old_at + at];
    }
    executor->text_used = used;
    return is_same;
}

// After the edit: the lines that only have the whitespace it put there, from the last one up, as
// `applyEdits` of the text buffer of Monaco finds them.
static void executor_find_trims(
    bk_executor *executor, const bk_document *document, uint32_t count) {
    BK_ASSERT(count <= executor->operations_count);
    BK_ASSERT(executor->trim_count == 0);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader};
    uint32_t found = 0;
    for (uint32_t position = 0; position < count; position += 1) {
        const bk_operation *operation = &executor->operations[executor->order[position]];
        if (!operation->is_auto_whitespace || operation->start != operation->end) continue;
        const uint32_t from = operation->new_start.line.at + (operation->is_blank_before ? 0U : 1U);
        for (uint32_t line = from; line <= operation->new_end.line.at && found < executor->trim_max;
            line += 1) {
            const bool is_first = line == operation->new_start.line.at;
            executor->candidates[found] = (bk_trim){
                .line = line,
                .old_at = is_first ? operation->old_at : 0U,
                .old_bytes = is_first ? operation->old_bytes : 0U,
            };
            found += 1;
        }
    }
    // They are in order, so the first of each line is the one a stable sort would keep.
    for (uint32_t index = found; index > 0; index -= 1) {
        const bk_trim *candidate = &executor->candidates[index - 1U];
        if (index > 1 && executor->candidates[index - 2U].line == candidate->line) continue;
        const uint32_t bytes = bk_moves_line_bytes(&moves, (bk_line){candidate->line});
        if (bytes == 0 || bk_moves_first_text(&moves, (bk_line){candidate->line}) != UINT32_MAX)
            continue;
        if (executor_is_same(executor, &moves, candidate, bytes)) continue;
        executor->trim_lines[executor->trim_count] = candidate->line;
        executor->trim_count += 1;
    }
}

// Running ----------------------------------------------------------------------------------------

// Whether the document has room for the anchors of `executor_keep`. The cursors gave theirs back.
static bool executor_has_room(const bk_executor *executor, const bk_document *document) {
    const bk_anchors *anchors = &document->anchors;
    BK_ASSERT(anchors->count_used <= anchors->count_max);
    BK_ASSERT(executor->commands_count > 0);
    uint32_t kept = 0;
    for (uint32_t index = 0; index < executor->commands_count; index += 1) {
        const bk_command *command = &executor->commands[index];
        if (executor_is_kept(command->after) && !command->is_loser) kept += 1;
    }
    return kept <= (anchors->count_max - anchors->count_used) / 2U;
}

// The command that came at some turn.
static bk_command *executor_command_at(const bk_executor *executor, uint32_t turn) {
    BK_ASSERT(turn < executor->commands_count);
    const uint32_t index = executor->turns == NULL ? turn : executor->turns[turn];
    BK_ASSERT(index < executor->commands_max);
    return &executor->commands[index];
}

// `trackSelection`: a selection never grows at its ends, and an empty one stays with the text
// after it, or with the text before it at the end of its line.
static void executor_keep(bk_executor *executor, bk_document *document) {
    BK_ASSERT(executor->commands_count > 0);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 1};
    for (uint32_t turn = 0; turn < executor->commands_count; turn += 1) {
        bk_command *command = executor_command_at(executor, turn);
        if (!executor_is_kept(command->after) || command->is_loser) continue;
        const bk_spot first = bk_selection_first(&command->tracked);
        const bk_spot last = bk_selection_last(&command->tracked);
        bk_side sides[2] = {BK_SIDE_AFTER, BK_SIDE_BEFORE};
        if (bk_spot_is_same(first, last)) {
            const bk_spot end = {first.line, bk_moves_line_bytes(&moves, first.line)};
            bk_side side = bk_spot_is_same(first, end) ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
            if (command->has_empty_side) side = command->empty_side;
            sides[0] = side;
            sides[1] = side;
        }
        const uint64_t bytes[2] = {bk_spot_byte(&reader, first), bk_spot_byte(&reader, last)};
        for (uint32_t end = 0; end < 2U; end += 1) {
            const bk_result result = bk_anchor_add(
                document, bytes[end], sides[end], &command->kept[end]);
            BK_ASSERT(result == BK_OK);
        }
    }
}

// The moves of `bk_executor_fix`, which may leave the text: the editor brings them back.
static void executor_fix(const bk_command *command, bk_spot *first, bk_spot *last) {
    BK_ASSERT(bk_spot_compare(*first, *last) <= 0);
    BK_ASSERT(command->after == BK_AFTER_KEPT || command->after == BK_AFTER_TRACKED);
    if (command->first_lines > 0) *first = (bk_spot){{first->line.at + command->first_lines}, 0};
    if (command->last_lines > 0) *last = (bk_spot){{last->line.at + command->last_lines}, 0};
    const bool is_lines = first->line.at < last->line.at;
    if (command->last_column != BK_EXECUTOR_NO_COLUMN && is_lines) {
        last->column = command->last_column;
    }
}

// The units of `bk_executor_units` on a spot of the text after. A line past the text stays as it
// is: the editor brings it back.
static bk_spot executor_units(const bk_reader *reader, bk_spot spot, uint32_t units) {
    BK_ASSERT(units > 0);
    BK_ASSERT(units <= BK_MOVES_FAR);
    if (spot.line.at >= bk_line_count(reader)) return spot;
    const bk_moves moves = {.reader = reader, .tab_size = 1};
    const uint32_t column = bk_moves_column_of_units(
        &moves, spot.line, bk_moves_units(&moves, spot) + units);
    BK_ASSERT(column >= spot.column);
    return (bk_spot){.line = spot.line, .column = column};
}

// Where the anchors of `executor_keep` are, as the selection of each command, and they go. The
// end of a range does not stay before its start. The last ones go first, so that the document gives
// the next ones in the same order.
static void executor_kept(bk_executor *executor, bk_document *document, bool is_done) {
    BK_ASSERT(executor->commands_count > 0);
    const bk_reader reader = bk_document_reader(document);
    for (uint32_t left = executor->commands_count; left > 0; left -= 1) {
        bk_command *command = executor_command_at(executor, left - 1U);
        if (!executor_is_kept(command->after) || command->is_loser) continue;
        uint32_t places[2] = {0, 0};
        for (uint32_t end = 2; end > 0; end -= 1) {
            places[end - 1U] = bk_anchor_place(document, command->kept[end - 1U]).at;
            bk_anchor_remove(document, command->kept[end - 1U]);
        }
        if (!is_done) continue;
        if (places[1] < places[0]) places[1] = places[0];
        bk_spot first = bk_spot_at(&reader, places[0]);
        const uint32_t start = bk_selection_first(&command->before).column;
        if (command->is_start_kept && first.column > start) first.column = start;
        bk_spot last = bk_spot_at(&reader, places[1]);
        executor_fix(command, &first, &last);
        if (command->units > 0) {
            first = executor_units(&reader, first, command->units);
            last = executor_units(&reader, last, command->units);
        }
        const bk_selection *tracked = command->is_direction_kept ? &command->before
                                                                 : &command->tracked;
        const bool is_forward = bk_spot_compare(tracked->anchor, tracked->place) <= 0;
        command->kept_after = is_forward ? (bk_selection){.anchor = first, .place = last}
                                         : (bk_selection){.anchor = last, .place = first};
    }
}

bk_result bk_executor_run(bk_executor *executor, bk_document *document, const bk_cursors *cursors,
    bool continues, bk_answer *answer) {
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(document != NULL);
    BK_ASSERT(answer != NULL);
    *answer = (bk_answer){.missing_bytes = 0};
    if (executor->is_over) {
        answer->limit = executor->limit;
        return BK_LIMIT_REACHED;
    }
    if (executor->operations_count == 0) return BK_NOTHING_TO_DO;
    executor_losers(executor);
    if (executor->commands[0].is_loser) return BK_NOTHING_TO_DO;
    uint32_t count = executor_batch(executor);
    if (count == EXECUTOR_NONE) return BK_INVALID;
    const bk_reader reader = bk_document_reader(document);
    const bool is_trimming = executor->is_trimming && !executor->is_in_rounds;
    const bool has_trims = is_trimming && executor->trim_count > 0 &&
                           executor->trim_version == document->version;
    if (has_trims) count = executor_trim(executor, cursors, &reader, count);
    if (count == EXECUTOR_NONE) return BK_INVALID;
    if (is_trimming) executor_old_lines(executor, &reader, count);
    if (executor->is_over || !executor_has_room(executor, document)) {
        answer->limit = executor->is_over ? executor->limit : BK_LIMIT_ANCHORS;
        return BK_LIMIT_REACHED;
    }
    bk_edits_clean(document, executor->edits, count);
    const bk_edit_batch batch = {
        .edits = executor->edits,
        .count = count,
        .is_clean = true,
        .continues = continues,
        .forgets = true,
    };
    executor_keep(executor, document);
    const bk_result result = bk_document_edit(document, &batch, answer);
    executor_kept(executor, document, result == BK_OK);
    // A command that changed nothing leaves them for the next one.
    if (result != BK_OK) return result;
    executor->trim_count = 0;
    // When every edit lost but the first cursor has none, the losers still go, as in Monaco.
    if (count > 0) executor_new_places(executor, document, count);
    if (is_trimming) executor_find_trims(executor, document, count);
    executor->trim_version = document->version;
    return BK_OK;
}

bk_selection bk_executor_selection(const bk_executor *executor, uint32_t command) {
    BK_ASSERT(command < executor->commands_count);
    const bk_command *done = &executor->commands[command];
    BK_ASSERT(!done->is_loser);
    BK_ASSERT(done->count > 0 || done->is_follower);
    if (executor_is_kept(done->after) || done->after == BK_AFTER_GIVEN) return done->kept_after;
    const bk_operation *first = &executor->operations[done->first];
    bk_selection selection = {.anchor = first->new_end, .place = first->new_end};
    if (done->after == BK_AFTER_START) {
        selection = (bk_selection){.anchor = first->new_start, .place = first->new_start};
    } else if (done->after == BK_AFTER_SELECTS) {
        // `bytes` takes the end back: a text that closes the selection stays out of it.
        BK_ASSERT(done->lines == 0);
        BK_ASSERT(done->bytes <= 0);
        bk_spot end = first->new_end;
        const bool is_one_line = end.line.at == first->new_start.line.at;
        const uint32_t least = is_one_line ? first->new_start.column : 0U;
        BK_ASSERT((int64_t)end.column + done->bytes >= (int64_t)least);
        end.column = (uint32_t)((int64_t)end.column + done->bytes);
        selection = (bk_selection){.anchor = first->new_start, .place = end};
    } else if (done->after == BK_AFTER_MOVED) {
        const int64_t line = (int64_t)first->new_end.line.at + done->lines;
        const int64_t column = (int64_t)first->new_end.column + done->bytes;
        const bk_spot moved = {
            .line = {line < 0 ? 0U : (uint32_t)line}, .column = column < 0 ? 0U : (uint32_t)column};
        selection = (bk_selection){.anchor = moved, .place = moved};
    } else if (done->after == BK_AFTER_BETWEEN) {
        const bk_operation *last = &executor->operations[done->first + done->count - 1U];
        selection = (bk_selection){.anchor = first->new_end, .place = last->new_start};
    } else if (done->after == BK_AFTER_LAST) {
        const bk_operation *last = &executor->operations[done->first + done->count - 1U];
        selection = (bk_selection){.anchor = last->new_end, .place = last->new_end};
    }
    return selection;
}

bool bk_executor_end(const bk_executor *executor, uint32_t command, bk_spot *end) {
    BK_ASSERT(command < executor->commands_count);
    const bk_command *done = &executor->commands[command];
    BK_ASSERT(!done->is_loser);
    if (done->count == 0) return false;
    *end = executor->operations[done->first + done->count - 1U].new_end;
    return true;
}
