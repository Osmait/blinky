#include "edit/cursor_undo.h"

#include "base/arena.h"
#include "base/memory.h"
#include "edit/cursor.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define MODEL_SELECTIONS_MAX 40U
#define STATE_MAX 12U

static uint64_t stack_bytes;

static bk_cursor_stack stack_make(void **memory, uint32_t selections_max) {
    bk_arena arena = bk_arena_measure();
    (void)bk_cursor_stack_create(&arena, selections_max);
    stack_bytes = arena.used_bytes;
    *memory = NULL;
    if (stack_bytes == 0) return bk_cursor_stack_create(&arena, selections_max);
    *memory = aligned_alloc(64, (size_t)((stack_bytes + 63U) / 64U * 64U));
    TEST_CHECK(*memory != NULL);
    arena = bk_arena_open(*memory, stack_bytes);
    const bk_cursor_stack stack = bk_cursor_stack_create(&arena, selections_max);
    bk_arena_seal(&arena);
    return stack;
}

static void stack_free(void *memory) {
    if (memory == NULL) return;
    bk_memory_allow(memory, stack_bytes);
    free(memory);
}

// The stack of Monaco, in plain arrays: each state has its own row, and the oldest goes first.
typedef struct model {
    bk_selection states[BK_CURSOR_STATES_MAX][STATE_MAX];
    uint32_t counts[BK_CURSOR_STATES_MAX];
    uint32_t count;
    uint32_t selections_max;
} model;

static uint32_t model_used(const model *of) {
    uint32_t used = 0;
    for (uint32_t index = 0; index < of->count; index += 1) used += of->counts[index];
    return used;
}

static void model_shift(model *of) {
    TEST_CHECK(of->count > 0);
    for (uint32_t index = 1; index < of->count; index += 1) {
        of->counts[index - 1U] = of->counts[index];
        for (uint32_t at = 0; at < STATE_MAX; at += 1) {
            of->states[index - 1U][at] = of->states[index][at];
        }
    }
    of->count -= 1;
}

static bool model_push(model *of, const bk_selection *selections, uint32_t count) {
    if (count > of->selections_max) {
        of->count = 0;
        return false;
    }
    while (of->count == BK_CURSOR_STATES_MAX || model_used(of) + count > of->selections_max) {
        model_shift(of);
    }
    for (uint32_t at = 0; at < count; at += 1) of->states[of->count][at] = selections[at];
    of->counts[of->count] = count;
    of->count += 1;
    return true;
}

static bool selections_same(const bk_selection *a, const bk_selection *b, uint32_t count) {
    for (uint32_t at = 0; at < count; at += 1) {
        if (!bk_spot_is_same(a[at].anchor, b[at].anchor)) return false;
        if (!bk_spot_is_same(a[at].place, b[at].place)) return false;
    }
    return true;
}

static bk_selection selection_random(test_random *random) {
    // Few places, so that equal states come often.
    const bk_spot anchor = {.line = {test_random_next(random) % 3U}, .column = 0};
    const bk_spot place = {.line = anchor.line, .column = test_random_next(random) % 3U};
    return (bk_selection){.anchor = anchor, .place = place};
}

// Pushes, pops and looks at the top, the same as the model, with rings of every size.
static void the_stack_is_the_model(void) {
    test_random random = {.state = 7};
    static model expected;
    for (uint32_t selections_max = 0; selections_max <= MODEL_SELECTIONS_MAX; selections_max += 1) {
        void *memory = NULL;
        bk_cursor_stack stack = stack_make(&memory, selections_max);
        expected = (model){.count = 0, .selections_max = selections_max};
        for (uint32_t round = 0; round < 3000U; round += 1) {
            bk_selection selections[STATE_MAX];
            const uint32_t count = 1U + test_random_next(&random) % STATE_MAX;
            for (uint32_t at = 0; at < count; at += 1) selections[at] = selection_random(&random);
            const uint32_t choice = test_random_next(&random) % 16U;
            if (choice < 9U) {
                const bool is_kept = bk_cursor_stack_push(&stack, selections, count);
                TEST_CHECK(is_kept == model_push(&expected, selections, count));
            } else if (choice < 15U) {
                if (expected.count == 0) continue;
                bk_selection popped[STATE_MAX];
                const uint32_t popped_count = bk_cursor_stack_pop(&stack, popped, STATE_MAX);
                expected.count -= 1;
                TEST_CHECK(popped_count == expected.counts[expected.count]);
                TEST_CHECK(selections_same(popped, expected.states[expected.count], popped_count));
            } else {
                bk_cursor_stack_clear(&stack);
                expected.count = 0;
            }
            TEST_CHECK(stack.count == expected.count);
            TEST_CHECK(stack.used == model_used(&expected));
            if (expected.count == 0) {
                TEST_CHECK(!bk_cursor_stack_top_is(&stack, selections, count));
                continue;
            }
            const uint32_t top = expected.count - 1U;
            const bool is_top = expected.counts[top] == count &&
                                selections_same(expected.states[top], selections, count);
            TEST_CHECK(bk_cursor_stack_top_is(&stack, selections, count) == is_top);
            TEST_CHECK(bk_cursor_stack_top_is(&stack, expected.states[top], expected.counts[top]));
        }
        stack_free(memory);
    }
}

// Monaco keeps 50 states, however small.
static void fifty_states_at_most(void) {
    void *memory = NULL;
    bk_cursor_stack stack = stack_make(&memory, 1000);
    for (uint32_t index = 0; index < 60U; index += 1) {
        const bk_selection one = {
            .anchor = {.line = {index}, .column = 0}, .place = {.line = {index}, .column = 0}};
        TEST_CHECK(bk_cursor_stack_push(&stack, &one, 1));
    }
    TEST_CHECK(stack.count == BK_CURSOR_STATES_MAX);
    bk_selection popped;
    for (uint32_t index = 60U; index > 10U; index -= 1) {
        TEST_CHECK(bk_cursor_stack_pop(&stack, &popped, 1) == 1);
        TEST_CHECK(popped.place.line.at == index - 1U);
    }
    TEST_CHECK(stack.count == 0);
    stack_free(memory);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_stack_is_the_model),
        TEST_CASE(fifty_states_at_most),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
