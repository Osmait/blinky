// `editor.action.trimTrailingWhitespace` of Monaco: the spaces and tabs at the ends of the lines
// go, in one command that keeps the first selection.

#pragma once

#include "edit/editor.h"

/// BK_LIMIT_REACHED when the lines with blanks at their ends are more than `edits_max`.
bk_done bk_trim_do(bk_editor *editor, const bk_do *command);
