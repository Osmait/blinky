#include "edit/typing.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/columns.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/enter.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "edit/undo.h"
#include "rules/grammar.h"
#include "rules/language.h"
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
static bk_done typing_run(bk_editor *editor, bk_edit_kind kind) {
    BK_ASSERT(editor->executor.commands_count == editor->cursors.count);
    BK_ASSERT(kind <= BK_EDIT_TYPING_MORE_SPACE);
    bk_done done = {.result = BK_OK};
    const bool continues = bk_document_group_is_open(editor->document);
    const uint32_t content = editor->document->content;
    editor->executor.is_trimming = editor->settings.is_trimming;
    done.result = bk_executor_run(&editor->executor, editor->document, continues, &done.answer);
    if (done.result != BK_OK) return done;
    bk_cursors *cursors = &editor->cursors;
    // An open group of another editor keeps the selections that it saved, as in Monaco.
    const bool is_mine = !continues || bk_undo_is_last(&editor->undo, content);
    if (!continues) bk_undo_open(&editor->undo, content, cursors->cursors, cursors->count);
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        if (editor->executor.commands[index].is_loser) continue;
        bk_selection after = bk_executor_selection(&editor->executor, index);
        after.anchor = bk_editor_spot_valid(editor, after.anchor);
        after.place = bk_editor_spot_valid(editor, after.place);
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

// `ReplaceOvertypeCommand`: the text also takes the place of as many units of UTF-16 after the
// selection, less one if it is not empty, without going past its line.
static bk_selection typing_overtype(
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
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        bk_selection range = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(&editor->executor, range, BK_AFTER_END);
        if (is_overtyping) range = typing_overtype(&moves, range, text, text_bytes);
        bk_executor_add(&editor->executor, &reader, range, text, text_bytes, false);
    }
    return typing_run(editor, kind);
}

// `EnterOperation._enter`: a line break, and the indentation of the new line.
static void typing_enter_one(bk_editor *editor, const bk_moves *moves, bk_selection selection) {
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    BK_ASSERT(moves->reader != NULL);
    const bk_enter_plan plan = bk_enter_plan_of(editor, moves, selection);
    const bk_editor_settings *settings = &editor->settings;
    const uint32_t indentation = bk_enter_indentation(settings, plan.width, NULL);
    uint32_t bytes = 1U + indentation + plan.rest.size;
    if (plan.second != BK_INDEX_NONE)
        bytes += 1U + bk_enter_indentation(settings, plan.second, NULL);
    uint8_t *text = bk_executor_text(&editor->executor, bytes);
    bk_executor_command(&editor->executor, selection, BK_AFTER_END);
    if (text == NULL) return;
    text[0] = '\n';
    (void)bk_enter_indentation(settings, plan.width, &text[1]);
    for (uint32_t at = 0; at < plan.rest.size; at += 1)
        text[1U + indentation + at] = plan.rest.text[at];
    if (plan.second != BK_INDEX_NONE) {
        const uint32_t second = 1U + indentation + plan.rest.size;
        text[second] = '\n';
        (void)bk_enter_indentation(settings, plan.second, &text[second + 1U]);
    }
    bk_executor_add(&editor->executor, moves->reader, plan.range, text, bytes, true);
    if (plan.after == BK_AFTER_MOVED) bk_executor_offset(&editor->executor, plan.lines, plan.bytes);
}

// `EnterOperation.getEdits`: Enter always starts a new group of undo.
static bk_done typing_enter(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->settings.tab_size > 0);
    bk_document_group_close(editor->document);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        typing_enter_one(editor, &moves, bk_cursor_selection(&editor->cursors.cursors[index]));
    }
    return typing_run(editor, BK_EDIT_TYPING_OTHER);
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
        const bool is_enter = bytes == 1 && text[at] == '\n';
        const bk_done one = is_enter ? typing_enter(editor)
                                     : typing_text(editor, &text[at], bytes, true);
        done.cursors_left_out += one.cursors_left_out;
        if (one.result != BK_NOTHING_TO_DO) {
            done.result = one.result;
            done.answer = one.answer;
        }
        if (one.result != BK_OK && one.result != BK_NOTHING_TO_DO) return done;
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
            const uint32_t tab = editor->settings.tab_size;
            const uint32_t visible = bk_columns_visible(moves->reader, spot.line, spot.column, tab);
            const uint32_t to = bk_columns_tab_before(visible, editor->settings.indent_size);
            const bk_spot start = {spot.line, bk_columns_find(moves->reader, spot.line, to, tab)};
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

// `deleteLeft` and `deleteRight`. A new group of undo starts when the kind of edit changes, or
// when a line break goes.
static bk_done typing_delete(bk_editor *editor, bool is_left) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->settings.tab_size > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bk_edit_kind kind = is_left ? BK_EDIT_DELETING_LEFT : BK_EDIT_DELETING_RIGHT;
    bool ends_group = editor->last_edit != kind;
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_selection range = selection;
        if (is_left) {
            range = typing_left_range(editor, &moves, selection);
        } else if (bk_selection_is_empty(&selection)) {
            range.anchor = bk_moves_right_spot(&moves, selection.place);
        }
        if (range.anchor.line.at != range.place.line.at) ends_group = true;
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        bk_executor_add(&editor->executor, &reader, range, NULL, 0, false);
    }
    if (ends_group) bk_document_group_close(editor->document);
    bk_done done = typing_run(editor, kind);
    // Monaco sets it after the command, also when nothing was deleted.
    editor->last_edit = kind;
    return done;
}

bk_done bk_typing_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind >= BK_DO_TYPE);
    BK_ASSERT(command->kind <= BK_DO_DELETE_RIGHT);
    if (command->kind == BK_DO_DELETE_LEFT) return typing_delete(editor, true);
    if (command->kind == BK_DO_DELETE_RIGHT) return typing_delete(editor, false);
    if (command->is_keyboard) return typing_keyboard(editor, command->text, command->text_bytes);
    return typing_text(editor, command->text, command->text_bytes, false);
}
