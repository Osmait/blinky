// The steps that write: edits, what is typed or pasted, and commands that a test made.
#include "parity/cursor_play.h"

#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "edit/spots.h"
#include "json.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marks.h"
#include "text/reader.h"
#include "text/room.h"
#include "view/projection.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The edits of a step, in the order of their places, as Monaco takes them in any order. Their texts
// go to `written`.
static uint32_t edits_read(
    const json *record, uint32_t list, bk_document *document, blk_edit *edits, char *written) {
    const bk_reader reader = bk_document_reader(document);
    uint32_t count = 0;
    uint32_t written_bytes = 0;
    items each = play_items_of(record, list);
    for (uint32_t item = play_items_next(record, &each); item != JSON_NONE;
        item = play_items_next(record, &each)) {
        TEST_CHECK(count < EDITS_MAX);
        const bk_spot start = play_spot_in(document, play_number(record, play_at(record, item, 0)),
            play_number(record, play_at(record, item, 1)));
        const bk_spot end = play_spot_in(document, play_number(record, play_at(record, item, 2)),
            play_number(record, play_at(record, item, 3)));
        const uint32_t text = play_at(record, item, 4);
        TEST_CHECK(written_bytes + json_text(record, text, NULL, 0) <= TEXT_BYTES_MAX);
        const uint32_t size = json_text(
            record, text, &written[written_bytes], (uint32_t)TEXT_BYTES_MAX - written_bytes);
        blk_edit edit = {.start = bk_spot_byte(&reader, start),
            .end = bk_spot_byte(&reader, end),
            .text = (const uint8_t *)&written[written_bytes],
            .text_bytes = size,
            .flags = record->nodes[play_at(record, item, 5)].kind == JSON_TRUE
                         ? BLK_EDIT_MOVES_ANCHORS
                         : 0U};
        written_bytes += size;
        uint32_t index = count;
        while (index > 0 && edits[index - 1U].start > edit.start) {
            edits[index] = edits[index - 1U];
            index -= 1;
        }
        edits[index] = edit;
        count += 1;
    }
    return count;
}

void play_model_edits_step(const json *record, uint32_t step) {
    static char written[TEXT_BYTES_MAX];
    static blk_edit edits[EDITS_MAX];
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    const uint32_t count = edits_read(
        record, play_at(record, step, 2), of->document, edits, written);
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    const bk_result result = bk_document_edit(of->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
}

void play_edits_step(const json *record, uint32_t step) {
    static char written[TEXT_BYTES_MAX];
    static blk_edit edits[EDITS_MAX];
    editor_slot *slot = play_editor_of(record, step);
    const uint32_t count = edits_read(
        record, play_at(record, step, 2), slot->editor.document, edits, written);
    bk_do command = {.kind = BK_DO_EDITS, .edits = edits, .edits_count = count};
    const uint32_t list = play_at(record, step, 3);
    if (record->nodes[list].kind != JSON_NULL) {
        uint32_t given = 0;
        items each = play_items_of(record, list);
        for (uint32_t item = play_items_next(record, &each); item != JSON_NONE;
            item = play_items_next(record, &each)) {
            TEST_CHECK(given < CURSORS_MAX);
            play_selections[given] = play_selection_read(record, &slot->editor, item);
            given += 1;
        }
        command.selections = play_selections;
        command.selections_count = given;
    }
    play_do(&slot->editor, &command);
}

void play_select_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    const uint32_t list = play_at(record, step, 2);
    uint32_t count = 0;
    items each = play_items_of(record, list);
    for (uint32_t item = play_items_next(record, &each); item != JSON_NONE;
        item = play_items_next(record, &each)) {
        TEST_CHECK(count < CURSORS_MAX);
        play_selections[count] = play_selection_read(record, &slot->editor, item);
        count += 1;
    }
    if (count > 0) (void)bk_editor_select(&slot->editor, play_selections, count);
    slot->is_selected = true;
}

void play_type_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    static char text[TEXT_BYTES_MAX];
    const uint32_t text_bytes = json_text(record, play_at(record, step, 2), text, TEXT_BYTES_MAX);
    const bk_do command = {
        .kind = BK_DO_TYPE,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .is_keyboard = record->nodes[play_at(record, step, 3)].kind == JSON_TRUE,
    };
    play_do(&slot->editor, &command);
}

void play_paste_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    static char texts_bytes[TEXT_BYTES_MAX];
    static bk_name texts[CURSORS_MAX];
    editor_slot *slot = play_editor_of(record, step);
    const uint32_t text_bytes = json_text(record, play_at(record, step, 2), text, TEXT_BYTES_MAX);
    TEST_CHECK(text_bytes < TEXT_BYTES_MAX);
    bk_do command = {
        .kind = BK_DO_PASTE,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .is_whole_line_text = record->nodes[play_at(record, step, 3)].kind == JSON_TRUE,
        .is_block = record->nodes[play_at(record, step, 5)].kind == JSON_TRUE,
        .is_keyboard = record->nodes[play_at(record, step, 6)].kind == JSON_TRUE,
    };
    const uint32_t list = play_at(record, step, 4);
    if (!play_is_null(record, list)) {
        uint32_t used = 0;
        items each = play_items_of(record, list);
        for (uint32_t item = play_items_next(record, &each); item != JSON_NONE;
            item = play_items_next(record, &each)) {
            TEST_CHECK(command.texts_count < CURSORS_MAX);
            const uint32_t bytes = json_text(
                record, item, &texts_bytes[used], TEXT_BYTES_MAX - used);
            TEST_CHECK(used + bytes < TEXT_BYTES_MAX);
            texts[command.texts_count] = (bk_name){
                .text = (const uint8_t *)&texts_bytes[used], .size = bytes};
            command.texts_count += 1;
            used += bytes;
        }
        command.texts = texts;
    }
    play_do(&slot->editor, &command);
}

void play_shift_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    const uint32_t options = play_at(record, step, 3);
    const bk_editor_settings kept = slot->editor.settings;
    bk_editor_settings *settings = &slot->editor.settings;
    settings->tab_size = (uint32_t)play_number(record, json_member(record, options, "tabSize"));
    settings->indent_size = (uint32_t)play_number(
        record, json_member(record, options, "indentSize"));
    settings->is_inserting_spaces = play_flag_of(record, options, "insertSpaces");
    settings->is_using_tab_stops = play_flag_of(record, options, "useTabStops");
    const int64_t level = play_number(record, json_member(record, options, "autoIndent"));
    TEST_CHECK(level >= 0 && level <= (int64_t)BK_LEVEL_FULL);
    settings->auto_indent = play_level_of[level];
    const bk_selection selection = play_selection_read(
        record, &slot->editor, play_at(record, step, 4));
    (void)bk_editor_select(&slot->editor, &selection, 1);
    const bool is_less = record->nodes[play_at(record, step, 2)].kind == JSON_TRUE;
    const bk_do command = {.kind = is_less ? BK_DO_OUTDENT : BK_DO_INDENT};
    play_do(&slot->editor, &command);
    slot->editor.settings = kept;
}

void play_made_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    const bk_editor_settings kept = slot->editor.settings;
    bk_do command;
    TEST_CHECK(play_made_read(record, step, &slot->editor.settings, &command));
    const uint32_t fields = play_at(record, step, 3);
    const bk_selection selection = play_selection_read(
        record, &slot->editor, json_member(record, fields, "selection"));
    // `SortLinesCommand` alone sorts nothing in fewer than two lines, where its action sorts the
    // whole text. With two or more, they are the same: what they write is the same, also when it
    // is the text as it was.
    const bk_spot last = bk_selection_last(&selection);
    const uint32_t end = last.column == 0 && last.line.at > 0 ? last.line.at - 1U : last.line.at;
    const bool is_sorting = bk_selection_first(&selection).line.at < end;
    (void)bk_editor_select(&slot->editor, &selection, 1);
    if (command.kind != BK_DO_SORT_LINES || is_sorting) play_do(&slot->editor, &command);
    slot->editor.settings = kept;
}

void play_composing_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    const bool is_start = record->nodes[play_at(record, step, 2)].kind == JSON_TRUE;
    const bk_do command = {
        .kind = is_start ? BK_DO_COMPOSE_START : BK_DO_COMPOSE_END,
        .is_keyboard = !is_start && record->nodes[play_at(record, step, 3)].kind == JSON_TRUE,
    };
    play_do(&slot->editor, &command);
}

void play_compose_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    editor_slot *slot = play_editor_of(record, step);
    const uint32_t text_bytes = json_text(record, play_at(record, step, 2), text, TEXT_BYTES_MAX);
    TEST_CHECK(text_bytes < TEXT_BYTES_MAX);
    const bk_do command = {
        .kind = BK_DO_COMPOSE,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .units_before = (uint32_t)play_number(record, play_at(record, step, 3)),
        .units_after = (uint32_t)play_number(record, play_at(record, step, 4)),
        .units_moved = (int32_t)play_number(record, play_at(record, step, 5)),
    };
    play_do(&slot->editor, &command);
}

void play_cut_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    const bk_do command = {.kind = BK_DO_CUT};
    play_do(&slot->editor, &command);
}
