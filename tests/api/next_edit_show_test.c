// What is painted for an edit that a source suggests, over a real view. A column has 2 pixels, and
// a row has 10. `tests/features/edit_boxes_test.c` has the numbers of each way.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINE_BYTES UINT64_C(4)    // Of `view_world_lines`: three digits and a break.
#define LONG_BYTES UINT64_C(2500) // A row of `view_world.c` has 1,000 at most.

typedef struct show_world {
    view_world world;
    blk_next_edit *next_edit;
} show_world;

static void next_open_with(show_world *self, uint32_t lines_bytes_max) {
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor,
        .pieces_max = 16,
        .text_bytes_max = 1024,
        .lines_max = 32,
        .boxes_max = 64,
        .lines_bytes_max = lines_bytes_max};
    TEST_CHECK(blk_next_edit_create(&options, &self->next_edit) == BLK_OK);
}

static void next_open(show_world *self) {
    next_open_with(self, 256);
}

static void show_open(show_world *self, const char *text, uint32_t columns) {
    blk_view_settings settings = view_world_settings();
    settings.width = columns * (uint32_t)WORLD_COLUMN;
    view_world_open(&self->world, text, &settings);
    next_open(self);
}

static void show_close(show_world *self) {
    blk_next_edit_destroy(self->next_edit);
    view_world_close(&self->world);
}

static void offer(
    const show_world *self, uint32_t id, uint64_t start, uint64_t end, const char *text) {
    const blk_offer one = {.size = sizeof(one),
        .edit = {.start = start,
            .end = end,
            .text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)},
            .id = id}};
    TEST_CHECK(blk_next_edit_offer(self->next_edit, &one) == BLK_OK);
}

static blk_next_edit_shown show(const show_world *self, uint32_t flags) {
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    TEST_CHECK(blk_next_edit_show(self->next_edit, flags, &shown) == BLK_OK);
    TEST_CHECK(shown.left_out == 0);
    return shown;
}

static const blk_next_edit_box *box_of(const blk_next_edit_shown *shown, uint32_t kind) {
    for (uint32_t index = 0; index < shown->boxes_count; index += 1) {
        if (shown->boxes[index].kind == kind) return &shown->boxes[index];
    }
    return NULL;
}

// The first one of a kind, or the end of the test.
static blk_next_edit_box box_there(const blk_next_edit_shown *shown, uint32_t kind) {
    const blk_next_edit_box *box = box_of(shown, kind);
    TEST_CHECK(box != NULL);
    return box != NULL ? *box : (blk_next_edit_box){0};
}

static void box_is(const blk_next_edit_shown *shown, uint32_t kind, uint32_t left, uint32_t top,
    uint32_t width, uint32_t height) {
    const blk_next_edit_box *box = box_of(shown, kind);
    TEST_CHECK(box != NULL);
    TEST_CHECK(box->left == left && box->top == top);
    TEST_CHECK(box->width == width && box->height == height);
}

static void letters_are(const blk_next_edit_shown *shown, const char *expected) {
    const blk_next_edit_box *box = box_of(shown, BLK_BOX_TEXT);
    TEST_CHECK(box != NULL && box->text_bytes == strlen(expected));
    TEST_CHECK(memcmp(&shown->text[box->text], expected, box->text_bytes) == 0);
}

// The answer asks for room, the app makes it, and the next answer is in it.
static void the_room(void) {
    static show_world self;
    show_open(&self, "one two\nthree\nfour", 40);
    // Letters in a row: a hint.
    offer(&self, 1, 3, 3, " xy");
    blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_INSERTION && shown.is_first == 1 && shown.line == 0);
    TEST_CHECK(shown.room_place == 3 && shown.room_width == 6 && shown.room_height == 0);
    TEST_CHECK(shown.room_line == UINT32_MAX && shown.side == BLK_SIDE_SEEN);
    letters_are(&shown, " xy");
    box_is(&shown, BLK_BOX_TEXT, 6, 0, 6, 10);
    const blk_hint hint = {.size = sizeof(hint), .start = 3, .end = 3, .width = 24};
    blk_mark added = {0};
    TEST_CHECK(blk_view_hint_add(self.world.view, &hint, &added) == BLK_OK);
    shown = show(&self, 0);
    TEST_CHECK(shown.is_first == 0);
    box_is(&shown, BLK_BOX_TEXT, 6, 0, 6, 10);
    TEST_CHECK(blk_view_hint_remove(self.world.view, added) == BLK_OK);
    // Whole lines: a zone.
    offer(&self, 2, 0, 13, "ten to\nthis is it");
    shown = show(&self, BLK_SHOW_NOT_BESIDE);
    TEST_CHECK(shown.way == BLK_WAY_LINES && shown.is_first == 1);
    TEST_CHECK(shown.room_line == 1 && shown.room_height == 20 && shown.room_width == 0);
    const blk_next_edit_box before = box_there(&shown, BLK_BOX_NEW);
    TEST_CHECK(before.top == 20 && before.height == 20);
    const blk_zone zone = {.size = sizeof(zone), .place = 13, .height = shown.room_height};
    TEST_CHECK(blk_view_zone_add(self.world.view, &zone, &added) == BLK_OK);
    shown = show(&self, BLK_SHOW_NOT_BESIDE);
    TEST_CHECK(memcmp(&before, box_of(&shown, BLK_BOX_NEW), sizeof(before)) == 0);
    // Without room, nothing asks for it.
    TEST_CHECK(blk_view_zone_remove(self.world.view, added) == BLK_OK);
    view_world_cursor(&self.world, 7);
    shown = show(&self, BLK_SHOW_NOT_BESIDE | BLK_SHOW_KEEPS_ROWS);
    TEST_CHECK(shown.way == BLK_WAY_LINES && shown.room_height == 0);
    // With the cursor under it, it goes beside.
    view_world_cursor(&self.world, 15);
    offer(&self, 3, 0, 13, "ten to\nthis is it");
    shown = show(&self, BLK_SHOW_NOT_BESIDE | BLK_SHOW_KEEPS_ROWS);
    TEST_CHECK(shown.way == BLK_WAY_BESIDE);
    show_close(&self);
}

// An edit of a line of blanks is painted in the same place if its range starts at the break before
// that line, and no box has a break inside (#665).
static void from_the_break_before(void) {
    static const struct {
        const char *text;
        uint64_t start; // Of the blanks.
        uint64_t end;
        const char *with; // With a break, that is left out without it.
    } rows[] = {{"let a = 1;\n    \nb", 11, 15, "\nreturn x"}, {"foo(a);\n  \nb", 8, 10, "\nbar"},
        {"a\n  \nb", 2, 4, "\nx\ny"}};
    static show_world self;
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        show_open(&self, rows[index].text, 100);
        offer(&self, 1, rows[index].start, rows[index].end, &rows[index].with[1]);
        const blk_next_edit_shown shown = show(&self, 0);
        const uint32_t way = shown.way;
        const uint32_t count = shown.boxes_count;
        blk_next_edit_box boxes[16];
        TEST_CHECK(count > 0 && count <= 16);
        memcpy(boxes, shown.boxes, count * sizeof(boxes[0]));
        offer(&self, 2, rows[index].start - 1U, rows[index].end, rows[index].with);
        const blk_next_edit_shown other = show(&self, 0);
        TEST_CHECK(other.way == way && other.boxes_count == count);
        for (uint32_t at = 0; at < count; at += 1) {
            const blk_next_edit_box *box = &other.boxes[at];
            TEST_CHECK(box->kind == boxes[at].kind && box->text_bytes == boxes[at].text_bytes);
            TEST_CHECK(box->left == boxes[at].left && box->top == boxes[at].top);
            TEST_CHECK(box->width == boxes[at].width && box->height == boxes[at].height);
            const bool is_new = box->kind == BLK_BOX_TEXT && box->text_bytes > 0;
            TEST_CHECK(!is_new || memchr(&other.text[box->text], '\n', box->text_bytes) == NULL);
        }
        show_close(&self);
    }
}

// Deleting what goes out before a break leaves an edit where both sides start with it.
static void up_to_the_break(void) {
    static show_world self;
    show_open(&self, "let a;x\n    \nb", 100);
    offer(&self, 1, 6, 12, "\nreturn x");
    view_world_cursor(&self.world, 7);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_DELETE_LEFT, NULL) == BLK_OK);
    const blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_WORDS);
    letters_are(&shown, "return x");
    // After the arrow, which has three letters.
    box_is(&shown, BLK_BOX_ARROW, 0, 24, 6, 10);
    box_is(&shown, BLK_BOX_TEXT, 6, 24, 16, 10);
    show_close(&self);
}

// The word grows over the break after it when it ends at the start of the next line, and is painted
// up to the end of its own one.
static void over_the_break(void) {
    static show_world self;
    show_open(&self, "one foo\nxyz\nb", 100);
    offer(&self, 1, 4, 9, "bar1\n");
    view_world_cursor(&self.world, 9);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_DELETE_LEFT, NULL) == BLK_OK);
    const blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_WORDS && shown.boxes_count == 4);
    letters_are(&shown, "bar1");
    box_is(&shown, BLK_BOX_OLD, 8, 0, 6, 10);
    box_is(&shown, BLK_BOX_ARROW, 8, 14, 6, 10);
    box_is(&shown, BLK_BOX_TEXT, 14, 14, 8, 10);
    show_close(&self);
}

// `inlineEditsDeletionView.test.ts`: a zone above it moves what goes out, and it stays as tall.
static void a_zone_above(void) {
    static show_world self;
    show_open(&self, view_world_lines(100), 100);
    offer(&self, 1, 30U * LINE_BYTES, (30U * LINE_BYTES) + 2U, "");
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_DELETION);
    const blk_next_edit_box before = box_there(&shown, BLK_BOX_OLD);
    TEST_CHECK(before.top >= 300 && before.top + before.height <= 311);
    const blk_zone zone = {.size = sizeof(zone), .place = 25U * LINE_BYTES, .height = 100};
    blk_mark added = {0};
    TEST_CHECK(blk_view_zone_add(self.world.view, &zone, &added) == BLK_OK);
    shown = show(&self, 0);
    const blk_next_edit_box *after = box_of(&shown, BLK_BOX_OLD);
    TEST_CHECK(after != NULL && after->top == before.top + 100U);
    TEST_CHECK(after->height == before.height && after->left == before.left);
    show_close(&self);
}

// It is the same while the edit is, but for the width.
static void the_way_stays(void) {
    static show_world self;
    show_open(&self, "one two\nthree\nfour", 60);
    offer(&self, 1, 0, 13, "ten to\nthis is it");
    TEST_CHECK(show(&self, 0).way == BLK_WAY_BESIDE);
    blk_view_settings settings = self.world.settings;
    settings.width = 20U * (uint32_t)WORLD_COLUMN;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    TEST_CHECK(show(&self, 0).way == BLK_WAY_LINES);
    // An insertion after the cursor, which goes over to its other side.
    offer(&self, 2, 3, 3, "ab");
    TEST_CHECK(show(&self, 0).way == BLK_WAY_INSERTION);
    view_world_cursor(&self.world, 6);
    TEST_CHECK(show(&self, 0).way == BLK_WAY_INSERTION);
    offer(&self, 3, 3, 3, "ab");
    TEST_CHECK(show(&self, 0).way == BLK_WAY_LINES);
    // Written by hand, only what is left is shown.
    view_world_cursor(&self.world, 3);
    offer(&self, 4, 3, 3, "abc");
    TEST_CHECK(show(&self, 0).way == BLK_WAY_INSERTION);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "a") == BLK_OK);
    const blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_INSERTION && shown.is_first == 0);
    letters_are(&shown, "bc");
    show_close(&self);
}

// A name has no breaks: with one, the source is wrong, and it is shown as any other edit.
static void a_rename(void) {
    static show_world self;
    show_open(&self, "one two\nthree\nfour", 40);
    blk_offer one = {.size = sizeof(one),
        .flags = BLK_OFFER_RENAME,
        .edit = {.start = 0, .end = 7, .text = {(const uint8_t *)"ten tw", 6}, .id = 1}};
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
    TEST_CHECK(show(&self, 0).way == BLK_WAY_WORDS);
    one.edit.text = (blk_piece){(const uint8_t *)"ten\ntwo", 7};
    one.edit.id = 2;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
    TEST_CHECK(show(&self, BLK_SHOW_NOT_BESIDE).way == BLK_WAY_LINES);
    one.edit = (blk_suggestion){.start = 4, .end = 11, .text = one.edit.text, .id = 3};
    one.edit.text.text_bytes = 3;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
    TEST_CHECK(show(&self, BLK_SHOW_NOT_BESIDE).way == BLK_WAY_LINES);
    show_close(&self);
}

static void out_of_the_screen(void) {
    static show_world self;
    show_open(&self, view_world_lines(40), 100);
    offer(&self, 1, 30U * LINE_BYTES, (30U * LINE_BYTES) + 3U, "abc");
    blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.side == BLK_SIDE_BELOW && shown.line == 30);
    const blk_next_edit_box *far = box_of(&shown, BLK_BOX_FAR);
    TEST_CHECK(far != NULL && far->top < 50 && far->left >= 6);
    const uint64_t top = far->top;
    shown = show(&self, BLK_SHOW_NOT_FAR);
    TEST_CHECK(box_of(&shown, BLK_BOX_FAR) == NULL && shown.side == BLK_SIDE_BELOW);
    // It stays in its line, and goes with it.
    view_world_cursor(&self.world, 2U * LINE_BYTES);
    shown = show(&self, 0);
    TEST_CHECK(box_there(&shown, BLK_BOX_FAR).top == top);
    // Where Tab goes there is no window any more.
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    shown = show(&self, 0);
    TEST_CHECK(shown.side == BLK_SIDE_SEEN && box_of(&shown, BLK_BOX_FAR) == NULL);
    // The other way.
    offer(&self, 2, 0, 3, "abc");
    TEST_CHECK(show(&self, 0).side == BLK_SIDE_ABOVE);
    // A place has a window with its line.
    const blk_offer place = {.size = sizeof(place),
        .flags = BLK_OFFER_PLACE,
        .edit = {.start = 5U * LINE_BYTES, .end = 5U * LINE_BYTES, .id = 3}};
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &place) == BLK_OK);
    shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_PLACE && shown.side == BLK_SIDE_ABOVE);
    const blk_next_edit_box *letters = box_of(&shown, BLK_BOX_TEXT_OLD);
    TEST_CHECK(letters != NULL && letters->text == 5U * LINE_BYTES && letters->text_bytes == 3);
    show_close(&self);
}

// A line may have more letters than a row of the view. The window has the ones that change.
static void far_in_a_long_line(void) {
    static const uint64_t places[] = {0, 8, 498, 499, 501, 502, 998, 999, 1001, 1500, 2494, 2496};
    for (uint32_t index = 0; index < 3U * sizeof(places) / sizeof(places[0]); index += 1) {
        static show_world self;
        static char text[(30U * LINE_BYTES) + LONG_BYTES + 1U];
        const uint32_t kind = index % 3U; // Letters go out, only a place, or others come in.
        memcpy(text, view_world_lines(30), 30U * LINE_BYTES);
        text[(30U * LINE_BYTES) - 1U] = '\n';
        for (uint32_t at = 0; at + 1U < LONG_BYTES; at += 2) {
            // The text has its size. NOLINTNEXTLINE(bugprone-not-null-terminated-result)
            memcpy(&text[(30U * LINE_BYTES) + at], "é", 2);
        }
        blk_view_settings settings = view_world_settings();
        settings.width = 100U * (uint32_t)WORLD_COLUMN;
        view_world_open(&self.world, text, &settings);
        next_open_with(&self, 2U * (uint32_t)LONG_BYTES);
        const uint64_t place = (30U * LINE_BYTES) + (places[index / 3U] / 2U * 2U);
        const blk_offer one = {.size = sizeof(one),
            .flags = kind == 1 ? BLK_OFFER_PLACE : 0U,
            .edit = {.start = place,
                .end = place + 4U,
                .text = {(const uint8_t *)"xyz", kind == 2 ? 3U : 0U},
                .id = 1}};
        TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
        const blk_next_edit_shown shown = show(&self, 0);
        TEST_CHECK(shown.side == BLK_SIDE_BELOW && box_of(&shown, BLK_BOX_FAR) != NULL);
        const blk_next_edit_box letters = box_there(
            &shown, kind == 2 ? BLK_BOX_TEXT : BLK_BOX_TEXT_OLD);
        const uint64_t seen = kind == 2 ? place - (30U * LINE_BYTES) : place;
        const uint64_t end = (uint64_t)letters.text + letters.text_bytes;
        // A place has no width, so it may be after the last letter that is seen.
        TEST_CHECK(letters.text <= seen && (seen < end || (kind == 1 && seen == end)));
        show_close(&self);
    }
}

// An edit of one letter in the first hidden line, or in the next one.
static void one_in_a_fold(uint64_t place) {
    static show_world self;
    show_open(&self, "a {\n  b\n  c\n}\nd", 100);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .allocator = app_allocator(&self.world.memory),
        .document = self.world.document};
    blk_document_indents *made = NULL;
    TEST_CHECK(blk_document_indents_create(&indents, &made) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self.world.editor, made) == BLK_OK);
    const blk_folds_options options = {.size = sizeof(options),
        .limit = 100,
        .allocator = app_allocator(&self.world.memory),
        .editor = self.world.editor};
    blk_folds *folds = NULL;
    TEST_CHECK(blk_folds_create(&options, &folds) == BLK_OK);
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) TEST_CHECK(blk_folds_step(folds, &state) == BLK_OK);
    const blk_folds_command fold = {.size = sizeof(fold), .kind = BLK_FOLDS_DO_FOLD_ALL};
    TEST_CHECK(blk_folds_do(folds, &fold) == BLK_OK);
    offer(&self, 1, place, place + 1U, "x");
    blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.side == BLK_SIDE_BELOW && box_of(&shown, BLK_BOX_FAR) != NULL);
    TEST_CHECK(box_of(&shown, BLK_BOX_OLD) == NULL);
    // Tab goes there, and the app opens it, as after any other move of the cursor.
    TEST_CHECK(blk_next_edit_key(self.next_edit) == BLK_KEY_JUMP);
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    TEST_CHECK(blk_folds_reveal(folds) == BLK_OK);
    shown = show(&self, 0);
    TEST_CHECK(shown.side == BLK_SIDE_SEEN && shown.boxes_count > 0);
    TEST_CHECK(blk_next_edit_key(self.next_edit) == BLK_KEY_ACCEPT);
    // Folded again, also one that was on the screen when it came after another one.
    blk_offer asked = {.size = sizeof(asked),
        .flags = BLK_OFFER_ASKED,
        .edit = {.start = place,
            .end = place + 1U,
            .text = {.text = (const uint8_t *)"y", .text_bytes = 1},
            .id = 2}};
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &asked) == BLK_OK);
    TEST_CHECK(blk_next_edit_key(self.next_edit) == BLK_KEY_ACCEPT);
    TEST_CHECK(blk_folds_do(folds, &fold) == BLK_OK);
    view_world_cursor(&self.world, 0);
    TEST_CHECK(blk_next_edit_key(self.next_edit) == BLK_KEY_JUMP);
    // The line under the fold is near it, and is seen.
    view_world_cursor(&self.world, 14);
    offer(&self, 3, 12, 13, "z");
    TEST_CHECK(blk_next_edit_key(self.next_edit) == BLK_KEY_ACCEPT);
    blk_folds_destroy(folds);
    TEST_CHECK(blk_editor_indents_set(self.world.editor, NULL) == BLK_OK);
    blk_document_indents_destroy(made);
    show_close(&self);
}

// Also when it is beside the line of the cursor (#494).
static void in_a_fold(void) {
    one_in_a_fold(6);
    one_in_a_fold(10);
}

// Every letter that is missing. How many there were.
static uint32_t widths_give(const show_world *self) {
    blk_letter_width missing[32];
    const uint32_t count = blk_view_widths_missing(self->world.view, missing, 32);
    TEST_CHECK(count <= 32);
    for (uint32_t index = 0; index < count; index += 1) missing[index].width = 8;
    TEST_CHECK(blk_view_widths_set(self->world.view, missing, count) == BLK_OK);
    return count;
}

static void widths_that_are_missing(void) {
    static show_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    view_world_open(&self.world, "one two\nthree", &settings);
    next_open(&self);
    blk_frame frame = {.size = sizeof(frame)};
    while (blk_view_frame(self.world.view, &frame) == BLK_NEEDS_WIDTHS) {
        TEST_CHECK(widths_give(&self) > 0);
    }
    // Nobody measured this letter.
    offer(&self, 1, 0, 3, "\xE2\x82\xAC");
    blk_next_edit_shown shown = {.size = sizeof(shown), .way = 77};
    TEST_CHECK(blk_next_edit_show(self.next_edit, 0, &shown) == BLK_NEEDS_WIDTHS);
    TEST_CHECK(shown.way == 77);
    TEST_CHECK(widths_give(&self) == 1);
    // The one that was refused did not count.
    TEST_CHECK(show(&self, 0).is_first == 1);
    show_close(&self);
}

// Of a letter with more than one byte, a glyph that is narrower than `wide`.
static void widths_give_narrow(const show_world *self) {
    blk_letter_width missing[64];
    const uint32_t count = blk_view_widths_missing(self->world.view, missing, 64);
    TEST_CHECK(count > 0 && count <= 64);
    for (uint32_t index = 0; index < count; index += 1) {
        missing[index].width = missing[index].text_bytes == 1 ? 8 : 10;
    }
    TEST_CHECK(blk_view_widths_set(self->world.view, missing, count) == BLK_OK);
}

// The edit takes out what is after the first code point of a letter, or changes it. That letter is
// on the screen in another line, so its width is known, and the one of its first part is not
// (#666).
static void a_part_of_a_letter_out_of_the_screen(void) {
    static const char *const letters[] = {"\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD",
        "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8",
        "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"};
    static show_world self;
    static char text[512];
    for (uint32_t index = 0; index < 6; index += 1) {
        const char *letter = letters[index / 2U];
        const uint32_t bytes = (uint32_t)strlen(letter);
        uint32_t size = 0;
        uint64_t place = 0;
        for (uint32_t line = 0; line < 60; line += 1) {
            const bool has_letter = line == 1 || line == 50;
            if (line == 50) place = size + 2U;
            size += (uint32_t)snprintf(&text[size], sizeof(text) - size, "%s%s\n",
                has_letter ? "x " : "abc", has_letter ? letter : "");
            TEST_CHECK(size < sizeof(text));
        }
        blk_view_settings settings = view_world_settings();
        settings.width = 200U * (uint32_t)WORLD_COLUMN;
        settings.flags |= BLK_VIEW_MEASURES_LETTERS;
        view_world_open(&self.world, text, &settings);
        next_open(&self);
        blk_frame frame = {.size = sizeof(frame)};
        while (blk_view_frame(self.world.view, &frame) == BLK_NEEDS_WIDTHS) {
            widths_give_narrow(&self);
        }
        offer(&self, 1, place + 4U, place + bytes, index % 2U == 0 ? "" : "y");
        blk_next_edit_shown shown = {.size = sizeof(shown)};
        blk_result done = blk_next_edit_show(self.next_edit, 0, &shown);
        for (uint32_t turn = 0; turn < 4 && done == BLK_NEEDS_WIDTHS; turn += 1) {
            widths_give_narrow(&self);
            done = blk_next_edit_show(self.next_edit, 0, &shown);
        }
        TEST_CHECK(done == BLK_OK && shown.side == BLK_SIDE_BELOW);
        TEST_CHECK(box_of(&shown, BLK_BOX_FAR) != NULL);
        show_close(&self);
    }
}

static void with_colours(void) {
    static show_world self;
    show_open(&self, "let a = 1;\nlet b = 2;", 100);
    const blk_grammar *const grammars[] = {blk_grammar_typescript(), blk_grammar_python()};
    const blk_allocator allocator = app_allocator(&self.world.memory);
    blk_languages *known = NULL;
    TEST_CHECK(blk_languages_create(&allocator, grammars, 2, &known) == BLK_OK);
    const blk_document_colours_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self.world.memory),
        .languages = known,
        .document = self.world.document};
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    offer(&self, 1, 0, 9, "const a = 'x'");
    blk_next_edit_shown shown = show(&self, 0);
    const blk_next_edit_box *letters = box_of(&shown, BLK_BOX_TEXT);
    TEST_CHECK(letters != NULL && letters->colours_count == 0);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, colours) == BLK_OK);
    (void)view_world_frame(&self.world);
    shown = show(&self, 0);
    letters = box_of(&shown, BLK_BOX_TEXT);
    TEST_CHECK(letters != NULL && letters->colours_count > 3);
    // The first one is a keyword and ends where it does, as in the document.
    const blk_next_edit_colour *first = &shown.colours[letters->colours_first];
    TEST_CHECK(first->end == 5);
    const blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(first->type == frame.pieces[frame.rows[0].pieces].token);
    // The same letters in another language, where `const` is no keyword.
    const uint32_t keyword = first->type;
    TEST_CHECK(blk_document_colours_language_set(colours, 1) == BLK_OK);
    (void)view_world_frame(&self.world);
    shown = show(&self, 0);
    letters = box_of(&shown, BLK_BOX_TEXT);
    TEST_CHECK(letters != NULL && letters->colours_count > 0);
    TEST_CHECK(shown.colours[letters->colours_first].type != keyword);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(colours);
    blk_languages_destroy(known);
    show_close(&self);
}

// The numbers of the types are of one object, and two new ones count everything the same. The app
// may set the other one at once, or none between them, and nobody shows the edit meanwhile.
static void with_the_colours_of_another(void) {
    static show_world self;
    const blk_grammar *const grammars[] = {blk_grammar_typescript(), blk_grammar_python()};
    for (uint32_t round = 0; round < 2; round += 1) {
        show_open(&self, "let a = 1;\nlet b = 2;", 100);
        const blk_allocator allocator = app_allocator(&self.world.memory);
        blk_languages *known[2] = {NULL};
        blk_document_colours *colours[2] = {NULL};
        for (uint32_t index = 0; index < 2; index += 1) {
            TEST_CHECK(
                blk_languages_create(&allocator, &grammars[index], 1, &known[index]) == BLK_OK);
            const blk_document_colours_options options = {.size = sizeof(options),
                .allocator = allocator,
                .languages = known[index],
                .document = self.world.document};
            TEST_CHECK(blk_document_colours_create(&options, &colours[index]) == BLK_OK);
        }
        offer(&self, 1, 0, 9, "const a = 'x'");
        for (uint32_t index = 0; index < 2; index += 1) {
            if (round == 1) TEST_CHECK(blk_editor_colours_set(self.world.editor, NULL) == BLK_OK);
            TEST_CHECK(blk_editor_colours_set(self.world.editor, colours[index]) == BLK_OK);
            (void)view_world_frame(&self.world);
            const blk_next_edit_shown shown = show(&self, 0);
            const blk_next_edit_box *letters = box_of(&shown, BLK_BOX_TEXT);
            TEST_CHECK(letters != NULL && letters->colours_count > 0);
            const char *const name = index == 0 ? "keyword.ts" : "identifier.python";
            const uint8_t *type = NULL;
            uint64_t bytes = 0;
            TEST_CHECK(blk_document_colours_type(colours[index],
                           shown.colours[letters->colours_first].type, &type, &bytes) == BLK_OK);
            TEST_CHECK(bytes == strlen(name) && memcmp(type, name, strlen(name)) == 0);
        }
        TEST_CHECK(blk_editor_colours_set(self.world.editor, NULL) == BLK_OK);
        for (uint32_t index = 0; index < 2; index += 1) {
            blk_document_colours_destroy(colours[index]);
            blk_languages_destroy(known[index]);
        }
        show_close(&self);
    }
}

// The new line would go over the one after it, which nobody wants if the cursor is there.
static void a_cursor_under_the_new_lines(void) {
    static show_world self;
    show_open(&self, "one two\nthree\nfour\nfive", 40);
    const uint32_t flags = BLK_SHOW_KEEPS_ROWS | BLK_SHOW_NOT_BESIDE;
    static const uint64_t places[] = {0, 8, 14, 19}; // The start of each line.
    for (uint32_t line = 0; line < 4; line += 1) {
        view_world_cursor(&self.world, places[line]);
        offer(&self, line + 1U, 0, 7, "none(two, 2)");
        const uint32_t way = show(&self, flags).way;
        TEST_CHECK(way == (line == 1 ? BLK_WAY_BESIDE : BLK_WAY_LINES));
    }
    show_close(&self);
}

static void what_is_refused(void) {
    static show_world self;
    show_open(&self, "one two\nthree\nfour", 40);
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    TEST_CHECK(blk_next_edit_show(self.next_edit, 32, &shown) == BLK_UNSUPPORTED);
    shown.size = 8;
    TEST_CHECK(blk_next_edit_show(self.next_edit, 0, &shown) == BLK_INVALID);
    shown.size = sizeof(shown);
    // More lines than there is room for are only a mark, and are written all the same.
    static char many[400];
    memset(many, 'x', sizeof(many) - 1U);
    offer(&self, 1, 0, 3, many);
    shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_MARK && shown.boxes_count == 1);
    TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_OK);
    // One that has no room for boxes, or whose editor has no view.
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self.world.memory),
        .editor = self.world.editor};
    blk_next_edit *other = NULL;
    TEST_CHECK(blk_next_edit_create(&options, &other) == BLK_OK);
    TEST_CHECK(blk_next_edit_show(other, 0, &shown) == BLK_UNSUPPORTED);
    blk_next_edit_destroy(other);
    blk_next_edit_options wrong = options;
    wrong.lines_bytes_max = 64;
    TEST_CHECK(blk_next_edit_create(&wrong, &other) == BLK_INVALID);
    wrong.boxes_max = (1U << 16U) + 1U;
    TEST_CHECK(blk_next_edit_create(&wrong, &other) == BLK_INVALID);
    blk_view_destroy(self.world.view);
    TEST_CHECK(blk_next_edit_show(self.next_edit, 0, &shown) == BLK_UNSUPPORTED);
    const blk_view_options view = view_world_options(&self.world);
    TEST_CHECK(blk_view_create(&view, &self.world.view) == BLK_OK);
    show_close(&self);
}

// With few boxes, the ones that do not fit are counted.
static void a_few_boxes(void) {
    static show_world self;
    show_open(&self, "one two\nthree\nfour", 40);
    blk_next_edit_destroy(self.next_edit);
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self.world.memory),
        .editor = self.world.editor,
        .boxes_max = 2};
    TEST_CHECK(blk_next_edit_create(&options, &self.next_edit) == BLK_OK);
    offer(&self, 1, 0, 13, "ten to\nthis is it");
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    TEST_CHECK(blk_next_edit_show(self.next_edit, 0, &shown) == BLK_OK);
    TEST_CHECK(shown.boxes_count == 2 && shown.left_out > 2);
    show_close(&self);
}

// Whether a box is on the screen, even if a part of it is cut.
static bool box_is_seen(show_world *self, const blk_next_edit_box *box) {
    const uint64_t top = view_world_info(&self->world).scroll_top;
    return box->top + box->height > top && box->top < top + self->world.settings.height;
}

static bool any_is_seen(show_world *self, const blk_next_edit_shown *shown, uint32_t kind) {
    for (uint32_t index = 0; index < shown->boxes_count; index += 1) {
        const blk_next_edit_box *box = &shown->boxes[index];
        if (box->kind == kind && box_is_seen(self, box)) return true;
    }
    return false;
}

static void ask_for(
    const show_world *self, uint64_t start, uint64_t end, const char *text, uint32_t flags) {
    const blk_offer one = {.size = sizeof(one),
        .flags = flags,
        .edit = {.start = start,
            .end = end,
            .text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)},
            .id = 1}};
    TEST_CHECK(blk_next_edit_offer(self->next_edit, &one) == BLK_OK);
}

// The first row of the screen is after a zone, and it may be under all that is seen (#534).
static void beside_a_high_zone(void) {
    static show_world self;
    for (uint32_t height = 180; height <= 210; height += 1) {
        show_open(&self, view_world_lines(60), 100);
        const blk_zone zone = {.size = sizeof(zone), .place = 2U * LINE_BYTES, .height = height};
        blk_mark added = {0};
        TEST_CHECK(blk_view_zone_add(self.world.view, &zone, &added) == BLK_OK);
        view_world_cursor(&self.world, 50U * LINE_BYTES);
        // From 150 to 200. The zone starts at 30, and line 3 comes after it.
        TEST_CHECK(blk_view_scroll_set(self.world.view, 150, 0) == BLK_OK);
        ask_for(&self, 3U * LINE_BYTES, (3U * LINE_BYTES) + 1U, "abc", BLK_OFFER_ASKED);
        const bool is_seen = 30U + height + WORLD_ROW <= 200U;
        TEST_CHECK(show(&self, 0).side == (is_seen ? BLK_SIDE_SEEN : BLK_SIDE_BELOW));
        TEST_CHECK(blk_next_edit_key(self.next_edit) == (is_seen ? BLK_KEY_ACCEPT : BLK_KEY_JUMP));
        show_close(&self);
    }
    // Nothing comes after the zone, so the row is the one before it.
    show_open(&self, view_world_lines(30), 100);
    const blk_zone last = {.size = sizeof(last), .place = 29U * LINE_BYTES, .height = 200};
    blk_mark added = {0};
    TEST_CHECK(blk_view_zone_add(self.world.view, &last, &added) == BLK_OK);
    TEST_CHECK(blk_view_scroll_set(self.world.view, 350, 0) == BLK_OK);
    ask_for(&self, 29U * LINE_BYTES, (29U * LINE_BYTES) + 1U, "abc", BLK_OFFER_ASKED);
    TEST_CHECK(show(&self, 0).side == BLK_SIDE_ABOVE);
    TEST_CHECK(blk_next_edit_key(self.next_edit) == BLK_KEY_JUMP);
    show_close(&self);
}

// The new word goes under its row, and over it if there it would not be seen whole (#598).
static void a_word_in_the_last_row(void) {
    static show_world self;
    for (uint32_t height = 5; height <= 60; height += 1) {
        show_open(&self, "one two\nthree four\nfive count\nseven\neight\n", 40);
        blk_view_settings settings = self.world.settings;
        settings.height = height;
        TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
        self.world.settings = settings;
        ask_for(&self, 24, 29, "counter", BLK_OFFER_ASKED | BLK_OFFER_RENAME);
        const blk_next_edit_shown shown = show(&self, 0);
        TEST_CHECK(shown.way == BLK_WAY_WORDS);
        TEST_CHECK((shown.side == BLK_SIDE_SEEN) == (height >= 30));
        if (shown.side == BLK_SIDE_SEEN) {
            // The row is from 20 to 30, and there are 4 pixels between it and the word.
            const uint64_t top = height >= 44 ? 34 : 6;
            TEST_CHECK(box_there(&shown, BLK_BOX_TEXT).top == top);
            TEST_CHECK(box_there(&shown, BLK_BOX_ARROW).top == top);
            TEST_CHECK(box_there(&shown, BLK_BOX_NEW).top == top);
            TEST_CHECK(any_is_seen(&self, &shown, BLK_BOX_TEXT));
        }
        show_close(&self);
    }
    // With room for the row and nothing else, it goes over the old one.
    show_open(&self, "one two\nthree four", 40);
    blk_view_settings settings = self.world.settings;
    settings.height = 12;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    ask_for(&self, 4, 7, "ten", BLK_OFFER_ASKED | BLK_OFFER_RENAME);
    const blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.side == BLK_SIDE_SEEN && box_there(&shown, BLK_BOX_TEXT).top == 2);
    show_close(&self);
}

// Its word is all of the second row, which goes up with the screen. The old one has a box while
// some pixel of it is seen, and nobody accepts a blank that nothing tells.
static void a_blank_in_a_wrapped_word(void) {
    static show_world self;
    static const char *const blanks[] = {
        " ", "\xe2\x80\xa8"}; // The second one is a line separator.
    for (uint32_t round = 0; round < 42; round += 1) {
        const uint64_t top = round / 2U;
        show_open(&self, "/// MARK: - y\none\n\n\n\n\n", 9);
        blk_view_settings settings = self.world.settings;
        settings.height = 13;
        settings.wrap = BLK_WRAP_COLUMN;
        settings.wrap_column = 9;
        TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
        TEST_CHECK(view_world_info(&self.world).rows_count == 8);
        (void)view_world_frame(&self.world);
        TEST_CHECK(blk_view_scroll_set(self.world.view, top, 0) == BLK_OK);
        ask_for(&self, 5, 5, blanks[round % 2U], BLK_OFFER_ASKED);
        const blk_next_edit_shown shown = show(&self, BLK_SHOW_KEEPS_LETTERS | BLK_SHOW_NOT_BESIDE);
        TEST_CHECK(shown.way == BLK_WAY_WORDS);
        TEST_CHECK((box_of(&shown, BLK_BOX_OLD) != NULL) == (top < 20));
        TEST_CHECK((shown.side == BLK_SIDE_SEEN) == (top >= 7 && top <= 10));
        TEST_CHECK(shown.side != BLK_SIDE_SEEN || any_is_seen(&self, &shown, BLK_BOX_NEW));
        show_close(&self);
    }
}

// New lines after the last one that is seen, when no row may move: they go beside, and there is
// nothing at their left that tells them.
static void new_lines_at_the_end_of_the_screen(void) {
    static show_world self;
    static const uint32_t heights[] = {5, 10, 13, 20, 25, 60, 100};
    for (uint64_t round = 0; round < 700; round += 1) {
        const uint32_t height = heights[round % 7U];
        const uint64_t flags = (round / 7U) % 4U; // Also without room for them at the right.
        const uint64_t top = ((round / 28U) * 5U);
        const char *text = "one\ntwo\nthree\nfour\nfive\nlonger than others";
        show_open(&self, text, (flags & 1U) != 0 ? 100 : 12);
        blk_view_settings settings = self.world.settings;
        settings.height = height;
        TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
        TEST_CHECK(blk_view_scroll_set(self.world.view, top, 0) == BLK_OK);
        const uint64_t seen_top = view_world_info(&self.world).scroll_top;
        ask_for(&self, strlen(text), strlen(text), flags < 2 ? "\nab" : "\nab\ncd\nef", 0);
        const blk_next_edit_shown shown = show(&self, BLK_SHOW_KEEPS_ROWS);
        // Its line goes from 50 to 60.
        const bool is_whole = seen_top <= 50 && seen_top + height >= 60;
        const bool is_seen = height < 10 ? seen_top >= 50 && seen_top + height <= 60 : is_whole;
        TEST_CHECK((shown.side == BLK_SIDE_SEEN) == is_seen);
        if (!is_seen) {
            show_close(&self);
            continue;
        }
        TEST_CHECK(shown.way == BLK_WAY_BESIDE);
        const blk_next_edit_box *frame = box_of(&shown, BLK_BOX_NEW);
        const blk_next_edit_box *letters = box_of(&shown, BLK_BOX_TEXT);
        TEST_CHECK(frame != NULL && letters != NULL);
        TEST_CHECK(frame->top < seen_top + height && letters->top < seen_top + height);
        // Nothing is over the letters of the line before if there is room.
        const bool is_free = frame->top >= 60 || frame->left >= 18U * (uint32_t)WORLD_COLUMN;
        TEST_CHECK((flags & 1U) == 0 || is_free);
        show_close(&self);
    }
}

// The first and the last of its rows are out of the screen, or only one of them.
static void more_rows_than_the_screen(void) {
    static show_world self;
    show_open(&self, view_world_lines(60), 100);
    for (uint64_t top = 0; top <= 200; top += 5) {
        TEST_CHECK(blk_view_scroll_set(self.world.view, top, 0) == BLK_OK);
        // From 100 to 170, and from 100 to 130.
        offer(&self, 1, 10U * LINE_BYTES, (16U * LINE_BYTES) + 1U, "abc");
        const uint32_t side = show(&self, 0).side;
        TEST_CHECK(side == (top > 100 ? BLK_SIDE_ABOVE : BLK_SIDE_BELOW));
        offer(&self, 2, 10U * LINE_BYTES, (12U * LINE_BYTES) + 1U, "abc");
        const bool is_seen = top >= 80 && top <= 100;
        TEST_CHECK((show(&self, 0).side == BLK_SIDE_SEEN) == is_seen);
    }
    show_close(&self);
}

// The least that a view accepts (#566).
static void a_view_without_height(void) {
    static show_world self;
    show_open(&self, "one two\nthree\nfour", 40);
    blk_view_settings settings = self.world.settings;
    settings.height = 0;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    ask_for(&self, 4, 7, "ten", BLK_OFFER_ASKED);
    const blk_next_edit_shown shown = show(&self, 0);
    TEST_CHECK(shown.way == BLK_WAY_WORDS && shown.side != BLK_SIDE_SEEN);
    TEST_CHECK(shown.boxes_count == 0);
    settings.height = 50;
    settings.units = 1024;
    settings.narrow = 1;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    offer(&self, 2, 4, 7, "");
    TEST_CHECK(show(&self, 0).way == BLK_WAY_DELETION);
    show_close(&self);
}

static const uint32_t few[] = {0, 1, 2, 7, 10, 12, 25, 50, 100, 300};

static uint32_t one_of_few(test_random *random) {
    return few[test_random_next(random) % (sizeof(few) / sizeof(few[0]))];
}

// Any settings that a view accepts, a zone, and any edit anywhere.
static void any_view(show_world *self, test_random *random) {
    show_open(self, "one two\n  three four\n\tfive count\n\nseven\n    eight\nnine\n}\nten", 60);
    blk_view_settings settings = self->world.settings;
    settings.width = one_of_few(random);
    settings.height = one_of_few(random);
    settings.row_height = 1U + (test_random_next(random) % 20U);
    settings.units = 1U + one_of_few(random);
    settings.narrow = 1U + one_of_few(random);
    settings.wide = settings.narrow * 2U;
    settings.control = 1U + one_of_few(random);
    settings.space_top = one_of_few(random);
    settings.space_bottom = one_of_few(random);
    settings.bar_width = one_of_few(random);
    settings.wrap = test_random_next(random) % 2U;
    TEST_CHECK(blk_view_settings_set(self->world.view, &settings) == BLK_OK);
    self->world.settings = settings;
    const uint32_t bytes = 59;
    if (test_random_next(random) % 2U == 0) {
        const blk_zone zone = {.size = sizeof(zone),
            .place = test_random_next(random) % bytes,
            .height = 1U + one_of_few(random)};
        blk_mark added = {0};
        TEST_CHECK(blk_view_zone_add(self->world.view, &zone, &added) == BLK_OK);
    }
    view_world_cursor(&self->world, test_random_next(random) % bytes);
}

// False if it would change nothing.
static bool any_edit(show_world *self, test_random *random) {
    static const char *const texts[] = {"", "x", "counter", "one\n  two", "\n", "a b c", "\tq"};
    static const uint32_t flags[] = {0, BLK_OFFER_ASKED, BLK_OFFER_ASKED | BLK_OFFER_RENAME,
        BLK_OFFER_RENAME, BLK_OFFER_ASKED | BLK_OFFER_PLACE};
    const uint64_t start = test_random_next(random) % 59U;
    const uint64_t size = test_random_next(random) % 8U;
    const uint64_t end = start + size < 59U ? start + size : 59U;
    // Around the edit, or anywhere.
    TEST_CHECK(blk_view_reveal(self->world.view, start, end, BLK_REVEAL_CENTER, 0) == BLK_OK);
    const blk_view_info info = view_world_info(&self->world);
    const uint32_t moved = test_random_next(random);
    const uint64_t top = moved % 2U == 0 ? info.scroll_top + (moved % 40U)
                                         : moved % (info.height + 1U);
    TEST_CHECK(blk_view_scroll_set(self->world.view, top, 0) == BLK_OK);
    const blk_offer one = {.size = sizeof(one),
        .flags = flags[test_random_next(random) % 5U],
        .edit = {.start = start, .end = end, .id = 1U + (test_random_next(random) % 1000U)}};
    blk_offer own = one;
    const char *text = texts[test_random_next(random) % 7U];
    own.edit.text = (blk_piece){(const uint8_t *)text, strlen(text)};
    if ((own.flags & BLK_OFFER_PLACE) != 0) own.edit.text.text_bytes = 0;
    if ((own.flags & BLK_OFFER_PLACE) != 0) own.edit.end = start;
    return blk_next_edit_offer(self->next_edit, &own) == BLK_OK;
}

// What is told as seen is on the screen, and so is each new word. Tab does not write from far what
// is not.
static void any_view_by_chance(void) {
    test_random random = {.state = 534};
    static show_world self;
    uint32_t seen = 0;
    for (uint32_t round = 0; round < 500; round += 1) {
        any_view(&self, &random);
        for (uint32_t turn = 0; turn < 12; turn += 1) {
            if (!any_edit(&self, &random)) continue;
            blk_next_edit_shown shown = {.size = sizeof(shown)};
            const uint32_t flags = test_random_next(&random) % 32U;
            TEST_CHECK(blk_next_edit_show(self.next_edit, flags, &shown) == BLK_OK);
            const uint32_t key = blk_next_edit_key(self.next_edit);
            if (self.world.settings.height == 0) TEST_CHECK(shown.side != BLK_SIDE_SEEN);
            blk_selection cursor = {.anchor = 0};
            TEST_CHECK(blk_editor_selections(self.world.editor, &cursor, 1) == 1);
            const blk_text *text = blk_document_text(self.world.document);
            blk_position place = {.line = 0};
            TEST_CHECK(
                blk_text_position_of(text, cursor.cursor, BLK_ENCODING_UTF8, &place) == BLK_OK);
            const uint32_t line = (uint32_t)place.line;
            const bool is_far = line + 1U < shown.line || line > shown.line + 3U;
            if (is_far && key == BLK_KEY_ACCEPT) TEST_CHECK(shown.side == BLK_SIDE_SEEN);
            if (shown.side != BLK_SIDE_SEEN || shown.way != BLK_WAY_WORDS) continue;
            // The letters that change may be in the second row of their word, and the first one
            // out.
            if (self.world.settings.height < 2U * self.world.settings.row_height) continue;
            TEST_CHECK(any_is_seen(&self, &shown, BLK_BOX_ARROW));
            seen += 1U;
        }
        show_close(&self);
    }
    TEST_CHECK(seen > 100);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_room),
        TEST_CASE(from_the_break_before),
        TEST_CASE(up_to_the_break),
        TEST_CASE(over_the_break),
        TEST_CASE(a_zone_above),
        TEST_CASE(the_way_stays),
        TEST_CASE(a_rename),
        TEST_CASE(out_of_the_screen),
        TEST_CASE(far_in_a_long_line),
        TEST_CASE(in_a_fold),
        TEST_CASE(widths_that_are_missing),
        TEST_CASE(a_part_of_a_letter_out_of_the_screen),
        TEST_CASE(with_colours),
        TEST_CASE(with_the_colours_of_another),
        TEST_CASE(a_cursor_under_the_new_lines),
        TEST_CASE(what_is_refused),
        TEST_CASE(a_few_boxes),
        TEST_CASE(beside_a_high_zone),
        TEST_CASE(a_word_in_the_last_row),
        TEST_CASE(a_blank_in_a_wrapped_word),
        TEST_CASE(new_lines_at_the_end_of_the_screen),
        TEST_CASE(more_rows_than_the_screen),
        TEST_CASE(a_view_without_height),
        TEST_CASE(any_view_by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
