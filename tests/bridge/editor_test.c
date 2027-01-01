// An editor of the bridge: commands to their end, cursors, folds, find, and what is left for later.
#include "bridge/bridge.h"
#include "help.h"
#include "test.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void commands_edit_and_undo(void) {
    blk_bridge_document *document = document_of("one\n", "c", BLK_BRIDGE_COUNTS_UNITS);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    TEST_CHECK(run(editor, BLK_DO_TYPE, "if (\xF0\x9F\x98\x80") == BLK_OK);
    text_is(document, "if (\xF0\x9F\x98\x80one\n");
    cursor_is(editor, 6);
    TEST_CHECK(run(editor, BLK_DO_BOTTOM, "") == BLK_OK);
    TEST_CHECK(run(editor, BLK_DO_TYPE, "{\n") == BLK_OK);
    text_is(document, "if (\xF0\x9F\x98\x80one\n{\n    \n}");
    while (run(editor, BLK_DO_UNDO, "") == BLK_OK) continue;
    text_is(document, "one\n");
    while (run(editor, BLK_DO_REDO, "") == BLK_OK) continue;
    // One place is inside of the letter.
    blk_selection selection = {.anchor = 4, .cursor = 5};
    TEST_CHECK(blk_bridge_editor_select(editor, &selection, 1) == BLK_INVALID);
    selection = (blk_selection){.anchor = 4, .cursor = 6};
    TEST_CHECK(blk_bridge_editor_select(editor, &selection, 1) == BLK_OK);
    blk_bridge_bytes parts = {.used = 0};
    TEST_CHECK(blk_bridge_editor_copied(editor, &parts) == BLK_OK);
    const blk_copied *copied = (const blk_copied *)(const void *)parts.items;
    TEST_CHECK(parts.used == sizeof(blk_copied) && copied->start == 4U && copied->end == 8U);
    blk_bridge_bytes_free(&parts);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void edits_take_the_cursors_along(void) {
    blk_bridge_document *document = document_of("one two", "c", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_selection end = {.anchor = 7, .cursor = 7};
    TEST_CHECK(blk_bridge_editor_select(editor, &end, 1) == BLK_OK);
    const blk_piece text = piece_of("\xC3\xB1\xC3\xB1");
    blk_edit edits[] = {{.start = 4, .end = 7, .text = text.text, .text_bytes = 4},
        {.start = 0, .end = 3, .text = text.text, .text_bytes = 2}};
    TEST_CHECK(blk_bridge_editor_edit(editor, edits, 2) == BLK_OK);
    text_is(document, "\xC3\xB1 \xC3\xB1\xC3\xB1");
    cursor_is(editor, 4);
    blk_range word = {.start = 0};
    TEST_CHECK(blk_bridge_editor_word(editor, 3, &word) == BLK_OK);
    TEST_CHECK(word.start == 2U && word.end == 4U);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static void the_size_of_a_tab_is_of_the_document(void) {
    blk_bridge_document *document = document_of("a:\n\tb\n", "makefile", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *first = editor_of(document);
    TEST_CHECK((blk_bridge_editor_settings(first).flags & BLK_SETTING_TABS) != 0);
    blk_bridge_editor *second = editor_of(document);
    blk_editor_settings settings = blk_bridge_editor_settings(second);
    settings.tab_size = 7;
    TEST_CHECK(blk_bridge_editor_settings_set(second, &settings) == BLK_OK);
    TEST_CHECK(blk_bridge_editor_settings(first).tab_size == 7U);
    blk_bridge_editor *third = editor_of(document);
    TEST_CHECK(blk_bridge_editor_settings(third).tab_size == 7U);
    TEST_CHECK(blk_bridge_editor_close(first) == BLK_OK);
    TEST_CHECK(blk_bridge_editor_close(third) == BLK_OK);
    TEST_CHECK(blk_bridge_editor_close(second) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void folds_open_and_close(void) {
    blk_bridge_document *document = document_of(
        "a {\n  b\n  c\n}\nd {\n  e\n}\n", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    const uint32_t lines[] = {0, 1};
    TEST_CHECK(blk_bridge_editor_fold(editor, BLK_FOLDS_DO_TOGGLE, &lines[0]) == BLK_OK);
    TEST_CHECK(blk_bridge_editor_fold_at(editor, 0) == BLK_BRIDGE_FOLD_CLOSED);
    TEST_CHECK(blk_bridge_editor_fold_at(editor, 4) == BLK_BRIDGE_FOLD_OPEN);
    TEST_CHECK(blk_bridge_editor_fold(editor, BLK_FOLDS_DO_TOGGLE, &lines[1]) == BLK_NOTHING_TO_DO);
    const blk_frame *frame = NULL;
    TEST_CHECK(blk_bridge_view_frame(view, &frame) == BLK_OK);
    TEST_CHECK(frame->rows_count == 6U);
    TEST_CHECK(blk_bridge_editor_fold(editor, BLK_FOLDS_DO_UNFOLD_ALL, NULL) == BLK_OK);
    TEST_CHECK(blk_bridge_editor_fold_at(editor, 0) == BLK_BRIDGE_FOLD_OPEN);
    TEST_CHECK(blk_bridge_editor_fold_at(editor, UINT32_MAX) == BLK_BRIDGE_FOLD_NONE);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static uint32_t matches_count(blk_bridge_editor *editor) {
    blk_bridge_bytes found = {.used = 0};
    TEST_CHECK(blk_bridge_find_matches(editor, &found) == BLK_OK);
    const uint32_t count = (uint32_t)(found.used / sizeof(blk_range));
    blk_bridge_bytes_free(&found);
    return count;
}

static void find_goes_and_replaces(void) {
    blk_bridge_document *document = document_of(
        "\xC3\xB1 one One\nbone\n", "c", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_bridge_find_do(editor, BLK_FINDING_NEXT, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_find_state(editor, &state) == BLK_NOTHING_TO_DO);
    const uint32_t loops = BLK_FINDING_LOOPING;
    TEST_CHECK(blk_bridge_find(editor, loops, piece_of("one"), piece_of("1")) == BLK_OK);
    TEST_CHECK(matches_count(editor) == 3U);
    TEST_CHECK(blk_bridge_find_do(editor, BLK_FINDING_NEXT, 0) == BLK_OK);
    TEST_CHECK(
        blk_bridge_find_state(editor, &state) == BLK_OK && state.count == 3U && state.at == 1U);
    // A view that opens later, and an edit in the middle, which nobody told it about.
    blk_bridge_view *view = view_of(editor);
    blk_edit edit = {.start = 0, .end = 5};
    TEST_CHECK(blk_bridge_document_edit(document, &edit, 1) == BLK_OK);
    TEST_CHECK(blk_bridge_find_state(editor, &state) == BLK_OK && state.count == 2U);
    TEST_CHECK(blk_bridge_find_do(editor, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    text_is(document, " 1\nb1\n");
    TEST_CHECK(run(editor, BLK_DO_UNDO, "") == BLK_OK);
    text_is(document, " One\nbone\n");
    TEST_CHECK(matches_count(editor) == 2U);
    TEST_CHECK(blk_bridge_find(editor, BLK_FINDING_REGEX, piece_of("(["), piece_of("")) == BLK_OK);
    TEST_CHECK(
        blk_bridge_find_state(editor, &state) == BLK_OK && state.pattern == BLK_PATTERN_WRONG);
    blk_bridge_find_end(editor);
    blk_bridge_find_end(editor);
    TEST_CHECK(blk_bridge_find_state(editor, &state) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_find(editor, 0, piece_of("bone"), piece_of("")) == BLK_OK);
    TEST_CHECK(matches_count(editor) == 1U);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

// Who has more to do does not wait for a search: some of it is done each time that there is nothing
// else.
static void find_does_not_wait(void) {
    static char text[400001];
    for (uint32_t at = 0; at < 400000U; at += 1) text[at] = "one \n"[at % 5U];
    blk_bridge_document *document = document_of(text, "plaintext", BLK_BRIDGE_COUNTS_UNITS);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_editor *other = editor_of(document);
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_bridge_find_now(editor, &state) == BLK_NOTHING_TO_DO);
    blk_range match = {.start = 0};
    TEST_CHECK(blk_bridge_find_match(editor, 0, &match) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_find_ask(editor, 0, piece_of("one"), piece_of("1")) == BLK_OK);
    TEST_CHECK(blk_bridge_find_now(editor, &state) == BLK_OK);
    TEST_CHECK((state.flags & BLK_FINDING_IS_BUSY) != 0);
    while (!blk_bridge_editor_rest(editor)) continue;
    TEST_CHECK(blk_bridge_find_now(editor, &state) == BLK_OK);
    TEST_CHECK((state.flags & BLK_FINDING_IS_BUSY) == 0);
    const uint32_t before = state.count;
    TEST_CHECK(before > 1000U);
    // What another editor writes, also while it is searching.
    TEST_CHECK(run(other, BLK_DO_TYPE, "\xF0\x9F\x98\x80 one one") == BLK_OK);
    TEST_CHECK(blk_bridge_find_now(editor, &state) == BLK_OK);
    TEST_CHECK((state.flags & BLK_FINDING_IS_BUSY) != 0);
    TEST_CHECK(!blk_bridge_editor_rest(editor));
    TEST_CHECK(run(other, BLK_DO_TYPE, " ") == BLK_OK);
    while (!blk_bridge_editor_rest(editor)) continue;
    TEST_CHECK(blk_bridge_find_match(editor, 0, &match) == BLK_OK);
    TEST_CHECK(match.start == 3U && match.end == 6U);
    TEST_CHECK(blk_bridge_find_match(editor, 1, &match) == BLK_OK && match.start == 7U);
    TEST_CHECK(blk_bridge_find_match(editor, UINT32_MAX, &match) == BLK_NOTHING_TO_DO);
    // A command waits for the search that there is.
    TEST_CHECK(run(other, BLK_DO_TYPE, "one ") == BLK_OK);
    TEST_CHECK(blk_bridge_find_ask(editor, 0, piece_of("e o"), piece_of("")) == BLK_OK);
    TEST_CHECK(blk_bridge_find_do(editor, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    TEST_CHECK(blk_bridge_find_now(editor, &state) == BLK_OK && state.count == 0);
    const blk_bridge_text now = blk_bridge_document_text(document);
    blk_range line = {.start = 0};
    TEST_CHECK(blk_bridge_text_line(&now, 0, &line) == BLK_OK && line.end == 10U);
    TEST_CHECK(blk_bridge_editor_close(other) == BLK_OK);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

// It lacks room for all of it, and asks for more by itself.
static void replacing_all_grows(void) {
    enum { MATCHES = 4000U };
    static char text[2U * MATCHES + 1U];
    static char more[1001];
    for (uint32_t at = 0; at < MATCHES; at += 1) {
        text[2UL * at] = 'x';
        text[2UL * at + 1U] = '\n';
    }
    for (uint32_t at = 0; at < 1000U; at += 1) more[at] = 'y';
    blk_bridge_document *document = document_of(text, "plaintext", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    TEST_CHECK(blk_bridge_find(editor, 0, piece_of("x"), piece_of(more)) == BLK_OK);
    TEST_CHECK(blk_bridge_find_do(editor, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    const blk_bridge_text now = blk_bridge_document_text(document);
    TEST_CHECK(blk_text_end(now.text).byte == (uint64_t)MATCHES * 1001U);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void what_is_left_ends(void) {
    enum { LINES = 5000U };
    static char text[8U * LINES + 1U];
    for (uint32_t at = 0; at < 8U * LINES; at += 1) text[at] = "int a;\n\n"[at % 8U];
    blk_bridge_document *document = document_of(text, "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    uint32_t turns = 0;
    while (!blk_bridge_editor_rest(editor)) turns += 1;
    TEST_CHECK(turns > 2U && turns < 1000U);
    TEST_CHECK(blk_bridge_editor_rest(editor));
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static bool never_measures(void *context, blk_letter_width *letters, uint32_t count) {
    (void)context;
    (void)letters;
    (void)count;
    return false;
}

// A letter that the app cannot measure does not leave the lines after it without colours.
static void what_is_left_ends_without_widths(void) {
    enum { LINES = 5000U };
    static char text[7U * LINES + 1U];
    for (uint32_t at = 0; at < 7U * LINES; at += 1) text[at] = "int a;\n"[at % 7U];
    blk_bridge_document *document = document_of(text, "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_view_settings look = blk_bridge_look(20, 8.0);
    look.width = 400;
    look.height = 100;
    blk_bridge_look_wrap(&look, 0);
    const blk_bridge_view_options options = {.settings = &look, .measure = never_measures};
    blk_bridge_view *view = NULL;
    TEST_CHECK(blk_bridge_view_open(editor, &options, &view) == BLK_OK);
    uint32_t turns = 0;
    while (!blk_bridge_editor_rest(editor)) turns += 1;
    TEST_CHECK(turns >= LINES / 1000U - 1U && turns < 1000U);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

// More cursors than the usual ones, with settings that somebody filled by hand.
static void all_the_cursors_of_the_document(void) {
    enum { CURSORS = 12000U };
    static char text[CURSORS + 1U];
    static blk_selection cursors[CURSORS];
    memset(text, 'a', CURSORS);
    for (uint32_t at = 0; at < CURSORS; at += 1) {
        cursors[at] = (blk_selection){.anchor = at, .cursor = at};
    }
    const blk_bridge_document_options options = {.text = piece_of(text),
        .language = BLK_LANGUAGE_UNKNOWN,
        .counts = BLK_BRIDGE_COUNTS_BYTES,
        .cursors_max = CURSORS};
    blk_bridge_document *document = NULL;
    TEST_CHECK(blk_bridge_document_open(&options, &document) == BLK_OK);
    enter(document);
    const blk_editor_settings settings = {.size = sizeof(settings)};
    blk_bridge_editor *editor = NULL;
    TEST_CHECK(blk_bridge_editor_open(document, &settings, &editor) == BLK_OK);
    TEST_CHECK(blk_bridge_editor_select(editor, cursors, CURSORS) == BLK_OK);
    TEST_CHECK(blk_editor_selections(blk_bridge_editor_raw(editor), NULL, 0) == CURSORS);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static void nothing_and_too_much(void) {
    const blk_bridge_document_options options = {.text = piece_of("a\nb\nc"),
        .language = BLK_LANGUAGE_UNKNOWN,
        .counts = BLK_BRIDGE_COUNTS_BYTES,
        .cursors_max = 2};
    blk_bridge_document *document = NULL;
    TEST_CHECK(blk_bridge_document_open(&options, &document) == BLK_OK);
    enter(document);
    blk_bridge_editor *editor = editor_of(document);
    blk_selection three[] = {{0, 0}, {2, 2}, {4, 4}};
    TEST_CHECK(blk_bridge_editor_select(editor, three, 3) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_bridge_editor_select(editor, three, 2) == BLK_OK);
    const uint64_t version = blk_bridge_document_info(document).version;
    TEST_CHECK(blk_bridge_editor_edit(editor, NULL, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_document_edit(document, NULL, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_document_info(document).version == version);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(commands_edit_and_undo),
        TEST_CASE(edits_take_the_cursors_along), TEST_CASE(the_size_of_a_tab_is_of_the_document),
        TEST_CASE(folds_open_and_close), TEST_CASE(find_goes_and_replaces),
        TEST_CASE(find_does_not_wait), TEST_CASE(replacing_all_grows), TEST_CASE(what_is_left_ends),
        TEST_CASE(what_is_left_ends_without_widths), TEST_CASE(all_the_cursors_of_the_document),
        TEST_CASE(nothing_and_too_much)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
