// The steps about find and snippets.
#include "parity/cursor_play.h"

#include "base/result.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/occurrences.h"
#include "edit/reveals.h"
#include "edit/snippet.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_session.h"
#include "edit/snippet_variables.h"
#include "edit/snippets.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "json.h"
#include "rules/names.h"
#include "test.h"
#include "text/document.h"
#include "text/reader.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// `change` of the state of find, as the app does it: the fields that the test gives.
static void find_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    editor_slot *slot = play_editor_of(record, step);
    const uint32_t given = play_at(record, step, 2);
    bk_find_change change = {.fields = 0};
    const uint32_t searched = json_member(record, given, "searchString");
    if (searched != JSON_NONE) {
        const uint32_t size = json_text(record, searched, text, TEXT_BYTES_MAX);
        TEST_CHECK(size <= TEXT_BYTES_MAX);
        change.fields |= BK_FIND_TEXT;
        change.text = (bk_name){.text = (const uint8_t *)text, .size = size};
    }
    static const char *const names[] = {"isRevealed", "isRegex", "wholeWord", "matchCase"};
    static const uint32_t fields[] = {
        BK_FIND_REVEALED, BK_FIND_REGEX, BK_FIND_WHOLE_WORD, BK_FIND_MATCHING_CASE};
    bool *values[] = {
        &change.is_revealed, &change.is_regex, &change.is_whole_word, &change.is_matching_case};
    for (uint32_t index = 0; index < 4U; index += 1) {
        if (json_member(record, given, names[index]) == JSON_NONE) continue;
        change.fields |= fields[index];
        *values[index] = play_flag_of(record, given, names[index]);
    }
    TEST_CHECK(bk_editor_find(&slot->editor, &change) == BK_OK);
}

// What find has after a step: its text, whether it is revealed, its options as they are and as
// they look, and how many times a command asked it to show them.
static void find_is_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    editor_slot *slot = play_editor_of(record, step);
    const bk_find *find = &slot->editor.find;
    const uint32_t size = json_text(record, play_at(record, step, 2), text, TEXT_BYTES_MAX);
    // `CommonFindController` loads from its storage what the find of the last test saved: that is
    // the app's, which gives it to the editor.
    if (slot->is_find_loading) {
        slot->is_find_loading = false;
        const bk_find_change change = {.fields = BK_FIND_ALL,
            .text = {.text = (const uint8_t *)text, .size = size},
            .is_revealed = play_flag_at(record, step, 3),
            .is_regex = play_flag_at(record, step, 4),
            .is_whole_word = play_flag_at(record, step, 5),
            .is_matching_case = play_flag_at(record, step, 6)};
        TEST_CHECK(bk_editor_find(&slot->editor, &change) == BK_OK);
    }
    const bool is_text = size == find->text_bytes && memcmp(text, find->text, size) == 0;
    const bool is_options = play_flag_at(record, step, 3) == find->is_revealed &&
                            play_flag_at(record, step, 4) == find->is_regex &&
                            play_flag_at(record, step, 5) == find->is_whole_word &&
                            play_flag_at(record, step, 6) == find->is_matching_case &&
                            play_flag_at(record, step, 7) == bk_find_is_regex(find) &&
                            play_flag_at(record, step, 8) == bk_find_is_whole_word(find) &&
                            play_flag_at(record, step, 9) == bk_find_is_matching_case(find);
    if (!is_text) play_fail("the text of find");
    if (!is_options) play_fail("the options of find");
    if ((uint32_t)play_number(record, play_at(record, step, 10)) != slot->highlights) {
        play_fail("how many times find showed its options");
    }
}

// `setHasTextFocus` of the test editor, and `setHasFocus` of the view model, which fires the events
// of focus. The tests give them apart.
static void focus_step(const json *record, uint32_t step, bool is_text) {
    editor_slot *slot = play_editor_of(record, step);
    const bool has_focus = play_flag_at(record, step, 2);
    if (is_text) {
        bk_editor_text_focus(&slot->editor, has_focus);
    } else {
        bk_editor_focus(&slot->editor, has_focus);
    }
}

// The template or the edits of a snippet, and its options.
static bk_snippet_insert insert_read(
    const json *record, uint32_t step, const bk_editor *editor, bk_snippet_values *values) {
    static char texts[TEXT_BYTES_MAX];
    static bk_snippet_edit edits[EDITS_MAX];
    static char clipboard[TEXT_BYTES_MAX];
    const uint32_t what = play_at(record, step, 3);
    bk_snippet_insert insert = {
        .units_before = (uint32_t)play_number(record, play_at(record, step, 4)),
        .units_after = (uint32_t)play_number(record, play_at(record, step, 5)),
        .is_keeping_blanks = !play_flag_at(record, step, 6),
        .is_joined_to_last = !play_flag_at(record, step, 7),
        .is_joined_to_next = !play_flag_at(record, step, 8),
        .values = values,
    };
    const uint32_t copied = play_at(record, step, 9);
    if (!play_is_null(record, copied)) {
        const uint32_t size = json_text(record, copied, clipboard, TEXT_BYTES_MAX);
        values->clipboard = (bk_name){.text = (const uint8_t *)clipboard, .size = size};
    }
    if (record->nodes[what].kind == JSON_STRING) {
        const uint32_t size = json_text(record, what, texts, TEXT_BYTES_MAX);
        TEST_CHECK(size < TEXT_BYTES_MAX);
        insert.text = (bk_name){.text = (const uint8_t *)texts, .size = size};
        return insert;
    }
    insert.edits = edits;
    uint32_t used = 0;
    items each = play_items_of(record, what);
    for (uint32_t item = play_items_next(record, &each); item != JSON_NONE;
        item = play_items_next(record, &each)) {
        TEST_CHECK(insert.edits_count < EDITS_MAX);
        const uint32_t size = json_text(
            record, play_at(record, item, 4), &texts[used], TEXT_BYTES_MAX - used);
        TEST_CHECK(used + size < TEXT_BYTES_MAX);
        bk_snippet_edit *edit = &edits[insert.edits_count];
        *edit = (bk_snippet_edit){.range = play_selection_read(record, editor, item),
            .text = {.text = (const uint8_t *)&texts[used], .size = size}};
        const uint32_t keeps = play_at(record, item, 5);
        if (!play_is_null(record, keeps)) {
            edit->blanks = play_flag_at(record, item, 5) ? BK_BLANKS_KEPT : BK_BLANKS_ADJUSTED;
        }
        insert.edits_count += 1;
        used += size;
    }
    return insert;
}

// A call of `SnippetController2`.
static void snippet_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    editor_slot *slot = play_editor_named(name);
    const uint32_t what = play_at(record, step, 2);
    // The tests end their model before their controller.
    if (slot == NULL || slot->model->document == NULL) return;
    if (json_is_text(record, what, "dispose")) {
        bk_snippets_end(&slot->editor);
        return;
    }
    // `cancel(true)` leaves the first selection also without a snippet, which its key does not do.
    if (json_is_text(record, what, "cancel") && play_flag_at(record, step, 3) &&
        !bk_snippets_state(&slot->editor).is_open) {
        (void)bk_editor_selections(&slot->editor, play_selections, CURSORS_MAX);
        (void)bk_editor_select(&slot->editor, play_selections, 1);
        return;
    }
    if (json_is_text(record, what, "cancel") && !play_flag_at(record, step, 3)) {
        bk_snippets_end(&slot->editor);
        return;
    }
    static const char *const names[] = {"next", "prev", "finish", "cancel"};
    static const bk_do_kind kinds[] = {
        BK_DO_SNIPPET_NEXT, BK_DO_SNIPPET_PREVIOUS, BK_DO_SNIPPET_FINISH, BK_DO_SNIPPET_LEAVE};
    bk_do command = {.kind = BK_DO_SNIPPET};
    bk_snippet_values values = {.has_time = false};
    bk_snippet_insert insert = {.values = &values};
    for (uint32_t index = 0; index < 4U; index += 1) {
        if (json_is_text(record, what, names[index])) command.kind = kinds[index];
    }
    if (command.kind == BK_DO_SNIPPET) {
        insert = insert_read(record, step, &slot->editor, &values);
        command.snippet = &insert;
    }
    play_do(&slot->editor, &command);
}

// A call of a `SnippetSession` without its controller, which would end it. The cursors are followed
// as after a command.
static void session_step(const json *record, uint32_t step) {
    const uint32_t what = play_at(record, step, 2);
    if (json_is_text(record, what, "dispose")) {
        char name[8];
        play_name_read(record, play_at(record, step, 1), name);
        editor_slot *ended = play_editor_named(name); // The editor may have gone first.
        if (ended != NULL) bk_snippet_session_end(&ended->editor);
        return;
    }
    bk_editor *editor = &play_editor_of(record, step)->editor;
    bk_editor_follow(editor);
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    bk_snippet_values values = {.has_time = false};
    bk_done done = {.result = BK_OK};
    bool is_in = true;
    if (json_is_text(record, what, "insert") || json_is_text(record, what, "merge")) {
        bk_snippet_insert insert = insert_read(record, step, editor, &values);
        insert.is_joined_to_last = true; // The undo stops are of the controller.
        insert.is_joined_to_next = true;
        if (json_is_text(record, what, "insert")) {
            bk_snippet_session_end(editor);
            done = bk_snippet_session_start(editor, &insert, &is_in);
        } else {
            done = bk_snippet_session_merge(editor, &insert, &is_in);
        }
    } else {
        done = bk_snippet_session_move(editor, json_is_text(record, what, "next"));
    }
    if (done.result != BK_OK || !is_in) play_fail("a session that could not go on");
    playing.last = done.result;
    play_editor_of(record, step)->shown = done.reveal;
    bk_editor_settle(editor);
}

// The choice of the active place: its options and its range, or null.
static void choice_check(const json *record, uint32_t node, const bk_editor *editor,
    uint32_t choice, bk_snippet_range range) {
    static char text[TEXT_BYTES_MAX];
    if (play_is_null(record, node) != (choice == BK_MARKER_NONE)) {
        play_fail("whether there is a choice");
        return;
    }
    if (choice == BK_MARKER_NONE) return;
    const bk_snippet_room *room = &editor->snippets.room;
    const uint32_t options = play_at(record, node, 0);
    bool is_same = room->markers[choice].count == record->nodes[options].count;
    uint32_t cell = room->markers[choice].first;
    items each = play_items_of(record, options);
    for (uint32_t item = play_items_next(record, &each); is_same && item != JSON_NONE;
        item = play_items_next(record, &each)) {
        const uint32_t size = json_text(record, item, text, TEXT_BYTES_MAX);
        const bk_name option = bk_slice_name(room, room->markers[room->cells[cell].marker].text);
        is_same = option.size == size && memcmp(option.text, text, size) == 0;
        cell = room->cells[cell].next;
    }
    if (!is_same) play_fail("the options of the choice");
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection expected = play_selection_read(record, editor, play_at(record, node, 1));
    if (bk_spot_byte(&reader, expected.anchor) != range.start ||
        bk_spot_byte(&reader, expected.place) != range.end) {
        play_fail("the range of the choice");
    }
}

// The context keys of the controller.
static void snippet_is_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    bk_editor_follow(&slot->editor);
    const bk_snippet_state state = bk_snippets_state(&slot->editor);
    // When both have none, what was put back is over.
    if (!state.is_open && !play_flag_at(record, step, 2)) playing.has_put_back = false;
    if (play_flag_at(record, step, 2) != state.is_open) play_fail("whether there is a snippet");
    if (play_flag_at(record, step, 3) != state.has_previous)
        play_fail("whether there is a place before");
    if (play_flag_at(record, step, 4) != state.has_next)
        play_fail("whether there is a place after");
    choice_check(record, play_at(record, step, 5), &slot->editor, state.choice, state.choice_range);
}

// What a session says of itself.
static void session_is_step(const json *record, uint32_t step) {
    editor_slot *slot = play_editor_of(record, step);
    const bk_snippets *snippets = &slot->editor.snippets;
    if (snippets->ones_count == 0) {
        play_fail("a session that is not here");
        return;
    }
    const bool has_places = bk_snippet_session_has_places(snippets);
    if (play_flag_at(record, step, 2) != has_places) play_fail("whether the snippet has places");
    if (play_flag_at(record, step, 3) != bk_snippet_session_is_first(snippets))
        play_fail("the first place");
    if (play_flag_at(record, step, 4) != bk_snippet_session_is_last(snippets))
        play_fail("the last place");
    if (play_flag_at(record, step, 5) != bk_snippet_session_is_within(&slot->editor)) {
        play_fail("whether the selections are in the places");
    }
    const uint32_t choice = bk_snippet_session_choice(snippets);
    bk_snippet_range range = {.start = 0, .end = 0};
    if (choice != BK_MARKER_NONE) {
        range = bk_snippet_stop_range(
            slot->editor.document, &snippets->stops[snippets->ones[0].active_from]);
    }
    choice_check(record, play_at(record, step, 6), &slot->editor, choice, range);
}

void play_find_act(const json *record, uint32_t step, uint32_t kind) {
    if (json_is_text(record, kind, "find")) {
        find_step(record, step);
    } else if (json_is_text(record, kind, "find_is")) {
        find_is_step(record, step);
    } else if (json_is_text(record, kind, "text_focus") || json_is_text(record, kind, "focus")) {
        focus_step(record, step, json_is_text(record, kind, "text_focus"));
    } else if (json_is_text(record, kind, "contribute")) {
        editor_slot *slot = play_editor_of(record, step);
        slot->is_find_loading = json_is_text(
            record, play_at(record, step, 2), "editor.contrib.findController");
    } else if (json_is_text(record, kind, "snippet")) {
        snippet_step(record, step);
    } else if (json_is_text(record, kind, "session")) {
        session_step(record, step);
    } else if (json_is_text(record, kind, "snippet_is")) {
        snippet_is_step(record, step);
    } else if (json_is_text(record, kind, "session_is")) {
        session_is_step(record, step);
    }
}
