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

/// Before something that is typed while a composition may be on: the lines of the cursors are
/// copied now if nothing was written yet, because the cursors may have moved since it started.
void bk_compose_before(bk_editor *editor);

/// After it, if it edited: what each cursor wrote, which the executor still has.
void bk_compose_after(bk_editor *editor);

/// In an editor that is read-only: the input method starts and ends as always, and nothing is
/// written. Nothing happens with another command.
void bk_compose_read_only(bk_editor *editor, const bk_do *command);
