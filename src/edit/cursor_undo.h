// The stacks of `CursorUndoRedoController` of Monaco: the selections before each change of the
// cursors that edited nothing, to go back to them and forth again. `docs/budgets/edit.md` has their
// memory.

#pragma once

#include "base/arena.h"
#include "edit/cursor.h"

#include <stdbool.h>
#include <stdint.h>

/// As Monaco, which drops the oldest state past 50.
#define BK_CURSOR_STATES_MAX 50U

typedef struct bk_cursor_state {
    uint32_t start; // In the ring of selections.
    uint32_t count;
} bk_cursor_state;

/// States one on another, from the oldest, with their selections in a ring.
typedef struct bk_cursor_stack {
    bk_selection *selections; // NULL when `selections_max` is zero.
    uint32_t selections_max;
    uint32_t used; // Selections of the states.
    bk_cursor_state states[BK_CURSOR_STATES_MAX];
    uint32_t first; // The oldest state, in `states`.
    uint32_t count;
} bk_cursor_stack;

bk_cursor_stack bk_cursor_stack_create(bk_arena *arena, uint32_t selections_max);

void bk_cursor_stack_clear(bk_cursor_stack *stack);

/// A state on top. The oldest ones go while there is no room for it, or more than
/// BK_CURSOR_STATES_MAX. One that is larger than the whole ring empties the stack, and false.
bool bk_cursor_stack_push(bk_cursor_stack *stack, const bk_selection *selections, uint32_t count);

/// Whether the state on top has these selections, in this order.
bool bk_cursor_stack_top_is(
    const bk_cursor_stack *stack, const bk_selection *selections, uint32_t count);

/// The selections of the state on top go to `selections`, and it goes. Their count.
uint32_t bk_cursor_stack_pop(bk_cursor_stack *stack, bk_selection *selections, uint32_t count_max);
