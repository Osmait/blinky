#include "edit/executor.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/spots.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define COMMANDS_MAX 6U
#define OPERATIONS_MAX 24U
#define TEXT_BYTES_MAX 256U
#define ROUNDS 20000U

typedef struct operation {
    uint32_t start;
    uint32_t end;
    uint32_t command;
    uint32_t index; // In the order they were added.
    char text[4];
    uint32_t text_bytes;
} operation;

typedef struct trial {
    char text[TEXT_BYTES_MAX];
    uint32_t text_bytes;
    operation operations[OPERATIONS_MAX];
    uint32_t count;
    uint32_t commands;
    uint32_t firsts[COMMANDS_MAX]; // The first operation of each command, or UINT32_MAX.
} trial;

// The model: `_getLoserCursorMap` of Monaco as it is written, with a stable sort and splices.

static int32_t compare_by_ends(const operation *a, const operation *b) {
    if (a->end != b->end) return a->end < b->end ? -1 : 1;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    return 0;
}

static void sort_stable(operation *operations, uint32_t count, int32_t sign) {
    for (uint32_t index = 1; index < count; index += 1) {
        const operation moved = operations[index];
        uint32_t at = index;
        while (at > 0 && sign * compare_by_ends(&operations[at - 1U], &moved) > 0) {
            operations[at] = operations[at - 1U];
            at -= 1;
        }
        operations[at] = moved;
    }
}

static void model_losers(const trial *self, bool *is_loser) {
    static operation sorted[OPERATIONS_MAX];
    (void)memcpy(sorted, self->operations, sizeof(operation) * self->count);
    int32_t count = (int32_t)self->count;
    sort_stable(sorted, self->count, -1);
    for (int32_t index = 1; index < count; index += 1) {
        const operation *previous = &sorted[index - 1];
        const operation *current = &sorted[index];
        if (previous->start >= current->end) continue;
        const uint32_t loser = previous->command > current->command ? previous->command
                                                                    : current->command;
        is_loser[loser] = true;
        for (int32_t at = 0; at < count; at += 1) {
            if (sorted[at].command != loser) continue;
            (void)memmove(
                &sorted[at], &sorted[at + 1], sizeof(operation) * (uint32_t)(count - at - 1));
            count -= 1;
            if (at < index) index -= 1;
            at -= 1;
        }
        if (index > 0) index -= 1;
    }
}

static uint32_t random_below(test_random *random, uint32_t limit) {
    return test_random_next(random) % limit;
}

static void trial_make(trial *self, test_random *random) {
    *self = (trial){.text_bytes = 1U + random_below(random, 40)};
    for (uint32_t at = 0; at < self->text_bytes; at += 1) {
        self->text[at] = "abc\n"[random_below(random, 4)];
    }
    self->commands = 1U + random_below(random, COMMANDS_MAX);
    for (uint32_t command = 0; command < self->commands; command += 1) {
        self->firsts[command] = UINT32_MAX;
        const uint32_t count = random_below(random, 4);
        for (uint32_t step = 0; step < count && self->count < OPERATIONS_MAX; step += 1) {
            operation *added = &self->operations[self->count];
            const uint32_t a = random_below(random, self->text_bytes + 1U);
            const uint32_t b = random_below(random, 3) == 0
                                   ? a
                                   : random_below(random, self->text_bytes + 1U);
            *added = (operation){.start = a < b ? a : b, .end = a < b ? b : a, .command = command};
            added->text_bytes = random_below(random, 4);
            for (uint32_t at = 0; at < added->text_bytes; at += 1) {
                added->text[at] = "xy\n"[random_below(random, 3)];
            }
            if (added->start == added->end && added->text_bytes == 0) continue;
            added->index = self->count;
            if (self->firsts[command] == UINT32_MAX) self->firsts[command] = self->count;
            self->count += 1;
        }
    }
}

typedef struct expected {
    bk_result result;
    char text[TEXT_BYTES_MAX * 2U];
    uint32_t text_bytes;
    uint32_t ends[OPERATIONS_MAX]; // Of each operation in the new text.
    bool is_loser[COMMANDS_MAX];
} expected;

static void model_run(const trial *self, expected *out) {
    *out = (expected){.result = BK_OK, .text_bytes = self->text_bytes};
    (void)memcpy(out->text, self->text, self->text_bytes);
    if (self->count == 0) {
        out->result = BK_NOTHING_TO_DO;
        return;
    }
    model_losers(self, out->is_loser);
    if (out->is_loser[0]) {
        out->result = BK_NOTHING_TO_DO;
        return;
    }
    static operation left[OPERATIONS_MAX];
    uint32_t count = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (!out->is_loser[self->operations[index].command])
            left[count++] = self->operations[index];
    }
    sort_stable(left, count, 1);
    int64_t moved = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        if (index > 0 && left[index].start < left[index - 1U].end) {
            out->result = BK_INVALID;
            out->text_bytes = self->text_bytes;
            (void)memcpy(out->text, self->text, self->text_bytes);
            return;
        }
        const uint32_t start = (uint32_t)((int64_t)left[index].start + moved);
        const uint32_t removed = left[index].end - left[index].start;
        (void)memmove(&out->text[start + left[index].text_bytes], &out->text[start + removed],
            out->text_bytes - start - removed);
        (void)memcpy(&out->text[start], left[index].text, left[index].text_bytes);
        out->text_bytes = out->text_bytes - removed + left[index].text_bytes;
        out->ends[left[index].index] = start + left[index].text_bytes;
        moved += (int64_t)left[index].text_bytes - (int64_t)removed;
    }
}

static uint64_t executor_bytes;

static bk_executor executor_make(void **memory) {
    bk_arena arena = bk_arena_measure();
    (void)bk_executor_create(&arena, COMMANDS_MAX, OPERATIONS_MAX, 64);
    const uint64_t bytes = arena.used_bytes;
    executor_bytes = bytes;
    *memory = aligned_alloc(64, (size_t)((bytes + 63U) / 64U * 64U));
    TEST_CHECK(*memory != NULL);
    arena = bk_arena_open(*memory, bytes);
    const bk_executor executor = bk_executor_create(&arena, COMMANDS_MAX, OPERATIONS_MAX, 64);
    bk_arena_seal(&arena);
    return executor;
}

/// Cursors in the first line, such that number `index` is the one at `places[index]`.
typedef struct placed {
    bk_cursor cursors[COMMANDS_MAX];
    uint32_t order[COMMANDS_MAX];
} placed;

static bk_cursors cursors_placed(placed *self, const uint32_t *places, uint32_t count) {
    TEST_CHECK(count <= COMMANDS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_spot spot = {.line = {0}, .column = places[index]};
        self->cursors[index] = bk_cursor_of((bk_selection){.anchor = spot, .place = spot});
    }
    return (bk_cursors){
        .cursors = self->cursors, .order = self->order, .count = count, .count_max = count};
}

// With `places`, the commands come in the order of those cursors, and nothing else changes.
static void trial_check(const trial *self, bk_executor *executor, const uint32_t *places) {
    expected wanted;
    model_run(self, &wanted);
    app_memory memory = {.allocations = 0};
    static char text[TEXT_BYTES_MAX + 1U];
    (void)memcpy(text, self->text, self->text_bytes);
    text[self->text_bytes] = '\0';
    bk_document *document = app_document(&memory, text, 4096);
    const bk_reader before = bk_document_reader(document);
    const bk_spot zero = {.line = {0}, .column = 0};
    const bk_selection nothing = {.anchor = zero, .place = zero};
    bk_executor_start(executor);
    static placed room;
    static uint32_t own[COMMANDS_MAX];
    for (uint32_t index = 0; index < COMMANDS_MAX; index += 1) own[index] = index;
    bk_cursors cursors = cursors_placed(&room, places == NULL ? own : places, self->commands);
    const uint32_t *turns = places == NULL ? own : bk_executor_turns(executor, &cursors);
    for (uint32_t turn = 0; turn < self->commands; turn += 1) {
        const uint32_t command = turns[turn];
        TEST_CHECK(places == NULL || places[command] == turn);
        bk_executor_command(executor, nothing, BK_AFTER_END);
        for (uint32_t index = 0; index < self->count; index += 1) {
            const operation *added = &self->operations[index];
            if (added->command != command) continue;
            const bk_selection range = {.anchor = bk_spot_at(&before, added->start),
                .place = bk_spot_at(&before, added->end)};
            bk_executor_add(
                executor, &before, range, (const uint8_t *)added->text, added->text_bytes, false);
        }
    }
    bk_answer answer;
    TEST_CHECK(bk_executor_run(executor, document, &cursors, false, &answer) == wanted.result);
    static char now[TEXT_BYTES_MAX * 2U + 1U];
    wanted.text[wanted.text_bytes] = '\0';
    const bk_reader after = bk_document_reader(document);
    const uint64_t size = bk_reader_copy(&after, (bk_byte){0}, (uint8_t *)now, sizeof(now) - 1U);
    now[size] = '\0';
    TEST_CHECK(strcmp(now, wanted.text) == 0);
    if (wanted.result == BK_OK) {
        for (uint32_t command = 0; command < self->commands; command += 1) {
            TEST_CHECK(executor->commands[command].is_loser == wanted.is_loser[command]);
            const uint32_t first = self->firsts[command];
            TEST_CHECK((first == UINT32_MAX) == (executor->commands[command].count == 0));
            if (wanted.is_loser[command] || first == UINT32_MAX) continue;
            const bk_selection selection = bk_executor_selection(executor, command);
            TEST_CHECK(bk_spot_byte(&after, selection.place) == wanted.ends[first]);
        }
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void random_commands_equal_monaco(void) {
    void *memory = NULL;
    bk_executor executor = executor_make(&memory);
    test_random random = {.state = 11};
    static trial self;
    static uint32_t ranks[COMMANDS_MAX];
    for (uint32_t step = 0; step < ROUNDS; step += 1) {
        trial_make(&self, &random);
        trial_check(&self, &executor, NULL);
        uint32_t places[COMMANDS_MAX] = {0};
        for (uint32_t index = 0; index < COMMANDS_MAX; index += 1) {
            const uint32_t other = random_below(&random, index + 1U);
            places[index] = places[other];
            places[other] = index;
        }
        // From 0 to the number of commands, without the ones past it.
        for (uint32_t index = 0; index < self.commands; index += 1) {
            uint32_t before = 0;
            for (uint32_t at = 0; at < self.commands; at += 1) {
                if (places[at] < places[index]) before += 1;
            }
            ranks[index] = before;
        }
        trial_check(&self, &executor, ranks);
    }
    bk_memory_allow(memory, executor_bytes);
    free(memory);
}

// Two cursors that write in the same place: the second loses, and only the first writes.
static void the_later_cursor_loses(void) {
    trial self = {.text = "abcdef", .text_bytes = 6, .commands = 2, .count = 2};
    self.operations[0] = (operation){
        .start = 1, .end = 3, .command = 0, .text = "X", .text_bytes = 1};
    self.operations[1] = (operation){
        .start = 2, .end = 4, .command = 1, .index = 1, .text = "Y", .text_bytes = 1};
    self.firsts[0] = 0;
    self.firsts[1] = 1;
    expected wanted;
    model_run(&self, &wanted);
    TEST_CHECK(wanted.is_loser[1]);
    TEST_CHECK(!wanted.is_loser[0]);
    void *memory = NULL;
    bk_executor executor = executor_make(&memory);
    trial_check(&self, &executor, NULL);
    bk_memory_allow(memory, executor_bytes);
    free(memory);
}

// Text that does not fit, or too many edits: nothing is done.
static void what_does_not_fit_does_nothing(void) {
    void *memory = NULL;
    bk_executor executor = executor_make(&memory);
    bk_executor_start(&executor);
    TEST_CHECK(bk_executor_text(&executor, 64) != NULL);
    TEST_CHECK(bk_executor_text(&executor, 1) == NULL);
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, "abc", 4096);
    bk_answer answer;
    const bk_spot zero = {.line = {0}, .column = 0};
    bk_cursor start = bk_cursor_of((bk_selection){.anchor = zero, .place = zero});
    const bk_cursors cursors = {.cursors = &start, .count = 1, .count_max = 1};
    TEST_CHECK(bk_executor_run(&executor, document, &cursors, false, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    bk_memory_allow(memory, executor_bytes);
    free(memory);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_commands_equal_monaco),
        TEST_CASE(the_later_cursor_loses),
        TEST_CASE(what_does_not_fit_does_nothing),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
