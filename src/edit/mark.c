#include "edit/mark.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "text/anchors.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_mark_end(bk_editor *editor) {
    BK_ASSERT(editor->document != NULL);
    if (!editor->has_mark) return;
    BK_ASSERT(bk_anchor_is_used(editor->document, editor->mark));
    bk_anchor_remove(editor->document, editor->mark);
    editor->has_mark = false;
}

// `setSelectionAnchor`: where the primary cursor is. The one before goes.
static bk_result mark_set(bk_editor *editor, const bk_reader *reader, bk_spot spot) {
    bk_mark_end(editor);
    BK_ASSERT(!editor->has_mark);
    // `NeverGrowsWhenTypingAtEdges`: the start of an empty range goes after what is typed there.
    const bk_result result = bk_anchor_add(
        editor->document, bk_spot_byte(reader, spot), BK_SIDE_AFTER, &editor->mark);
    BK_ASSERT(result != BK_INVALID);
    editor->has_mark = result == BK_OK;
    if (!editor->has_mark) editor->limit = BK_LIMIT_ANCHORS;
    return result;
}

bk_done bk_mark_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind >= BK_DO_MARK_SET);
    BK_ASSERT(command->kind <= BK_DO_MARK_CANCEL);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_spot place = bk_cursor_selection(&editor->cursors.cursors[0]).place;
    if (command->kind == BK_DO_MARK_SET) {
        return (bk_done){.result = mark_set(editor, &reader, place)};
    }
    if (!editor->has_mark) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bk_byte byte = bk_anchor_place(editor->document, editor->mark);
    const bk_spot mark = bk_spot_at(&reader, byte.at);
    if (command->kind != BK_DO_MARK_GO) bk_mark_end(editor);
    if (command->kind == BK_DO_MARK_CANCEL) return (bk_done){.result = BK_OK};
    const bool is_selecting = command->kind == BK_DO_MARK_SELECT;
    const bk_selection selection = {.anchor = mark, .place = is_selecting ? place : mark};
    bk_cursors_next_start(&editor->cursors);
    bk_cursors_next_add(&editor->cursors, bk_cursor_of(selection));
    return bk_editor_take(editor);
}
