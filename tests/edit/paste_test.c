#include "edit/paste.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 256U

// The model of `splitLines`: `\r\n` is one line break, and `\r` and `\n` alone are too.
static uint32_t model_lines(const char *text, uint32_t size, uint32_t *starts, uint32_t *ends) {
    uint32_t count = 0;
    uint32_t start = 0;
    for (uint32_t at = 0; at <= size; at += 1) {
        const bool is_end = at == size || text[at] == '\n' || text[at] == '\r';
        if (!is_end) continue;
        starts[count] = start;
        ends[count] = at;
        count += 1;
        if (at + 1U < size && text[at] == '\r' && text[at + 1U] == '\n') at += 1U;
        start = at + 1U;
    }
    return count;
}

static void lines_as_the_model_splits_them(void) {
    static const char letters[] = "a\r\n";
    test_random random = {.state = 3};
    char text[24] = {0};
    uint32_t starts[24];
    uint32_t ends[24];
    for (uint32_t round = 0; round < 20000U; round += 1) {
        const uint32_t size = test_random_next(&random) % (uint32_t)sizeof(text);
        for (uint32_t at = 0; at < size; at += 1) {
            text[at] = letters[test_random_next(&random) % 3U];
        }
        const uint32_t count = model_lines(text, size, starts, ends);
        const uint8_t *bytes = (const uint8_t *)text;
        TEST_CHECK(bk_paste_lines(bytes, size) == count);
        uint32_t at = 0;
        for (uint32_t line = 0; line < count; line += 1) {
            uint32_t next = 0;
            const bk_name name = bk_paste_line(bytes, size, at, &next);
            TEST_CHECK(at == starts[line]);
            TEST_CHECK(name.size == ends[line] - starts[line]);
            at = next;
        }
        TEST_CHECK(at > size);
    }
    TEST_CHECK(bk_paste_lines(NULL, 0) == 1);
}

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(world *self, const char *chars) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, chars, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 16,
        .text_bytes_max = 128,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 64,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .is_overtyping_paste = true,
            .is_cutting_lines = true}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_selection at(uint32_t line, uint32_t anchor, uint32_t place) {
    return (bk_selection){
        .anchor = {.line = {line}, .column = anchor}, .place = {.line = {line}, .column = place}};
}

static void world_paste(world *self, const char *text, bool is_line, bool is_block) {
    const bk_do command = {.kind = BK_DO_PASTE,
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text),
        .is_whole_line_text = is_line,
        .is_block = is_block};
    (void)bk_editor_do(&self->editor, &command);
}

static void world_check(world *self, const char *expected, bk_spot place) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
    const bk_selection selection = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(bk_spot_is_same(selection.place, place));
}

// A line copied without a selection goes before the line, and the cursor stays where it was in
// the text.
static void a_whole_line_goes_before(void) {
    world self;
    world_open(&self, "ab\ncd");
    const bk_selection selection = at(1, 1, 1);
    (void)bk_editor_select(&self.editor, &selection, 1);
    world_paste(&self, "x\n", true, false);
    world_check(&self, "ab\nx\ncd", (bk_spot){{2}, 1});
    world_paste(&self, "y", true, false);
    world_check(&self, "ab\nx\ncyd", (bk_spot){{2}, 2});
    world_close(&self);
}

// One line for each cursor, from the first one in the text to the last.
static void lines_spread_over_the_cursors(void) {
    world self;
    world_open(&self, "a\nb");
    const bk_selection selections[] = {at(1, 1, 1), at(0, 1, 1)};
    (void)bk_editor_select(&self.editor, selections, 2);
    world_paste(&self, "1\n2\n", false, false);
    world_check(&self, "a1\nb2", (bk_spot){{0}, 2});
    self.editor.settings.multi_paste = BK_PASTE_FULL;
    world_paste(&self, "3\n4", false, false);
    world_check(&self, "a13\n4\nb23\n4", (bk_spot){{1}, 1});
    world_close(&self);
}

// A block goes down from the column of the cursor, each line as wide as the widest, with spaces
// up to that column on a short line, and new lines past the end.
static void a_block_keeps_its_column(void) {
    world self;
    world_open(&self, "abcd\nx\nabcd");
    const bk_selection selection = at(0, 2, 2);
    (void)bk_editor_select(&self.editor, &selection, 1);
    world_paste(&self, "1\n22\n3\n4", false, true);
    world_check(&self, "ab1 cd\nx 22\nab3 cd\n  4 ", (bk_spot){{3}, 4});
    world_close(&self);
}

// An empty selection cuts its line, and the last line takes the line break before it.
static void cut_takes_whole_lines(void) {
    world self;
    world_open(&self, "ab\ncd\nef");
    const bk_selection selection = at(1, 1, 1);
    (void)bk_editor_select(&self.editor, &selection, 1);
    const bk_do cut = {.kind = BK_DO_CUT};
    (void)bk_editor_do(&self.editor, &cut);
    world_check(&self, "ab\nef", (bk_spot){{1}, 0});
    const bk_selection last = at(1, 1, 1);
    (void)bk_editor_select(&self.editor, &last, 1);
    (void)bk_editor_do(&self.editor, &cut);
    world_check(&self, "ab", (bk_spot){{0}, 2});
    self.editor.settings.is_cutting_lines = false;
    (void)bk_editor_do(&self.editor, &cut);
    world_check(&self, "ab", (bk_spot){{0}, 2});
    const bk_selection part = at(0, 0, 1);
    (void)bk_editor_select(&self.editor, &part, 1);
    (void)bk_editor_do(&self.editor, &cut);
    world_check(&self, "b", (bk_spot){{0}, 0});
    world_close(&self);
}

typedef struct copy_case {
    const char *name; // Of the test of `viewModelImpl.test.ts`.
    const char *parts[2];
    uint32_t parts_count;
    uint32_t ranges_count;
    uint32_t ranges[3][3]; // The line, and from one column to another.
    bool is_cutting_lines;
} copy_case;

static const copy_case copy_cases[] = {
    {"0/1", {NULL}, 0, 1, {{1, 1, 1}}, false},
    {"0/1 - emptySelectionClipboard", {"line2\n"}, 1, 1, {{1, 1, 1}}, true},
    {"1/1", {"ine2"}, 1, 1, {{1, 1, 5}}, false},
    {"1/1 - emptySelectionClipboard", {"ine2"}, 1, 1, {{1, 1, 5}}, true},
    {"0/2", {NULL}, 0, 2, {{1, 1, 1}, {2, 1, 1}}, false},
    {"0/2 - emptySelectionClipboard", {"line2\n", "line3\n"}, 2, 2, {{1, 1, 1}, {2, 1, 1}}, true},
    {"issue #256039", {"line2\n", "line3\n"}, 2, 2, {{1, 0, 0}, {2, 0, 0}}, true},
    {"1/2", {"ine2"}, 1, 2, {{1, 1, 5}, {2, 1, 1}}, false},
    {"1/2 - emptySelectionClipboard", {"ine2", "line3\n"}, 2, 2, {{1, 1, 5}, {2, 1, 1}}, true},
    {"2/2", {"ine2", "ine3"}, 2, 2, {{1, 1, 5}, {2, 1, 5}}, false},
    {"2/2 reversed", {"ine2", "ine3"}, 2, 2, {{2, 1, 5}, {1, 1, 5}}, false},
    {"0/3 - emptySelectionClipboard", {"line2\n", "line3\n"}, 2, 3,
        {{1, 1, 1}, {1, 2, 2}, {2, 1, 1}}, true},
    // Not in Monaco: an empty one after text that starts on its line copies nothing.
    {"text and nothing on one line", {"i"}, 1, 2, {{1, 1, 2}, {1, 4, 4}}, true},
};

static void copies_as_monaco_does(void) {
    for (uint32_t index = 0; index < sizeof(copy_cases) / sizeof(copy_cases[0]); index += 1) {
        const copy_case *one = &copy_cases[index];
        world self;
        world_open(&self, "\nline2\nline3\nline4\n");
        self.editor.settings.is_cutting_lines = one->is_cutting_lines;
        bk_selection selections[3];
        for (uint32_t range = 0; range < one->ranges_count; range += 1) {
            const uint32_t *place = one->ranges[range];
            selections[range] = at(place[0], place[1], place[2]);
        }
        (void)bk_editor_select(&self.editor, selections, one->ranges_count);
        bk_copied copied[3];
        TEST_CHECK(bk_paste_copied(&self.editor, copied, 3) == one->parts_count);
        const bk_reader reader = bk_document_reader(self.document);
        for (uint32_t part = 0; part < one->parts_count; part += 1) {
            uint8_t text[16];
            const uint64_t from = bk_executor_byte(&reader, copied[part].range.anchor);
            uint64_t bytes = bk_executor_byte(&reader, copied[part].range.place) - from;
            (void)bk_reader_copy(&reader, (bk_byte){(uint32_t)from}, text, bytes);
            if (copied[part].is_line) {
                text[bytes] = '\n';
                bytes += 1;
            }
            TEST_CHECK(bytes == strlen(one->parts[part]));
            TEST_CHECK(memcmp(text, one->parts[part], (size_t)bytes) == 0);
        }
        // Without room, it still says how many there are.
        TEST_CHECK(bk_paste_copied(&self.editor, NULL, 0) == one->parts_count);
        world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(lines_as_the_model_splits_them),
        TEST_CASE(a_whole_line_goes_before),
        TEST_CASE(lines_spread_over_the_cursors),
        TEST_CASE(a_block_keeps_its_column),
        TEST_CASE(cut_takes_whole_lines),
        TEST_CASE(copies_as_monaco_does),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
