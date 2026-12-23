#include "features/finding_seed.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/word_at.h"
#include "features/finding.h"
#include "rules/language.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SEED_UNITS_MAX 524288U // `SEARCH_STRING_MAX_LENGTH`, which is already too long.

typedef struct seed_text {
    uint8_t *text;
    uint32_t max;
    uint32_t size;
} seed_text;

static bool seed_put(seed_text *to, uint8_t byte) {
    BK_ASSERT(to->size <= to->max);
    BK_ASSERT(to->text != NULL || to->max == 0);
    if (to->size == to->max) return false;
    to->text[to->size] = byte;
    to->size += 1;
    return true;
}

// `escapeRegExpCharacters`.
static bool seed_is_special(uint8_t byte) {
    static const char special[] = "\\{}*+?|^$.[]()";
    const uint32_t count = (uint32_t)(sizeof(special) - 1U);
    BK_ASSERT(count == 14);
    BK_ASSERT(special[count] == 0);
    for (uint32_t index = 0; index < count; index += 1) {
        if ((uint8_t)special[index] == byte) return true;
    }
    return false;
}

static bk_result seed_copy(
    const bk_reader *reader, const bk_match *range, bool is_regex, seed_text *to) {
    BK_ASSERT(range->start.at <= range->end.at);
    BK_ASSERT(to->size == 0);
    uint32_t at = range->start.at;
    while (at < range->end.at) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){at});
        const uint32_t left = range->end.at - at;
        const uint32_t count = chunk.size_bytes < left ? chunk.size_bytes : left;
        BK_ASSERT(count > 0);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint8_t byte = chunk.text[index];
            BK_ASSERT(byte != '\r'); // Every line break of a document is `\n`.
            if (is_regex && seed_is_special(byte) && !seed_put(to, '\\')) return BK_LIMIT_REACHED;
            if (!seed_put(to, byte)) return BK_LIMIT_REACHED;
        }
        at += count;
    }
    return BK_OK;
}

static bk_match seed_range(const bk_reader *reader, const bk_selection *selection) {
    const uint64_t first = bk_executor_byte(reader, bk_selection_first(selection));
    const uint64_t last = bk_executor_byte(reader, bk_selection_last(selection));
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= UINT32_MAX);
    return (bk_match){.start = {(uint32_t)first}, .end = {(uint32_t)last}};
}

bk_result bk_finding_seed(bk_editor *editor, const bk_seed_options *options, uint8_t *text,
    uint32_t text_max, uint32_t *text_bytes) {
    BK_ASSERT(text != NULL || text_max == 0);
    BK_ASSERT(text_bytes != NULL);
    *text_bytes = 0;
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[0]);
    bk_match range = seed_range(&reader, &selection);
    if (range.start.at == range.end.at) {
        if (options->is_only_taken) return BK_NOTHING_TO_DO;
        bk_word word = {.start = 0};
        const bk_result result = bk_word_at_spot(editor, selection.place, &word);
        if (result != BK_OK) return result;
        const uint32_t line = range.start.at - selection.place.column;
        range = (bk_match){.start = {line + word.start}, .end = {line + word.end}};
    } else {
        const bk_tree_sums first = bk_reader_place(&reader, range.start);
        const bk_tree_sums last = bk_reader_place(&reader, range.end);
        const bool is_one_line = first.of[BK_SUM_BREAKS] == last.of[BK_SUM_BREAKS];
        if (!is_one_line && !options->is_multiple) return BK_NOTHING_TO_DO;
        const uint32_t units = last.of[BK_SUM_UNITS] - first.of[BK_SUM_UNITS];
        if (units >= SEED_UNITS_MAX) return BK_NOTHING_TO_DO;
    }
    seed_text to = {.text = text, .max = text_max};
    const bk_result result = seed_copy(&reader, &range, options->is_regex, &to);
    if (result == BK_OK) *text_bytes = to.size;
    return result;
}

// The part of a selection where it searches. False if the selection does not count.
static bool scope_of(
    const bk_reader *reader, const bk_selection *selection, bool is_trimmed, bk_match *scope) {
    const bk_spot first = bk_selection_first(selection);
    const bk_spot last = bk_selection_last(selection);
    BK_ASSERT(first.line.at <= last.line.at);
    *scope = seed_range(reader, selection);
    if (!is_trimmed) return true;
    if (last.column == 0 && last.line.at > first.line.at) {
        const bk_line before = {last.line.at - 1U};
        scope->end = (bk_byte){bk_line_end(reader, before).of[BK_SUM_BYTES]};
    }
    BK_ASSERT(scope->start.at <= scope->end.at);
    return scope->start.at < scope->end.at;
}

bk_result bk_finding_scopes_take(bk_finding *self, bool is_trimmed, bool is_moving) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->options.scopes_max > 0);
    // Meanwhile, `areas` is in use.
    if (self->job == BK_FINDING_REPLACING) return BK_BUSY;
    bk_editor_follow(self->editor);
    const bk_reader reader = bk_document_reader(self->editor->document);
    const bk_cursors *cursors = &self->editor->cursors;
    uint32_t count = 0;
    bool is_some = false;
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        bk_match scope;
        if (!scope_of(&reader, &selection, is_trimmed, &scope)) continue;
        count += 1;
        if (scope.start.at < scope.end.at) is_some = true;
    }
    if (!is_some) return BK_NOTHING_TO_DO;
    if (count > self->options.scopes_max) return BK_LIMIT_REACHED;
    // Whatever was being done stops now, so there is room for the new parts here.
    self->job = BK_FINDING_IDLE;
    uint32_t taken = 0;
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        bk_match scope;
        if (!scope_of(&reader, &selection, is_trimmed, &scope)) continue;
        self->areas[taken] = scope;
        taken += 1;
    }
    BK_ASSERT(taken == count);
    return bk_finding_scopes_set(self, self->areas, count, is_moving);
}
