#include "edit/pair_at.h"

#include "base/assert.h"
#include "base/result.h"
#include "edit/closing.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/tokens.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The cursors of the editor while a question is asked for another place.
typedef struct pair_kept {
    bk_cursor first;
    uint32_t count;
} pair_kept;

static pair_kept pair_cursor_put(bk_editor *editor, bk_spot spot) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->cursors != NULL);
    const pair_kept kept = {.first = cursors->cursors[0], .count = cursors->count};
    cursors->cursors[0] = bk_cursor_of((bk_selection){.anchor = spot, .place = spot});
    cursors->count = 1;
    return kept;
}

static void pair_cursor_return(bk_editor *editor, const pair_kept *kept) {
    BK_ASSERT(kept->count > 0);
    BK_ASSERT(editor->cursors.count == 1);
    editor->cursors.cursors[0] = kept->first;
    editor->cursors.count = kept->count;
}

bk_result bk_pair_typed_at(
    bk_editor *editor, bk_spot spot, bk_name letter, bool is_without_tokens, bk_pair_typed *typed) {
    BK_ASSERT(letter.text != NULL);
    BK_ASSERT(typed != NULL);
    *typed = (bk_pair_typed){.does = BK_PAIR_DOES_NOTHING, .close = {.text = letter.text}};
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    BK_ASSERT(spot.column <= bk_moves_line_bytes(&moves, spot.line));
    const pair_kept kept = pair_cursor_put(editor, spot);
    const bool has_colours = editor->tokens.source == BK_TOKENS_COLOURS;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens,
        .document = editor->document,
        .is_without_tokens = is_without_tokens,
        .lines = has_colours ? editor->tokens.colours->limits.command_lines : 0};
    bk_closing closing = {.pair = NULL};
    if (bk_closing_overtypes(editor, &moves, letter)) {
        typed->does = BK_PAIR_GOES_OVER;
    } else if (bk_closing_pair(editor, &moves, letter, false, &closing) &&
               closing.close_bytes > 0) {
        typed->does = BK_PAIR_CLOSES;
        typed->close = bk_names_at(&editor->languages->names, closing.pair->close);
        typed->close.size = closing.close_bytes;
    }
    pair_cursor_return(editor, &kept);
    const bk_tokens_ask done = editor->ask;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    if (!done.has_need) return BK_OK;
    editor->need = done.need;
    editor->need_version = editor->document->version;
    return BK_NEEDS_TOKENS;
}

bool bk_pair_deleted_at(bk_editor *editor, bk_spot spot, bk_selection *range) {
    BK_ASSERT(range != NULL);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    BK_ASSERT(spot.column <= bk_moves_line_bytes(&moves, spot.line));
    const pair_kept kept = pair_cursor_put(editor, spot);
    const bool deletes = bk_closing_deletes(editor, &moves);
    if (deletes) *range = bk_closing_delete_range(editor, &moves, spot);
    pair_cursor_return(editor, &kept);
    return deletes;
}

void bk_pair_closed_at(bk_editor *editor, bk_spot end, uint32_t open_bytes, uint32_t close_bytes) {
    BK_ASSERT(open_bytes > 0);
    BK_ASSERT(close_bytes > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_closed_add(editor, &reader, &end, 1, &open_bytes, close_bytes);
}
