// The options that an app changes while somebody works, and reads back to show them.
#include "simulator/simulator.h"

#include "blinky.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static void options_formatting(sim *self, const sim_editor *editor) {
    if (editor->formatting == NULL) return;
    const uint32_t flags = sim_choose(self, 4);
    sim_did(
        self, "blk_formatting_flags_set", blk_formatting_flags_set(editor->formatting, flags), 0);
    TEST_CHECK(blk_formatting_flags_get(editor->formatting) == flags);
}

static void options_signatures(sim *self, const sim_editor *editor) {
    if (editor->signatures == NULL) return;
    const uint32_t flags = sim_choose(self, 4);
    sim_did(
        self, "blk_signatures_flags_set", blk_signatures_flags_set(editor->signatures, flags), 0);
    TEST_CHECK(blk_signatures_flags_get(editor->signatures) == flags);
}

/// Each way to select remembers another thing, so the same one leaves what there was.
static void options_picks(sim *self) {
    const uint32_t before = blk_picks_selection_get(self->picks);
    const uint32_t count = blk_picks_count(self->picks);
    const uint32_t selection = sim_choose(self, 3);
    sim_did(self, "blk_picks_selection_set", blk_picks_selection_set(self->picks, selection), 0);
    TEST_CHECK(blk_picks_selection_get(self->picks) == selection);
    TEST_CHECK(blk_picks_count(self->picks) == (selection == before ? count : 0));
}

static void options_brackets(sim *self, const sim_editor *editor) {
    if (editor->view == NULL) return;
    blk_bracket_looks looks = {.size = sizeof(looks),
        .shows = sim_choose(self, 3),
        .match = {.look = 9, .paint = BLK_PAINT_BACK},
        .look_first = 20,
        .looks_count = 1U + sim_choose(self, 6),
        .look_unexpected = 30,
        .is_by_kind = sim_choose(self, 2)};
    sim_did(self, "blk_view_brackets_set", blk_view_brackets_set(editor->view, &looks), 0);
    blk_bracket_looks now = {.size = sizeof(now)};
    TEST_CHECK(blk_view_brackets_get(editor->view, &now) == BLK_OK);
    TEST_CHECK(now.shows == looks.shows && now.looks_count == looks.looks_count);
    TEST_CHECK(now.is_by_kind == looks.is_by_kind);
}

static void options_growing(sim *self, const sim_editor *editor) {
    const uint32_t flags = sim_choose(self, 4);
    sim_did(self, "blk_editor_growing_set",
        blk_editor_growing_set(editor->editor, self->growing, flags), 0);
    TEST_CHECK(blk_editor_growing_get(editor->editor) == flags);
}

void sim_do_options(sim *self) {
    const sim_editor *editor = sim_any_editor(self);
    const uint32_t kind = sim_choose(self, 5);
    if (kind == 0) {
        options_picks(self);
    } else if (editor == NULL) {
        return;
    } else if (kind == 1) {
        options_formatting(self, editor);
    } else if (kind == 2) {
        options_signatures(self, editor);
    } else if (kind == 3) {
        options_brackets(self, editor);
    } else {
        options_growing(self, editor);
    }
}
