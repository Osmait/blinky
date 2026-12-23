// The actions that a language server offers for a place: which ones are shown and in what order, as
// `getCodeActions` of Monaco. The app has their names and what they do.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "edit/cursor.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Leaves the ones that a filter lets pass, in order. `info` says what they are.
void bk_actions_choose(
    blk_action *actions, uint32_t count, const blk_actions_filter *filter, blk_actions_info *info);

/// Whether a server that offers one kind may give something that the filter lets pass.
bool bk_actions_may_give(const blk_actions_filter *filter, blk_piece kind);

/// Whether there is something to ask about: a selection, or a cursor that touches a letter that is
/// not a blank. An empty line has none.
bool bk_actions_is_on_code(const bk_reader *reader, const bk_selection *selection);
