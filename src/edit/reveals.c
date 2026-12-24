#include "edit/reveals.h"

#include "base/assert.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"

#include <stdbool.h>
#include <stdint.h>

// The commands that show nothing. The ones that edit use `executeEdits`, which only says where the
// cursors go.
static const bk_do_kind reveal_none[] = {BK_DO_LAST_MOVE_TO, BK_DO_SELECT_ALL,
    BK_DO_LAST_LINE_SELECT, BK_DO_CREATE_CURSOR, BK_DO_LAST_WORD_SELECT, BK_DO_DELETE_DUPLICATES,
    BK_DO_REVERSE_LINES, BK_DO_DELETE_ALL_LEFT, BK_DO_DELETE_ALL_RIGHT, BK_DO_JOIN_LINES,
    BK_DO_CASE, BK_DO_CURSOR_UNDO, BK_DO_CURSOR_REDO, BK_DO_REINDENT, BK_DO_REINDENT_SELECTED,
    BK_DO_SELECT_MATCHES, BK_DO_SNIPPET_LEAVE, BK_DO_MARK_SET, BK_DO_MARK_SELECT, BK_DO_MARK_CANCEL,
    BK_DO_DROP_NOTHING, BK_DO_UNUSUAL_BREAKS, BK_DO_EDITS, BK_DO_ADD_LINE_ENDS, BK_DO_ADD_TO_BOTTOM,
    BK_DO_ADD_TO_TOP};

static bool reveal_is_none(bk_do_kind kind) {
    const uint32_t count = sizeof(reveal_none) / sizeof(reveal_none[0]);
    BK_ASSERT(kind <= BK_DO_REPLACE_MATCHES);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        if (reveal_none[index] == kind) return true;
    }
    return false;
}

// The commands that move show the cursors always. The others, as `_executeEdit`, when the text or
// the cursors are others.
static bool reveal_is_move(bk_do_kind kind) {
    BK_ASSERT(kind <= BK_DO_REPLACE_MATCHES);
    BK_ASSERT(BK_DO_SCREEN_TOP < BK_DO_SCREEN_INSIDE);
    return kind < BK_DO_TYPE || (kind >= BK_DO_SCREEN_TOP && kind <= BK_DO_PREVIOUS_CURSOR);
}

// The first cursor is where the selection by columns started, and the last one where it ends.
static bk_reveal column_reveal(const bk_editor *editor) {
    const bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    const bk_spot first = cursors->cursors[0].place;
    const bk_spot last = cursors->cursors[cursors->count - 1U].place;
    BK_ASSERT(cursors->count > 1 || bk_spot_is_same(first, last));
    const bool is_up = bk_spot_compare(last, first) < 0;
    return (bk_reveal){.what = is_up ? BK_REVEAL_TOP : BK_REVEAL_BOTTOM};
}

bk_reveal bk_reveal_after(const bk_editor *editor, const bk_do *command, bool is_changed) {
    const bk_do_kind kind = command->kind;
    BK_ASSERT(kind <= BK_DO_REPLACE_MATCHES);
    BK_ASSERT(editor->cursors.count > 0);
    if (kind >= BK_DO_COLUMN_SELECT && kind <= BK_DO_COLUMN_DOWN) return column_reveal(editor);
    bk_reveal reveal = {.what = BK_REVEAL_CURSORS};
    // `compositionType` without an edit only puts the cursors.
    const bool has_edit = command->text_bytes + command->units_before + command->units_after > 0;
    // A word moves the screen only with one cursor, before the ones that meet are joined.
    const bool is_word = kind == BK_DO_WORD_LEFT || kind == BK_DO_WORD_RIGHT;
    if (kind == BK_DO_MOVE_TO) {
        reveal.is_minimal = true;
        if (!is_changed) reveal.what = BK_REVEAL_NOTHING;
    } else if (kind == BK_DO_LINE_SELECT || kind == BK_DO_WORD_SELECT) {
        reveal.is_minimal = true;
        reveal.is_vertical = kind == BK_DO_LINE_SELECT;
    } else if (kind == BK_DO_ADD_UP) {
        reveal.what = BK_REVEAL_TOP;
    } else if (kind == BK_DO_ADD_DOWN) {
        reveal.what = BK_REVEAL_BOTTOM;
    } else if (kind == BK_DO_NEXT_CURSOR || kind == BK_DO_PREVIOUS_CURSOR) {
        reveal.what = BK_REVEAL_SELECTION;
    } else if (kind == BK_DO_MARK_GO) {
        reveal.what = BK_REVEAL_MAIN;
        reveal.is_centered = true;
    } else if (reveal_is_none(kind) || (kind == BK_DO_COMPOSE && !has_edit) ||
               (is_word && editor->cursor_before_count > 1) ||
               (!reveal_is_move(kind) && !is_changed)) {
        reveal.what = BK_REVEAL_NOTHING;
    }
    return reveal;
}
