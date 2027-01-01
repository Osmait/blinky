#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/end_of_line.h"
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
    // The text has at most `LINES_MAX` lines, and each one is copied once, so the copy fits.
    if (self->count + size > 2U * LINES_MAX || last >= self->count) abort();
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
    end_of_line_set(wide.document, true);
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

// Several selections -----------------------------------------------------------------------------

typedef struct many_case {
    const char *text;
    const char *expected;
    bk_do_kind kind;
    uint32_t count;
    uint32_t after_count;
    uint32_t before[3][2]; // Bytes, the anchor and the place.
    uint32_t after[3][2];
    bool keeps_overlaps;
} many_case;

#define UNIQUE "x\na\na\ny\nb\nb\nz"
#define FOUR "ab\ncd\nef\ngh"
#define FIVE "a\nb\nc\nd\ne"

// In all of them but the ones of one selection, Monaco leaves other cursors, other lines, or
// throws.
static const many_case many_cases[] = {
    // What is deleted moves only what is after it, in any order of the cursors (#463).
    {UNIQUE, "x\na\ny\nb\nz", BK_DO_DELETE_DUPLICATES, 2, 2, {{2, 5}, {8, 11}}, {{2, 3}, {6, 7}},
        false},
    {UNIQUE, "x\na\ny\nb\nz", BK_DO_DELETE_DUPLICATES, 2, 2, {{8, 11}, {2, 5}}, {{6, 7}, {2, 3}},
        false},
    // Two that share a line are one.
    {"a\na\nb\nb", "a\nb", BK_DO_DELETE_DUPLICATES, 2, 1, {{0, 2}, {3, 7}}, {{0, 3}}, false},
    {"ab\ncd", "ab\ncd", BK_DO_DELETE_DUPLICATES, 2, 1, {{1, 1}, {2, 2}}, {{0, 2}}, false},
    // Turned around, their ends cross in the line that they share.
    {"ab\ncd\nef", "ef\ncd\nab", BK_DO_REVERSE_LINES, 2, 1, {{0, 4}, {5, 8}}, {{6, 2}}, false},
    {"ab\ncd", "ab\ncd", BK_DO_REVERSE_LINES, 2, 2, {{1, 1}, {2, 2}}, {{1, 1}, {2, 2}}, false},
    // Each cursor goes to where its own text was (#471).
    {FOUR, "abcd\ne\ngh", BK_DO_DELETE_ALL_RIGHT, 2, 2, {{2, 2}, {7, 7}}, {{2, 2}, {6, 6}}, false},
    {FOUR, "abcd\ne\ngh", BK_DO_DELETE_ALL_RIGHT, 2, 2, {{7, 7}, {2, 2}}, {{6, 6}, {2, 2}}, false},
    {FOUR, "abcd\nf\ngh", BK_DO_DELETE_ALL_LEFT, 2, 2, {{3, 3}, {7, 7}}, {{2, 2}, {5, 5}}, false},
    {"abcde", "bce", BK_DO_DELETE_ALL_RIGHT, 2, 2, {{0, 1}, {3, 4}}, {{0, 0}, {2, 2}}, false},
    {"ab\ncdef", "abde", BK_DO_DELETE_ALL_RIGHT, 3, 2, {{2, 2}, {3, 4}, {6, 6}}, {{2, 2}, {4, 4}},
        false},
    // One inside of another adds nothing (#472).
    {FIVE, "e", BK_DO_DELETE_LINES, 2, 1, {{0, 7}, {2, 3}}, {{1, 1}}, true},
    {FIVE, "e", BK_DO_DELETE_LINES, 2, 1, {{2, 3}, {7, 0}}, {{0, 0}}, true},
    {FIVE, "a b c d\ne", BK_DO_JOIN_LINES, 2, 1, {{0, 7}, {2, 3}}, {{0, 7}}, true},
    {FIVE, "a b c d\ne", BK_DO_JOIN_LINES, 2, 1, {{2, 3}, {0, 7}}, {{0, 7}}, true},
    // One inside of its line joins the next one, so it shares it with who is there (#476).
    {FOUR, "ab cd\nef\ngh", BK_DO_JOIN_LINES, 2, 1, {{0, 1}, {4, 4}}, {{0, 4}}, false},
    {FOUR, "ab cd\nef\ngh", BK_DO_JOIN_LINES, 2, 1, {{0, 1}, {3, 4}}, {{0, 4}}, false},
    {FOUR, "ab cd\nef\ngh", BK_DO_JOIN_LINES, 2, 1, {{4, 4}, {1, 0}}, {{0, 4}}, false},
    {FOUR, "ab cd\nef gh", BK_DO_JOIN_LINES, 2, 2, {{0, 1}, {7, 7}}, {{0, 1}, {8, 8}}, false},
    // Two in one line copy it once, also with another one above them (#642).
    {"one\ntwo three", "one\none\ntwo three\ntwo three", BK_DO_COPY_LINES, 3, 3,
        {{0, 0}, {4, 4}, {8, 8}}, {{0, 0}, {8, 8}, {12, 12}}, false},
};

#define FLAG "\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4" // Two code points, of two units of UTF-16 each.
#define ACUTE "e\xCC\x81"
#define THAI "\xE0\xB8\x99\xE0\xB9\x89\xE0\xB8\xB3" // One letter of three code points.

// A letter of several code points goes whole, and no cursor ends inside of one (#838).
static const many_case letter_cases[] = {
    {"a" FLAG "b", FLAG "ab", BK_DO_TRANSPOSE, 1, 1, {{1, 1}}, {{9, 9}}, false},
    {"a" ACUTE "z", "az" ACUTE, BK_DO_TRANSPOSE, 1, 1, {{4, 4}}, {{5, 5}}, false},
    {ACUTE "\na", "\n" ACUTE "a", BK_DO_TRANSPOSE, 1, 1, {{3, 3}}, {{4, 4}}, false},
    {"a" FLAG "b", FLAG "ab", BK_DO_TRANSPOSE_LETTERS, 1, 1, {{1, 1}}, {{9, 9}}, false},
    {"a" FLAG "b", FLAG "ab", BK_DO_CARET_RIGHT, 1, 1, {{0, 1}}, {{8, 9}}, false},
    {"a" FLAG "b", "ab" FLAG, BK_DO_CARET_LEFT, 1, 1, {{9, 10}}, {{1, 2}}, false},
    // The column of a cursor is in the middle of a letter of the line where it goes.
    {"ab\n" FLAG " c", FLAG " c", BK_DO_DELETE_LINES, 1, 1, {{2, 2}}, {{0, 0}}, false},
    {"ab\n" THAI, THAI, BK_DO_DELETE_LINES, 1, 1, {{1, 1}}, {{0, 0}}, false},
    {"ab\n" FLAG " c", "ab\n" FLAG " c", BK_DO_ADD_TO_BOTTOM, 1, 2, {{2, 2}}, {{2, 2}, {3, 3}},
        false},
    {FLAG " c\nab", FLAG " c\nab", BK_DO_ADD_TO_TOP, 1, 2, {{13, 13}}, {{13, 13}, {0, 0}}, false},
    // The first line has nowhere to go, and another one comes in its place.
    {"ab\n" FLAG " c", FLAG " c\nab", BK_DO_MOVE_LINES, 2, 2, {{2, 2}, {12, 12}}, {{0, 0}, {9, 9}},
        false},
    // And so may be half of a line.
    {"ab" FLAG "cd", "ab" FLAG "cd", BK_DO_ROW_CENTER, 1, 1, {{0, 0}}, {{2, 2}}, false},
    {"ab" FLAG "cd", "ab" FLAG "cd", BK_DO_RIGHT_HALF, 1, 1, {{0, 0}}, {{10, 10}}, false},
    // One letter that is three in capitals, with two marks over it.
    {"\xCE\x90"
     "a",
        "\xCE\x99\xCC\x88\xCC\x81"
        "A",
        BK_DO_CASE, 1, 1, {{2, 2}}, {{0, 0}}, false},
    // One that an app puts inside of a letter stays, where nothing moves it.
    {FLAG "\n", FLAG "\n", BK_DO_ADD_TO_BOTTOM, 1, 2, {{4, 4}}, {{4, 4}, {9, 9}}, false},
};

static bk_selection many_selection(const bk_reader *reader, const uint32_t bytes[2]) {
    return (bk_selection){
        .anchor = bk_spot_at(reader, bytes[0]), .place = bk_spot_at(reader, bytes[1])};
}

static void many_run(const many_case *one) {
    world wide;
    world_open(&wide, one->text, SORT_LINES_MAX, NULL);
    wide.editor.settings.is_merging_overlaps = !one->keeps_overlaps;
    bk_reader reader = bk_document_reader(wide.document);
    bk_selection before[3];
    for (uint32_t at = 0; at < one->count; at += 1) {
        before[at] = many_selection(&reader, one->before[at]);
    }
    (void)bk_editor_select(&wide.editor, before, one->count);
    const bool is_same = strcmp(one->text, one->expected) == 0;
    const bk_result result = bk_editor_do(&wide.editor, &(bk_do){.kind = one->kind}).result;
    TEST_CHECK(result == BK_OK || (is_same && result == BK_NOTHING_TO_DO));
    world_check(&wide, one->expected);
    reader = bk_document_reader(wide.document);
    TEST_CHECK(wide.editor.cursors.count == one->after_count);
    for (uint32_t at = 0; at < one->after_count; at += 1) {
        const bk_selection after = many_selection(&reader, one->after[at]);
        const bk_selection got = bk_cursor_selection(&wide.editor.cursors.cursors[at]);
        TEST_CHECK(bk_spot_is_same(got.anchor, after.anchor));
        TEST_CHECK(bk_spot_is_same(got.place, after.place));
    }
    if (!is_same) {
        TEST_CHECK(bk_editor_do(&wide.editor, &(bk_do){.kind = BK_DO_UNDO}).result == BK_OK);
        world_check(&wide, one->text);
    }
    world_close(&wide);
}

static void several_selections_change_their_own_lines(void) {
    for (uint32_t at = 0; at < sizeof(many_cases) / sizeof(many_cases[0]); at += 1) {
        many_run(&many_cases[at]);
    }
}

static void a_letter_of_several_code_points_goes_whole(void) {
    for (size_t at = 0; at < sizeof(letter_cases) / sizeof(letter_cases[0]); at += 1) {
        many_run(&letter_cases[at]);
    }
}

// The model of the edges: what each selection takes goes, one byte at a time, and each cursor is
// where what is left of the text before its range ends.
static void edge_range(
    const char *text, const uint32_t place[2], bool is_right, uint32_t range[2]) {
    const uint32_t size = (uint32_t)strlen(text);
    range[0] = place[0];
    range[1] = place[1];
    const bool is_empty = place[0] == place[1];
    if (is_right && is_empty) {
        while (range[1] < size && text[range[1]] != '\n') range[1] += 1U;
        if (range[1] == place[1] && range[1] < size) range[1] += 1U;
    }
    if (!is_right) {
        while (range[0] > 0 && text[range[0] - 1U] != '\n') range[0] -= 1U;
        if (is_empty && range[0] == place[0] && range[0] > 0) range[0] -= 1U;
    }
}

typedef struct many_random {
    char text[TEXT_MAX];
    uint32_t places[4][2];
    uint32_t count;
} many_random;

static many_random many_make(test_random *random) {
    many_random made = {.count = 0};
    const uint32_t size = test_random_next(random) % 16U;
    for (uint32_t at = 0; at < size; at += 1U) {
        made.text[at] = test_random_next(random) % 3U == 0
                            ? '\n'
                            : (char)('a' + (test_random_next(random) % 2U));
    }
    uint32_t at = test_random_next(random) % 3U;
    while (made.count == 0 || (at <= size && made.count < 4U)) {
        if (at > size) at = size;
        uint32_t end = at;
        if (test_random_next(random) % 2U == 0) end += 1U + (test_random_next(random) % 5U);
        if (end > size) end = size;
        made.places[made.count][0] = at;
        made.places[made.count][1] = end;
        made.count += 1U;
        at = end + 1U + (test_random_next(random) % 4U);
    }
    return made;
}

// Runs it with the selections turned, and copies the text and the cursors, in the order of the
// text.
static uint32_t many_do(
    many_random *made, uint32_t turn, bk_do_kind kind, char *after, uint32_t places[4][2]) {
    world wide;
    world_open(&wide, made->text, SORT_LINES_MAX * 2U, NULL);
    bk_reader reader = bk_document_reader(wide.document);
    bk_selection before[4];
    for (uint32_t at = 0; at < made->count; at += 1U) {
        before[at] = many_selection(&reader, made->places[(at + turn) % made->count]);
    }
    (void)bk_editor_select(&wide.editor, before, made->count);
    const bk_result result = bk_editor_do(&wide.editor, &(bk_do){.kind = kind}).result;
    // The selections are right, so nothing says that they are not.
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    reader = bk_document_reader(wide.document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    (void)bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)after, size);
    after[size] = '\0';
    bk_cursors *cursors = &wide.editor.cursors;
    bk_cursors_order(cursors);
    for (uint32_t at = 0; at < cursors->count; at += 1U) {
        const bk_selection one = bk_cursor_selection(&cursors->cursors[cursors->order[at]]);
        places[at][0] = (uint32_t)bk_spot_byte(&reader, bk_selection_first(&one));
        places[at][1] = (uint32_t)bk_spot_byte(&reader, bk_selection_last(&one));
    }
    const uint32_t count = cursors->count;
    world_close(&wide);
    return count;
}

static void edges_check(
    many_random *made, bool is_right, const char *after, uint32_t count, uint32_t places[4][2]) {
    bool goes[TEXT_MAX] = {false};
    uint32_t starts[4];
    for (uint32_t index = 0; index < made->count; index += 1U) {
        uint32_t range[2];
        edge_range(made->text, made->places[index], is_right, range);
        starts[index] = range[0];
        for (uint32_t at = range[0]; at < range[1]; at += 1U) goes[at] = true;
    }
    char left[TEXT_MAX] = {0};
    uint32_t size = 0;
    uint32_t found = 0;
    for (uint32_t at = 0; at <= strlen(made->text); at += 1U) {
        for (uint32_t index = 0; index < made->count; index += 1U) {
            if (starts[index] != at) continue;
            if (found > 0 && places[found - 1U][0] == size) continue; // They are one now.
            TEST_CHECK(found < count);
            TEST_CHECK(places[found][0] == size);
            TEST_CHECK(places[found][1] == size);
            found += 1U;
        }
        if (made->text[at] != '\0' && !goes[at]) left[size++] = made->text[at];
    }
    TEST_CHECK(found == count);
    TEST_CHECK(strcmp(left, after) == 0);
}

// The order of the selections says only which one is the primary one.
static void any_order_of_the_selections_does_the_same(void) {
    static const bk_do_kind of_lines[] = {BK_DO_DELETE_DUPLICATES, BK_DO_REVERSE_LINES,
        BK_DO_DELETE_LINES, BK_DO_JOIN_LINES, BK_DO_DELETE_ALL_LEFT, BK_DO_DELETE_ALL_RIGHT};
    test_random random = {.state = 463};
    for (uint32_t round = 0; round < 12000U; round += 1U) {
        many_random made = many_make(&random);
        const bk_do_kind kind = of_lines[round % (sizeof(of_lines) / sizeof(of_lines[0]))];
        char first[TEXT_MAX];
        uint32_t first_places[4][2];
        const uint32_t count = many_do(&made, 0, kind, first, first_places);
        const bool is_right = kind == BK_DO_DELETE_ALL_RIGHT;
        if (is_right || kind == BK_DO_DELETE_ALL_LEFT) {
            edges_check(&made, is_right, first, count, first_places);
        }
        const uint32_t turn = test_random_next(&random) % made.count;
        char second[TEXT_MAX];
        uint32_t second_places[4][2];
        const uint32_t second_count = many_do(&made, turn, kind, second, second_places);
        TEST_CHECK(strcmp(first, second) == 0);
        // Of the cursors in one line that goes, the first one says the column, as in Monaco.
        if (kind == BK_DO_DELETE_LINES) continue;
        TEST_CHECK(second_count == count);
        TEST_CHECK(memcmp(first_places, second_places, count * sizeof(first_places[0])) == 0);
    }
}

// Selections that share a line are one group of lines, and each group is copied once: from the last
// one up, so that the lines of the others stay where they were. `after` has where each one ends.
static void copies_model(
    model *self, const bk_selection *before, uint32_t count, bool is_down, bk_selection *after) {
    bool is_taken[LINES_MAX + 1U] = {false};
    bool is_joined[LINES_MAX + 1U] = {false}; // With the line before it.
    if (self->count > LINES_MAX) abort();
    uint32_t first = 0;
    uint32_t last = 0;
    for (uint32_t at = 0; at < count; at += 1U) {
        model_lines(before[at], &first, &last);
        for (uint32_t line = first; line <= last; line += 1U) {
            is_taken[line] = true;
            is_joined[line] = is_joined[line] || line > first;
        }
        after[at] = before[at];
    }
    for (uint32_t end = self->count; end > 0; end = first) {
        first = end - 1U;
        while (first > 0 && is_joined[first]) first -= 1U;
        if (!is_taken[first]) continue;
        model_copy(self, on(first, 0, end - 1U, 1));
        for (uint32_t at = 0; at < count; at += 1U) {
            const uint32_t line = bk_selection_first(&before[at]).line.at;
            if (line < first || (line < end && !is_down)) continue;
            after[at].anchor.line.at += end - first;
            after[at].place.line.at += end - first;
        }
    }
}

// Random selections, in any order, one over another in half of the rounds (#642).
static void a_line_is_copied_once(void) {
    test_random random = {.state = 642};
    for (uint32_t round = 0; round < 6000U; round += 1U) {
        model self;
        model_random(&self, &random);
        char text[TEXT_MAX];
        model_text(&self, text);
        world wide;
        world_open(&wide, text, SORT_LINES_MAX, NULL);
        wide.editor.settings.is_merging_overlaps = round % 2U == 0;
        bk_selection before[4];
        uint32_t count = 1U + (test_random_next(&random) % 4U);
        for (uint32_t at = 0; at < count; at += 1U) {
            before[at].anchor = model_spot(&self, &random);
            before[at].place = test_random_next(&random) % 2U == 0 ? before[at].anchor
                                                                   : model_spot(&self, &random);
        }
        (void)bk_editor_select(&wide.editor, before, count);
        const bk_cursors *cursors = &wide.editor.cursors;
        count = cursors->count; // The ones that touch are one.
        for (uint32_t at = 0; at < count; at += 1U) {
            before[at] = bk_cursor_selection(&cursors->cursors[at]);
        }
        const bk_do command = {.kind = BK_DO_COPY_LINES, .is_down = round % 4U < 2U};
        TEST_CHECK(bk_editor_do(&wide.editor, &command).result == BK_OK);
        bk_selection after[4];
        copies_model(&self, before, count, command.is_down, after);
        model_text(&self, text);
        world_check(&wide, text);
        // Of several in one line that copy nothing only one stays, as in Monaco.
        TEST_CHECK(cursors->count <= count);
        for (uint32_t at = 0; at < cursors->count; at += 1U) {
            const bk_selection one = bk_cursor_selection(&cursors->cursors[at]);
            bool is_there = false;
            for (uint32_t index = 0; index < count; index += 1U) {
                is_there = is_there || (bk_spot_is_same(one.anchor, after[index].anchor) &&
                                           bk_spot_is_same(one.place, after[index].place));
            }
            TEST_CHECK(is_there);
        }
        world_close(&wide);
    }
}

// Some cursors, two of them often in one line, which is copied once for all of them. Each one goes
// to the copy, and none goes away.
static void a_line_is_duplicated_once(void) {
    test_random random = {.state = 643};
    for (uint32_t round = 0; round < 4000U; round += 1U) {
        model self;
        model_random(&self, &random);
        char text[TEXT_MAX];
        model_text(&self, text);
        world wide;
        world_open(&wide, text, SORT_LINES_MAX, NULL);
        bk_selection before[4];
        uint32_t count = 1U + (test_random_next(&random) % 4U);
        for (uint32_t at = 0; at < count; at += 1U) {
            before[at].anchor = model_spot(&self, &random);
            before[at].place = before[at].anchor;
        }
        (void)bk_editor_select(&wide.editor, before, count);
        const bk_cursors *cursors = &wide.editor.cursors;
        count = cursors->count;
        bk_selection after[4];
        for (uint32_t at = 0; at < count; at += 1U) {
            before[at] = bk_cursor_selection(&cursors->cursors[at]);
            after[at] = before[at];
        }
        const uint32_t lines = self.count;
        for (uint32_t line = lines; line > 0; line -= 1U) {
            bool is_taken = false;
            for (uint32_t at = 0; at < count; at += 1U) {
                is_taken = is_taken || before[at].place.line.at == line - 1U;
            }
            if (!is_taken) continue;
            model_copy(&self, on(line - 1U, 0, line - 1U, 0));
            for (uint32_t at = 0; at < count; at += 1U) {
                if (before[at].place.line.at < line - 1U) continue;
                after[at].anchor.line.at += 1U;
                after[at].place.line.at += 1U;
            }
        }
        const bk_do command = {.kind = BK_DO_DUPLICATE};
        TEST_CHECK(bk_editor_do(&wide.editor, &command).result == BK_OK);
        model_text(&self, text);
        world_check(&wide, text);
        TEST_CHECK(cursors->count == count);
        for (uint32_t at = 0; at < count; at += 1U) {
            const bk_selection one = bk_cursor_selection(&cursors->cursors[at]);
            TEST_CHECK(bk_spot_is_same(one.anchor, after[at].anchor));
            TEST_CHECK(bk_spot_is_same(one.place, after[at].place));
        }
        world_close(&wide);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(actions_do_what_the_model_says),
        TEST_CASE(sorting_has_a_compare_and_a_limit),
        TEST_CASE(one_selection_is_sorted_once),
        TEST_CASE(letters_and_edges),
        TEST_CASE(several_selections_change_their_own_lines),
        TEST_CASE(a_letter_of_several_code_points_goes_whole),
        TEST_CASE(any_order_of_the_selections_does_the_same),
        TEST_CASE(a_line_is_copied_once),
        TEST_CASE(a_line_is_duplicated_once),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
