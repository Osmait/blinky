#include "edit/drop.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/spots.h"
#include "edit/typing.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// `containsPosition`: also at its ends.
static bool drop_has(const bk_selection *selection, bk_spot spot) {
    const bk_spot first = bk_selection_first(selection);
    const bk_spot last = bk_selection_last(selection);
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    BK_ASSERT(spot.line.at < UINT32_MAX);
    return bk_spot_compare(first, spot) <= 0 && bk_spot_compare(spot, last) <= 0;
}

// The one selection with text that has the place where the drag started. False if there is none, or
// if two of them touch there.
static bool drop_find(const bk_editor *editor, bk_spot from, bk_selection *dragged) {
    uint32_t count = 0;
    BK_ASSERT(editor->cursors.count > 0);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!drop_has(&selection, from)) continue;
        *dragged = selection;
        count += 1;
    }
    BK_ASSERT(count <= editor->cursors.count);
    return count == 1 && !bk_selection_is_empty(dragged);
}

bk_done bk_drop_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_DROP);
    bk_selection dragged = {0};
    if (!drop_find(editor, command->from, &dragged)) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bk_spot first = bk_selection_first(&dragged);
    const bk_spot last = bk_selection_last(&dragged);
    const bk_spot target = command->spot;
    // Text can be copied just beside itself, but not dragged there.
    const bool is_edge = bk_spot_is_same(target, first) || bk_spot_is_same(target, last);
    if (drop_has(&dragged, target) && !(command->is_copying && is_edge)) {
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    const bk_reader reader = bk_document_reader(editor->document);
    bk_executor *executor = &editor->executor;
    bk_executor_start(executor);
    bk_executor_command(
        executor, bk_cursor_selection(&editor->cursors.cursors[0]), BK_AFTER_SELECTS);
    const uint64_t start = bk_spot_byte(&reader, first);
    const uint64_t bytes = bk_spot_byte(&reader, last) - start;
    BK_ASSERT(bytes > 0);
    BK_ASSERT(bytes <= UINT32_MAX);
    uint8_t *text = bk_executor_text(executor, (uint32_t)bytes);
    if (text != NULL) {
        const uint64_t copied = bk_reader_copy(&reader, (bk_byte){(uint32_t)start}, text, bytes);
        BK_ASSERT(copied == bytes);
        // The text at its new place goes first, as the selection after is the one of that edit.
        const bk_selection place = {.anchor = target, .place = target};
        bk_executor_add(executor, &reader, place, text, (uint32_t)bytes, false);
        if (!command->is_copying) bk_executor_add(executor, &reader, dragged, NULL, 0, false);
    }
    return bk_typing_run_alone(editor);
}

bk_done bk_drop_nothing(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_DROP_NOTHING);
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    bk_cursors_next_start(cursors);
    if (command->is_selecting) {
        bk_selection primary = bk_cursor_selection(&cursors->cursors[0]);
        primary.place = command->spot;
        bk_cursors_next_add(cursors, bk_cursor_of(primary));
        return bk_editor_take(editor);
    }
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        if (drop_has(&selection, command->spot)) {
            selection = (bk_selection){.anchor = command->spot, .place = command->spot};
        }
        bk_cursors_next_add(cursors, bk_cursor_of(selection));
    }
    return bk_editor_take(editor);
}
