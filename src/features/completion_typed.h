// What the user typed over, for `$TM_SELECTED_TEXT` of a snippet that is accepted after it:
// `suggestOvertypingCapturer.ts` of Monaco.
#pragma once

#include "base/arena.h"
#include "edit/editor.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// A longer selection is not kept, in units of UTF-16.
#define BK_COMPLETION_TYPED_UNITS_MAX 51200U

typedef struct bk_completion_typed {
    bk_name *names; // One for each cursor, in their order.
    uint8_t *texts;
    uint32_t count;
    uint32_t names_max;
    uint32_t texts_max;
    bool is_locked; // While there are proposals, what is typed is about them.
} bk_completion_typed;

bk_completion_typed bk_completion_typed_create(
    bk_arena *arena, uint32_t names_max, uint32_t texts_max);

/// Before something is typed. Without a selection there is nothing to keep, and what there was
/// goes. If one does not fit, only the ones before it are kept.
void bk_completion_typed_take(bk_completion_typed *typed, const bk_editor *editor);
