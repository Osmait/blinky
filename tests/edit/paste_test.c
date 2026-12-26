#include "edit/paste.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/spots.h"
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
            const uint64_t from = bk_spot_byte(&reader, copied[part].range.anchor);
            uint64_t bytes = bk_spot_byte(&reader, copied[part].range.place) - from;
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

// The model of cut: what each selection has goes, and the line of an empty one does if no selection
// has a byte of it. What goes is what was copied, but for the line breaks of whole lines.
typedef struct cut_model {
    char text[TEXT_MAX];
    uint32_t size;
    bool goes[TEXT_MAX];
    uint32_t parts[4][3]; // Where it starts and ends, and whether it is a line.
    uint32_t parts_count;
} cut_model;

static void model_part(cut_model *self, uint32_t start, uint32_t end, bool is_line) {
    uint32_t at = self->parts_count;
    for (; at > 0 && self->parts[at - 1U][0] > start; at -= 1U) {
        (void)memcpy(self->parts[at], self->parts[at - 1U], sizeof(self->parts[0]));
    }
    self->parts[at][0] = start;
    self->parts[at][1] = end;
    self->parts[at][2] = is_line ? 1U : 0U;
    self->parts_count += 1U;
}

static void model_cut_line(cut_model *self, uint32_t place) {
    uint32_t start = place;
    uint32_t end = place;
    while (start > 0 && self->text[start - 1U] != '\n') start -= 1U;
    while (end < self->size && self->text[end] != '\n') end += 1U;
    const bool has_break = end < self->size;
    for (uint32_t at = start; at < end + (has_break ? 1U : 0U); at += 1U) {
        if (self->goes[at]) return; // Of a selection, or of another empty one.
    }
    for (uint32_t part = 0; part < self->parts_count; part += 1U) {
        // The last line may be empty, and then no byte of it says that it goes already.
        if (self->parts[part][2] == 1U && self->parts[part][0] == start) return;
    }
    model_part(self, start, end, true);
    for (uint32_t at = start; at < end; at += 1U) self->goes[at] = true;
    if (has_break) self->goes[end] = true;
    if (!has_break && start > 0) self->goes[start - 1U] = true;
}

static void model_cut(cut_model *self, uint32_t places[4][2], uint32_t count) {
    self->parts_count = 0;
    (void)memset(self->goes, 0, sizeof(self->goes));
    for (uint32_t index = 0; index < count; index += 1U) {
        const uint32_t start = places[index][0];
        const uint32_t end = places[index][1];
        if (start == end) continue;
        model_part(self, start, end, false);
        for (uint32_t at = start; at < end; at += 1U) self->goes[at] = true;
    }
    // From the first line, as the break before the last one may be of the line before it.
    for (uint32_t place = 0; place <= self->size; place += 1U) {
        for (uint32_t index = 0; index < count; index += 1U) {
            const bool is_here = places[index][0] == place && places[index][1] == place;
            if (is_here) model_cut_line(self, place);
        }
    }
    uint32_t left = 0;
    for (uint32_t at = 0; at < self->size; at += 1U) {
        if (!self->goes[at]) self->text[left++] = self->text[at];
    }
    self->text[left] = '\0';
}

// Selections that do not touch, in the order of the text, and how many.
static uint32_t cut_places(test_random *random, uint32_t size, uint32_t places[4][2]) {
    uint32_t count = 0;
    uint32_t at = test_random_next(random) % 3U;
    while (at <= size && count < 4U) {
        uint32_t end = at;
        if (test_random_next(random) % 2U == 0) end += 1U + (test_random_next(random) % 5U);
        if (end > size) end = size;
        places[count][0] = at;
        places[count][1] = end;
        count += 1U;
        at = end + 1U + (test_random_next(random) % 4U);
    }
    return count;
}

static void what_is_cut_is_what_was_copied(void) {
    test_random random = {.state = 477};
    for (uint32_t round = 0; round < 20000U; round += 1U) {
        cut_model model = {.size = test_random_next(&random) % 14U};
        for (uint32_t at = 0; at < model.size; at += 1U) {
            model.text[at] = test_random_next(&random) % 4U == 0 ? '\n' : (char)('a' + at);
        }
        uint32_t places[4][2];
        const uint32_t count = cut_places(&random, model.size, places);
        if (count == 0) continue;
        world self;
        world_open(&self, model.text);
        bk_reader reader = bk_document_reader(self.document);
        bk_selection selections[4];
        const uint32_t turn = test_random_next(&random) % count;
        for (uint32_t index = 0; index < count; index += 1U) {
            const uint32_t *place = places[(index + turn) % count];
            selections[index] = (bk_selection){
                .anchor = bk_spot_at(&reader, place[0]), .place = bk_spot_at(&reader, place[1])};
        }
        (void)bk_editor_select(&self.editor, selections, count);
        model_cut(&model, places, count);
        bk_copied copied[4];
        TEST_CHECK(bk_paste_copied(&self.editor, copied, 4) == model.parts_count);
        for (uint32_t part = 0; part < model.parts_count; part += 1U) {
            const bk_selection range = copied[part].range;
            TEST_CHECK(bk_spot_byte(&reader, range.anchor) == model.parts[part][0]);
            TEST_CHECK(bk_spot_byte(&reader, range.place) == model.parts[part][1]);
            TEST_CHECK(copied[part].is_line == (model.parts[part][2] == 1U));
        }
        const bk_result result = bk_editor_do(&self.editor, &(bk_do){.kind = BK_DO_CUT}).result;
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        reader = bk_document_reader(self.document);
        app_text_check(&reader, model.text);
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
        TEST_CASE(what_is_cut_is_what_was_copied),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
