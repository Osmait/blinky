#include "edit/value.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "edit/next_value.h"
#include "edit/typing.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// `navigateValueSet`: what goes from `from` to `to` of the line, or the letter after `from` when
// they are the same, if it has a value; or else the word at `from`. Without a word nothing counts.
static uint32_t value_find(bk_editor *editor, bk_name line, bool is_next, bk_word *range,
    uint8_t value[BK_NEXT_VALUE_MAX]) {
    BK_ASSERT(range->start <= range->end);
    BK_ASSERT(range->end <= line.size);
    const bool has_language = editor->languages != NULL && editor->language != BK_INDEX_NONE;
    const bk_language *language = has_language ? &editor->languages->languages[editor->language]
                                               : NULL;
    bk_word word;
    if (!bk_language_word(language, &editor->room, line, range->start, &word)) return 0;
    bk_word chosen = *range;
    if (chosen.start == chosen.end && chosen.end < line.size) {
        chosen.end += bk_utf8_letter_bytes(&line.text[chosen.end], line.size - chosen.end);
    }
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        const bk_name text = {.text = &line.text[chosen.start], .size = chosen.end - chosen.start};
        const uint32_t bytes = bk_next_value(text, is_next, value);
        if (bytes > 0) {
            *range = chosen;
            return bytes;
        }
        chosen = word;
    }
    return 0;
}

bk_done bk_value_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_VALUE_PREVIOUS || command->kind == BK_DO_VALUE_NEXT);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[0]);
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const uint32_t line_bytes = bk_moves_line_bytes(&moves, first.line);
    if (first.line.at != last.line.at) return (bk_done){.result = BK_NOTHING_TO_DO};
    if (line_bytes > editor->line_bytes_max) {
        return (bk_done){.result = BK_LIMIT_REACHED, .answer = {.limit = BK_LIMIT_LINE}};
    }
    const bk_byte start = {bk_line_start(&reader, first.line).of[BK_SUM_BYTES]};
    const uint64_t copied = bk_reader_copy(&reader, start, editor->lines, line_bytes);
    BK_ASSERT(copied == line_bytes);
    const bk_name line = {.text = editor->lines, .size = line_bytes};
    bk_word range = {.start = first.column, .end = last.column};
    uint8_t value[BK_NEXT_VALUE_MAX];
    const bool is_next = command->kind == BK_DO_VALUE_NEXT;
    const uint32_t bytes = value_find(editor, line, is_next, &range, value);
    if (bytes == 0) return (bk_done){.result = BK_NOTHING_TO_DO};
    // Of an empty selection, only a value of one letter leaves the cursor as it was: Monaco makes
    // the selection longer by what the value has over it, and selects the value then.
    const bool is_caret = bk_selection_is_empty(&selection) && bytes == 1;
    bk_executor *executor = &editor->executor;
    bk_executor_start(executor);
    bk_executor_command(executor, selection, is_caret ? BK_AFTER_END : BK_AFTER_SELECTS);
    uint8_t *text = bk_executor_text(executor, bytes);
    if (text != NULL) {
        for (uint32_t at = 0; at < bytes; at += 1) text[at] = value[at];
        const bk_selection old = {.anchor = {.line = first.line, .column = range.start},
            .place = {.line = first.line, .column = range.end}};
        bk_executor_add(executor, &reader, old, text, bytes, false);
    }
    if (is_caret) {
        const uint32_t end = range.start + bytes;
        const bk_spot spot = {
            .line = first.line, .column = first.column < end ? first.column : end};
        bk_executor_give(executor, (bk_selection){.anchor = spot, .place = spot});
    }
    return bk_typing_run_alone(editor);
}
