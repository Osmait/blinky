// The comment actions of Monaco: `LineCommentCommand` and `BlockCommentCommand`, with the marks of
// comments of the language of the editor.

#pragma once

#include "edit/editor.h"

/// Runs BK_DO_LINE_COMMENT or BK_DO_BLOCK_COMMENT.
bk_done bk_comments_do(bk_editor *editor, const bk_do *command);
