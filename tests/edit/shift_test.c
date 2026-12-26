#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LINES_MAX 6U
#define LINE_MAX 48U
#define TEXT_MAX (LINES_MAX * (LINE_MAX + 1U))

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(world *self, const char *chars, bool is_spaces, bool uses_stops) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, chars, 4096);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 32,
        .text_bytes_max = 512,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 128,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = is_spaces,
            .is_merging_overlaps = true,
            .is_using_tab_stops = uses_stops}};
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

static void world_do(world *self, bk_selection selection, bk_do_kind kind) {
    (void)bk_editor_select(&self->editor, &selection, 1);
    const bk_do command = {.kind = kind};
    (void)bk_editor_do(&self->editor, &command);
}

static bk_selection on(uint32_t anchor_line, uint32_t anchor, uint32_t line, uint32_t place) {
    return (bk_selection){.anchor = {.line = {anchor_line}, .column = anchor},
        .place = {.line = {line}, .column = place}};
}

static void world_check(world *self, const char *expected, bk_selection selection) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
    const bk_selection got = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(bk_spot_is_same(got.anchor, selection.anchor));
    TEST_CHECK(bk_spot_is_same(got.place, selection.place));
}

// The model --------------------------------------------------------------------------------------

typedef struct model {
    char lines[LINES_MAX][LINE_MAX * 2U];
    uint32_t count;
} model;

static uint32_t model_blank(const char *line) {
    uint32_t at = 0;
    while (line[at] == ' ' || line[at] == '\t') at += 1;
    return at;
}

static uint32_t model_shown(const char *line, uint32_t bytes, uint32_t tab) {
    uint32_t shown = 0;
    for (uint32_t at = 0; at < bytes; at += 1) {
        shown = line[at] == '\t' ? shown + tab - shown % tab : shown + 1U;
    }
    return shown;
}

static void model_replace(char *line, uint32_t bytes, const char *with, uint32_t with_bytes) {
    const size_t rest = strlen(&line[bytes]) + 1U; // With its end.
    TEST_CHECK(with_bytes + rest <= (size_t)LINE_MAX * 2U);
    (void)memmove(&line[with_bytes], &line[bytes], rest);
    (void)memcpy(line, with, with_bytes);
}

// One line, as `ShiftCommand` changes it in a language without rules, with a tab of 4 and an
// indentation of 4.
static void model_line(
    char *line, bool is_less, bool is_spaces, bool uses_stops, bool indents_empty) {
    const uint32_t size = (uint32_t)strlen(line);
    const uint32_t blank = model_blank(line);
    if (is_less && blank == 0) return;
    if (!is_less && !indents_empty && size == 0) return;
    char with[LINE_MAX];
    if (!uses_stops) {
        uint32_t end = blank < 4U ? blank : 4U;
        for (uint32_t at = 0; at < end; at += 1) {
            if (line[at] == '\t') end = at + 1U;
        }
        if (is_less) model_replace(line, end, "", 0);
        if (!is_less) model_replace(line, 0, is_spaces ? "    " : "\t", is_spaces ? 4U : 1U);
        return;
    }
    const uint32_t shown = model_shown(line, blank, 4);
    uint32_t stop = (shown / 4U + 1U) * 4U;
    if (is_less) stop = shown == 0 ? 0 : (shown - 1U) / 4U * 4U;
    const uint32_t count = is_spaces ? stop : stop / 4U;
    for (uint32_t at = 0; at < count; at += 1) with[at] = is_spaces ? ' ' : '\t';
    model_replace(line, blank, with, count);
}

// One line with stops and as many cursors.
static void model_cursors(char *line, uint32_t cursors, bool is_less, bool is_spaces) {
    if (cursors == 0) return;
    if (is_less || model_blank(line) > 0) {
        model_line(line, is_less, is_spaces, true, true);
        return;
    }
    char with[LINE_MAX];
    const uint32_t bytes = cursors * (is_spaces ? 4U : 1U);
    for (uint32_t at = 0; at < bytes; at += 1) with[at] = is_spaces ? ' ' : '\t';
    model_replace(line, 0, with, bytes);
}

static void model_text(const model *self, char *text) {
    size_t at = 0;
    for (uint32_t line = 0; line < self->count; line += 1) {
        if (line > 0) text[at++] = '\n';
        const size_t size = strlen(self->lines[line]);
        (void)memcpy(&text[at], self->lines[line], size);
        at += size;
    }
    text[at] = '\0';
}

// Random lines of tabs, spaces and letters, shifted in and out over random selections, against
// the model.
static void lines_shift_as_the_model_says(void) {
    static const char letters[] = "  \t\ta";
    test_random random = {.state = 11};
    for (uint32_t round = 0; round < 400U; round += 1) {
        model self = {.count = 1U + test_random_next(&random) % LINES_MAX};
        for (uint32_t line = 0; line < self.count; line += 1) {
            const uint32_t size = test_random_next(&random) % 9U;
            for (uint32_t at = 0; at < size; at += 1) {
                self.lines[line][at] = letters[test_random_next(&random) % 5U];
            }
            self.lines[line][size] = '\0';
        }
        static char text[TEXT_MAX * 2U];
        model_text(&self, text);
        const bool is_spaces = test_random_next(&random) % 2U == 0;
        const bool uses_stops = test_random_next(&random) % 2U == 0;
        const bool is_less = test_random_next(&random) % 2U == 0;
        world it;
        world_open(&it, text, is_spaces, uses_stops);
        uint32_t first = test_random_next(&random) % self.count;
        uint32_t last = test_random_next(&random) % self.count;
        if (last < first) {
            const uint32_t swap = first;
            first = last;
            last = swap;
        }
        // Whole lines, so that the cursor stays out of the way of what the model knows.
        const uint32_t end = (uint32_t)strlen(self.lines[last]);
        world_do(&it, on(first, 0, last, end), is_less ? BK_DO_OUTDENT : BK_DO_INDENT);
        for (uint32_t line = first; line <= last; line += 1) {
            model_line(self.lines[line], is_less, is_spaces, uses_stops, first == last);
        }
        model_text(&self, text);
        const bk_reader reader = bk_document_reader(it.document);
        app_text_check(&reader, text);
        world_close(&it);
    }
}

// Some cursors, two of them often in the same line. Their edits are over the same blanks, so only
// one stays, but where there are no blanks each one adds its own. What the line before wrote is
// not of this one (#519).
static void cursors_shift_their_lines(void) {
    static const char letters[] = "  \t a";
    test_random random = {.state = 519};
    for (uint32_t round = 0; round < 400U; round += 1) {
        model self = {.count = 3};
        for (uint32_t line = 0; line < self.count; line += 1) {
            const uint32_t size = 1U + test_random_next(&random) % 9U;
            for (uint32_t at = 0; at < size; at += 1) {
                self.lines[line][at] = letters[test_random_next(&random) % 5U];
            }
            self.lines[line][size] = '\0';
        }
        static char text[TEXT_MAX * 2U];
        model_text(&self, text);
        const bool is_spaces = test_random_next(&random) % 2U == 0;
        const bool is_less = test_random_next(&random) % 2U == 0;
        world it;
        world_open(&it, text, is_spaces, true);
        bk_selection cursors[4];
        uint32_t there[3] = {0};
        for (uint32_t index = 0; index < 4U; index += 1) {
            const uint32_t line = test_random_next(&random) % self.count;
            const uint32_t size = (uint32_t)strlen(self.lines[line]);
            const uint32_t column = test_random_next(&random) % (size + 1U);
            cursors[index] = on(line, column, line, column);
            bool is_new = true; // Two in one place are one.
            for (uint32_t other = 0; other < index; other += 1) {
                if (bk_spot_is_same(cursors[other].place, cursors[index].place)) is_new = false;
            }
            there[line] += is_new ? 1U : 0U;
        }
        TEST_CHECK(bk_editor_select(&it.editor, cursors, 4).result == BK_OK);
        const bk_do command = {.kind = is_less ? BK_DO_OUTDENT : BK_DO_INDENT};
        const bk_result result = bk_editor_do(&it.editor, &command).result;
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        for (uint32_t line = 0; line < self.count; line += 1) {
            model_cursors(self.lines[line], there[line], is_less, is_spaces);
        }
        model_text(&self, text);
        const bk_reader reader = bk_document_reader(it.document);
        app_text_check(&reader, text);
        world_close(&it);
    }
}

// Tab --------------------------------------------------------------------------------------------

// On a blank line, the indentation of one level; on a line with it, the next stop.
static void tab_fills_a_blank_line(void) {
    world self;
    world_open(&self, "a\n  \nb", true, true);
    world_do(&self, on(1, 1, 1, 1), BK_DO_TAB);
    world_check(&self, "a\n    \nb", on(1, 4, 1, 4));
    world_do(&self, on(1, 4, 1, 4), BK_DO_TAB);
    world_check(&self, "a\n        \nb", on(1, 8, 1, 8));
    world_close(&self);
}

// A cursor, or a part of one line, goes to the next stop; a tab without spaces.
static void tab_jumps_to_the_next_stop(void) {
    world self;
    world_open(&self, "ab\tc", true, true);
    world_do(&self, on(0, 1, 0, 1), BK_DO_TAB);
    world_check(&self, "a   b\tc", on(0, 4, 0, 4));
    world_do(&self, on(0, 4, 0, 5), BK_DO_TAB);
    world_check(&self, "a       \tc", on(0, 8, 0, 8));
    world_close(&self);
    world_open(&self, "ab", false, true);
    world_do(&self, on(0, 1, 0, 1), BK_DO_TAB);
    world_check(&self, "a\tb", on(0, 2, 0, 2));
    world_close(&self);
}

// A whole line, or several, shift; the start of a selection in the indentation stays.
static void tab_shifts_whole_lines(void) {
    world self;
    world_open(&self, "ab\ncd", true, true);
    world_do(&self, on(0, 0, 0, 2), BK_DO_TAB);
    world_check(&self, "    ab\ncd", on(0, 0, 0, 6));
    world_do(&self, on(0, 5, 1, 1), BK_DO_TAB);
    world_check(&self, "        ab\n    cd", on(0, 9, 1, 5));
    world_do(&self, on(1, 5, 0, 0), BK_DO_OUTDENT);
    world_check(&self, "    ab\ncd", on(1, 1, 0, 0));
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(lines_shift_as_the_model_says),
        TEST_CASE(cursors_shift_their_lines),
        TEST_CASE(tab_fills_a_blank_line),
        TEST_CASE(tab_jumps_to_the_next_stop),
        TEST_CASE(tab_shifts_whole_lines),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
