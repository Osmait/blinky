#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LINES_MAX 6U
#define LINE_MAX 4U
#define TEXT_MAX (2U * LINES_MAX * (LINE_MAX + 1U))
#define SORT_LINES_MAX 8U

// The editor -------------------------------------------------------------------------------------

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(
    world *self, const char *text, uint32_t sort_lines_max, bk_line_compare compare) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 4096);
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
        .sort_lines_max = sort_lines_max,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .compare = compare}};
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

static bk_result world_do(world *self, bk_selection selection, bk_do_kind kind, bool is_down) {
    (void)bk_editor_select(&self->editor, &selection, 1);
    const bk_do command = {.kind = kind, .is_down = is_down};
    return bk_editor_do(&self->editor, &command).result;
}

static bk_selection on(uint32_t anchor_line, uint32_t anchor, uint32_t line, uint32_t place) {
    return (bk_selection){.anchor = {.line = {anchor_line}, .column = anchor},
        .place = {.line = {line}, .column = place}};
}

static void world_check(world *self, const char *expected) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
}

static void world_check_selection(world *self, bk_selection selection) {
    const bk_selection got = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(bk_spot_is_same(got.anchor, selection.anchor));
    TEST_CHECK(bk_spot_is_same(got.place, selection.place));
}

// The model: the actions of `linesOperations` of Monaco on whole lines, as their tests say ------

typedef struct model {
    char lines[2U * LINES_MAX][LINE_MAX + 1U];
    uint32_t count;
} model;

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

// The lines of a selection: its last line is not one where it ends at the start.
static void model_lines(bk_selection selection, uint32_t *first, uint32_t *last) {
    const bk_spot start = bk_selection_first(&selection);
    const bk_spot end = bk_selection_last(&selection);
    *first = start.line.at;
    *last = end.line.at;
    if (*first < *last && end.column == 0) *last -= 1U;
}

static void model_copy(model *self, bk_selection selection) {
    uint32_t first = 0;
    uint32_t last = 0;
    model_lines(selection, &first, &last);
    const uint32_t size = last - first + 1U;
    // The text has at most `LINES_MAX` lines, so the copy fits.
    if (self->count > LINES_MAX || last >= self->count) abort();
    for (uint32_t line = self->count; line > last + 1U; line -= 1U) {
        (void)memcpy(self->lines[line - 1U + size], self->lines[line - 1U], LINE_MAX + 1U);
    }
    for (uint32_t at = 0; at < size; at += 1) {
        (void)memcpy(self->lines[last + 1U + at], self->lines[first + at], LINE_MAX + 1U);
    }
    self->count += size;
}

static void model_move(model *self, bk_selection selection, bool is_down) {
    uint32_t first = 0;
    uint32_t last = 0;
    // At the edge of the text before the last line is left out, as `MoveLinesCommand` looks.
    const bool is_at_edge = is_down ? bk_selection_last(&selection).line.at + 1U == self->count
                                    : bk_selection_first(&selection).line.at == 0;
    if (is_at_edge) return;
    model_lines(selection, &first, &last);
    char moving[LINE_MAX + 1U];
    if (is_down) {
        (void)memcpy(moving, self->lines[last + 1U], sizeof(moving));
        for (uint32_t line = last + 1U; line > first; line -= 1U) {
            (void)memcpy(self->lines[line], self->lines[line - 1U], sizeof(moving));
        }
        (void)memcpy(self->lines[first], moving, sizeof(moving));
        return;
    }
    (void)memcpy(moving, self->lines[first - 1U], sizeof(moving));
    for (uint32_t line = first - 1U; line < last; line += 1U) {
        (void)memcpy(self->lines[line], self->lines[line + 1U], sizeof(moving));
    }
    (void)memcpy(self->lines[last], moving, sizeof(moving));
}

// One cursor on one line works on the whole text.
static void model_whole(const model *self, bk_selection *selection) {
    if (selection->anchor.line.at != selection->place.line.at) return;
    *selection = on(0, 0, self->count - 1U, (uint32_t)strlen(self->lines[self->count - 1U]));
}

// An insertion sort: stable, and by bytes, as the editor sorts without a compare of the app.
static void model_sort(model *self, bk_selection selection, bool is_down) {
    model_whole(self, &selection);
    // `SortLinesCommand` leaves out a last line where the selection ends at its start.
    const uint32_t first = bk_selection_first(&selection).line.at;
    const bk_spot end = bk_selection_last(&selection);
    const uint32_t last = end.column == 0 && end.line.at > 0 ? end.line.at - 1U : end.line.at;
    for (uint32_t line = first + 1U; line <= last; line += 1) {
        char taken[LINE_MAX + 1U];
        (void)memcpy(taken, self->lines[line], sizeof(taken));
        uint32_t at = line;
        while (at > first) {
            const int order = strcmp(self->lines[at - 1U], taken);
            if (is_down ? order >= 0 : order <= 0) break;
            (void)memcpy(self->lines[at], self->lines[at - 1U], sizeof(taken));
            at -= 1U;
        }
        (void)memcpy(self->lines[at], taken, sizeof(taken));
    }
}

static void model_remove(model *self, uint32_t line, uint32_t count) {
    for (uint32_t at = line; at + count < self->count; at += 1) {
        (void)memcpy(self->lines[at], self->lines[at + count], LINE_MAX + 1U);
    }
    self->count -= count;
}

static void model_unique(model *self, bk_selection selection) {
    model_whole(self, &selection);
    const uint32_t first = bk_selection_first(&selection).line.at;
    uint32_t last = bk_selection_last(&selection).line.at;
    for (uint32_t line = first + 1U; line <= last;) {
        bool is_seen = false;
        for (uint32_t before = first; before < line; before += 1) {
            is_seen = is_seen || strcmp(self->lines[before], self->lines[line]) == 0;
        }
        if (!is_seen) {
            line += 1U;
            continue;
        }
        model_remove(self, line, 1);
        last -= 1U;
    }
}

static void model_delete(model *self, bk_selection selection) {
    uint32_t first = 0;
    uint32_t last = 0;
    model_lines(selection, &first, &last);
    model_remove(self, first, last - first + 1U);
    if (self->count > 0) return;
    self->count = 1;
    self->lines[0][0] = '\0';
}

static void model_reverse(model *self, bk_selection selection) {
    model_whole(self, &selection);
    uint32_t first = 0;
    uint32_t last = 0;
    model_lines(selection, &first, &last);
    const bool is_last_empty = last + 1U == self->count && first < last &&
                               self->lines[last][0] == 0;
    if (is_last_empty) last -= 1U;
    for (uint32_t low = first, high = last; low < high; low += 1, high -= 1) {
        char swapped[LINE_MAX + 1U];
        (void)memcpy(swapped, self->lines[low], sizeof(swapped));
        (void)memcpy(self->lines[low], self->lines[high], sizeof(swapped));
        (void)memcpy(self->lines[high], swapped, sizeof(swapped));
    }
}

static void model_random(model *self, test_random *random) {
    static const char letters[] = "ab ";
    *self = (model){.count = 0};
    self->count = 1U + (test_random_next(random) % LINES_MAX);
    for (uint32_t line = 0; line < self->count; line += 1) {
        const uint32_t size = test_random_next(random) % (LINE_MAX + 1U);
        for (uint32_t at = 0; at < size; at += 1) {
            self->lines[line][at] = letters[test_random_next(random) % (sizeof(letters) - 1U)];
        }
        self->lines[line][size] = '\0';
    }
}

static bk_spot model_spot(const model *self, test_random *random) {
    const uint32_t line = test_random_next(random) % self->count;
    const uint32_t column = test_random_next(random) % ((uint32_t)strlen(self->lines[line]) + 1U);
    return (bk_spot){.line = {line}, .column = column};
}

// The checks -------------------------------------------------------------------------------------

enum { COPY, MOVE, SORT, UNIQUE, DELETE, REVERSE, ACTIONS };

static const bk_do_kind kinds[ACTIONS] = {BK_DO_COPY_LINES, BK_DO_MOVE_LINES, BK_DO_SORT_LINES,
    BK_DO_DELETE_DUPLICATES, BK_DO_DELETE_LINES, BK_DO_REVERSE_LINES};

static void model_do(model *self, uint32_t action, bk_selection selection, bool is_down) {
    if (action == COPY) model_copy(self, selection);
    if (action == MOVE) model_move(self, selection, is_down);
    if (action == SORT) model_sort(self, selection, is_down);
    if (action == UNIQUE) model_unique(self, selection);
    if (action == DELETE) model_delete(self, selection);
    if (action == REVERSE) model_reverse(self, selection);
}

// Each action on random lines and a random selection: the text that the model says, and undo
// brings back the text before.
static void actions_do_what_the_model_says(void) {
    test_random random = {.state = 9};
    for (uint32_t round = 0; round < 3000U; round += 1) {
        model self;
        model_random(&self, &random);
        char before[TEXT_MAX];
        model_text(&self, before);
        const uint32_t action = test_random_next(&random) % ACTIONS;
        const bool is_down = (test_random_next(&random) & 1U) != 0;
        const bk_selection selection = {
            .anchor = model_spot(&self, &random), .place = model_spot(&self, &random)};
        world wide;
        world_open(&wide, before, SORT_LINES_MAX, NULL);
        const bk_result result = world_do(&wide, selection, kinds[action], is_down);
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        model_do(&self, action, selection, is_down);
        char after[TEXT_MAX];
        model_text(&self, after);
        world_check(&wide, after);
        if (result == BK_OK) {
            const bk_do undo = {.kind = BK_DO_UNDO};
            (void)bk_editor_do(&wide.editor, &undo);
            world_check(&wide, before);
        }
        world_close(&wide);
    }
}

// Lines past the end, compared backwards.
static int32_t backwards(void *context, bk_name a, bk_name b) {
    (void)context;
    const uint32_t common = a.size < b.size ? a.size : b.size;
    const int order = common == 0 ? 0 : memcmp(a.text, b.text, common);
    if (order != 0) return order < 0 ? 1 : -1;
    if (a.size == b.size) return 0;
    return a.size < b.size ? 1 : -1;
}

// The app may compare the lines, as `Intl.Collator` does in Monaco, and a limit stops the rest.
static void sorting_has_a_compare_and_a_limit(void) {
    world wide;
    world_open(&wide, "b\na\nc", SORT_LINES_MAX, backwards);
    TEST_CHECK(world_do(&wide, on(0, 0, 2, 1), BK_DO_SORT_LINES, false) == BK_OK);
    world_check(&wide, "c\nb\na");
    world_close(&wide);
    world_open(&wide, "b\na\nc", 2, NULL);
    TEST_CHECK(world_do(&wide, on(0, 0, 2, 1), BK_DO_SORT_LINES, false) == BK_LIMIT_REACHED);
    TEST_CHECK(world_do(&wide, on(0, 0, 1, 1), BK_DO_SORT_LINES, false) == BK_OK);
    world_check(&wide, "a\nb\nc");
    world_close(&wide);
}

static uint32_t compares;

static int32_t counted(void *context, bk_name a, bk_name b) {
    compares += 1;
    return backwards(context, b, a);
}

// With one selection the lines are sorted once: eight of them in order take 12 comparisons (#36).
static void one_selection_is_sorted_once(void) {
    world wide;
    world_open(&wide, "h\ng\nf\ne\nd\nc\nb\na", SORT_LINES_MAX, counted);
    compares = 0;
    TEST_CHECK(world_do(&wide, on(0, 0, 7, 1), BK_DO_SORT_LINES, false) == BK_OK);
    world_check(&wide, "a\nb\nc\nd\ne\nf\ng\nh");
    TEST_CHECK(compares == 12);
    world_close(&wide);
}

// The actions on letters and on the ends of lines, by hand.
static void letters_and_edges(void) {
    world wide;
    world_open(&wide, "abc\n  de", 0, NULL);
    TEST_CHECK(world_do(&wide, on(0, 1, 0, 1), BK_DO_TRANSPOSE_LETTERS, false) == BK_OK);
    world_check(&wide, "bac\n  de");
    world_check_selection(&wide, on(0, 2, 0, 2));
    TEST_CHECK(world_do(&wide, on(0, 1, 0, 2), BK_DO_CARET_LEFT, false) == BK_OK);
    world_check(&wide, "abc\n  de");
    world_check_selection(&wide, on(0, 0, 0, 1));
    TEST_CHECK(world_do(&wide, on(0, 1, 0, 1), BK_DO_JOIN_LINES, false) == BK_OK);
    world_check(&wide, "abc de");
    TEST_CHECK(world_do(&wide, on(0, 2, 0, 2), BK_DO_DELETE_ALL_RIGHT, false) == BK_OK);
    world_check(&wide, "ab");
    TEST_CHECK(world_do(&wide, on(0, 1, 0, 1), BK_DO_DELETE_ALL_LEFT, false) == BK_OK);
    world_check(&wide, "b");
    TEST_CHECK(world_do(&wide, on(0, 0, 0, 0), BK_DO_LINE_AFTER, false) == BK_OK);
    world_check(&wide, "b\n");
    world_check_selection(&wide, on(1, 0, 1, 0));
    world_close(&wide);
    // At the end of a line, its last letter and the line break. With `\r\n` Monaco turns the two
    // halves of the break around too, and leaves one more line.
    world_open(&wide, "ab\ncd", 0, NULL);
    bk_document_newline_apart(wide.document, true);
    TEST_CHECK(world_do(&wide, on(0, 2, 0, 2), BK_DO_TRANSPOSE, false) == BK_OK);
    world_check(&wide, "a\nbcd");
    world_close(&wide);
    // A letter outside the BMP moves whole, where Monaco moves one unit of UTF-16.
    world_open(&wide,
        "a\xF0\x9F\x98\x80"
        "b",
        0, NULL);
    TEST_CHECK(world_do(&wide, on(0, 5, 0, 6), BK_DO_CARET_LEFT, false) == BK_OK);
    world_check(&wide, "ab\xF0\x9F\x98\x80");
    world_check_selection(&wide, on(0, 1, 0, 2));
    world_close(&wide);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(actions_do_what_the_model_says),
        TEST_CASE(sorting_has_a_compare_and_a_limit),
        TEST_CASE(one_selection_is_sorted_once),
        TEST_CASE(letters_and_edges),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
