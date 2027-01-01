#include "edit/typing.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/closing.h"
#include "edit/columns.h"
#include "edit/compose.h"
#include "edit/counted.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/links.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "edit/undo.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TYPING_JOINER 0x200DU
#define TYPING_VARIANT 0xFE0FU
#define TYPING_KEYCAP 0x20E3U
#define TYPING_REPLACEMENT 0xFFFDU

static bool typing_is_typing(bk_edit_kind kind) {
    BK_ASSERT(kind <= BK_EDIT_TYPING_MORE_SPACE);
    const bool is_typing = kind == BK_EDIT_TYPING_OTHER || kind == BK_EDIT_TYPING_FIRST_SPACE ||
                           kind == BK_EDIT_TYPING_MORE_SPACE;
    if (is_typing) BK_ASSERT(kind >= BK_EDIT_TYPING_OTHER);
    return is_typing;
}

bk_edit_kind bk_typing_kind(const uint8_t *text, uint32_t text_bytes, bk_edit_kind last) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    BK_ASSERT(last <= BK_EDIT_TYPING_MORE_SPACE);
    if (text_bytes != 1 || text[0] != ' ') return BK_EDIT_TYPING_OTHER;
    const bool is_more = last == BK_EDIT_TYPING_FIRST_SPACE || last == BK_EDIT_TYPING_MORE_SPACE;
    return is_more ? BK_EDIT_TYPING_MORE_SPACE : BK_EDIT_TYPING_FIRST_SPACE;
}

bool bk_typing_ends_group(bk_edit_kind last, bk_edit_kind next) {
    BK_ASSERT(last <= BK_EDIT_TYPING_MORE_SPACE);
    BK_ASSERT(next <= BK_EDIT_TYPING_MORE_SPACE);
    // Before anything that is not typing. `abc |d` has no stop, but `abc  |d` does.
    if (typing_is_typing(last) && !typing_is_typing(next)) return true;
    if (last == BK_EDIT_TYPING_FIRST_SPACE) return false;
    const bk_edit_kind space = BK_EDIT_TYPING_FIRST_SPACE;
    const bk_edit_kind last_plain = last == BK_EDIT_TYPING_MORE_SPACE ? space : last;
    const bk_edit_kind next_plain = next == BK_EDIT_TYPING_MORE_SPACE ? space : next;
    return last_plain != next_plain;
}

// Runs what the executor has, and the cursors go where it says. The kind of the last edit only
// changes if something was edited.
// The cursors that will keep their selection of before, in units of UTF-16, where the text may be
// another one by then. They wait in the places of the next cursors.
static void typing_keep(bk_editor *editor) {
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->count <= cursors->count_max);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = 1};
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_executor *executor = &editor->executor;
        const bool has_command = index < executor->commands_count;
        if (has_command && executor->commands[index].count > 0) continue;
        bk_selection kept = bk_cursor_selection(&cursors->cursors[index]);
        const bool is_carried = has_command && executor->commands[index].is_follower;
        bk_editor_letters_look(
            editor, index, is_carried ? executor->commands[index].tracked : kept);
        kept.anchor.column = bk_moves_units(&moves, kept.anchor);
        kept.place.column = bk_moves_units(&moves, kept.place);
        cursors->next[index] = bk_cursor_of(kept);
    }
}

bk_done bk_typing_run(bk_editor *editor, bk_edit_kind kind) {
    // One command for each cursor, or fewer, as an action that runs one command for all of them.
    BK_ASSERT(editor->executor.commands_count > 0);
    BK_ASSERT(editor->executor.commands_count <= editor->cursors.count);
    BK_ASSERT(kind <= BK_EDIT_TYPING_MORE_SPACE);
    bk_done done = {.result = BK_OK};
    const bool continues = bk_document_group_is_open(editor->document);
    const uint64_t content = editor->document->content;
    editor->executor.is_trimming = editor->settings.is_trimming;
    typing_keep(editor);
    done.result = bk_executor_run(
        &editor->executor, editor->document, &editor->cursors, continues, &done.answer);
    bk_tokens_follow(&editor->tokens);
    if (done.result != BK_OK) return done;
    bk_links_look(editor);
    bk_cursors *cursors = &editor->cursors;
    // An open group of another editor keeps the selections that it saved, as in Monaco.
    const bool is_mine = !continues || bk_undo_is_last(&editor->undo, content);
    if (!continues) bk_undo_open(&editor->undo, content, cursors->cursors, cursors->count);
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        // A cursor without a command, or with one that has no edits, keeps its selection of before,
        // even where other edits moved it, as `_innerExecuteCommands` does. The commands may be in
        // another order than the cursors, so it may be the one of another command, as in Monaco.
        const bool has_command = index < editor->executor.commands_count;
        if (has_command && editor->executor.commands[index].is_loser) continue;
        bk_selection after;
        if (bk_executor_has_selection(&editor->executor, index)) {
            after = bk_executor_selection(&editor->executor, index);
            after.anchor = bk_editor_spot_valid(editor, after.anchor);
            after.place = bk_editor_spot_valid(editor, after.place);
        } else {
            after = bk_cursor_selection(&cursors->next[index]);
            after.anchor = bk_editor_spot_of_units(editor, after.anchor);
            after.place = bk_editor_spot_of_units(editor, after.place);
        }
        // Without edits of its own, where it is may be another text by now.
        const bool has_edits = has_command && editor->executor.commands[index].count > 0;
        if (!has_edits) after = bk_editor_letters_keep(editor, index, after);
        bk_cursors_next_add(cursors, bk_cursor_of(after));
    }
    if (is_mine) {
        bk_undo_close(&editor->undo, editor->document->content, cursors->next, cursors->next_count);
    }
    const bk_done taken = bk_editor_take(editor);
    BK_ASSERT(taken.result == BK_OK);
    done.cursors_left_out = taken.cursors_left_out;
    editor->last_edit = kind;
    return done;
}

bk_done bk_typing_run_alone(bk_editor *editor) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    BK_ASSERT(editor->executor.commands_count == 1);
    bk_document_group_close(editor->document);
    editor->cursors.count = 1;
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    if (done.result != BK_OK) editor->cursors.count = count;
    bk_document_group_close(editor->document);
    return done;
}

// `ReplaceOvertypeCommand`: the text also takes the place of as many units of UTF-16 after the
// selection, less one if it is not empty, without going past its line.
bk_selection bk_typing_overtype(
    const bk_moves *moves, bk_selection selection, const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(text_bytes > 0);
    const uint32_t units = bk_utf8_count(text, text_bytes).units;
    const bool is_empty = bk_selection_is_empty(&selection);
    const uint32_t more = units - (is_empty || units == 0 ? 0U : 1U);
    const bk_spot first = bk_selection_first(&selection);
    bk_spot last = bk_selection_last(&selection);
    const uint32_t end_units = bk_moves_units(moves, last) + more;
    last.column = bk_moves_column_of_units(moves, last.line, end_units);
    return (bk_selection){.anchor = first, .place = last};
}

// `TypeWithoutInterceptorsOperation`, and `SimpleCharacterTypeOperation` for one letter: each
// selection becomes the text. A letter of the keyboard in overtype also takes the place of the
// ones after it.
static bk_done typing_text(
    bk_editor *editor, const uint8_t *text, uint32_t text_bytes, bool is_keyboard) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_edit_kind kind = bk_typing_kind(text, text_bytes, editor->last_edit);
    if (bk_typing_ends_group(editor->last_edit, kind)) bk_document_group_close(editor->document);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bool is_overtyping = is_keyboard && editor->settings.is_overtyping && text_bytes > 0;
    bk_executor_start(&editor->executor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        bk_selection range = bk_cursor_selection(&editor->cursors.cursors[turns[at]]);
        bk_executor_command(&editor->executor, range, BK_AFTER_END);
        if (is_overtyping) range = bk_typing_overtype(&moves, range, text, text_bytes);
        bk_executor_add(&editor->executor, &reader, range, text, text_bytes, false);
    }
    return bk_typing_run(editor, kind);
}

// `EnterOperation._enter`: a line break, and the indentation of the new line.
void bk_typing_enter_one(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, bool is_plain) {
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    BK_ASSERT(moves->reader != NULL);
    const bk_indent_plan plan = bk_indent_enter(editor, moves, selection, is_plain);
    bk_typing_enter_as(editor, moves, selection, &plan);
}

void bk_typing_enter_as(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, const bk_indent_plan *plan) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(plan->rest.size == 0 || plan->rest.text != NULL);
    const bk_editor_settings *settings = &editor->settings;
    const uint32_t indentation = bk_indent_text(settings, plan->width, NULL);
    uint32_t bytes = 1U + indentation + plan->rest.size;
    if (plan->second != BK_INDEX_NONE) bytes += 1U + bk_indent_text(settings, plan->second, NULL);
    uint8_t *text = bk_executor_text(&editor->executor, bytes);
    bk_executor_command(&editor->executor, selection, BK_AFTER_END);
    if (text == NULL) return;
    text[0] = '\n';
    (void)bk_indent_text(settings, plan->width, &text[1]);
    for (uint32_t at = 0; at < plan->rest.size; at += 1)
        text[1U + indentation + at] = plan->rest.text[at];
    if (plan->second != BK_INDEX_NONE) {
        const uint32_t second = 1U + indentation + plan->rest.size;
        text[second] = '\n';
        (void)bk_indent_text(settings, plan->second, &text[second + 1U]);
    }
    bk_executor_add(&editor->executor, moves->reader, plan->range, text, bytes, true);
    if (plan->after == BK_AFTER_MOVED)
        bk_executor_offset(&editor->executor, plan->lines, plan->bytes);
}

// `EnterOperation.getEdits`: Enter always starts a new group of undo.
static bk_done typing_enter(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->settings.tab_size > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_moves_climbs climbs = {.of = {{.from = 0}}};
    const bk_moves moves = {
        .reader = &reader, .tab_size = editor->settings.tab_size, .climbs = &climbs};
    const bool is_plain = bk_indent_is_costly(editor, &moves);
    bk_executor_start(&editor->executor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const bk_selection each = bk_cursor_selection(&editor->cursors.cursors[turns[at]]);
        bk_typing_enter_one(editor, &moves, each, is_plain);
    }
    // Tokens that are not ready stop it before anything changes, the group of undo too.
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    bk_document_group_close(editor->document);
    return bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
}

// The interceptors -------------------------------------------------------------------------------

static bk_moves typing_moves(const bk_editor *editor, const bk_reader *reader) {
    BK_ASSERT(editor->settings.tab_size > 0);
    BK_ASSERT(reader != NULL);
    return (bk_moves){.reader = reader, .tab_size = editor->settings.tab_size};
}

// Remembers what the commands closed: each one ends with `close_bytes` that it wrote after the
// typed letter, as `BaseTypeWithAutoClosingCommand` says.
static void typing_closed(bk_editor *editor, uint32_t typed_bytes, uint32_t close_bytes) {
    BK_ASSERT(editor->executor.commands_count > 0);
    BK_ASSERT(typed_bytes > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_spot *ends = editor->closing_ends;
    uint32_t count = 0;
    for (uint32_t index = 0; index < editor->executor.commands_count; index += 1) {
        if (editor->executor.commands[index].is_loser) continue;
        bk_spot end;
        if (!bk_executor_end(&editor->executor, index, &end)) continue;
        if (end.column < typed_bytes + close_bytes) continue;
        ends[count] = end;
        editor->cursor_order[count] = typed_bytes;
        count += 1;
    }
    if (count > 0) {
        bk_closed_add(editor, &reader, ends, count, editor->cursor_order, close_bytes);
    }
}

// `TypeWithAutoClosingCommand` at each cursor: the letter if it is not there yet, and what closes
// the pair. The cursor stays between them.
bk_done bk_typing_close(bk_editor *editor, bk_name typed, bk_name close, bool writes_typed) {
    BK_ASSERT(close.text != NULL || close.size == 0);
    BK_ASSERT(typed.size > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const uint32_t bytes = (writes_typed ? typed.size : 0U) + close.size;
    uint8_t *text = bk_executor_text(&editor->executor, bytes);
    if (text != NULL) {
        for (uint32_t at = 0; at < typed.size && writes_typed; at += 1) text[at] = typed.text[at];
        for (uint32_t at = 0; at < close.size; at += 1)
            text[bytes - close.size + at] = close.text[at];
    }
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(&editor->executor, selection, BK_AFTER_MOVED);
        bk_executor_offset(&editor->executor, 0, -(int32_t)close.size);
        if (text != NULL)
            bk_executor_add(&editor->executor, &reader, selection, text, bytes, false);
    }
    const bk_done done = bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
    if (done.result == BK_OK) typing_closed(editor, typed.size, close.size);
    return done;
}

// `typeAndAutoCloseWithUndoStop`, after the commands that typed the letter: a group of undo ends,
// and the pair closes in the next one if each cursor is still just after the letter.
static bool typing_is_after_typed(
    const bk_editor *editor, bk_name typed, uint64_t version, uint32_t cursors) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(typed.size <= 4U);
    BK_ASSERT(cursors > 0);
    if (editor->document->version != version + 1U || editor->cursors.count != cursors) return false;
    const bk_reader reader = bk_document_reader(editor->document);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!bk_selection_is_empty(&selection) || selection.place.column < typed.size) return false;
        uint8_t before[4];
        const uint64_t byte = bk_spot_byte(&reader, selection.place) - typed.size;
        BK_ASSERT(byte <= UINT32_MAX);
        (void)bk_reader_copy(&reader, (bk_byte){(uint32_t)byte}, before, typed.size);
        for (uint32_t at = 0; at < typed.size; at += 1) {
            if (before[at] != typed.text[at]) return false;
        }
    }
    return true;
}

// What an edit did, and then another one that may have been refused: undo forgot what both say.
static void typing_and_then(bk_done *done, const bk_done *after) {
    BK_ASSERT(done->result == BK_OK);
    BK_ASSERT(done != after);
    const uint32_t forgotten = done->answer.forgotten_records + after->answer.forgotten_records;
    if (after->result == BK_OK) *done = *after;
    done->answer.forgotten_records = forgotten;
}

static bk_done typing_close_after(
    bk_editor *editor, bk_name typed, bk_name close, uint64_t version, uint32_t cursors) {
    BK_SEEN(PAIR_LONG);
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(cursors > 0);
    bk_document_group_close(editor->document);
    bk_done done = {.result = BK_NOTHING_TO_DO};
    if (typing_is_after_typed(editor, typed, version, cursors)) {
        bk_executor_start(&editor->executor);
        done = bk_typing_close(editor, typed, close, false);
    }
    return done;
}

// `AutoClosingOpenCharTypeOperation`: the letter and what closes its pair. When the open text is
// longer than the letter, the closing text goes in a group of undo of its own.
static bk_done typing_close(bk_editor *editor, bk_name typed, const bk_closing *closing) {
    BK_ASSERT(closing->pair != NULL);
    BK_ASSERT(typed.size > 0);
    const bk_name whole = bk_names_at(&editor->languages->names, closing->pair->close);
    const bk_name close = {.text = whole.text, .size = closing->close_bytes};
    const bk_name open = bk_names_at(&editor->languages->names, closing->pair->open);
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    bk_done done = {.result = BK_NOTHING_TO_DO};
    if (bk_utf8_count(open.text, open.size).units <= bk_utf8_count(typed.text, typed.size).units) {
        done = bk_typing_close(editor, typed, close, true);
    } else {
        const uint64_t version = editor->document->version;
        const uint32_t cursors = editor->cursors.count;
        const bk_reader reader = bk_document_reader(editor->document);
        for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
            const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
            bk_executor_command(&editor->executor, selection, BK_AFTER_END);
            bk_executor_add(&editor->executor, &reader, selection, typed.text, typed.size, true);
        }
        done = bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
        if (done.result == BK_OK) {
            const bk_done after = typing_close_after(editor, typed, close, version, cursors);
            typing_and_then(&done, &after);
        }
    }
    return done;
}

// `AutoClosingOvertypeOperation`: the letter takes the place of the same one after each cursor.
static bk_done typing_over_closed(bk_editor *editor, bk_name typed) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(editor->cursors.count > 0);
    if (bk_typing_ends_group(editor->last_edit, BK_EDIT_TYPING_OTHER)) {
        bk_document_group_close(editor->document);
    }
    const bk_reader reader = bk_document_reader(editor->document);
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_spot after = {
            .line = selection.place.line, .column = selection.place.column + typed.size};
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        const bk_selection range = {.anchor = selection.place, .place = after};
        bk_executor_add(&editor->executor, &reader, range, typed.text, typed.size, false);
    }
    return bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
}

// `SurroundSelectionCommand`: the letter before each selection, the closing text after it, and
// the selection stays on what it had.
static bk_done typing_surround(bk_editor *editor, bk_name typed, bk_name close) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(close.text != NULL || close.size == 0);
    bk_document_group_close(editor->document);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_spot first = bk_selection_first(&selection);
        const bk_spot last = bk_selection_last(&selection);
        bk_executor_command(&editor->executor, selection, BK_AFTER_BETWEEN);
        const bk_selection before = {.anchor = first, .place = first};
        bk_executor_add(&editor->executor, &reader, before, typed.text, typed.size, false);
        const bk_selection after = {.anchor = last, .place = last};
        bk_executor_add_kept(&editor->executor, &reader, after, close.text, close.size);
    }
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}

// The text that a new indentation gives a line: the indentation, what stays of the line, and the
// letter if it goes too. NULL if there is no room.
static uint8_t *typing_indented(bk_editor *editor, const bk_moves *moves,
    const bk_indent_typing *plan, bk_name typed, uint32_t *bytes) {
    BK_ASSERT(plan->keep_from <= plan->keep_to);
    BK_ASSERT(typed.text != NULL);
    const uint32_t indentation = bk_indent_text(&editor->settings, plan->width, NULL);
    const uint32_t kept = plan->keep_to - plan->keep_from;
    *bytes = indentation + kept + typed.size;
    uint8_t *text = bk_executor_text(&editor->executor, *bytes);
    if (text == NULL) return NULL;
    (void)bk_indent_text(&editor->settings, plan->width, text);
    const uint32_t start = bk_line_start(moves->reader, plan->range.anchor.line).of[BK_SUM_BYTES];
    const uint64_t copied = bk_reader_copy(
        moves->reader, (bk_byte){start + plan->keep_from}, &text[indentation], kept);
    BK_ASSERT(copied == kept);
    for (uint32_t at = 0; at < typed.size; at += 1) text[indentation + kept + at] = typed.text[at];
    return text;
}

// `_getIndentationAndAutoClosingPairEdits` for one cursor, with a pair that closes in the same
// group: the new indentation and what stays, then the letter and the closing text.
static void typing_indent_and_close(bk_editor *editor, const bk_moves *moves,
    bk_selection selection, const bk_indent_typing *plan, bk_name typed, bk_name close) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(bk_selection_is_empty(&selection));
    uint32_t bytes = 0;
    uint8_t *text = typing_indented(
        editor, moves, plan, (bk_name){.text = typed.text, .size = 0}, &bytes);
    uint8_t *pair = bk_executor_text(&editor->executor, typed.size + close.size);
    bk_executor_command(&editor->executor, selection, BK_AFTER_MOVED);
    bk_executor_offset(&editor->executor, 0, (int32_t)typed.size);
    if (text == NULL || pair == NULL) return;
    for (uint32_t at = 0; at < typed.size; at += 1) pair[at] = typed.text[at];
    for (uint32_t at = 0; at < close.size; at += 1) pair[typed.size + at] = close.text[at];
    bk_executor_add_kept(&editor->executor, moves->reader, plan->range, text, bytes);
    bk_executor_add(
        &editor->executor, moves->reader, selection, pair, typed.size + close.size, false);
}

// Whether every cursor gets a new indentation from the letter, as `_findActualIndentationFor-
// Selection` must answer for all of them. How wide each one is goes to `cursor_order`.
static bool typing_is_indenting(
    bk_editor *editor, const bk_moves *moves, bk_name typed, bool has_pair) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(typed.size > 0);
    bk_cursors_order(&editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t index = editor->cursors.order[at];
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_indent_typing plan;
        if (!bk_indent_typed(editor, moves, selection, typed, has_pair, &plan)) return false;
        editor->cursor_order[index] = plan.width;
    }
    // `_isAutoIndentType`: a line that Monaco would not colour is not indented again. Its tokens
    // are asked for only when it would be.
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t index = editor->cursors.order[at];
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!bk_tokens_ask_ready(&editor->ask, bk_selection_last(&selection).line.at)) return false;
    }
    return true;
}

// `AutoIndentOperation`: the letter makes the rules of the language indent its line again.
static bool typing_auto_indent(bk_editor *editor, bk_name typed, bk_done *done) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(typed.size > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_moves_climbs climbs = {.of = {{.from = 0}}};
    bk_moves moves = typing_moves(editor, &reader);
    moves.climbs = &climbs;
    const bool has_pair = bk_closing_opens_with(editor, typed);
    const bool is_indenting = typing_is_indenting(editor, &moves, typed, has_pair);
    if (editor->ask.has_need) {
        *done = (bk_done){.result = BK_NEEDS_TOKENS};
        return true;
    }
    if (!is_indenting) return false;
    bk_closing closing = {.pair = NULL};
    bk_name close = {.text = typed.text, .size = 0};
    bool has_closing = bk_closing_pair(editor, &moves, typed, false, &closing);
    if (editor->ask.has_need) {
        *done = (bk_done){.result = BK_NEEDS_TOKENS};
        return true;
    }
    bool has_stop = false;
    if (has_closing) {
        close = bk_names_at(&editor->languages->names, closing.pair->close);
        close.size = closing.close_bytes;
        const bk_name open = bk_names_at(&editor->languages->names, closing.pair->open);
        has_stop = bk_utf8_count(open.text, open.size).units >
                   bk_utf8_count(typed.text, typed.size).units;
    }
    const uint64_t version = editor->document->version;
    const uint32_t cursors = editor->cursors.count;
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t index = turns[at];
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_indent_typing plan = bk_indent_typed_with(
            editor, &moves, selection, editor->cursor_order[index]);
        if (has_closing && !has_stop) {
            typing_indent_and_close(editor, &moves, selection, &plan, typed, close);
            continue;
        }
        uint32_t bytes = 0;
        uint8_t *text = typing_indented(editor, &moves, &plan, typed, &bytes);
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        if (text != NULL)
            bk_executor_add(&editor->executor, &reader, plan.range, text, bytes, true);
    }
    *done = bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
    if (done->result != BK_OK) return true;
    if (has_closing && !has_stop) typing_closed(editor, typed.size, close.size);
    if (has_closing && has_stop) {
        const bk_done after = typing_close_after(editor, typed, close, version, cursors);
        typing_and_then(done, &after);
    }
    return true;
}

// `InterceptorElectricCharOperation`: a closing bracket alone on its line takes the indentation
// of the line of its open bracket. A group of undo ends after it.
static bool typing_electric(bk_editor *editor, bk_name typed, bk_done *done) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(typed.size > 0);
    if (editor->cursors.count != 1) return false;
    const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[0]);
    if (!bk_selection_is_empty(&selection)) return false;
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = typing_moves(editor, &reader);
    bk_indent_typing plan;
    if (!bk_indent_electric(editor, &moves, selection.place, typed, &plan)) {
        if (!editor->ask.has_need) return false;
        *done = (bk_done){.result = BK_NEEDS_TOKENS};
        return true;
    }
    bk_executor_start(&editor->executor);
    uint32_t bytes = 0;
    uint8_t *text = typing_indented(editor, &moves, &plan, typed, &bytes);
    bk_executor_command(&editor->executor, selection, BK_AFTER_END);
    if (text != NULL) bk_executor_add(&editor->executor, &reader, plan.range, text, bytes, false);
    // In Monaco it goes with what was typed before, and here too. But not with the step of somebody
    // else, as a rename of the app in several documents, which is undone by its tag.
    const bool is_mine = bk_undo_is_last(&editor->undo, editor->document->content);
    if (text != NULL && !is_mine && bk_document_group_is_open(editor->document)) {
        BK_SEEN(ELECTRIC_APART);
        bk_document_group_close(editor->document);
    }
    const bk_edit_kind kind = text == NULL ? BK_EDIT_TYPING_OTHER
                                           : bk_typing_kind(text, bytes, editor->last_edit);
    *done = bk_typing_run(editor, kind);
    bk_document_group_close(editor->document);
    return true;
}

// `typeWithInterceptors` after Enter: the first one that applies is the command.
static void typing_intercept(bk_editor *editor, bk_name typed, bk_done *done) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = typing_moves(editor, &reader);
    bk_closing closing;
    if (bk_closing_overtypes(editor, &moves, typed)) {
        *done = typing_over_closed(editor, typed);
        return;
    }
    if (bk_closing_pair(editor, &moves, typed, false, &closing)) {
        *done = typing_close(editor, typed, &closing);
        return;
    }
    if (editor->ask.has_need) {
        *done = (bk_done){.result = BK_NEEDS_TOKENS};
        return;
    }
    const uint32_t close = bk_closing_surround(editor, &moves, typed);
    if (close != BK_NAME_NONE) {
        *done = typing_surround(editor, typed, bk_names_at(&editor->languages->names, close));
    } else if (!typing_electric(editor, typed, done)) {
        *done = typing_text(editor, typed.text, typed.size, true);
    }
}

// While a composition goes on, a letter only goes over a character that the editor closed, and
// takes no place of the text after it.
static bk_done typing_composing(bk_editor *editor, bk_name typed) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(editor->compose.is_on);
    if (editor->language != BK_INDEX_NONE) {
        const bk_reader reader = bk_document_reader(editor->document);
        const bk_moves moves = typing_moves(editor, &reader);
        if (bk_closing_overtypes(editor, &moves, typed)) return typing_over_closed(editor, typed);
    }
    return typing_text(editor, typed.text, typed.size, false);
}

static bk_done typing_letter(bk_editor *editor, bk_name typed) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(editor->cursors.count > 0);
    bk_done done = {.result = BK_NOTHING_TO_DO};
    if (editor->compose.is_on) {
        bk_compose_before(editor);
        done = typing_composing(editor, typed);
        if (done.result == BK_OK) bk_compose_after(editor);
    } else if (editor->language == BK_INDEX_NONE) {
        done = typing_text(editor, typed.text, typed.size, true);
    } else if (!typing_auto_indent(editor, typed, &done)) {
        typing_intercept(editor, typed, &done);
    }
    return done;
}

// How many bytes the next grapheme of a text has, as `nextCharLength`.
static uint32_t typing_grapheme_bytes(const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text_bytes > 0);
    BK_ASSERT(text != NULL);
    bk_grapheme state = {.has_last = false};
    uint32_t at = 0;
    while (at < text_bytes) {
        uint32_t bytes = bk_utf8_letter_bytes(&text[at], text_bytes - at);
        uint32_t point = bytes == 0 ? TYPING_REPLACEMENT : bk_utf8_point(&text[at]);
        if (bytes == 0) bytes = bk_utf8_error_bytes(&text[at], text_bytes - at);
        BK_ASSERT(bytes > 0);
        if (bk_grapheme_next(&state, point) && at > 0) return at;
        at += bytes;
    }
    BK_ASSERT(at == text_bytes);
    return at;
}

// Typed on the keyboard, each letter is a command of its own, as `type` with the source
// `keyboard`, and Enter keeps the indentation.
static bk_done typing_keyboard(bk_editor *editor, const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    BK_ASSERT(editor->cursors.count > 0);
    bk_done done = {.result = BK_NOTHING_TO_DO};
    uint32_t at = 0;
    while (at < text_bytes) {
        const uint32_t bytes = typing_grapheme_bytes(&text[at], text_bytes - at);
        // Enter in a composition is a letter like the others.
        const bool is_enter = bytes == 1 && text[at] == '\n' && !editor->compose.is_on;
        const bk_name typed = {.text = &text[at], .size = bytes};
        const bk_group_before group = bk_editor_group_before(editor);
        const bk_done one = is_enter ? typing_enter(editor) : typing_letter(editor, typed);
        done.cursors_left_out += one.cursors_left_out;
        const uint32_t forgotten = done.answer.forgotten_records + one.answer.forgotten_records;
        if (one.result != BK_NOTHING_TO_DO) {
            done.result = one.result;
            done.answer = one.answer;
        }
        done.answer.forgotten_records = forgotten;
        if (one.result != BK_OK && one.result != BK_NOTHING_TO_DO) {
            // The letters before it stay, and what is typed next goes on with them.
            bk_editor_group_back(editor, &group);
            done.text_done = at;
            return done;
        }
        at += bytes;
    }
    return done;
}

static bool typing_is_modifier(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_skin = point >= 0x1F3FBU && point <= 0x1F3FFU;
    if (is_skin) BK_ASSERT(point != TYPING_VARIANT);
    return is_skin || point == TYPING_VARIANT || point == TYPING_KEYCAP;
}

// `getOffsetBeforeLastEmojiComponent`: UINT32_MAX if there is no emoji before `spot`.
static uint32_t typing_emoji_start(const bk_reader *reader, bk_byte line_start, bk_byte place) {
    BK_ASSERT(place.at > line_start.at);
    BK_ASSERT(bk_reader_is_place(reader, place.at));
    bk_letters letters = bk_letters_open(reader, place);
    uint32_t point = 0;
    (void)bk_letters_back(&letters, &point);
    while (typing_is_modifier(point)) {
        if (letters.place.at == line_start.at) return UINT32_MAX;
        (void)bk_letters_back(&letters, &point);
    }
    if (!bk_columns_is_emoji(point)) return UINT32_MAX;
    uint32_t start = letters.place.at;
    if (start > line_start.at) {
        (void)bk_letters_back(&letters, &point);
        if (point == TYPING_JOINER) start = letters.place.at;
    }
    return start - line_start.at;
}

uint32_t bk_typing_left_delete(const bk_reader *reader, bk_spot spot) {
    BK_ASSERT(spot.column > 0);
    const bk_byte line_start = {bk_line_start(reader, spot.line).of[BK_SUM_BYTES]};
    const bk_byte place = {line_start.at + spot.column};
    const uint32_t emoji = typing_emoji_start(reader, line_start, place);
    if (emoji != UINT32_MAX) return emoji;
    bk_letters letters = bk_letters_open(reader, place);
    uint32_t point = 0;
    const bool has_letter = bk_letters_back(&letters, &point);
    BK_ASSERT(has_letter);
    return letters.place.at - line_start.at;
}

// `getDeleteLeftRange`: a selection goes whole. In the indentation, back to the stop before.
static bk_selection typing_left_range(
    const bk_editor *editor, const bk_moves *moves, bk_selection selection) {
    BK_ASSERT(editor->settings.indent_size > 0);
    if (!bk_selection_is_empty(&selection)) return selection;
    const bk_spot spot = selection.place;
    if (editor->settings.is_using_tab_stops && spot.column > 0) {
        const uint32_t first_text = bk_moves_first_text(moves, spot.line);
        const uint32_t indentation = first_text == UINT32_MAX
                                         ? bk_moves_line_bytes(moves, spot.line)
                                         : first_text;
        if (spot.column <= indentation) {
            const uint32_t visible = bk_moves_visible(moves, spot);
            const uint32_t to = bk_columns_tab_before(visible, editor->settings.indent_size);
            const bk_spot start = {spot.line, bk_moves_find(moves, spot.line, to)};
            return (bk_selection){.anchor = start, .place = spot};
        }
    }
    bk_spot start = spot;
    if (spot.column > 0) {
        start.column = bk_typing_left_delete(moves->reader, spot);
    } else if (spot.line.at > 0) {
        start.line.at -= 1;
        start.column = bk_moves_line_bytes(moves, start.line);
    }
    return (bk_selection){.anchor = start, .place = spot};
}

// `getDeleteRightRange`: up to where `deleteRight` deletes from an empty selection. With
// `trimWhitespaceOnDelete`, from the end of a line with text to the text of the next one.
static bk_spot typing_right_end(const bk_editor *editor, const bk_moves *moves, bk_spot place) {
    const bk_cursor cursor = bk_cursor_of((bk_selection){.anchor = place, .place = place});
    bk_spot end = bk_moves_right(moves, &cursor, false, 1).place;
    BK_ASSERT(bk_spot_compare(place, end) <= 0);
    BK_ASSERT(end.line.at <= place.line.at + 1U);
    if (!editor->settings.is_trimming_on_delete || end.line.at == place.line.at) return end;
    const uint32_t first_text = bk_moves_first_text(moves, end.line);
    const bool has_text = bk_moves_first_text(moves, place.line) != UINT32_MAX;
    if (has_text && first_text != UINT32_MAX) end.column = first_text;
    return end;
}

// `deleteLeft` and `deleteRight`. A new group of undo starts when the kind of edit changes, or
// when a line break goes.
static bk_done typing_delete(bk_editor *editor, bool is_left) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->settings.tab_size > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_reader_seen seen = {.has_line = false};
    bk_counted_lines counted = {.last = {0}};
    const bk_moves moves = {.reader = &reader,
        .tab_size = editor->settings.tab_size,
        .is_sticky_tab_stops = editor->settings.is_sticky_tab_stops,
        .seen = &seen,
        .counted = &counted};
    const bk_edit_kind kind = is_left ? BK_EDIT_DELETING_LEFT : BK_EDIT_DELETING_RIGHT;
    // Between the two letters of a pair that the editor closed, both go, in a group of their own.
    const bool is_pair = is_left && bk_closing_deletes(editor, &moves);
    bool ends_group = is_pair || editor->last_edit != kind;
    bk_executor_start(&editor->executor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[turns[at]]);
        bk_selection range = selection;
        if (is_pair) {
            range = bk_closing_delete_range(editor, &moves, selection.place);
        } else if (is_left) {
            range = typing_left_range(editor, &moves, selection);
        } else if (bk_selection_is_empty(&selection)) {
            range.anchor = typing_right_end(editor, &moves, selection.place);
        }
        if (range.anchor.line.at != range.place.line.at) ends_group = true;
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        bk_executor_add(&editor->executor, &reader, range, NULL, 0, false);
    }
    if (ends_group) bk_document_group_close(editor->document);
    bk_done done = bk_typing_run(editor, kind);
    // Monaco sets it after the command, also when nothing was deleted.
    editor->last_edit = kind;
    return done;
}

bk_done bk_typing_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind >= BK_DO_TYPE);
    BK_ASSERT(command->kind <= BK_DO_DELETE_RIGHT);
    if (command->kind == BK_DO_TYPE && command->is_keyboard) {
        return typing_keyboard(editor, command->text, command->text_bytes);
    }
    bk_compose_before(editor);
    const bk_done done = command->kind == BK_DO_TYPE
                             ? typing_text(editor, command->text, command->text_bytes, false)
                             : typing_delete(editor, command->kind == BK_DO_DELETE_LEFT);
    if (done.result == BK_OK) bk_compose_after(editor);
    return done;
}
