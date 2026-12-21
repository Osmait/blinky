// The commands of the indentation contribution of Monaco that are not typing: the indentation of
// the whole text to spaces or to tabs, and the indentation again by the rules of the language.

#pragma once

#include "edit/editor.h"

/// `IndentationToSpacesCommand` and `IndentationToTabsCommand`: one command, which tracks the first
/// selection; the other cursors keep theirs. The action also changes `insertSpaces`: that is a
/// setting of the app.
/// BK_LIMIT_REACHED when the indented lines are more than `edits_max`.
///
/// `ReindentLinesAction` and `ReindentSelectedLinesAction`: the edits of
/// `getReindentEditOperations`, as `executeEdits`. BK_NEEDS_TOKENS, and nothing changes, when the
/// tokens of a line are not ready; BK_INVALID when the edits of two selections overlap, as Monaco
/// throws.
bk_done bk_indentation_do(bk_editor *editor, const bk_do *command);
