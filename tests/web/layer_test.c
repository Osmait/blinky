// The layer of the web module in this computer, with a page that only measures letters.
#include "web/web.h"

#include "test.h"
#include "web/check.h"
#include "web/heap.h"
#include "web/module.h"

#include <blinky.h>

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES (512U << 20U)

static alignas(WEB_HEAP_UNIT) uint8_t memory[MEMORY_BYTES];
static uint64_t memory_used;
static uint64_t memory_max = MEMORY_BYTES; // What the page has.
static uint32_t letters_measured;

void web_fail(const char *condition, const char *file, uint32_t line) {
    test_fail(condition, file, line);
}

void *web_memory_base(void) {
    return memory;
}

bool web_memory_grow(void *context, uint64_t bytes) {
    (void)context;
    if (bytes > memory_max - memory_used) return false;
    memory_used += bytes;
    return true;
}

// 8 pixels for a letter of ASCII, and 16 for the others.
void web_measure(const web_editor *editor, blk_letter_width *letters, uint32_t count) {
    TEST_CHECK(editor != NULL);
    letters_measured += count;
    for (uint32_t index = 0; index < count; index += 1) {
        letters[index].width = letters[index].text_bytes == 1U ? 8U : 16U;
    }
}

// What the layer left in a number, which is whole.
static int64_t number(uint32_t index) {
    return (int64_t)web_numbers()[index];
}

static uint32_t language(const char *name) {
    return web_language((const uint8_t *)name, (uint32_t)strlen(name));
}

static web_document *document_of(const char *text, const char *name, double room) {
    double *numbers = web_numbers();
    for (uint32_t index = 0; index < WEB_NUMBERS; index += 1) numbers[index] = 0;
    numbers[0] = room;
    numbers[1] = 100;
    web_document *self = web_document_open(
        (const uint8_t *)text, (uint32_t)strlen(text), language(name));
    TEST_CHECK(self != NULL && number(0) == BLK_OK && number(1) == 0);
    return self;
}

// 40 columns and 10 rows.
static web_editor *editor_of(web_document *document) {
    web_editor *self = web_editor_open(document, 1);
    TEST_CHECK(self != NULL && number(0) == BLK_OK);
    blk_view_settings *look = web_editor_look(self);
    look->flags |= BLK_VIEW_MEASURES_LETTERS;
    look->width = 320;
    look->height = 100;
    look->row_height = 10;
    look->units = 1;
    look->narrow = 8;
    look->wide = 16;
    look->control = 8;
    TEST_CHECK(web_editor_look_set(self, 1) == BLK_OK);
    return self;
}

static blk_result run(web_editor *self, uint32_t kind, uint32_t flags, const char *text) {
    blk_editor_command *command = web_editor_command(self);
    command->kind = kind;
    command->flags = flags;
    command->text = (const uint8_t *)text;
    command->text_bytes = strlen(text);
    return web_editor_run(self);
}

static void text_is(web_document *self, const char *expected) {
    const uint32_t bytes = web_text_read(web_document_text(self), 0, WEB_BUFFER_BYTES);
    TEST_CHECK(bytes == strlen(expected));
    TEST_CHECK(memcmp(web_buffer(), expected, bytes) == 0);
}

static void all_is_done(web_editor *self) {
    for (uint32_t turn = 0; turn < 100000U; turn += 1) {
        if (web_editor_rest(self, 1000) == 1U) return;
    }
    TEST_CHECK(false);
}

static void commands_edit_and_undo(void) {
    web_document *document = document_of("one\n", "c", 0);
    web_editor *self = editor_of(document);
    TEST_CHECK(run(self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "if (") == BLK_OK);
    text_is(document, "if (one\n");
    TEST_CHECK(run(self, BLK_DO_BOTTOM, 0, "") == BLK_OK);
    TEST_CHECK(run(self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "{\n\xC3\xB1") == BLK_OK);
    text_is(document, "if (one\n{\n    \xC3\xB1\n}");
    blk_selection selections[2];
    TEST_CHECK(web_editor_selections(self, selections, 2) == 1U);
    TEST_CHECK(selections[0].cursor == 16U);
    TEST_CHECK(web_document_info(document)->can_undo == 1U);
    while (run(self, BLK_DO_UNDO, 0, "") == BLK_OK) continue;
    text_is(document, "one\n");
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void the_cursors_that_are_asked_for_are_there(void) {
    static char text[24001];
    static blk_selection cursors[12000];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = at % 2U == 0 ? 'a' : '\n';
    for (uint32_t at = 0; at < 12000U; at += 1) {
        cursors[at] = (blk_selection){.anchor = at * UINT64_C(2), .cursor = at * UINT64_C(2)};
    }
    double *numbers = web_numbers();
    numbers[0] = numbers[2] = numbers[3] = 0;
    numbers[1] = 12000;
    web_document *document = web_document_open(
        (const uint8_t *)text, (uint32_t)strlen(text), BLK_LANGUAGE_UNKNOWN);
    TEST_CHECK(document != NULL && number(0) == BLK_OK);
    web_editor *self = editor_of(document);
    TEST_CHECK(web_editor_select(self, cursors, 12000) == BLK_OK);
    TEST_CHECK(web_editor_answer(self)->cursors_left_out == 0);
    TEST_CHECK(web_editor_selections(self, NULL, 0) == 12000U);
    // And fewer, if the page says it later.
    web_editor_settings(self)->cursors_limit = 100;
    TEST_CHECK(web_editor_settings_set(self) == BLK_OK);
    TEST_CHECK(web_editor_select(self, cursors, 12000) == BLK_OK);
    TEST_CHECK(web_editor_selections(self, NULL, 0) == 100U);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// What Enter writes in a file of a language after a line of `text`, which ends with a bracket.
static bool starts_with_tabs(const char *text, const char *name) {
    web_document *document = document_of(text, name, 0);
    web_editor *self = editor_of(document);
    const bool has_tabs = (web_editor_settings(self)->flags & BLK_SETTING_TABS) != 0;
    TEST_CHECK(run(self, BLK_DO_TAB, 0, "") == BLK_OK);
    TEST_CHECK(web_text_read(web_document_text(document), 0, 1) == 1U);
    TEST_CHECK((web_buffer()[0] == '\t') == has_tabs);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
    return has_tabs;
}

static void a_new_makefile_has_tabs(void) {
    TEST_CHECK(starts_with_tabs("", "makefile") && starts_with_tabs("package main\n", "go"));
    TEST_CHECK(!starts_with_tabs("", "c") && !starts_with_tabs("", "cmake"));
    // The text says more than its language.
    TEST_CHECK(!starts_with_tabs("a {\n  b\n  c\n  d\n}\n", "go"));
    TEST_CHECK(starts_with_tabs("a {\n\tb\n\tc\n\td\n}\n", "c"));
    const char *path = "rules.mk";
    const uint32_t found = web_language_of_file(
        (const uint8_t *)path, (uint32_t)strlen(path), (const uint8_t *)"", 0);
    TEST_CHECK(found == language("makefile"));
}

static void a_text_longer_than_its_room_fits(void) {
    // Lines so short that the usual room of the colours is not enough.
    static char more[40001];
    for (uint32_t at = 0; at + 1U < sizeof(more); at += 1) more[at] = at % 2U == 0 ? 'a' : '\n';
    web_document *document = document_of("int one;\n", "c", 1000);
    web_editor *self = editor_of(document);
    for (uint32_t turn = 0; turn < 3U; turn += 1) {
        TEST_CHECK(run(self, BLK_DO_PASTE, 0, more) == BLK_OK);
    }
    all_is_done(self);
    // The colours have room for the lines that there are now.
    blk_document_colours_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_colours_info_get(document->colours, &info) == BLK_OK);
    TEST_CHECK(info.is_full == 0 && info.lines_known == 60002U);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// Rests until all is done, and then a hundred times more: how much the document grew in these.
static uint64_t room_after_the_end(web_editor *self) {
    all_is_done(self);
    const web_document *owner = self->owner;
    const uint64_t room = owner->room_bytes;
    const uint64_t used = memory_used;
    for (uint32_t turn = 0; turn < 100U; turn += 1) {
        TEST_CHECK(web_editor_rest(self, 1000) == 1U);
    }
    return (owner->room_bytes - room) + (memory_used - used);
}

// Each rest asks for more room while the brackets have none, and it has to end: with all of them
// there, or without memory for more.
static void a_text_of_brackets_stops_growing(void) {
    static char text[(1U << 19U) + 1U];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = "()()()()\n"[at % 9U];
    // Before any other test, as what one releases is used again.
    for (uint32_t is_whole = 0; is_whole < 2U; is_whole += 1) {
        web_document *document = document_of(text, "c", 1000);
        web_editor *self = editor_of(document);
        if (is_whole == 0) memory_max = memory_used;
        TEST_CHECK(room_after_the_end(self) == 0);
        blk_document_brackets_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_document_brackets_info_get(document->brackets, &info) == BLK_OK);
        TEST_CHECK((info.is_full == 0) == (is_whole != 0));
        // And it can be written in.
        TEST_CHECK(run(self, BLK_DO_TYPE, 0, "x") == BLK_OK);
        TEST_CHECK(room_after_the_end(self) == 0);
        web_editor_close(self);
        TEST_CHECK(web_document_close(document) == BLK_OK);
        memory_max = MEMORY_BYTES;
    }
}

// A command that writes all of the text again, which is longer than what an editor writes by itself
// if nobody says another limit.
static void a_command_writes_a_whole_text(void) {
    static char text[1200001];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = at % 60U == 59U ? '\n' : 'x';
    web_document *document = document_of(text, "plaintext", 1000);
    web_editor *self = editor_of(document);
    TEST_CHECK(run(self, BLK_DO_SELECT_ALL, 0, "") == BLK_OK);
    TEST_CHECK(run(self, BLK_DO_CASE, 0, "") == BLK_OK);
    TEST_CHECK(run(self, BLK_DO_UNDO, 0, "") == BLK_OK);
    TEST_CHECK(run(self, BLK_DO_INDENT, 0, "") == BLK_OK);
    web_text_end(web_document_text(document));
    TEST_CHECK(number(0) == 1200000 + 4 * 20000);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void a_frame_has_what_is_seen(void) {
    web_document *document = document_of("int a;\n\xE6\x96\x87 b\n", "c", 0);
    web_editor *self = editor_of(document);
    letters_measured = 0;
    const blk_frame *frame = web_editor_frame(self);
    TEST_CHECK(frame != NULL && frame->rows_count == 3U && letters_measured > 0);
    const blk_row_piece *first = &frame->pieces[frame->rows[0].pieces];
    const uint8_t *type = web_editor_type(self, first->token);
    TEST_CHECK(number(0) >= 7 && memcmp(type, "keyword", 7) == 0);
    TEST_CHECK(frame->rows[1].width == 32U);
    blk_row_letter letters[3];
    TEST_CHECK(web_editor_letters(self, frame->rows[1].row, 0, letters, 3) == 3U);
    TEST_CHECK(letters[1].left == 16U && letters[2].left == 24U);
    const blk_view_hit *hit = web_editor_hit(self, 17, 15);
    TEST_CHECK(hit != NULL && hit->line == 1U && hit->place == 10U);
    const blk_view_box *box = web_editor_box(self, 11, 0);
    TEST_CHECK(box != NULL && box->left == 24U && box->top == 10U);
    TEST_CHECK(web_editor_box(self, 8, 0) == NULL); // Inside of a letter.
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// Three letters of Hebrew between two of ASCII: `a`, a blank, them, a blank and `b`.
static void a_row_in_two_directions_has_runs(void) {
    web_document *document = document_of("a \xD7\x90\xD7\x91\xD7\x92 b\n", "plaintext", 0);
    web_editor *self = editor_of(document);
    const blk_frame *frame = web_editor_frame(self);
    TEST_CHECK(frame != NULL && (frame->rows[0].flags & BLK_FRAME_ROW_IS_ORDERED) != 0);
    blk_row_run runs[4];
    TEST_CHECK(web_editor_runs(self, 0, 0, runs, 4) == 3U);
    TEST_CHECK(runs[1].range.start == 2U && runs[1].range.end == 8U && runs[1].level == 1U);
    TEST_CHECK(runs[1].left == 16U && runs[1].right == 64U);
    TEST_CHECK(web_editor_runs(self, 0, 1, runs, 1) == 3U && runs[0].level == 1U);
    // From the first letter to the second one of Hebrew.
    blk_row_box boxes[2];
    TEST_CHECK(web_editor_boxes(self, 0, 0, 4, boxes, 2) == 2U);
    TEST_CHECK(boxes[0].left == 0 && boxes[0].right == 16U);
    TEST_CHECK(boxes[1].left == 48U && boxes[1].right == 64U);
    TEST_CHECK(web_editor_runs(self, 9, 0, runs, 4) == 0);
    web_editor_close(self);

    // The page did not ask for it, so all the letters go to the right.
    self = web_editor_open(document, 0);
    TEST_CHECK(self != NULL);
    frame = web_editor_frame(self);
    TEST_CHECK(frame != NULL && (frame->rows[0].flags & BLK_FRAME_ROW_IS_ORDERED) == 0);
    web_editor_look(self)->direction = BLK_DIRECTION_FROM_RIGHT;
    TEST_CHECK(web_editor_look_set(self, 0) == BLK_INVALID);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// A letter that nobody saw has no width, and the last lines are far from the screen.
static void rest_measures_what_nobody_saw(void) {
    static char text[10003];
    for (uint32_t at = 0; at < 10000U; at += 1) text[at] = at % 2U == 0 ? 'a' : '\n';
    memcpy(&text[10000], "\xC3\xB1", 3);
    web_document *document = document_of(text, "plaintext", 0);
    web_editor *self = editor_of(document);
    web_editor_look(self)->wrap = BLK_WRAP_ON;
    TEST_CHECK(web_editor_look_set(self, 0) == BLK_OK);
    TEST_CHECK(web_editor_frame(self) != NULL);
    letters_measured = 0;
    all_is_done(self);
    TEST_CHECK(letters_measured == 1U);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void folds_survive_more_room(void) {
    static char lines[20000];
    for (uint32_t at = 0; at + 1U < sizeof(lines); at += 1) lines[at] = '\n';
    web_document *document = document_of("a {\n  b\n  c\n}\n", "c", 2000);
    web_editor *self = editor_of(document);
    TEST_CHECK(web_editor_fold(self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    TEST_CHECK(web_editor_fold_of(self, 0) == 2U && web_editor_fold_of(self, 1) == 0U);
    TEST_CHECK(run(self, BLK_DO_BOTTOM, 0, "") == BLK_OK);
    TEST_CHECK(run(self, BLK_DO_PASTE, 0, lines) == BLK_OK);
    all_is_done(self);
    // Lines of one byte, which are more than the usual ones of any room.
    blk_document_colours_info colours = {.size = sizeof(colours)};
    TEST_CHECK(blk_document_colours_info_get(document->colours, &colours) == BLK_OK);
    TEST_CHECK(colours.is_full == 0 && colours.lines_known == 20004U);
    blk_document_indents_info indents = {.size = sizeof(indents)};
    TEST_CHECK(blk_document_indents_info_get(document->indents, &indents) == BLK_OK);
    TEST_CHECK(indents.is_full == 0 && indents.lines_known == 20004U);
    TEST_CHECK(web_editor_fold_of(self, 0) == 2U);
    TEST_CHECK(web_editor_fold_press(self, 0, 0) == BLK_OK);
    TEST_CHECK(web_editor_fold_of(self, 0) == 1U);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void a_fold_without_its_lines_has_no_arrow(void) {
    web_document *document = document_of("a {\n  b\n  c\n}\n", "c", 0);
    web_editor *self = editor_of(document);
    all_is_done(self);
    TEST_CHECK(web_editor_fold_of(self, 0) == 1U);
    const blk_selection lines = {.anchor = 1, .cursor = 12};
    TEST_CHECK(web_editor_select(self, &lines, 1) == BLK_OK);
    TEST_CHECK(run(self, BLK_DO_DELETE_LEFT, 0, "") == BLK_OK);
    // The step of the folds did not come yet.
    TEST_CHECK(web_editor_fold_of(self, 0) == 0);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static blk_result find(web_editor *self, const char *text, const char *instead) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_LOOPING,
        .text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)},
        .replacement = {.text = (const uint8_t *)instead, .text_bytes = strlen(instead)}};
    return web_find_change(self, &asked);
}

static void find_replaces_all_without_room(void) {
    static char text[40001];
    static char instead[61];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = at % 2U == 0 ? 'x' : '\n';
    memset(instead, 'y', sizeof(instead) - 1U);
    web_document *document = document_of(text, "c", 1000);
    web_editor *self = editor_of(document);
    TEST_CHECK(web_find_state(self) == NULL && web_find_do(self, 1, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(web_find_open(self) == BLK_OK);
    TEST_CHECK(web_find_open(self) == BLK_NOTHING_TO_DO);
    TEST_CHECK(find(self, "X", instead) == BLK_OK);
    all_is_done(self);
    TEST_CHECK(web_find_state(self)->count == 19999U);
    // 1.2 MB in place of 40 KB, which is more than one step writes: the document asks for the room
    // by itself, some times.
    TEST_CHECK(web_find_do(self, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    all_is_done(self);
    TEST_CHECK(web_find_state(self)->result == BLK_OK);
    web_text_end(web_document_text(document));
    TEST_CHECK(number(0) == INT64_C(20000) * 61);
    // What is written later is searched too.
    TEST_CHECK(run(self, BLK_DO_TYPE, 0, "x") == BLK_OK);
    all_is_done(self);
    TEST_CHECK(web_find_state(self)->count == 1U);
    web_find_close(self);
    TEST_CHECK(web_find_state(self) == NULL);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

/// The page has a snapshot of a longer text, and what replacing all lacks is the memory of it.
static void find_replaces_all_while_a_snapshot_has_the_memory(void) {
    static char held[1500001];
    memset(held, 'h', sizeof(held) - 1U);
    const blk_edit longer = {.text = (const uint8_t *)held, .text_bytes = sizeof(held) - 1U};
    const blk_edit mark = {.text = (const uint8_t *)"#", .text_bytes = 1};
    web_document *document = document_of("x\nx\nx\nx\nx\nx\nx\nx\n", "c", 1000);
    web_editor *self = editor_of(document);
    TEST_CHECK(web_document_edit(document, &longer, 1) == BLK_OK);
    blk_snapshot *snapshot = web_snapshot_take(document);
    TEST_CHECK(snapshot != NULL);
    TEST_CHECK(blk_document_undo(document->document, NULL) == BLK_OK);
    TEST_CHECK(web_document_edit(document, &mark, 1) == BLK_OK);
    held[1000] = 0;
    TEST_CHECK(web_find_open(self) == BLK_OK && find(self, "x", held) == BLK_OK);
    // The rest of the room goes away, by the way that asks for no more.
    const blk_edit piece = {.text = longer.text, .text_bytes = 1000};
    const blk_command fill = {.size = sizeof(fill), .edits = &piece, .count = 1};
    uint32_t filled = 0;
    while (blk_document_edit(document->document, &fill, NULL) == BLK_OK) filled += 1;
    TEST_CHECK(filled > 0);
    all_is_done(self);
    TEST_CHECK(web_find_do(self, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    all_is_done(self);
    TEST_CHECK(web_find_state(self)->result == BLK_OK);
    TEST_CHECK(web_find_state(self)->count == 0);
    web_find_close(self);
    web_editor_close(self);
    web_snapshot_release(document, snapshot);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// 4,000 lines with `x`, and 60 letters for each one: the document has no room for them.
static web_editor *editor_with_x(void) {
    static char text[8001];
    static char instead[61];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = at % 2U == 0 ? 'x' : '\n';
    memset(instead, 'y', sizeof(instead) - 1U);
    web_editor *self = editor_of(document_of(text, "c", 1000));
    TEST_CHECK(web_find_open(self) == BLK_OK && find(self, "x", instead) == BLK_OK);
    all_is_done(self);
    TEST_CHECK(web_find_do(self, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    return self;
}

static void editor_with_y(web_editor *self, uint32_t letters_more) {
    web_document *document = self->owner;
    all_is_done(self);
    TEST_CHECK(web_find_state(self)->result == BLK_OK && web_find_state(self)->count == 0);
    web_text_end(web_document_text(document));
    TEST_CHECK(number(0) == INT64_C(4000) * 61 + letters_more);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void a_refused_command_changes_nothing(void) {
    web_editor *self = editor_with_x();
    TEST_CHECK(web_find_do(self, BLK_FINDING_NEXT, 0) == BLK_BUSY);
    editor_with_y(self, 0);
    // Also while it waits for more room.
    self = editor_with_x();
    for (uint32_t turn = 0; web_editor_rest(self, 1000) == 0; turn += 1) {
        TEST_CHECK(turn < 100000U);
        const blk_result result = web_find_do(self, BLK_FINDING_NEXT, 0);
        TEST_CHECK(result == BLK_BUSY || (web_find_state(self)->flags & BLK_FINDING_IS_BUSY) == 0);
    }
    editor_with_y(self, 0);
}

// The text is free for a moment while the document gets more room, and what is typed then is kept.
static void typing_does_not_stop_a_replacement(void) {
    web_editor *self = editor_with_x();
    uint32_t typed = 0;
    for (uint32_t turn = 0; typed == 0 && turn < 100000U; turn += 1) {
        (void)web_editor_rest(self, 1000);
        const blk_result result = run(self, BLK_DO_TYPE, 0, "z");
        TEST_CHECK(result == BLK_OK || result == BLK_BUSY);
        if (result == BLK_OK) typed += 1U;
    }
    TEST_CHECK(typed == 1U);
    editor_with_y(self, typed);
}

static void two_editors_share_a_document(void) {
    web_document *document = document_of("one two\n", "c", 0);
    web_editor *first = editor_of(document);
    web_editor *second = editor_of(document);
    TEST_CHECK(run(second, BLK_DO_BOTTOM, 0, "") == BLK_OK);
    TEST_CHECK(run(first, BLK_DO_TYPE, 0, "zero ") == BLK_OK);
    blk_selection cursor = {.cursor = 0};
    TEST_CHECK(web_editor_selections(second, &cursor, 1) == 1U && cursor.cursor == 13U);
    const blk_edit edit = {.start = 0, .end = 5};
    TEST_CHECK(web_document_edit(document, &edit, 1) == BLK_OK);
    TEST_CHECK(web_document_changes(document, 0) == 1U);
    text_is(document, "one two\n");
    TEST_CHECK(web_document_language_set(document, language("json")) == BLK_OK);
    TEST_CHECK(web_document_close(document) == BLK_BUSY);
    web_editor_close(first);
    TEST_CHECK(run(second, BLK_DO_SELECT_ALL, 0, "") == BLK_OK);
    web_editor_close(second);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// How wide a tab is belongs to the document, as in Monaco: its guides and its folds have only one.
static void a_tab_is_as_wide_in_all_the_editors(void) {
    web_document *document = document_of("a\n  b\n", "c", 0);
    web_editor *first = editor_of(document);
    TEST_CHECK(web_editor_settings(first)->tab_size == 2U);
    web_editor *second = editor_of(document);
    web_editor_settings(second)->tab_size = 7;
    TEST_CHECK(web_editor_settings_set(second) == BLK_OK);
    TEST_CHECK(web_editor_settings(first)->tab_size == 7U);
    // One that is refused changes nobody.
    web_editor_settings(second)->tab_size = 1000;
    TEST_CHECK(web_editor_settings_set(second) == BLK_INVALID);
    TEST_CHECK(web_editor_settings(first)->tab_size == 7U);
    web_editor_settings(second)->tab_size = 0;
    TEST_CHECK(web_editor_settings_set(second) == BLK_OK);
    TEST_CHECK(web_editor_settings(first)->tab_size == 4U);
    // The rest is of each one.
    blk_editor_settings *asked = web_editor_settings(second);
    asked->tab_size = 7;
    asked->flags |= BLK_SETTING_READ_ONLY;
    TEST_CHECK(web_editor_settings_set(second) == BLK_OK);
    TEST_CHECK((web_editor_settings(first)->flags & BLK_SETTING_READ_ONLY) == 0);
    web_editor_close(first);
    web_editor_close(second);
    // Also for one that opens later, and nobody guesses it again.
    web_editor *third = editor_of(document);
    TEST_CHECK(web_editor_settings(third)->tab_size == 7U);
    TEST_CHECK(run(third, BLK_DO_TYPE, 0, "\t") == BLK_OK);
    web_editor_close(third);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// The box of an editor is told what anybody else writes: the page, or the box of another one.
static void find_sees_what_others_write(void) {
    web_document *document = document_of("one two\n", "c", 0);
    web_editor *first = editor_of(document);
    web_editor *second = editor_of(document);
    TEST_CHECK(web_find_open(first) == BLK_OK && find(first, "one", "") == BLK_OK);
    all_is_done(first);
    TEST_CHECK(web_find_state(first)->count == 1U);
    const char *more = "one one one\n";
    const blk_edit edit = {
        .start = 8, .end = 8, .text = (const uint8_t *)more, .text_bytes = strlen(more)};
    TEST_CHECK(web_document_edit(document, &edit, 1) == BLK_OK);
    all_is_done(first);
    TEST_CHECK(web_find_state(first)->count == 4U);
    // All of them, which goes on in the steps.
    TEST_CHECK(web_find_open(second) == BLK_OK && find(second, "two", "one") == BLK_OK);
    all_is_done(second);
    TEST_CHECK(web_find_do(second, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    all_is_done(second);
    all_is_done(first);
    TEST_CHECK(web_find_state(first)->count == 5U);
    // And one, the first time to go to it.
    TEST_CHECK(find(second, "one", "two") == BLK_OK);
    all_is_done(second);
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        TEST_CHECK(web_find_do(second, BLK_FINDING_REPLACE, 0) == BLK_OK);
        all_is_done(second);
    }
    all_is_done(first);
    TEST_CHECK(web_find_state(first)->count == 4U && web_find_state(second)->count == 4U);
    web_editor_close(first);
    web_editor_close(second);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void a_snapshot_stays(void) {
    web_document *document = document_of("a\xC3\xB1o\r\nb", "c", 0);
    blk_snapshot *snapshot = web_snapshot_take(document);
    const blk_edit edit = {.start = 0, .end = 4};
    TEST_CHECK(web_document_edit(document, &edit, 1) == BLK_OK);
    TEST_CHECK(web_document_close(document) == BLK_BUSY);
    const blk_text *text = web_snapshot_text(snapshot);
    TEST_CHECK(web_text_read(text, 0, 2) == 1U); // It does not cut a letter.
    TEST_CHECK(web_text_save(text, BLK_NEWLINE_CRLF, BLK_SAVE_MARK, 1) == 10U);
    TEST_CHECK(web_text_save(text, BLK_NEWLINE_CRLF, BLK_SAVE_MARK, 0) == 0);
    TEST_CHECK(web_text_line(text, 1) == BLK_OK && number(0) == 5);
    TEST_CHECK(web_text_line(text, 2) == BLK_INVALID);
    const double after_two = web_text_place(text, 0, 2);
    TEST_CHECK((int64_t)after_two == 3);
    TEST_CHECK(web_text_position(text, 3) == BLK_OK && number(1) == 2);
    TEST_CHECK(web_text_position(text, -1) == BLK_INVALID);
    web_snapshot_release(document, snapshot);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// A page that formats gives all of the text again, and what a person typed before is not forgotten.
static void edits_of_the_page_keep_undo(void) {
    static char text[260001];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = at % 60U == 59U ? '\n' : 'x';
    web_document *document = document_of(text, "plaintext", 0);
    web_editor *self = editor_of(document);
    TEST_CHECK(run(self, BLK_DO_TYPE, 0, "MINE") == BLK_OK);
    for (uint32_t turn = 0; turn < 30U; turn += 1) {
        web_text_end(web_document_text(document));
        const blk_edit all = {.start = 0,
            .end = (uint64_t)number(0),
            .text = (const uint8_t *)text,
            .text_bytes = strlen(text)};
        TEST_CHECK(web_document_edit(document, &all, 1) == BLK_OK);
    }
    uint32_t undone = 0;
    while (run(self, BLK_DO_UNDO, 0, "") == BLK_OK) undone += 1U;
    TEST_CHECK(undone == 31U);
    TEST_CHECK(web_text_read(web_document_text(document), 0, 5) == 5U);
    TEST_CHECK(memcmp(web_buffer(), "xxxxx", 5) == 0);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

// With no more room to have, the oldest undo goes away and the edit still fits.
static void an_edit_forgets_when_it_has_to(void) {
    static char text[8000001];
    memset(text, 'x', sizeof(text) - 1U);
    web_document *document = document_of("", "plaintext", 0);
    for (uint32_t turn = 0; turn < 24U; turn += 1) {
        web_text_end(web_document_text(document));
        const blk_edit all = {.start = 0,
            .end = (uint64_t)number(0),
            .text = (const uint8_t *)text,
            .text_bytes = strlen(text)};
        TEST_CHECK(web_document_edit(document, &all, 1) == BLK_OK);
    }
    // It does not grow for ever: 192 MB were given.
    TEST_CHECK(web_document_info(document)->reserved_bytes < 160000000U);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void a_mark_follows_the_text(void) {
    web_document *document = document_of("one two\n", "c", 0);
    const blk_decoration_options options = {.size = sizeof(options),
        .start = 4,
        .end = 7,
        .decoration = {.look = WEB_LOOK_PAGE, .paint = BLK_PAINT_BACK}};
    TEST_CHECK(web_mark_add(document, &options) == BLK_OK);
    const uint32_t index = (uint32_t)web_numbers()[0];
    const uint32_t age = (uint32_t)web_numbers()[1];
    const blk_edit edit = {.start = 0, .end = 4};
    TEST_CHECK(web_document_edit(document, &edit, 1) == BLK_OK);
    TEST_CHECK(web_mark_get(document, index, age) == BLK_OK);
    TEST_CHECK(number(0) == 0 && number(1) == 3);
    TEST_CHECK(web_mark_change(document, index, age, &options) == BLK_INVALID);
    TEST_CHECK(web_mark_remove(document, index, age) == BLK_OK);
    TEST_CHECK(web_mark_get(document, index, age) == BLK_NOTHING_TO_DO);
    web_marks_clear(document, 0);
    TEST_CHECK(web_document_close(document) == BLK_OK);
}

static void what_is_not_text_is_replaced(void) {
    double *numbers = web_numbers();
    numbers[0] = numbers[1] = numbers[2] = numbers[3] = 0;
    web_document *document = web_document_open((const uint8_t *)"a\xFFz", 3, BLK_LANGUAGE_UNKNOWN);
    TEST_CHECK(document != NULL && number(1) == 1);
    text_is(document, "a\xEF\xBF\xBDz");
    web_editor *self = editor_of(document);
    all_is_done(self);
    web_editor_close(self);
    TEST_CHECK(web_document_close(document) == BLK_OK);
    // More room than a document may have.
    numbers[0] = 5e9;
    TEST_CHECK(web_document_open(NULL, 0, BLK_LANGUAGE_UNKNOWN) == NULL);
    TEST_CHECK(number(0) == BLK_LIMIT_REACHED);
}

// Before any document, and with the lexer that the module makes the first time that it needs it.
static int64_t memory_at_start;

// Every case closed what it opened, so this one is the last one.
static void nothing_is_left(void) {
    web_memory();
    TEST_CHECK(memory_at_start > 0 && number(0) == memory_at_start);
}

static void languages_have_names(void) {
    const char *path = "main.cpp";
    const uint32_t found = web_language_of_file(
        (const uint8_t *)path, (uint32_t)strlen(path), (const uint8_t *)"", 0);
    TEST_CHECK(found == language("C++") && found < web_languages_count());
    const uint8_t *name = web_language_name(found);
    TEST_CHECK(number(0) == 3 && memcmp(name, "cpp", 3) == 0);
    TEST_CHECK(language("nothing like it") == BLK_LANGUAGE_UNKNOWN);
    TEST_CHECK(web_layout(NULL, 0) > 1000U);
    web_memory();
    memory_at_start = number(0);
}

int main(void) {
    TEST_CHECK(web_start() == BLK_OK);
    static const test_case cases[] = {
        TEST_CASE(a_text_of_brackets_stops_growing),
        TEST_CASE(languages_have_names),
        TEST_CASE(commands_edit_and_undo),
        TEST_CASE(the_cursors_that_are_asked_for_are_there),
        TEST_CASE(a_new_makefile_has_tabs),
        TEST_CASE(a_text_longer_than_its_room_fits),
        TEST_CASE(a_command_writes_a_whole_text),
        TEST_CASE(a_frame_has_what_is_seen),
        TEST_CASE(a_row_in_two_directions_has_runs),
        TEST_CASE(rest_measures_what_nobody_saw),
        TEST_CASE(folds_survive_more_room),
        TEST_CASE(a_fold_without_its_lines_has_no_arrow),
        TEST_CASE(find_replaces_all_without_room),
        TEST_CASE(find_replaces_all_while_a_snapshot_has_the_memory),
        TEST_CASE(a_refused_command_changes_nothing),
        TEST_CASE(typing_does_not_stop_a_replacement),
        TEST_CASE(two_editors_share_a_document),
        TEST_CASE(a_tab_is_as_wide_in_all_the_editors),
        TEST_CASE(find_sees_what_others_write),
        TEST_CASE(a_snapshot_stays),
        TEST_CASE(edits_of_the_page_keep_undo),
        TEST_CASE(an_edit_forgets_when_it_has_to),
        TEST_CASE(a_mark_follows_the_text),
        TEST_CASE(what_is_not_text_is_replaced),
        TEST_CASE(nothing_is_left),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
