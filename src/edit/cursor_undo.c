#include "edit/cursor_undo.h"

#include "base/arena.h"
#include "base/assert.h"
#include "edit/cursor.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_cursor_stack bk_cursor_stack_create(bk_arena *arena, uint32_t selections_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(selections_max <= UINT32_MAX / 2U);
    bk_cursor_stack stack = {.selections = NULL, .selections_max = selections_max};
    if (selections_max > 0) {
        stack.selections = bk_arena_take(
            arena, sizeof(bk_selection) * (uint64_t)selections_max, alignof(bk_selection));
    }
    return stack;
}

void bk_cursor_stack_clear(bk_cursor_stack *stack) {
    BK_ASSERT(stack->count <= BK_CURSOR_STATES_MAX);
    BK_ASSERT(stack->used <= stack->selections_max);
    stack->count = 0;
    stack->first = 0;
    stack->used = 0;
}

static bk_cursor_state *stack_state(bk_cursor_stack *stack, uint32_t index) {
    BK_ASSERT(index < stack->count);
    BK_ASSERT(stack->first < BK_CURSOR_STATES_MAX);
    return &stack->states[(stack->first + index) % BK_CURSOR_STATES_MAX];
}

static const bk_cursor_state *stack_state_of(const bk_cursor_stack *stack, uint32_t index) {
    BK_ASSERT(index < stack->count);
    BK_ASSERT(stack->first < BK_CURSOR_STATES_MAX);
    return &stack->states[(stack->first + index) % BK_CURSOR_STATES_MAX];
}

// The oldest state goes.
static void stack_shift(bk_cursor_stack *stack) {
    BK_ASSERT(stack->count > 0);
    const bk_cursor_state *oldest = stack_state(stack, 0);
    BK_ASSERT(oldest->count <= stack->used);
    stack->used -= oldest->count;
    stack->first = (stack->first + 1U) % BK_CURSOR_STATES_MAX;
    stack->count -= 1;
}

bool bk_cursor_stack_push(bk_cursor_stack *stack, const bk_selection *selections, uint32_t count) {
    BK_ASSERT(selections != NULL);
    BK_ASSERT(count > 0);
    if (count > stack->selections_max) {
        bk_cursor_stack_clear(stack);
        return false;
    }
    while (stack->count == BK_CURSOR_STATES_MAX || stack->selections_max - stack->used < count) {
        stack_shift(stack);
    }
    uint32_t start = 0;
    if (stack->count > 0) {
        const bk_cursor_state *top = stack_state(stack, stack->count - 1U);
        start = (top->start + top->count) % stack->selections_max;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        stack->selections[(start + index) % stack->selections_max] = selections[index];
    }
    stack->count += 1;
    *stack_state(stack, stack->count - 1U) = (bk_cursor_state){.start = start, .count = count};
    stack->used += count;
    BK_ASSERT(stack->used <= stack->selections_max);
    return true;
}

bool bk_cursor_stack_top_is(
    const bk_cursor_stack *stack, const bk_selection *selections, uint32_t count) {
    BK_ASSERT(selections != NULL);
    BK_ASSERT(count > 0);
    if (stack->count == 0) return false;
    const bk_cursor_state *top = stack_state_of(stack, stack->count - 1U);
    if (top->count != count) return false;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_selection *kept = &stack->selections[(top->start + index) % stack->selections_max];
        if (!bk_spot_is_same(kept->anchor, selections[index].anchor)) return false;
        if (!bk_spot_is_same(kept->place, selections[index].place)) return false;
    }
    return true;
}

uint32_t bk_cursor_stack_pop(bk_cursor_stack *stack, bk_selection *selections, uint32_t count_max) {
    BK_ASSERT(stack->count > 0);
    BK_ASSERT(selections != NULL);
    const bk_cursor_state top = *stack_state(stack, stack->count - 1U);
    BK_ASSERT(top.count <= count_max);
    BK_ASSERT(top.count <= stack->used);
    for (uint32_t index = 0; index < top.count; index += 1) {
        selections[index] = stack->selections[(top.start + index) % stack->selections_max];
    }
    stack->count -= 1;
    stack->used -= top.count;
    return top.count;
}
