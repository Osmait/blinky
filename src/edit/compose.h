// Composition, as an input method writes letters: `startComposition`, `compositionType` and
// `endComposition` of Monaco, with the interceptors that run when it ends.
#pragma once

#include "base/arena.h"
#include "edit/editor.h"

#include <stdint.h>

/// Room for the lines of `count_max` cursors, in `bytes_max` bytes for all of them.
bk_compose bk_compose_create(bk_arena *arena, uint32_t count_max, uint32_t bytes_max);

/// Runs BK_DO_COMPOSE_START, BK_DO_COMPOSE or BK_DO_COMPOSE_END.
bk_done bk_compose_do(bk_editor *editor, const bk_do *command);
