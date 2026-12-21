// The comment actions of Monaco: `LineCommentCommand` and `BlockCommentCommand`, with the marks of
// comments of the language of the editor.

#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/names.h"

#include <stdbool.h>

/// The marks of comments of a language, empty where it has none.
typedef struct bk_comment_marks {
    bk_name line;
    bk_name open;
    bk_name close;
    bool is_at_start; // `lineCommentNoIndent`.
} bk_comment_marks;

/// The ones of the language at a place, as `getLanguageIdAtPosition`. If its tokens are not ready,
/// the ones of the text, and the ask of the editor has the need.
bk_comment_marks bk_comments_marks(bk_editor *editor, bk_spot spot);

/// Runs BK_DO_LINE_COMMENT or BK_DO_BLOCK_COMMENT.
bk_done bk_comments_do(bk_editor *editor, const bk_do *command);
