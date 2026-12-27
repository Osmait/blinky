// The room that replacing all says that it needs.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

#define MATCH_LINE "value = value + 1;\n"
#define ROUND_EDITS 100U
#define NODE_BYTES 3584U // `BK_DOCUMENT_NODE_BYTES`.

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
        .cursors_max = 16};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    const blk_finding_options finding = {.size = sizeof(finding),
        .allocator = allocator,
        .text_bytes_max = 64,
        .matches_max = 64,
        .edits_max = ROUND_EDITS,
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
    for (uint32_t lines = 120; lines <= 1320; lines += 300) {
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

// What a match takes out is one piece, which needs no tree. So replacing all asks for a little more
// than half a node for each match, and for less than twice what is enough (#260).
static void it_asks_for_what_it_needs(void) {
    static const uint32_t sizes[] = {2500, 4500, 6500};
    for (uint32_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index += 1) {
        const uint32_t lines = sizes[index];
        static room_world self;
        room_open(&self, lines, 64, 0);
        const blk_finding_state state = room_replace_all(&self);
        TEST_CHECK(state.result == BLK_LIMIT_REACHED);
        room_close(&self);
        const uint64_t asked = state.missing_bytes;
        TEST_CHECK(asked < 2U * (uint64_t)lines * NODE_BYTES * 6U / 10U);
        room_open(&self, lines, asked / 2U, 0);
        TEST_CHECK(room_replace_all(&self).result == BLK_LIMIT_REACHED);
        room_close(&self);
        room_open(&self, lines, asked, 0);
        TEST_CHECK(room_replace_all(&self).result == BLK_OK);
        room_close(&self);
    }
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

static void room_key(room_world *self, uint32_t kind, const char *letter) {
    const blk_piece text = piece(letter);
    const blk_editor_command key = {.size = sizeof(key),
        .kind = kind,
        .flags = kind == BLK_DO_TYPE ? BLK_HOW_KEYBOARD : 0U,
        .text = text.text,
        .text_bytes = text.text_bytes};
    TEST_CHECK(blk_editor_do(self->editor, &key, NULL) == BLK_OK);
}

// Replacing all was refused, or stopped before it wrote, in the middle of a word: one undo takes
// back all of the word.
static void a_refused_one_ends_no_word(void) {
    for (uint32_t run = 0; run < 3; run += 1) {
        static room_world self;
        room_open(&self, 2000, UINT64_C(1) << 25U, 1200);
        const blk_finding_asked asked = {
            .size = sizeof(asked), .text = piece("value"), .replacement = piece("Other")};
        TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
        while (blk_finding_step(self.finding, 4096) == 0) {
        }
        const blk_selection top = {.anchor = 0, .cursor = 0};
        TEST_CHECK(blk_editor_select(self.editor, &top, 1, NULL) == BLK_OK);
        room_key(&self, BLK_DO_TYPE, "x");
        while (blk_finding_step(self.finding, 4096) == 0) {
        }
        if (run > 0) {
            TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
            (void)blk_finding_step(self.finding, 1);
            if (run == 2) blk_finding_close(self.finding);
            while (run == 1 && blk_finding_step(self.finding, 4096) == 0) {
            }
        }
        room_key(&self, BLK_DO_TYPE, "y");
        uint8_t text[2];
        uint64_t size = 0;
        const blk_text *now = blk_document_text(self.document);
        TEST_CHECK(blk_text_read(now, 0, text, sizeof(text), &size) == BLK_OK);
        TEST_CHECK(text[0] == 'x' && text[1] == 'y');
        room_key(&self, BLK_DO_UNDO, "");
        now = blk_document_text(self.document);
        TEST_CHECK(blk_text_read(now, 0, text, sizeof(text), &size) == BLK_OK);
        TEST_CHECK(text[0] == 'v' && text[1] == 'a');
        room_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(one_reserve_is_enough),
        TEST_CASE(it_asks_for_what_it_needs),
        TEST_CASE(more_edits_than_the_steps_of_undo),
        TEST_CASE(a_refused_one_ends_no_word),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
