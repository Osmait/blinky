// The steps about editors: their options, what they show, and where their cursors have to be.
#include "parity/cursor_play.h"

#include "base/result.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "json.h"
#include "parity/replay_view.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/wrapping.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bk_indent_level auto_indent_of(const json *record, uint32_t value) {
    static const char *const names[] = {"none", "keep", "brackets", "advanced", "full"};
    for (uint32_t index = 0; index < 5U; index += 1) {
        if (json_is_text(record, value, names[index])) return (bk_indent_level)index;
    }
    TEST_CHECK(false);
    return BK_LEVEL_FULL;
}

// The value of an option, by its names in the order of the values of the setting.
static uint32_t choice_of(
    const json *record, uint32_t value, const char *const *names, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        if (json_is_text(record, value, names[index])) return index;
    }
    TEST_CHECK(false);
    return 0;
}

static void closing_options(const json *record, uint32_t options, bk_editor_settings *settings) {
    static const char *const closes[] = {"languageDefined", "always", "beforeWhitespace", "never"};
    static const char *const closed[] = {"auto", "always", "never"};
    static const char *const surrounds[] = {"languageDefined", "quotes", "brackets", "never"};
    static const bk_auto_close close_of[] = {
        BK_CLOSE_BY_LANGUAGE, BK_CLOSE_ALWAYS, BK_CLOSE_BEFORE_WHITESPACE, BK_CLOSE_NEVER};
    static const bk_closed_edit closed_of[] = {BK_CLOSED_AUTO, BK_CLOSED_ALWAYS, BK_CLOSED_NEVER};
    static const bk_auto_surround surround_of[] = {
        BK_SURROUND_BY_LANGUAGE, BK_SURROUND_QUOTES, BK_SURROUND_BRACKETS, BK_SURROUND_NEVER};
    uint32_t value = json_member(record, options, "autoClosingBrackets");
    if (value != JSON_NONE)
        settings->close_brackets = close_of[choice_of(record, value, closes, 4)];
    value = json_member(record, options, "autoClosingQuotes");
    if (value != JSON_NONE) settings->close_quotes = close_of[choice_of(record, value, closes, 4)];
    value = json_member(record, options, "autoClosingComments");
    if (value != JSON_NONE)
        settings->close_comments = close_of[choice_of(record, value, closes, 4)];
    value = json_member(record, options, "autoClosingOvertype");
    if (value != JSON_NONE)
        settings->overtype_closed = closed_of[choice_of(record, value, closed, 3)];
    value = json_member(record, options, "autoClosingDelete");
    if (value != JSON_NONE)
        settings->delete_closed = closed_of[choice_of(record, value, closed, 3)];
    value = json_member(record, options, "autoSurround");
    if (value != JSON_NONE)
        settings->surround = surround_of[choice_of(record, value, surrounds, 4)];
}

bool play_is_overtyping;

void play_input_mode_step(const json *record, uint32_t step) {
    play_is_overtyping = json_is_text(record, play_at(record, step, 1), "overtype");
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        playing.editors[index].editor.settings.is_overtyping = play_is_overtyping;
    }
}

// The options of `editor` and `updateOptions`: the ones that are not there keep their value.
static void editor_options_read(
    const json *record, uint32_t options, bk_editor_settings *settings, char *separators) {
    if (play_is_null(record, options)) return;
    const uint32_t words = json_member(record, options, "wordSeparators");
    if (words != JSON_NONE) {
        const uint32_t size = json_text(record, words, separators, 127U);
        TEST_CHECK(size < 127U);
        settings->word_separators = (bk_name){.text = (const uint8_t *)separators, .size = size};
    }
    const uint32_t sticky = json_member(record, options, "stickyTabStops");
    if (sticky != JSON_NONE)
        settings->is_sticky_tab_stops = play_flag_of(record, options, "stickyTabStops");
    const uint32_t merging = json_member(record, options, "multiCursorMergeOverlapping");
    if (merging != JSON_NONE) {
        settings->is_merging_overlaps = play_flag_of(
            record, options, "multiCursorMergeOverlapping");
    }
    const uint32_t limit = json_member(record, options, "multiCursorLimit");
    if (limit != JSON_NONE) settings->cursors_limit = (uint32_t)play_number(record, limit);
    const uint32_t indent = json_member(record, options, "autoIndent");
    if (indent != JSON_NONE) settings->auto_indent = auto_indent_of(record, indent);
    if (json_member(record, options, "autoIndentOnPaste") != JSON_NONE) {
        settings->is_indenting_pastes = play_flag_of(record, options, "autoIndentOnPaste");
    }
    if (json_member(record, options, "autoIndentOnPasteWithinString") != JSON_NONE) {
        settings->is_indenting_pasted_strings = play_flag_of(
            record, options, "autoIndentOnPasteWithinString");
    }
    const uint32_t stops = json_member(record, options, "useTabStops");
    if (stops != JSON_NONE)
        settings->is_using_tab_stops = play_flag_of(record, options, "useTabStops");
    closing_options(record, options, settings);
    const uint32_t paste = json_member(record, options, "multiCursorPaste");
    if (paste != JSON_NONE) {
        settings->multi_paste = json_is_text(record, paste, "full") ? BK_PASTE_FULL
                                                                    : BK_PASTE_SPREAD;
    }
    if (json_member(record, options, "readOnly") != JSON_NONE)
        settings->is_read_only = play_flag_of(record, options, "readOnly");
    const uint32_t lines = json_member(record, options, "emptySelectionClipboard");
    if (lines != JSON_NONE)
        settings->is_cutting_lines = play_flag_of(record, options, "emptySelectionClipboard");
    if (json_member(record, options, "trimWhitespaceOnDelete") != JSON_NONE)
        settings->is_trimming_on_delete = play_flag_of(record, options, "trimWhitespaceOnDelete");
    const uint32_t comments = json_member(record, options, "comments");
    if (comments != JSON_NONE) {
        if (json_member(record, comments, "insertSpace") != JSON_NONE)
            settings->is_comment_spaced = play_flag_of(record, comments, "insertSpace");
        if (json_member(record, comments, "ignoreEmptyLines") != JSON_NONE) {
            settings->is_comment_skipping_blank = play_flag_of(
                record, comments, "ignoreEmptyLines");
        }
    }
    const uint32_t overtype = json_member(record, options, "overtypeOnPaste");
    if (overtype != JSON_NONE)
        settings->is_overtyping_paste = play_flag_of(record, options, "overtypeOnPaste");
    const uint32_t mode = json_member(record, options, "selectedTextMatchMode");
    if (mode != JSON_NONE) {
        settings->match_mode = json_is_text(record, mode, "caseSensitive")     ? BK_MATCH_CASE
                               : json_is_text(record, mode, "caseInsensitive") ? BK_MATCH_ANY_CASE
                                                                               : BK_MATCH_FIND;
    }
}

editor_slot *play_editor_of(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    editor_slot *slot = play_editor_named(name);
    TEST_CHECK(slot != NULL);
    return slot;
}

// `wordWrap`, which is always `wordWrapColumn` or `off` in the tests.
static void wrap_options(const json *record, uint32_t options, replay_view *view) {
    static const char *const indents[] = {"none", "same", "indent", "deepIndent"};
    if (play_is_null(record, options)) return;
    const uint32_t wrap = json_member(record, options, "wordWrap");
    if (wrap == JSON_NONE) return;
    const bool is_on = json_is_text(record, wrap, "wordWrapColumn");
    TEST_CHECK(is_on || json_is_text(record, wrap, "off"));
    const uint32_t column = json_member(record, options, "wordWrapColumn");
    TEST_CHECK(!is_on || column != JSON_NONE);
    const uint32_t indent = json_member(record, options, "wrappingIndent");
    bk_wrapping_indent found = BK_WRAPPING_INDENT_SAME;
    for (uint32_t index = 0; index < 4U && indent != JSON_NONE; index += 1) {
        if (json_is_text(record, indent, indents[index])) found = (bk_wrapping_indent)index;
    }
    playing.is_by_rows = playing.is_by_rows || is_on;
    replay_view_wrap(view, is_on ? (uint32_t)play_number(record, column) : 0, found);
}

void play_hide_step(const json *record, uint32_t step) {
    uint32_t lines[2U * AREAS_MAX];
    uint32_t count = 0;
    items each = play_items_of(record, play_at(record, step, 2));
    for (uint32_t area = play_items_next(record, &each); area != JSON_NONE;
        area = play_items_next(record, &each)) {
        TEST_CHECK(count < AREAS_MAX);
        lines[(size_t)2 * count] = (uint32_t)play_number(record, play_at(record, area, 0));
        lines[((size_t)2 * count) + 1U] = (uint32_t)play_number(record, play_at(record, area, 1));
        count += 1;
    }
    replay_view_hide(&play_editor_of(record, step)->view, lines, count);
    playing.is_by_rows = true;
}

void play_hints_step(const json *record, uint32_t step) {
    playing.is_by_rows = true;
    static char text[1024];
    editor_slot *slot = play_editor_of(record, step);
    items each = play_items_of(record, play_at(record, step, 2));
    for (uint32_t hint = play_items_next(record, &each); hint != JSON_NONE;
        hint = play_items_next(record, &each)) {
        const bk_spot spot = play_spot_of(&slot->editor,
            play_number(record, play_at(record, hint, 0)),
            play_number(record, play_at(record, hint, 1)));
        const uint32_t size = json_text(record, play_at(record, hint, 3), text, sizeof(text));
        TEST_CHECK(size > 0 && size < sizeof(text));
        const uint32_t stops = (uint32_t)play_number(record, play_at(record, hint, 4));
        TEST_CHECK(stops <= BK_HINT_STOPS_NONE);
        const bk_reader reader = bk_document_reader(slot->model->document);
        const uint32_t at_byte = bk_line_start(&reader, spot.line).of[BK_SUM_BYTES] + spot.column;
        const bk_hint_options options = {
            .mark = {.range = {.start = at_byte, .end = at_byte}, .flags = BK_MARK_END_AFTER},
            .is_after = record->nodes[play_at(record, hint, 2)].kind == JSON_TRUE,
            .stops = (bk_hint_stops)stops,
            .text = (const uint8_t *)text,
            .text_bytes = size};
        bk_mark added;
        TEST_CHECK(bk_projection_hint_add(&slot->view.projection, &options, &added) == BK_OK);
    }
}

void play_screen_step(const json *record, uint32_t step) {
    replay_view *view = &play_editor_of(record, step)->view;
    view->screen_first = (uint32_t)play_number(record, play_at(record, step, 2)) - 1U;
    view->screen_last = (uint32_t)play_number(record, play_at(record, step, 3)) - 1U;
    TEST_CHECK(view->screen_first <= view->screen_last);
    playing.is_by_rows = true;
}

void play_editor_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_named("");
    TEST_CHECK(slot != NULL);
    play_name_read(record, play_at(record, step, 1), slot->name);
    char name[8];
    play_name_read(record, play_at(record, step, 2), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    bk_editor_settings settings = play_settings_of(of);
    settings.is_overtyping = play_is_overtyping;
    editor_options_read(record, json_item(record, step, 3), &settings, slot->separators);
    play_editor_open(slot, of, &settings);
    wrap_options(record, json_item(record, step, 3), &slot->view);
    // `hasTextFocus` is true unless the test says otherwise.
    const uint32_t options = json_item(record, step, 3);
    const bool has_focus = play_is_null(record, options) ||
                           json_member(record, options, "hasTextFocus") == JSON_NONE ||
                           play_flag_of(record, options, "hasTextFocus");
    slot->highlights = 0;
    slot->cursors = JSON_NONE;
    bk_editor_text_focus(&slot->editor, has_focus);
    bk_editor_focus(&slot->editor, has_focus);
}

static void cursors_check(const json *record, editor_slot *slot) {
    const uint32_t list = slot->cursors;
    const uint32_t count = bk_editor_selections(&slot->editor, play_selections, CURSORS_MAX);
    if (count != record->nodes[list].count) {
        play_fail("how many cursors");
        return;
    }
    uint32_t index = 0;
    items each = play_items_of(record, list);
    for (uint32_t item = play_items_next(record, &each); item != JSON_NONE;
        item = play_items_next(record, &each)) {
        int64_t got[4];
        play_spot_write(&slot->editor, play_selections[index].anchor, &got[0], &got[1]);
        play_spot_write(&slot->editor, play_selections[index].place, &got[2], &got[3]);
        for (uint32_t part = 0; part < 4; part += 1) {
            if (got[part] == play_number(record, play_at(record, item, part))) continue;
            static char what[128];
            (void)snprintf(what, sizeof(what), "cursor %u is [%lld, %lld, %lld, %lld]", index,
                (long long)got[0], (long long)got[1], (long long)got[2], (long long)got[3]);
            play_fail(what);
            return;
        }
        index += 1;
    }
}

// The cursor that is above the others, or below.
static bk_selection cursor_most(uint32_t count, bool is_top) {
    bk_selection most = play_selections[0];
    for (uint32_t index = 1; index < count; index += 1) {
        const int32_t order = bk_spot_compare(play_selections[index].place, most.place);
        if (is_top ? order < 0 : order > 0) most = play_selections[index];
    }
    return most;
}

static bool range_is(
    const json *record, uint32_t item, const bk_editor *editor, bk_spot first, bk_spot last) {
    int64_t got[4];
    play_spot_write(editor, first, &got[0], &got[1]);
    play_spot_write(editor, last, &got[2], &got[3]);
    for (uint32_t part = 0; part < 4; part += 1) {
        if (got[part] != play_number(record, play_at(record, item, part))) return false;
    }
    return true;
}

// `reveals`: without space around it, where, also sideways, whether it is a list of selections, and
// the list.
static bool reveal_is(const json *record, uint32_t step, editor_slot *slot) {
    const bk_reveal *shown = &slot->shown;
    if (shown->what == BK_REVEAL_NOTHING) return false;
    if (play_flag_at(record, step, 2) != shown->is_minimal) return false;
    if (play_number(record, play_at(record, step, 3)) != (shown->is_centered ? 2 : 0)) return false;
    if (play_flag_at(record, step, 4) == shown->is_vertical) return false;
    const uint32_t count = bk_editor_selections(&slot->editor, play_selections, CURSORS_MAX);
    const uint32_t list = play_at(record, step, 6);
    const bool is_main = shown->what == BK_REVEAL_SELECTION;
    const bool is_all = shown->what == BK_REVEAL_CURSORS && count > 1;
    if (play_flag_at(record, step, 5) != (is_all || is_main)) return false;
    if (record->nodes[list].count != (is_all ? count : 1U)) return false;
    for (uint32_t index = 0; is_all && index < count; index += 1) {
        const bk_selection *one = &play_selections[index];
        if (!range_is(record, play_at(record, list, index), &slot->editor, bk_selection_first(one),
                bk_selection_last(one))) {
            return false;
        }
    }
    if (is_all) return true;
    bk_selection one = play_selections[0];
    if (shown->what == BK_REVEAL_TOP) one = cursor_most(count, true);
    if (shown->what == BK_REVEAL_BOTTOM) one = cursor_most(count, false);
    if (shown->what == BK_REVEAL_RANGE) one = shown->range;
    if (shown->what != BK_REVEAL_RANGE && !is_main) one.anchor = one.place;
    return range_is(record, play_at(record, list, 0), &slot->editor, bk_selection_first(&one),
        bk_selection_last(&one));
}

void play_cursors_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    slot->cursors = play_at(record, step, 2);
    cursors_check(record, slot);
}

void play_same_check(const json *record) {
    for (uint32_t index = 0; index < MODELS_MAX && !playing.has_failed; index += 1) {
        model *of = &playing.models[index];
        if (of->document != NULL && !of->is_new) play_text_check(of);
    }
    for (uint32_t index = 0; index < EDITORS_MAX && !playing.has_failed; index += 1) {
        editor_slot *slot = &playing.editors[index];
        const bool is_on = slot->memory != NULL && slot->model->document != NULL;
        if (!is_on || slot->cursors == JSON_NONE) continue;
        bk_editor_follow(&slot->editor);
        cursors_check(record, slot);
    }
}

void play_reveals_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    // `restoreState` is a selection and then a call to show it, which are two calls of the app
    // here.
    if (slot->is_selected) slot->shown.what = BK_REVEAL_CURSORS;
    const bool is_right = reveal_is(record, step, slot);
    if (!is_right && !playing.has_failed && getenv("BLINKY_REPLAY_SHOW") != NULL) {
        printf("shows %u, minimal %d, centered %d\n", (uint32_t)slot->shown.what,
            slot->shown.is_minimal, slot->shown.is_centered);
    }
    if (!is_right) play_fail("what is shown");
    slot->shown = (bk_reveal){.what = BK_REVEAL_NOTHING};
}

void play_reveals_end(void) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &playing.editors[index];
        slot->is_selected = false;
        if (slot->shown.what != BK_REVEAL_NOTHING) play_fail("something is shown");
        slot->shown = (bk_reveal){.what = BK_REVEAL_NOTHING};
    }
}

void play_dispose_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *closed = play_model_named(name);
    if (closed != NULL) {
        // An edit that Monaco did not make shows only here when no event comes after it.
        play_text_check(closed);
        play_model_close(closed);
        return;
    }
    // A model that was disposed already, or an editor that was left without one: nothing to do.
    editor_slot *slot = play_editor_named(name);
    if (slot != NULL) play_editor_close(slot);
}

void play_options_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    if (name[0] == 'm') return;
    editor_slot *slot = play_editor_of(record, step);
    bk_editor_settings settings = slot->editor.settings;
    editor_options_read(record, play_at(record, step, 2), &settings, slot->separators);
    bk_editor_settings_set(&slot->editor, &settings);
    wrap_options(record, play_at(record, step, 2), &slot->view);
}
