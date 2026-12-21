#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ROUNDS 3000U

static bk_spot spot_of_byte(const char *text, uint32_t byte) {
    bk_spot spot = {.line = {0}, .column = 0};
    for (uint32_t at = 0; at < byte; at += 1) {
        spot.column += 1;
        if (text[at] != '\n') continue;
        spot.line.at += 1;
        spot.column = 0;
    }
    return spot;
}

// The model: a string without the bytes from `start` to `end`, unless it copies, and with them at
// `target`. Answers where they are after.
static uint32_t model_drop(
    char *text, uint32_t start, uint32_t end, uint32_t target, bool is_copying) {
    char piece[EDITOR_WORLD_TEXT];
    const uint32_t size = end - start;
    (void)memcpy(piece, &text[start], size);
    uint32_t to = target;
    if (!is_copying) {
        (void)memmove(&text[start], &text[end], strlen(&text[end]) + 1U);
        if (target >= end) to -= size;
    }
    (void)memmove(&text[to + size], &text[to], strlen(&text[to]) + 1U);
    (void)memcpy(&text[to], piece, size);
    return to;
}

static void the_text_goes_where_the_model_says(void) {
    test_random random = {.state = 11};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[EDITOR_WORLD_TEXT] = {0};
        const uint32_t size = 2U + (test_random_next(&random) % 30U);
        for (uint32_t at = 0; at < size; at += 1) {
            text[at] = test_random_next(&random) % 4U == 0
                           ? '\n'
                           : (char)('a' + (test_random_next(&random) % 26U));
        }
        text[size] = '\0';
        const uint32_t start = test_random_next(&random) % size;
        const uint32_t end = start + 1U + (test_random_next(&random) % (size - start));
        const uint32_t target = test_random_next(&random) % (size + 1U);
        const bool is_copying = test_random_next(&random) % 2U == 0;
        const bool is_backward = test_random_next(&random) % 2U == 0;
        editor_world self;
        editor_world_open(&self, text, 8, 64);
        const bk_spot first = spot_of_byte(text, start);
        const bk_spot last = spot_of_byte(text, end);
        const bk_selection dragged = is_backward ? (bk_selection){.anchor = last, .place = first}
                                                 : (bk_selection){.anchor = first, .place = last};
        (void)bk_editor_select(&self.editor, &dragged, 1);
        const bk_do drop = {.kind = BK_DO_DROP,
            .from = first,
            .spot = spot_of_byte(text, target),
            .is_copying = is_copying};
        const bk_result result = bk_editor_do(&self.editor, &drop).result;
        const bool is_edge = target == start || target == end;
        const bool is_inside = target >= start && target <= end;
        if (is_inside && !(is_copying && is_edge)) {
            TEST_CHECK(result == BK_NOTHING_TO_DO);
            editor_world_check(&self, 0, dragged);
        } else {
            char before[EDITOR_WORLD_TEXT];
            (void)memcpy(before, text, sizeof(before));
            TEST_CHECK(result == BK_OK);
            const uint32_t at = model_drop(text, start, end, target, is_copying);
            const bk_selection wanted = {
                .anchor = spot_of_byte(text, at), .place = spot_of_byte(text, at + (end - start))};
            editor_world_check(&self, 0, wanted);
            editor_world_text(&self, text);
            const bk_do undo = {.kind = BK_DO_UNDO};
            TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
            (void)memcpy(text, before, sizeof(before));
        }
        editor_world_text(&self, text);
        editor_world_close(&self);
    }
}

static void a_drag_needs_one_selection(void) {
    editor_world self;
    editor_world_open(&self, "one two\nthree", 8, 64);
    editor_world_select(&self, 0, 0, 0, 3);
    // Where nothing is selected.
    bk_do drop = {.kind = BK_DO_DROP, .from = {{0}, 5}, .spot = {{1}, 0}};
    TEST_CHECK(bk_editor_do(&self.editor, &drop).result == BK_NOTHING_TO_DO);
    // An empty selection has no text to drag.
    editor_world_select(&self, 0, 5, 0, 5);
    TEST_CHECK(bk_editor_do(&self.editor, &drop).result == BK_NOTHING_TO_DO);
    // Two that touch: it is not known which one.
    const bk_selection both[] = {editor_world_range(0, 0, 0, 3), editor_world_range(0, 3, 0, 5)};
    (void)bk_editor_select(&self.editor, both, 2);
    drop.from.column = 3;
    TEST_CHECK(bk_editor_do(&self.editor, &drop).result == BK_NOTHING_TO_DO);
    drop.from.column = 1;
    TEST_CHECK(bk_editor_do(&self.editor, &drop).result == BK_OK);
    editor_world_text(&self, " two\nonethree");
    // Only the selection of the text is left, also after undo.
    TEST_CHECK(self.editor.cursors.count == 1);
    editor_world_check(&self, 0, editor_world_range(1, 0, 1, 3));
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
    TEST_CHECK(self.editor.cursors.count == 1);
    editor_world_close(&self);
}

static void too_much_text_is_a_limit(void) {
    editor_world self;
    editor_world_open(&self, "one two\nthree", 8, 4);
    const bk_selection both[] = {editor_world_range(0, 0, 0, 7), editor_world_range(1, 2, 1, 2)};
    (void)bk_editor_select(&self.editor, both, 2);
    const bk_do drop = {.kind = BK_DO_DROP, .from = {{0}, 5}, .spot = {{1}, 0}};
    TEST_CHECK(bk_editor_do(&self.editor, &drop).result == BK_LIMIT_REACHED);
    editor_world_text(&self, "one two\nthree");
    editor_world_check(&self, 0, both[0]);
    editor_world_check(&self, 1, both[1]);
    editor_world_close(&self);
}

static void a_click_leaves_a_cursor(void) {
    editor_world self;
    editor_world_open(&self, "one two\nthree", 8, 64);
    const bk_selection both[] = {editor_world_range(0, 0, 0, 3), editor_world_range(1, 0, 1, 4)};
    (void)bk_editor_select(&self.editor, both, 2);
    bk_do click = {.kind = BK_DO_DROP_NOTHING, .spot = {{1}, 2}};
    TEST_CHECK(bk_editor_do(&self.editor, &click).result == BK_OK);
    editor_world_check(&self, 0, both[0]);
    editor_world_check(&self, 1, editor_world_range(1, 2, 1, 2));
    // With Shift, the primary selection goes up to there, and is the only one.
    click.is_selecting = true;
    TEST_CHECK(bk_editor_do(&self.editor, &click).result == BK_OK);
    editor_world_check(&self, 0, editor_world_range(0, 0, 1, 2));
    TEST_CHECK(self.editor.cursors.count == 1);
    editor_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_text_goes_where_the_model_says),
        TEST_CASE(a_drag_needs_one_selection),
        TEST_CASE(too_much_text_is_a_limit),
        TEST_CASE(a_click_leaves_a_cursor),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
