// `InPlaceReplaceController` of Monaco: the primary selection, or the word at it, becomes the next
// value of its kind.

#pragma once

#include "edit/editor.h"

/// Runs BK_DO_VALUE_PREVIOUS and BK_DO_VALUE_NEXT. BK_NOTHING_TO_DO if there is no value, or if the
/// selection has more than one line.
bk_done bk_value_do(bk_editor *editor, const bk_do *command);
