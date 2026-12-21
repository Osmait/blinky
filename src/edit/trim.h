// `editor.action.trimTrailingWhitespace` of Monaco: the spaces and tabs at the ends of the lines
// go, in one command that keeps the first selection.

#pragma once

#include "edit/editor.h"

/// BK_LIMIT_REACHED when the lines with blanks at their ends are more than `edits_max`.
bk_done bk_trim_do(bk_editor *editor, const bk_do *command);

/// `editor.action.insertFinalNewLine`: one more line break at the end of the text, in one command
/// that keeps the first selection.
bk_done bk_trim_final_break(bk_editor *editor);

/// `removeUnusualLineTerminators`: the separators of lines and paragraphs of Unicode go, in the
/// group of undo that is open. BK_LIMIT_REACHED when they are more than `edits_max`.
bk_done bk_trim_unusual_breaks(bk_editor *editor);
