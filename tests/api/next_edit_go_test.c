// What a person does with an edit that a source suggests, as an app sees it: Tab, Escape, and what
// its source is told. Also a model of it, with steps by chance.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINE_BYTES UINT64_C(4) // Of `view_world_lines`: three digits and a break.
#define NONE UINT32_MAX

typedef struct go_world {
    view_world world;
    blk_next_edit *next_edit;
} go_world;

static void go_open_wide(go_world *self, const char *text, uint32_t columns) {
    blk_view_settings settings = view_world_settings();
    settings.width = columns * (uint32_t)WORLD_COLUMN;
    view_world_open(&self->world, text, &settings);
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor,
        .boxes_max = 64};
    TEST_CHECK(blk_next_edit_create(&options, &self->next_edit) == BLK_OK);
}

static void go_open(go_world *self, const char *text) {
    go_open_wide(self, text, 20);
}

static void go_close(go_world *self) {
    blk_next_edit_destroy(self->next_edit);
    view_world_close(&self->world);
}

static blk_offer offer_of(uint32_t id, uint64_t start, uint64_t end, const char *text) {
    return (blk_offer){.size = sizeof(blk_offer),
        .edit = {.start = start,
            .end = end,
            .text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)},
            .id = id}};
}

static void offer(const go_world *self, uint32_t id, uint64_t start, uint64_t end, const char *text,
    uint32_t flags) {
    blk_offer one = offer_of(id, start, end, text);
    one.flags = flags;
    TEST_CHECK(blk_next_edit_offer(self->next_edit, &one) == BLK_OK);
}

static uint32_t show(const go_world *self, uint32_t flags, uint32_t way) {
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    TEST_CHECK(blk_next_edit_show(self->next_edit, flags, &shown) == BLK_OK);
    TEST_CHECK(shown.way == way);
    return shown.is_first;
}

static void end_is(
    const go_world *self, uint32_t id, uint32_t ending, uint32_t way, uint32_t next) {
    blk_next_edit_end end = {.size = sizeof(end)};
    TEST_CHECK(blk_next_edit_end_get(self->next_edit, &end) == BLK_OK);
    TEST_CHECK(end.id == id && end.ending == ending && end.way == way && end.next == next);
    TEST_CHECK(end.lost == 0);
}

static void no_ends(const go_world *self) {
    blk_next_edit_end end = {.size = sizeof(end)};
    TEST_CHECK(blk_next_edit_end_get(self->next_edit, &end) == BLK_NOTHING_TO_DO);
}

static uint64_t cursor_of(const go_world *self) {
    blk_selection one = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self->world.editor, &one, 1) == 1);
    return one.cursor;
}

static void text_is(const view_world *self, const char *expected) {
    uint8_t text[64] = {0};
    uint64_t copied = 0;
    const blk_text *now = blk_document_text(self->document);
    TEST_CHECK(blk_text_read(now, 0, text, sizeof(text), &copied) == BLK_OK);
    TEST_CHECK(copied == strlen(expected) && memcmp(text, expected, strlen(expected)) == 0);
}

static uint32_t key(const go_world *self) {
    return blk_next_edit_key(self->next_edit);
}

// The first Tab goes there and the second one accepts.
static void two_tabs(void) {
    static go_world self;
    go_open(&self, view_world_lines(30));
    TEST_CHECK(key(&self) == BLK_KEY_NONE);
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_next_edit_reject(self.next_edit) == BLK_NOTHING_TO_DO);
    offer(&self, 7, 20U * LINE_BYTES, (20U * LINE_BYTES) + 3U, "abc", 0);
    TEST_CHECK(key(&self) == BLK_KEY_JUMP);
    TEST_CHECK(show(&self, 0, BLK_WAY_WORDS) == 1);
    TEST_CHECK(show(&self, 0, BLK_WAY_WORDS) == 0);
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    TEST_CHECK(cursor_of(&self) == 20U * LINE_BYTES);
    // The lines around it are seen too.
    const blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].line <= 19 && frame.rows[frame.rows_count - 1U].line >= 21);
    TEST_CHECK(key(&self) == BLK_KEY_ACCEPT);
    no_ends(&self);
    TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_OK);
    end_is(&self, 7, BLK_END_ACCEPTED, BLK_WAY_WORDS, NONE);
    no_ends(&self);
    TEST_CHECK(key(&self) == BLK_KEY_NONE);
    // The next one comes at once: on the screen it needs one Tab, and out of it two.
    offer(&self, 8, 18U * LINE_BYTES, (18U * LINE_BYTES) + 3U, "abc", 0);
    TEST_CHECK(key(&self) == BLK_KEY_ACCEPT);
    offer(&self, 9, 0, 3, "abc", 0);
    TEST_CHECK(key(&self) == BLK_KEY_JUMP);
    end_is(&self, 8, BLK_END_IGNORED, BLK_WAY_HIDDEN, 9);
    go_close(&self);
}

static void when_it_indents(void) {
    static go_world self;
    go_open(&self, "ab\n\n  cd ef  \ngh\n");
    offer(&self, 1, 0, 2, "xy", 0);
    TEST_CHECK(key(&self) == BLK_KEY_ACCEPT);
    // In a line without letters Tab indents.
    view_world_cursor(&self.world, 3);
    TEST_CHECK(key(&self) == BLK_KEY_NONE);
    // As with several lines, or all the letters of one.
    const blk_selection all = {.anchor = 6, .cursor = 11};
    TEST_CHECK(blk_editor_select(self.world.editor, &all, 1, NULL) == BLK_OK);
    TEST_CHECK(key(&self) == BLK_KEY_NONE);
    const blk_selection part = {.anchor = 7, .cursor = 11};
    TEST_CHECK(blk_editor_select(self.world.editor, &part, 1, NULL) == BLK_OK);
    TEST_CHECK(key(&self) == BLK_KEY_JUMP);
    const blk_selection lines = {.anchor = 1, .cursor = 5};
    TEST_CHECK(blk_editor_select(self.world.editor, &lines, 1, NULL) == BLK_OK);
    TEST_CHECK(key(&self) == BLK_KEY_NONE);
    // But not if the person asked for it, or accepts one after another.
    offer(&self, 2, 0, 2, "xz", BLK_OFFER_ASKED);
    TEST_CHECK(key(&self) == BLK_KEY_ACCEPT);
    go_close(&self);
}

// What the person asked for needs one Tab if it is on the screen, which has five whole rows.
static void the_edges_of_the_screen(void) {
    static go_world self;
    go_open(&self, view_world_lines(20));
    TEST_CHECK(blk_view_scroll_set(self.world.view, 5U * WORLD_ROW, 0) == BLK_OK);
    for (uint32_t line = 2; line < 12; line += 1) {
        const uint64_t start = UINT64_C(4) * line;
        offer(&self, line, start, start + 3U, "ten", BLK_OFFER_ASKED);
        const bool is_seen = line >= 5 && line < 10;
        TEST_CHECK(key(&self) == (is_seen ? BLK_KEY_ACCEPT : BLK_KEY_JUMP));
    }
    go_close(&self);
}

// `showCollapsed`, and an edit that is older than what was written.
static void a_mark_until_one_goes(void) {
    static go_world self;
    go_open(&self, "one two\nthree\nfour\nfive\nsix\n");
    offer(&self, 1, 0, 3, "ten", 0);
    TEST_CHECK(show(&self, BLK_SHOW_MARKS, BLK_WAY_MARK) == 1);
    TEST_CHECK(key(&self) == BLK_KEY_JUMP);
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    TEST_CHECK(show(&self, BLK_SHOW_MARKS, BLK_WAY_WORDS) == 0);
    TEST_CHECK(key(&self) == BLK_KEY_ACCEPT);
    // Away from it, it is a mark again.
    view_world_cursor(&self.world, 20);
    TEST_CHECK(show(&self, BLK_SHOW_MARKS, BLK_WAY_MARK) == 0);
    TEST_CHECK(show(&self, 0, BLK_WAY_WORDS) == 0);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "x") == BLK_OK);
    TEST_CHECK(show(&self, 0, BLK_WAY_MARK) == 0);
    TEST_CHECK(blk_next_edit_reject(self.next_edit) == BLK_OK);
    end_is(&self, 1, BLK_END_REJECTED, BLK_WAY_MARK, NONE);
    TEST_CHECK(show(&self, 0, BLK_WAY_HIDDEN) == 0);
    // What nobody saw is not rejected.
    offer(&self, 2, 0, 3, "ten", 0);
    TEST_CHECK(blk_next_edit_reject(self.next_edit) == BLK_OK);
    end_is(&self, 2, BLK_END_IGNORED, BLK_WAY_HIDDEN, NONE);
    go_close(&self);
}

// Where the edit is, how it is told, and what Tab does then.
static void told(const go_world *self, uint32_t way, uint32_t side, uint32_t line, uint32_t tab) {
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    TEST_CHECK(blk_next_edit_show(self->next_edit, 0, &shown) == BLK_OK);
    TEST_CHECK(shown.way == way && shown.side == side && shown.line == line);
    // The small window for what is far does not fit in a view of 20 columns.
    TEST_CHECK(shown.boxes_count > 0 || side != BLK_SIDE_SEEN);
    TEST_CHECK(key(self) == tab);
}

static void a_place_and_a_label(void) {
    static go_world self;
    go_open(&self, "one two\nthree\nfour\nfive\nsix\nseven\n");
    offer(&self, 1, 25, 25, "", BLK_OFFER_PLACE);
    TEST_CHECK(show(&self, 0, BLK_WAY_PLACE) == 1);
    TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(key(&self) == BLK_KEY_JUMP);
    // It follows the text.
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "ab") == BLK_OK);
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    TEST_CHECK(cursor_of(&self) == 27);
    end_is(&self, 1, BLK_END_ACCEPTED, BLK_WAY_PLACE, NONE);
    TEST_CHECK(show(&self, 0, BLK_WAY_HIDDEN) == 0);
    // An edit that is told in another line: Tab goes to that line, and then the edit is seen.
    view_world_cursor(&self.world, 0);
    blk_offer label = offer_of(2, 2, 5, "ten");
    label.flags = BLK_OFFER_LABEL;
    label.label = 25;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &label) == BLK_OK);
    TEST_CHECK(show(&self, 0, BLK_WAY_LABEL) == 1);
    TEST_CHECK(key(&self) == BLK_KEY_JUMP);
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    TEST_CHECK(cursor_of(&self) == 25);
    // It is above the screen, so Tab still has to go there.
    told(&self, BLK_WAY_WORDS, BLK_SIDE_ABOVE, 0, BLK_KEY_JUMP);
    // Without the text of its label, it is as any other.
    const blk_edit out = {.start = 24, .end = 27, .text = NULL, .text_bytes = 0};
    const blk_command command = {.size = sizeof(command), .edits = &out, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(show(&self, 0, BLK_WAY_MARK) == 0);
    TEST_CHECK(blk_next_edit_set(self.next_edit, NULL) == BLK_OK);
    end_is(&self, 2, BLK_END_IGNORED, BLK_WAY_LABEL, NONE);
    // A place that is taken out ends.
    offer(&self, 3, 10, 10, "", BLK_OFFER_PLACE);
    const blk_edit around = {.start = 8, .end = 12, .text = NULL, .text_bytes = 0};
    const blk_command other = {.size = sizeof(other), .edits = &around, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &other, NULL) == BLK_OK);
    blk_next_edit_end end = {.size = sizeof(end)};
    TEST_CHECK(blk_next_edit_end_get(self.next_edit, &end) == BLK_OK);
    TEST_CHECK(end.id == 3 && end.ending == BLK_END_IGNORED && end.is_typed_over == 1);
    go_close(&self);
}

static void how_they_end(void) {
    static go_world self;
    go_open(&self, "one two\nthree\n");
    // The same one again is not told.
    offer(&self, 1, 0, 3, "ten", 0);
    TEST_CHECK(show(&self, 0, BLK_WAY_WORDS) == 1);
    offer(&self, 1, 0, 3, "ten", 0);
    TEST_CHECK(show(&self, 0, BLK_WAY_WORDS) == 0);
    no_ends(&self);
    // Written against.
    view_world_cursor(&self.world, 1);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "z") == BLK_OK);
    blk_next_edit_end end = {.size = sizeof(end)};
    TEST_CHECK(blk_next_edit_end_get(self.next_edit, &end) == BLK_OK);
    TEST_CHECK(end.ending == BLK_END_IGNORED && end.is_typed_over == 1 && end.next == NONE);
    // Written by hand to its end, it is ignored as in Monaco, but not against it.
    offer(&self, 2, 14, 14, "ab", 0);
    view_world_cursor(&self.world, 14);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "ab") == BLK_OK);
    TEST_CHECK(blk_next_edit_end_get(self.next_edit, &end) == BLK_OK);
    TEST_CHECK(end.id == 2 && end.ending == BLK_END_IGNORED && end.is_typed_over == 0);
    // Nobody asks: the last 8 stay.
    for (uint32_t id = 10; id < 21; id += 1) offer(&self, id, 0, 1, "q", 0);
    TEST_CHECK(blk_next_edit_end_get(self.next_edit, &end) == BLK_OK);
    TEST_CHECK(end.id == 12 && end.next == 13 && end.lost == 2);
    TEST_CHECK(blk_next_edit_end_get(self.next_edit, &end) == BLK_OK);
    TEST_CHECK(end.id == 13 && end.lost == 0);
    go_close(&self);
}

static void what_is_refused(void) {
    static go_world self;
    go_open(&self, "one two\nthree\n");
    blk_offer one = offer_of(1, 0, 3, "ten");
    one.flags = 16;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_UNSUPPORTED);
    one.flags = BLK_OFFER_LABEL;
    one.label = 99;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_INVALID);
    one.flags = BLK_OFFER_LABEL | BLK_OFFER_PLACE;
    one.label = 0;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_INVALID);
    one.flags = 0;
    one.edit.id = UINT32_MAX;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_INVALID);
    one.edit.id = 1;
    one.size = 8;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_INVALID);
    // Without its flag nobody looks at the label.
    one = offer_of(1, 0, 3, "ten");
    one.flags = BLK_OFFER_ASKED;
    one.label = 99;
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
    TEST_CHECK(blk_next_edit_set(self.next_edit, NULL) == BLK_OK);
    end_is(&self, 1, BLK_END_IGNORED, BLK_WAY_HIDDEN, NONE);
    // From an app that is newer than the library, also than the one of `cmake/grown.cmake`.
    struct {
        blk_offer offer;
        uint64_t more[8];
    } newer = {.offer = offer_of(1, 0, 3, "ten"), .more = {[7] = 1}};
    newer.offer.size = sizeof(newer);
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &newer.offer) == BLK_UNSUPPORTED);
    no_ends(&self);
    // What changes nothing is no edit, and ends the one before.
    offer(&self, 5, 0, 3, "ten", 0);
    one = offer_of(6, 0, 3, "one");
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_NOTHING_TO_DO);
    end_is(&self, 5, BLK_END_IGNORED, BLK_WAY_HIDDEN, NONE);
    no_ends(&self);
    blk_next_edit_end end = {.size = 4};
    TEST_CHECK(blk_next_edit_end_get(self.next_edit, &end) == BLK_INVALID);
    go_close(&self);
}

// The place of a label that is gone counts for nothing, also when it was after the end (#493).
static void a_label_is_deleted(void) {
    static const uint32_t others[] = {0, BLK_OFFER_RENAME, BLK_OFFER_ASKED};
    for (uint32_t index = 0; index < 3; index += 1) {
        static go_world self;
        go_open(&self, "foo bar baz");
        blk_offer one = offer_of(1, 0, 3, "ten");
        one.flags = BLK_OFFER_LABEL | others[index];
        one.label = 9;
        TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
        const blk_edit out = {.start = 4, .end = 11};
        const blk_command command = {.size = sizeof(command), .edits = &out, .count = 1};
        TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
        TEST_CHECK(key(&self) == BLK_KEY_JUMP);
        TEST_CHECK(show(&self, 0, BLK_WAY_MARK) == 1);
        TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
        TEST_CHECK(show(&self, 0, BLK_WAY_WORDS) == 0);
        TEST_CHECK(key(&self) == BLK_KEY_ACCEPT);
        TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_OK);
        text_is(&self.world, "ten ");
        go_close(&self);
    }
}

// After its label the edit is told where it is, and Tab goes there before it writes (#495).
static void a_label_far_from_its_edit(void) {
    for (uint32_t is_up = 0; is_up < 2; is_up += 1) {
        static go_world self;
        go_open_wide(&self, view_world_lines(30), 100);
        const uint32_t line = is_up == 1 ? 0U : 20U;
        const uint32_t label = 20U - line;
        const uint32_t side = is_up == 1 ? BLK_SIDE_ABOVE : BLK_SIDE_BELOW;
        const uint32_t label_side = is_up == 1 ? BLK_SIDE_BELOW : BLK_SIDE_ABOVE;
        view_world_cursor(&self.world, line * LINE_BYTES);
        const uint64_t top = is_up == 1 ? 0 : 18U * WORLD_ROW;
        TEST_CHECK(blk_view_scroll_set(self.world.view, top, 0) == BLK_OK);
        blk_offer one = offer_of(1, line * LINE_BYTES, (line * LINE_BYTES) + 3U, "ten");
        one.flags = BLK_OFFER_LABEL;
        one.label = label * LINE_BYTES;
        TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
        told(&self, BLK_WAY_LABEL, label_side, label, BLK_KEY_JUMP);
        TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
        TEST_CHECK(cursor_of(&self) == label * LINE_BYTES);
        told(&self, BLK_WAY_WORDS, side, line, BLK_KEY_JUMP);
        // It is seen beside the line of the label.
        blk_next_edit_shown shown = {.size = sizeof(shown)};
        TEST_CHECK(blk_next_edit_show(self.next_edit, 0, &shown) == BLK_OK);
        TEST_CHECK(shown.boxes_count > 0);
        // The same one again goes on without its label.
        TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
        told(&self, BLK_WAY_WORDS, side, line, BLK_KEY_JUMP);
        TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
        TEST_CHECK(cursor_of(&self) == line * LINE_BYTES);
        told(&self, BLK_WAY_WORDS, BLK_SIDE_SEEN, line, BLK_KEY_ACCEPT);
        // Another one has its label again.
        one.edit.id = 2;
        TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
        told(&self, BLK_WAY_LABEL, label_side, label, BLK_KEY_JUMP);
        go_close(&self);
    }
}

// If all of the edit is on the screen when the label goes, one more Tab is enough.
static void a_label_beside_its_edit(void) {
    static go_world self;
    go_open(&self, view_world_lines(30));
    blk_offer one = offer_of(1, 12, 15, "ten");
    one.flags = BLK_OFFER_LABEL;
    one.label = 4;
    view_world_cursor(&self.world, 100);
    TEST_CHECK(blk_next_edit_offer(self.next_edit, &one) == BLK_OK);
    TEST_CHECK(key(&self) == BLK_KEY_JUMP);
    TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
    told(&self, BLK_WAY_WORDS, BLK_SIDE_SEEN, 3, BLK_KEY_ACCEPT);
    go_close(&self);
}

// Asking what Tab does changes nothing, wherever the cursor is (#496).
static void asking_changes_nothing(void) {
    for (uint32_t is_asked = 0; is_asked < 2; is_asked += 1) {
        static go_world self;
        go_open(&self, view_world_lines(30));
        offer(&self, 1, 80, 83, "abc", 0);
        TEST_CHECK(show(&self, BLK_SHOW_MARKS, BLK_WAY_MARK) == 1);
        TEST_CHECK(blk_next_edit_jump(self.next_edit) == BLK_OK);
        TEST_CHECK(show(&self, BLK_SHOW_MARKS, BLK_WAY_WORDS) == 0);
        view_world_cursor(&self.world, 0);
        if (is_asked == 1) TEST_CHECK(key(&self) == BLK_KEY_JUMP);
        view_world_cursor(&self.world, 80);
        TEST_CHECK(key(&self) == BLK_KEY_ACCEPT);
        TEST_CHECK(show(&self, BLK_SHOW_MARKS, BLK_WAY_WORDS) == 0);
        // Once it is shown with the cursor away, the person has to go there again.
        view_world_cursor(&self.world, 0);
        TEST_CHECK(show(&self, BLK_SHOW_MARKS, BLK_WAY_MARK) == 0);
        view_world_cursor(&self.world, 80);
        TEST_CHECK(key(&self) == BLK_KEY_JUMP);
        go_close(&self);
    }
}

// The rows of now --------------------------------------------------------------------------------

typedef struct moved_case {
    const char *text;
    uint32_t top;     // The row at the top of the screen.
    uint32_t columns; // After it was painted with 2.
    uint32_t removed; // Bytes that the app takes out from the start.
    uint32_t start;   // Of the edit.
    uint32_t end;
} moved_case;

static void moved_open(go_world *self, const moved_case *one) {
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_ON;
    settings.width = 2U * (uint32_t)WORLD_COLUMN;
    view_world_open(&self->world, one->text, &settings);
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor,
        .boxes_max = 64};
    TEST_CHECK(blk_next_edit_create(&options, &self->next_edit) == BLK_OK);
    (void)view_world_frame(&self->world);
    TEST_CHECK(blk_view_scroll_set(self->world.view, one->top * WORLD_ROW, 0) == BLK_OK);
    (void)view_world_frame(&self->world);
    settings.width = one->columns * (uint32_t)WORLD_COLUMN;
    TEST_CHECK(blk_view_settings_set(self->world.view, &settings) == BLK_OK);
    const blk_edit out = {.start = 0, .end = one->removed};
    const blk_command command = {.size = sizeof(command), .edits = &out, .count = 1};
    if (one->removed == 0) return;
    TEST_CHECK(blk_document_edit(self->world.document, &command, NULL) == BLK_OK);
}

// The lines wrap in another way, or there is less text above, and nobody painted it yet. The rows
// that were counted before are of nothing now (#788).
static void before_the_next_frame(void) {
    static const moved_case cases[] = {
        {.text = "aaa\naaa", .top = 1, .columns = 26, .start = 7, .end = 7},
        {.text = "aaaa\n\n aaaa", .top = 1, .columns = 20, .start = 8, .end = 8},
        {.text = "aaaaa\n\na", .top = 2, .columns = 2, .removed = 4, .start = 3, .end = 4},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        uint32_t keys[2];
        for (uint32_t is_painted = 0; is_painted < 2; is_painted += 1) {
            static go_world self;
            moved_open(&self, &cases[index]);
            if (is_painted == 1) (void)view_world_frame(&self.world);
            offer(&self, 1, cases[index].start, cases[index].end, "b", BLK_OFFER_ASKED);
            keys[is_painted] = key(&self);
            go_close(&self);
        }
        TEST_CHECK(keys[0] == BLK_KEY_ACCEPT && keys[1] == BLK_KEY_ACCEPT);
    }
}

// A slow and simple one -------------------------------------------------------------------------

#define MODEL_LINES 40U
#define MODEL_ENDS 8U

typedef struct model_end {
    uint32_t id;
    uint32_t ending;
    uint32_t next;
    bool was_shown;
} model_end;

// All the edits change the three digits of one line, and nothing else changes the text but blanks
// at the start of the last line. A label is after the digits of a line, or after those blanks but
// one, so it goes with them.
typedef struct model {
    model_end ends[MODEL_ENDS];
    uint32_t ends_count;
    uint32_t lost;
    uint32_t cursor_line;
    uint32_t id;
    uint32_t line;  // Of the edit.
    uint32_t label; // The line of its label.
    uint32_t blanks;
    bool is_there;
    bool is_shown;
    bool is_jumped;
    bool has_label;
    bool is_past_label;
    uint32_t touched; // How many times the text changed after it.
    bool wants_mark;
    bool flows; // Nothing was written since one was accepted, or since the person asked.
    bool is_changed[MODEL_LINES];
} model;

static void model_ends(model *self, uint32_t ending, uint32_t next) {
    if (!self->is_there) return;
    if (self->ends_count == MODEL_ENDS) {
        memmove(self->ends, &self->ends[1], (MODEL_ENDS - 1U) * sizeof(self->ends[0]));
        self->ends_count -= 1U;
        self->lost += 1U;
    }
    const bool is_ignored = ending == BLK_END_REJECTED && !self->is_shown;
    self->ends[self->ends_count] = (model_end){.id = self->id,
        .ending = is_ignored ? BLK_END_IGNORED : ending,
        .next = next,
        .was_shown = self->is_shown};
    self->ends_count += 1U;
    self->is_there = false;
    self->is_shown = false;
    self->is_jumped = false;
}

static bool model_is_near(const model *self) {
    const uint32_t line = self->has_label ? self->label : self->line;
    return self->cursor_line + 1U >= line && self->cursor_line <= line + 1U;
}

static bool model_is_mark(const model *self) {
    if (self->has_label) return false;
    const bool is_jumped = self->is_jumped && model_is_near(self);
    return (self->wants_mark || self->touched > 0) && !is_jumped && !self->flows;
}

static uint32_t model_key(const model *self) {
    if (!self->is_there) return BLK_KEY_NONE;
    if (model_is_mark(self)) return BLK_KEY_JUMP;
    return model_is_near(self) ? BLK_KEY_ACCEPT : BLK_KEY_JUMP;
}

static uint32_t random_next(uint32_t *seed, uint32_t top) {
    *seed = (*seed * 1103515245U) + 12345U;
    return (*seed >> 16U) % top;
}

static uint64_t line_start(const go_world *self, uint32_t line) {
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_text *text = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
    return start;
}

static void model_ends_check(const go_world *self, model *expected) {
    for (uint32_t index = 0; index < expected->ends_count; index += 1) {
        const model_end *own = &expected->ends[index];
        blk_next_edit_end end = {.size = sizeof(end)};
        TEST_CHECK(blk_next_edit_end_get(self->next_edit, &end) == BLK_OK);
        TEST_CHECK(end.id == own->id && end.ending == own->ending && end.next == own->next);
        TEST_CHECK((end.way != BLK_WAY_HIDDEN) == own->was_shown);
        TEST_CHECK(end.lost == (index == 0 ? expected->lost : 0));
    }
    no_ends(self);
    expected->ends_count = 0;
    expected->lost = 0;
}

static void model_offer(const go_world *self, model *expected, uint32_t *seed) {
    const uint32_t line = random_next(seed, MODEL_LINES);
    if (expected->is_changed[line]) return;
    const bool is_same = expected->is_there && random_next(seed, 4) == 0;
    const uint32_t id = is_same ? expected->id : expected->id + 1U;
    const uint64_t start = line_start(self, line);
    static const uint32_t others[] = {0, 0, BLK_OFFER_RENAME, BLK_OFFER_ASKED};
    blk_offer one = offer_of(id, start, start + 3U, "abc");
    one.flags = others[random_next(seed, 4)];
    const bool is_in_blanks = expected->blanks > 0 && random_next(seed, 2) == 0;
    const uint32_t label = is_in_blanks ? MODEL_LINES : random_next(seed, MODEL_LINES);
    const bool has_label = random_next(seed, 2) == 0;
    if (has_label) {
        one.flags |= BLK_OFFER_LABEL;
        one.label = line_start(self, label) + (is_in_blanks ? expected->blanks - 1U : 3U);
    }
    TEST_CHECK(blk_next_edit_offer(self->next_edit, &one) == BLK_OK);
    if ((one.flags & BLK_OFFER_ASKED) != 0) expected->flows = true;
    if (!is_same) {
        model_ends(expected, BLK_END_IGNORED, id);
        expected->wants_mark = false; // As the app says when it is shown.
        expected->is_past_label = false;
    }
    expected->has_label = has_label && !expected->is_past_label;
    expected->label = label;
    expected->id = id;
    expected->line = line;
    expected->is_there = true;
    expected->touched = 0;
}

// Writes some blanks, or takes all of them out with the label that is in them.
static void model_blanks(const go_world *self, model *expected, uint32_t *seed) {
    const uint64_t start = line_start(self, MODEL_LINES);
    const bool goes = random_next(seed, 3) == 0 && expected->blanks > 0;
    const blk_edit blanks = {.start = start,
        .end = start + (goes ? expected->blanks : 0),
        .text = (const uint8_t *)"    ",
        .text_bytes = goes ? 0 : 4};
    const blk_command command = {.size = sizeof(command), .edits = &blanks, .count = 1};
    TEST_CHECK(blk_document_edit(self->world.document, &command, NULL) == BLK_OK);
    expected->blanks = goes ? 0 : expected->blanks + 4U;
    if (goes && expected->label == MODEL_LINES) expected->has_label = false;
    expected->touched += 1U;
    expected->flows = false;
    // One that nobody writes goes away after 20 commands.
    if (expected->touched > 20) model_ends(expected, BLK_END_IGNORED, NONE);
}

static void model_show(const go_world *self, model *expected, uint32_t *seed) {
    const bool wants_mark = random_next(seed, 3) == 0;
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    TEST_CHECK(
        blk_next_edit_show(self->next_edit, wants_mark ? BLK_SHOW_MARKS : 0, &shown) == BLK_OK);
    expected->wants_mark = wants_mark;
    TEST_CHECK((shown.way == BLK_WAY_HIDDEN) == !expected->is_there);
    TEST_CHECK(shown.is_first == (expected->is_there && !expected->is_shown ? 1U : 0U));
    if (expected->is_there) {
        TEST_CHECK((shown.way == BLK_WAY_MARK) == model_is_mark(expected));
        TEST_CHECK((shown.way == BLK_WAY_LABEL) == expected->has_label);
        TEST_CHECK(shown.line == (expected->has_label ? expected->label : expected->line));
        TEST_CHECK(shown.side != BLK_SIDE_SEEN || shown.boxes_count > 0);
        // From far, only what is on the screen is accepted.
        const bool is_far = shown.side != BLK_SIDE_SEEN && !model_is_near(expected);
        TEST_CHECK(!is_far || key(self) == BLK_KEY_JUMP);
    }
    expected->is_shown = expected->is_there;
    // The person sees it from another place.
    if (!model_is_near(expected)) expected->is_jumped = false;
}

static void model_step(go_world *self, model *expected, uint32_t *seed) {
    const uint32_t step = random_next(seed, 8);
    // An app may ask at any time, and nothing changes.
    if (random_next(seed, 2) == 0) (void)key(self);
    if (step == 0) model_offer(self, expected, seed);
    if (step == 1) {
        expected->cursor_line = random_next(seed, 3) == 0 ? expected->line
                                                          : random_next(seed, MODEL_LINES);
        view_world_cursor(&self->world, line_start(self, expected->cursor_line));
    }
    if (step == 2) model_blanks(self, expected, seed);
    if (step == 3) model_show(self, expected, seed);
    if (step == 4 && random_next(seed, 4) == 0) {
        const blk_result result = blk_next_edit_reject(self->next_edit);
        TEST_CHECK(result == (expected->is_there ? BLK_OK : BLK_NOTHING_TO_DO));
        model_ends(expected, BLK_END_REJECTED, NONE);
    }
    if (step == 5) model_ends_check(self, expected);
    if (step < 6) return;
    // One after another, it also depends on what is on the screen.
    const uint32_t found = key(self);
    const bool is_seen = expected->flows && expected->is_there && found == BLK_KEY_ACCEPT;
    const uint32_t usual = model_key(expected);
    const uint32_t wanted = is_seen ? BLK_KEY_ACCEPT : usual;
    TEST_CHECK(found == wanted);
    if (wanted == BLK_KEY_JUMP) {
        TEST_CHECK(blk_next_edit_jump(self->next_edit) == BLK_OK);
        if (expected->has_label) {
            // It is as any other edit from here on, after another one.
            expected->cursor_line = expected->label;
            expected->has_label = false;
            expected->is_past_label = true;
            expected->flows = true;
        } else {
            expected->cursor_line = expected->line;
            expected->is_jumped = true;
        }
    } else if (wanted == BLK_KEY_ACCEPT) {
        TEST_CHECK(blk_next_edit_accept(self->next_edit, NULL) == BLK_OK);
        expected->is_changed[expected->line] = true;
        expected->cursor_line = expected->line;
        expected->flows = true;
        model_ends(expected, BLK_END_ACCEPTED, NONE);
    }
}

static void by_chance(void) {
    for (uint32_t first = 1; first <= 40; first += 1) {
        static go_world self;
        go_open(&self, view_world_lines(MODEL_LINES + 1U));
        model expected = {.id = 1, .ends_count = 0};
        uint32_t seed = first;
        for (uint32_t step = 0; step < 300; step += 1) model_step(&self, &expected, &seed);
        model_ends_check(&self, &expected);
        go_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(two_tabs),
        TEST_CASE(when_it_indents),
        TEST_CASE(the_edges_of_the_screen),
        TEST_CASE(a_mark_until_one_goes),
        TEST_CASE(a_place_and_a_label),
        TEST_CASE(how_they_end),
        TEST_CASE(what_is_refused),
        TEST_CASE(a_label_is_deleted),
        TEST_CASE(a_label_far_from_its_edit),
        TEST_CASE(a_label_beside_its_edit),
        TEST_CASE(asking_changes_nothing),
        TEST_CASE(before_the_next_frame),
        TEST_CASE(by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
