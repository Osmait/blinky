#include "features/completion_typed.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_completion_typed bk_completion_typed_create(
    bk_arena *arena, uint32_t names_max, uint32_t texts_max) {
    BK_ASSERT(names_max > 0);
    BK_ASSERT(texts_max < UINT32_MAX);
    return (bk_completion_typed){
        .names = bk_arena_take(arena, (uint64_t)names_max * sizeof(bk_name), alignof(bk_name)),
        .texts = texts_max == 0 ? NULL : bk_arena_take(arena, texts_max, 1),
        .names_max = names_max,
        .texts_max = texts_max,
    };
}

// The text of a selection as `getValueInRange` gives it: a line break of two bytes counts as two.
static uint64_t typed_units(
    const bk_editor *editor, const bk_tree_sums *start, const bk_tree_sums *end) {
    const uint64_t units = end->of[BK_SUM_UNITS] - start->of[BK_SUM_UNITS];
    const uint64_t breaks = end->of[BK_SUM_BREAKS] - start->of[BK_SUM_BREAKS];
    BK_ASSERT(breaks <= units);
    BK_ASSERT(editor->document != NULL);
    return units + (editor->document->newline_is_pair ? breaks : 0U);
}

void bk_completion_typed_take(bk_completion_typed *typed, const bk_editor *editor) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->count <= typed->names_max);
    if (typed->is_locked) return;
    typed->count = 0;
    bool has_selection = false;
    for (uint32_t index = 0; index < cursors->count && !has_selection; index += 1U) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        has_selection = !bk_selection_is_empty(&selection);
    }
    if (!has_selection) return;
    uint32_t used = 0;
    for (uint32_t index = 0; index < cursors->count; index += 1U) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        const bk_byte first = {(uint32_t)bk_executor_byte(&reader, bk_selection_first(&selection))};
        const bk_byte last = {(uint32_t)bk_executor_byte(&reader, bk_selection_last(&selection))};
        const bk_tree_sums start = bk_reader_place(&reader, first);
        const bk_tree_sums end = bk_reader_place(&reader, last);
        const uint32_t size = last.at - first.at;
        if (typed_units(editor, &start, &end) > BK_COMPLETION_TYPED_UNITS_MAX) return;
        if (size > typed->texts_max - used) return;
        uint8_t *to = size == 0 ? NULL : &typed->texts[used];
        if (size > 0) {
            const uint64_t copied = bk_reader_copy(&reader, first, to, size);
            BK_ASSERT(copied == size);
        }
        typed->names[index] = (bk_name){.text = to, .size = size};
        typed->count = index + 1U;
        used += size;
    }
}
