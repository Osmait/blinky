// Replacing all in several rounds, after what a person may do before, against a slow model.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 8192U
#define SESSIONS 1500U

typedef struct text_copy {
    uint8_t text[TEXT_MAX];
    uint32_t size;
} text_copy;

typedef struct box {
    view_world world;
    blk_finding *finding;
    uint32_t edits_max; // Of a round.
    test_random random;
} box;

static uint32_t draw(box *self, uint32_t below) {
    TEST_CHECK(below > 0);
    return test_random_next(&self->random) % below;
}

static void box_open(box *self, const char *text, uint32_t edits_max) {
    view_world_open(&self->world, text, NULL);
    self->edits_max = edits_max;
    const blk_finding_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .text_bytes_max = 64,
        .matches_max = 64,
        .edits_max = edits_max,
        .written_bytes_max = 256};
    TEST_CHECK(blk_finding_create(&options, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->world.editor) == BLK_OK);
}

static void box_close(box *self) {
    blk_finding_destroy(self->finding);
    view_world_close(&self->world);
}

static void box_wait(box *self) {
    uint32_t calls = 0;
    while (blk_finding_step(self->finding, 256) == 0) {
        calls += 1;
        TEST_CHECK(calls < 100000);
    }
}

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void read_all(const box *self, text_copy *to) {
    uint64_t size = 0;
    const blk_text *now = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(now, 0, to->text, sizeof(to->text), &size) == BLK_OK);
    TEST_CHECK(size < sizeof(to->text));
    to->size = (uint32_t)size;
}

// Every `foo` is `instead`, and it says how many there were.
static uint32_t model(const text_copy *from, const char *instead, text_copy *to) {
    const uint32_t size = (uint32_t)strlen(instead);
    uint32_t count = 0;
    to->size = 0;
    for (uint32_t at = 0; at < from->size;) {
        TEST_CHECK(to->size + size + 1U < TEXT_MAX);
        const bool is_match = from->size - at >= 3U && memcmp(&from->text[at], "foo", 3) == 0;
        (void)memcpy(&to->text[to->size], is_match ? (const void *)instead : &from->text[at],
            is_match ? size : 1U);
        to->size += is_match ? size : 1U;
        at += is_match ? 3U : 1U;
        count += is_match ? 1U : 0U;
    }
    return count;
}

// Without the blanks of the lines that have nothing else: one round takes out the ones of Enter.
static void without_blanks(text_copy *self) {
    uint32_t size = 0;
    uint32_t start = 0;
    bool is_blank = true;
    for (uint32_t at = 0; at < self->size; at += 1) {
        const uint8_t byte = self->text[at];
        if (byte == '\n' && is_blank) size = start;
        self->text[size] = byte;
        size += 1;
        if (byte == '\n') start = size;
        is_blank = byte == '\n' || (is_blank && byte == ' ');
    }
    self->size = is_blank ? start : size;
}

static bool is_same(const text_copy *one, const text_copy *other) {
    return one->size == other->size && memcmp(one->text, other->text, one->size) == 0;
}

static blk_result replace_all(box *self, const char *written) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_LOOPING | BLK_FINDING_MATCHING_CASE,
        .text = piece("foo"),
        .replacement = piece(written)};
    TEST_CHECK(blk_finding_change(self->finding, &asked) == BLK_OK);
    box_wait(self);
    TEST_CHECK(blk_finding_do(self->finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    box_wait(self);
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
    return state.result;
}

// `written` goes in the box, and the document has `instead`.
static void replace_and_check(box *self, const char *written, const char *instead) {
    static text_copy before;
    static text_copy wanted;
    static text_copy found;
    read_all(self, &before);
    const uint32_t count = model(&before, instead, &wanted);
    TEST_CHECK(replace_all(self, written) == BLK_OK);
    read_all(self, &found);
    if (count <= self->edits_max) {
        without_blanks(&wanted);
        without_blanks(&found);
    }
    TEST_CHECK(is_same(&found, &wanted));
    if (count == 0) return;
    TEST_CHECK(view_world_run(&self->world, BLK_DO_UNDO, NULL) == BLK_OK);
    read_all(self, &found);
    TEST_CHECK(is_same(&found, &before));
}

static blk_result put_snippet(box *self, const char *text) {
    const blk_snippet snippet = {.size = sizeof(snippet), .text = piece(text)};
    return blk_editor_snippet(self->world.editor, &snippet, NULL);
}

static void enter(box *self) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)"\n",
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self->world.editor, &command, NULL) == BLK_OK);
}

// The next edit takes out the indentation that Enter left (#155).
static void after_an_enter(void) {
    static box self;
    box_open(&self, "    a\n    foo foo foo\n    foo foo\n    foo", 2);
    view_world_cursor(&self.world, 5);
    enter(&self);
    view_world_cursor(&self.world, 15); // The box does it when it goes to a match.
    replace_and_check(&self, "bar!", "bar!");
    box_close(&self);
}

// The document writes less bytes than it was given (#155).
static void with_two_letters_in_a_line_break(void) {
    static box self;
    box_open(&self, "foo foo foo foo foo", 2);
    replace_and_check(&self, "a\r\nb", "a\nb");
    box_close(&self);
}

// It ended after the first round, and the group of undo with it (#160).
static void with_a_snippet_open(void) {
    static box self;
    box_open(&self, "\nfoo foo foo foo foo foo", 2);
    view_world_cursor(&self.world, 0);
    TEST_CHECK(put_snippet(&self, "for (${1:i}; $1 < ${2:n}; $1)") == BLK_OK);
    replace_and_check(&self, "bar", "bar");
    box_close(&self);
}

// What goes in the range of the cursor goes to the other ones too.
static void with_linked_ranges(void) {
    static box self;
    box_open(&self, "foo foo foo foo foo", 1);
    const blk_range ranges[] = {{.start = 0, .end = 3}, {.start = 8, .end = 11}};
    view_world_cursor(&self.world, 1);
    TEST_CHECK(blk_editor_link(self.world.editor, ranges, 2, NULL, NULL) == BLK_OK);
    replace_and_check(&self, "ab", "ab");
    box_close(&self);
}

static uint64_t draw_place(box *self) {
    const uint64_t end = blk_text_end(blk_document_text(self->world.document)).byte;
    return draw(self, (uint32_t)end + 1U);
}

static void act(box *self) {
    static const char *const words[] = {"foo", " ", "x", "foo foo", "(", "\"", "fo"};
    static const char *const templates[] = {
        "$1 foo $1 ${2:foo}$0", "for (${1:i}; $1 < ${2:n}; $1) {\n\tfoo\n}", "<$1>foo</$1>"};
    static const uint32_t kinds[] = {
        BLK_DO_DELETE_LEFT, BLK_DO_DOWN, BLK_DO_END, BLK_DO_UNDO, BLK_DO_REDO, BLK_DO_DUPLICATE};
    const uint32_t what = draw(self, 10);
    if (what < 3) (void)view_world_run(&self->world, BLK_DO_TYPE, words[draw(self, 7)]);
    if (what == 3 || what == 4) enter(self);
    if (what == 5) (void)view_world_run(&self->world, kinds[draw(self, 6)], NULL);
    if (what == 6) (void)put_snippet(self, templates[draw(self, 3)]);
    if (what == 7) (void)view_world_run(&self->world, BLK_DO_SNIPPET_NEXT, NULL);
    if (what == 8) {
        blk_selection selections[3];
        const uint32_t count = 1U + draw(self, 3);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint64_t place = draw_place(self);
            const uint64_t other = draw(self, 2) == 0 ? place : draw_place(self);
            selections[index] = (blk_selection){.anchor = place, .cursor = other};
        }
        TEST_CHECK(blk_editor_select(self->world.editor, selections, count, NULL) == BLK_OK);
    }
    if (what == 9) {
        static text_copy now;
        read_all(self, &now);
        blk_range ranges[4];
        uint32_t count = 0;
        for (uint32_t at = 0; at + 3U <= now.size && count < 4U; at += 1) {
            if (memcmp(&now.text[at], "foo", 3) != 0) continue;
            ranges[count] = (blk_range){.start = at, .end = at + 3U};
            count += 1;
        }
        if (count == 0) return;
        view_world_cursor(&self->world, ranges[draw(self, count)].start + draw(self, 4));
        (void)blk_editor_link(self->world.editor, ranges, count, NULL, NULL);
    }
}

static void after_anything(void) {
    static box self;
    self.random = (test_random){.state = 155};
    for (uint32_t session = 0; session < SESSIONS; session += 1) {
        box_open(&self, "    foo a\n  foo foo\n\n    b foo\nfoo", 1U + draw(&self, 3));
        const uint32_t count = 1U + draw(&self, 8);
        for (uint32_t step = 0; step < count; step += 1) act(&self);
        static const char *const written[][2] = {
            {"", ""}, {"ab", "ab"}, {"long word", "long word"}, {"a\r\n b", "a\n b"}};
        const uint32_t which = draw(&self, 4);
        replace_and_check(&self, written[which][0], written[which][1]);
        box_close(&self);
    }
}

#define MATCH_LINE "value = value + 1;\n"

typedef struct room_world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_finding *finding;
} room_world;

static uint8_t room_text[1U << 17U];

static void room_open(
    room_world *self, uint32_t lines, uint64_t room_bytes, uint32_t undo_steps_max) {
    const uint32_t line_bytes = sizeof(MATCH_LINE) - 1U;
    TEST_CHECK((uint64_t)lines * line_bytes <= sizeof(room_text));
    for (uint32_t line = 0; line < lines; line += 1) {
        (void)memcpy(&room_text[(size_t)line * line_bytes], MATCH_LINE, line_bytes);
    }
    self->memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = app_allocator(&self->memory);
    const uint64_t bytes = (uint64_t)lines * line_bytes;
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = room_text,
        .text_bytes = bytes,
        .text_bytes_max = bytes + room_bytes,
        .undo_steps_max = undo_steps_max};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = allocator,
        .document = self->document,
        .cursors_max = 16,
        .settings = {.size = sizeof(blk_editor_settings)}};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    const blk_finding_options finding = {.size = sizeof(finding),
        .allocator = allocator,
        .text_bytes_max = 64,
        .matches_max = 64,
        .edits_max = 500,
        .written_bytes_max = 1U << 16U};
    TEST_CHECK(blk_finding_create(&finding, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->editor) == BLK_OK);
}

static void room_close(room_world *self) {
    blk_finding_destroy(self->finding);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static uint64_t room_version(const room_world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

// If it is refused, the text never changed, not even for a while.
static blk_finding_state room_replace_all(room_world *self) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_LOOPING | BLK_FINDING_MATCHING_CASE,
        .text = piece("value"),
        .replacement = piece("Other")};
    TEST_CHECK(blk_finding_change(self->finding, &asked) == BLK_OK);
    while (blk_finding_step(self->finding, 4096) == 0) {
    }
    const uint64_t version = room_version(self);
    TEST_CHECK(blk_finding_do(self->finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    bool has_changed = false;
    while (blk_finding_step(self->finding, 4096) == 0) {
        has_changed = has_changed || room_version(self) != version;
    }
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
    has_changed = has_changed || room_version(self) != version;
    TEST_CHECK(has_changed == (state.result == BLK_OK));
    return state;
}

// Reserving once what it says is enough, with a few rounds and with many (#173).
static void one_reserve_is_enough(void) {
    uint32_t refused = 0;
    uint32_t done = 0;
    for (uint32_t lines = 600; lines <= 6600; lines += 1500) {
        for (uint64_t room_bytes = 64; room_bytes <= UINT64_C(1) << 23U; room_bytes *= 2U) {
            static room_world self;
            room_open(&self, lines, room_bytes, 0);
            blk_finding_state state = room_replace_all(&self);
            if (state.result == BLK_OK) {
                done += 1;
            } else {
                refused += 1;
                TEST_CHECK(state.result == BLK_LIMIT_REACHED);
                TEST_CHECK(state.missing_bytes > 0);
                TEST_CHECK(blk_document_reserve(self.document, state.missing_bytes) == BLK_OK);
                state = room_replace_all(&self);
                TEST_CHECK(state.result == BLK_OK);
            }
            TEST_CHECK(state.missing_bytes == 0);
            room_close(&self);
        }
    }
    TEST_CHECK(refused > 0);
    TEST_CHECK(done > 0);
}

// More memory does not help.
static void more_edits_than_the_steps_of_undo(void) {
    static room_world self;
    room_open(&self, 2000, UINT64_C(1) << 25U, 1200);
    const blk_finding_state state = room_replace_all(&self);
    TEST_CHECK(state.result == BLK_LIMIT_REACHED);
    TEST_CHECK(state.missing_bytes == 0);
    room_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(after_an_enter),
        TEST_CASE(with_two_letters_in_a_line_break),
        TEST_CASE(with_a_snippet_open),
        TEST_CASE(with_linked_ranges),
        TEST_CASE(after_anything),
        TEST_CASE(one_reserve_is_enough),
        TEST_CASE(more_edits_than_the_steps_of_undo),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
