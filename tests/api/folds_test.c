// The folds of an editor and what they hide in its view, as an app sees them.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "api/view_world.h"
#include "edit/editor.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct folds_world {
    view_world world;
    blk_document_indents *indents;
    blk_folds *folds;
} folds_world;

// Lines:                    0  1   2    3    4   5  6  7   8
#define PARTS 13U

static const char text[] = "a\n b\n  c\n  d\n e\nf\ng\n h\ni";

static blk_folds_options options_usual(folds_world *self) {
    return (blk_folds_options){.size = sizeof(blk_folds_options),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
}

static uint32_t steps_run(blk_folds *folds) {
    uint32_t state = BLK_FOLDS_MORE;
    for (uint32_t step = 0; step < 100 && state == BLK_FOLDS_MORE; step += 1) {
        TEST_CHECK(blk_folds_step(folds, &state) == BLK_OK);
    }
    TEST_CHECK(state != BLK_FOLDS_MORE);
    return state;
}

static void world_folds_open(folds_world *self, uint32_t flags) {
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = app_allocator(&self->world.memory),
        .document = self->world.document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    blk_folds_options options = options_usual(self);
    options.flags = flags;
    TEST_CHECK(blk_folds_create(&options, &self->folds) == BLK_INVALID);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, self->indents) == BLK_OK);
    TEST_CHECK(blk_folds_create(&options, &self->folds) == BLK_OK);
}

static void world_open(folds_world *self, const char *of, uint32_t flags) {
    view_world_open(&self->world, of, NULL);
    world_folds_open(self, flags);
}

static void world_close(folds_world *self) {
    if (self->folds != NULL) blk_folds_destroy(self->folds);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, NULL) == BLK_OK);
    blk_document_indents_destroy(self->indents);
    view_world_close(&self->world);
}

static blk_result run(folds_world *self, uint32_t kind, uint32_t levels) {
    const blk_folds_command command = {.size = sizeof(command), .kind = kind, .levels = levels};
    return blk_folds_do(self->folds, &command);
}

static uint32_t rows_count(folds_world *self) {
    return view_world_info(&self->world).rows_count;
}

static uint64_t cursor_at(folds_world *self) {
    blk_selection one;
    TEST_CHECK(blk_editor_selections(self->world.editor, &one, 1) == 1);
    return one.cursor;
}

static blk_folds_info info_of(const folds_world *self) {
    blk_folds_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_folds_info_get(self->folds, &info) == BLK_OK);
    return info;
}

static uint64_t version_of(const folds_world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->world.document, &info) == BLK_OK);
    return info.version;
}

// The slow way: the first one of all of them that starts there and hides something.
static void at_line_check(const folds_world *self, uint32_t line) {
    blk_fold wanted = {.start_line = 0};
    bool is_there = false;
    for (uint32_t at = 0; !is_there && blk_folds_get(self->folds, at, &wanted) == BLK_OK; at += 1) {
        is_there = wanted.start_line == line && wanted.end_line > line;
    }
    blk_fold fold = {.start_line = 77};
    const blk_result result = blk_folds_at_line(self->folds, line, &fold);
    TEST_CHECK(result == (is_there ? BLK_OK : BLK_NOTHING_TO_DO));
    TEST_CHECK(is_there ? memcmp(&fold, &wanted, sizeof(fold)) == 0 : fold.start_line == 77);
}

static void what_folds_goes_out_of_the_view(void) {
    static folds_world self;
    world_open(&self, text, 0);
    TEST_CHECK(info_of(&self).is_stale == 1);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_BUSY);
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_DONE);
    TEST_CHECK(info_of(&self).is_stale == 0 && info_of(&self).count == 3);
    blk_fold fold;
    TEST_CHECK(blk_folds_get(self.folds, 0, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 0 && fold.end_line == 4);
    TEST_CHECK(blk_folds_get(self.folds, 1, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 1 && fold.end_line == 3 && fold.is_collapsed == 0);
    TEST_CHECK(blk_folds_get(self.folds, 3, &fold) == BLK_INVALID);
    TEST_CHECK(blk_folds_from(self.folds, 0) == 0 && blk_folds_from(self.folds, 2) == 2);
    TEST_CHECK(blk_folds_from(self.folds, 7) == 3);
    for (uint32_t line = 0; line < 12; line += 1) at_line_check(&self, line);
    at_line_check(&self, UINT32_MAX);
    TEST_CHECK(blk_folds_at_line(self.folds, 1, &fold) == BLK_OK && fold.end_line == 3);
    // The cursor in `c` goes to the end of the line that is seen.
    view_world_cursor(&self.world, 7);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD, 0) == BLK_OK);
    TEST_CHECK(rows_count(&self) == 7 && cursor_at(&self) == 4);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(rows_count(&self) == 4 && cursor_at(&self) == 1);
    const blk_frame frame = view_world_frame(&self.world);
    view_world_row_is(&frame, 0, "a");
    view_world_row_is(&frame, 1, "f");
    TEST_CHECK(run(&self, BLK_FOLDS_DO_UNFOLD_ALL, 0) == BLK_OK);
    TEST_CHECK(rows_count(&self) == 9);
    world_close(&self);
}

// An app paints between an edit and the steps that look for the folds again.
static void what_an_edit_leaves_until_the_steps(void) {
    static folds_world self;
    world_open(&self, text, 0);
    (void)steps_run(self.folds);
    // Lines 1 to 3 are one now, so their fold has one line and hides none.
    const blk_edit edit = {.start = 4, .end = 11};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(info_of(&self).is_stale == 1);
    blk_fold fold;
    TEST_CHECK(blk_folds_get(self.folds, 1, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 1 && fold.end_line == 1);
    TEST_CHECK(blk_folds_at_line(self.folds, 1, &fold) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_folds_get(self.folds, 0, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 0 && fold.end_line == 2);
    (void)steps_run(self.folds);
    for (uint32_t at = 0; at < info_of(&self).count; at += 1) {
        TEST_CHECK(blk_folds_get(self.folds, at, &fold) == BLK_OK);
        TEST_CHECK(fold.start_line < fold.end_line);
    }
    world_close(&self);
}

// Until the steps, edits may leave them in another order, and then an app has to look at all. The
// first edit joins some lines, and the second one writes others in their place.
static void what_edits_put_out_of_order(void) {
    static folds_world self;
    static const uint8_t breaks[] = "\n\n\n";
    const uint64_t bytes = sizeof(text) - 1U;
    const uint32_t inner = 1; // It is folded, and the one around it is not.
    const blk_folds_command fold_it = {
        .size = sizeof(fold_it), .kind = BLK_FOLDS_DO_FOLD, .lines = &inner, .lines_count = 1};
    uint32_t moved = 0;
    for (uint64_t pair = 0; pair < bytes * bytes; pair += 1) {
        const blk_edit edits[] = {{.start = pair / bytes, .end = pair % bytes},
            {.start = pair / bytes, .end = pair / bytes, .text = breaks, .text_bytes = 3}};
        if (edits[0].start > edits[0].end) continue;
        world_open(&self, text, 0);
        (void)steps_run(self.folds);
        TEST_CHECK(blk_folds_do(self.folds, &fold_it) == BLK_OK);
        for (uint32_t index = 0; index < 2; index += 1) {
            const blk_command command = {
                .size = sizeof(command), .edits = &edits[index], .count = 1};
            (void)blk_document_edit(self.world.document, &command, NULL);
        }
        uint32_t last = 0;
        for (uint32_t at = 0; at < info_of(&self).count; at += 1) {
            blk_fold fold;
            TEST_CHECK(blk_folds_get(self.folds, at, &fold) == BLK_OK);
            TEST_CHECK(blk_folds_from(self.folds, fold.start_line) <= at);
            moved += fold.start_line < last ? 1U : 0U;
            last = fold.start_line;
        }
        for (uint32_t line = 0; line < 12; line += 1) at_line_check(&self, line);
        world_close(&self);
    }
    TEST_CHECK(moved > 0);
}

// Each edit that joins a line looks at every range that is in the line by then. After enough of
// them the ranges that are open go until the next steps, and what is folded stays.
static void thousands_of_lines_that_are_joined(void) {
    enum { BLOCKS = 2000, BLOCK_BYTES = 5, JOINED = 1500 };
    static char blocks[(BLOCKS * BLOCK_BYTES) + 1];
    for (uint32_t at = 0; at < BLOCKS * BLOCK_BYTES; at += 1) blocks[at] = "a\n b\n"[at % 5U];
    static folds_world self;
    world_open(&self, blocks, 0);
    (void)steps_run(self.folds);
    TEST_CHECK(info_of(&self).count == BLOCKS);
    const uint32_t line = (2U * BLOCKS) - 2U;
    const blk_folds_command fold_it = {
        .size = sizeof(fold_it), .kind = BLK_FOLDS_DO_FOLD, .lines = &line, .lines_count = 1};
    TEST_CHECK(blk_folds_do(self.folds, &fold_it) == BLK_OK);
    blk_fold fold;
    TEST_CHECK(blk_folds_get(self.folds, BLOCKS - 1U, &fold) == BLK_OK);
    const uint32_t end = fold.end_line;
    // "a b", and then the next block goes after it: from the end, so that no place moves.
    for (uint32_t at = JOINED; at > 0; at -= 1) {
        const uint64_t start = (uint64_t)(at - 1U) * BLOCK_BYTES;
        const blk_edit edits[] = {
            {.start = start + 1U, .end = start + 2U}, {.start = start + 4U, .end = start + 5U}};
        const blk_command command = {.size = sizeof(command), .edits = edits, .count = 2};
        TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    }
    TEST_CHECK(info_of(&self).count < BLOCKS - JOINED);
    const uint32_t last = info_of(&self).count - 1U;
    TEST_CHECK(blk_folds_get(self.folds, last, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == line - (2U * JOINED));
    TEST_CHECK(fold.end_line == end - (2U * JOINED));
    TEST_CHECK(fold.is_collapsed != 0);
    (void)steps_run(self.folds);
    TEST_CHECK(info_of(&self).count == BLOCKS - JOINED);
    world_close(&self);
}

static void a_view_that_comes_and_goes(void) {
    static folds_world self;
    world_open(&self, text, 0);
    (void)steps_run(self.folds);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    blk_view_destroy(self.world.view);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_UNFOLD_ALL, 0) == BLK_OK);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    const blk_view_options options = view_world_options(&self.world);
    TEST_CHECK(blk_view_create(&options, &self.world.view) == BLK_OK);
    TEST_CHECK(rows_count(&self) == 4);
    TEST_CHECK(blk_editor_indents_set(self.world.editor, NULL) == BLK_BUSY);
    const blk_folds_options again = options_usual(&self);
    blk_folds *other = NULL;
    TEST_CHECK(blk_folds_create(&again, &other) == BLK_BUSY);
    // Without them, everything is seen.
    blk_folds_destroy(self.folds);
    self.folds = NULL;
    TEST_CHECK(rows_count(&self) == 9);
    world_close(&self);
}

static void edits_and_steps(void) {
    static folds_world self;
    world_open(&self, text, 0);
    (void)steps_run(self.folds);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    view_world_cursor(&self.world, 0);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "\n") == BLK_OK);
    TEST_CHECK(rows_count(&self) == 5);
    TEST_CHECK(info_of(&self).is_stale == 1);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_UNFOLD_ALL, 0) == BLK_BUSY);
    (void)steps_run(self.folds);
    blk_fold fold;
    TEST_CHECK(blk_folds_get(self.folds, 0, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 1 && fold.end_line == 5 && fold.is_collapsed == 1);
    // While a command is open, nobody changes the lines that are seen.
    bk_api_editor(self.world.editor)->is_in_sequence = true;
    uint32_t state = 0;
    TEST_CHECK(blk_folds_step(self.folds, &state) == BLK_BUSY);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_UNFOLD_ALL, 0) == BLK_BUSY);
    TEST_CHECK(blk_folds_settings_set(self.folds, BLK_FOLDS_OFF, 0) == BLK_BUSY);
    TEST_CHECK(blk_folds_reveal(self.folds) == BLK_BUSY);
    bk_api_editor(self.world.editor)->is_in_sequence = false;
    TEST_CHECK(blk_folds_settings_set(self.folds, BLK_FOLDS_OFF, 0) == BLK_OK);
    TEST_CHECK(rows_count(&self) == 10 && info_of(&self).count == 0);
    TEST_CHECK(blk_folds_settings_set(self.folds, 16, 0) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_folds_settings_set(self.folds, 0, 5001) == BLK_INVALID);
    world_close(&self);
}

// `f` goes into the fold of `a`, which opens if somebody is in that line.
static void a_fold_that_reaches_a_cursor_opens(void) {
    static const uint64_t places[] = {0, 17};
    for (uint32_t index = 0; index < 2; index += 1) {
        static folds_world self;
        world_open(&self, text, 0);
        (void)steps_run(self.folds);
        TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
        const blk_selection cursors[] = {
            {.anchor = 0, .cursor = 0}, {.anchor = places[index], .cursor = places[index]}};
        TEST_CHECK(blk_editor_select(self.world.editor, cursors, 1U + index, NULL) == BLK_OK);
        const blk_edit edit = {
            .start = 16, .end = 16, .text = (const uint8_t *)" ", .text_bytes = 1};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
        (void)steps_run(self.folds);
        blk_fold fold;
        TEST_CHECK(blk_folds_get(self.folds, 0, &fold) == BLK_OK);
        TEST_CHECK(fold.start_line == 0 && fold.end_line == 5);
        TEST_CHECK(fold.is_collapsed == 1U - index);
        world_close(&self);
    }
}

static void ranges_of_the_app(void) {
    static folds_world self;
    world_open(&self, text, BLK_FOLDS_HAS_RANGES);
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_NEEDS_RANGES);
    const uint64_t version = version_of(&self);
    blk_fold_given ranges[] = {{.start_line = 5, .end_line = 8, .kind = BLK_FOLD_OWN + 1U},
        {.start_line = 1, .end_line = 2, .kind = BLK_FOLD_COMMENT}};
    TEST_CHECK(blk_folds_give(self.folds, version + 1U, ranges, 2) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_folds_give(self.folds, version, NULL, 1) == BLK_INVALID);
    ranges[0].kind = 256;
    TEST_CHECK(blk_folds_give(self.folds, version, ranges, 2) == BLK_INVALID);
    ranges[0].kind = BLK_FOLD_OWN + 1U;
    TEST_CHECK(blk_folds_give(self.folds, version, ranges, 2) == BLK_OK);
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_DONE);
    blk_fold fold;
    TEST_CHECK(blk_folds_get(self.folds, 1, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 5 && fold.kind == BLK_FOLD_OWN + 1U);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_COMMENTS, 0) == BLK_OK);
    TEST_CHECK(rows_count(&self) == 8);
    blk_folds_forget_given(self.folds);
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_NEEDS_RANGES);
    TEST_CHECK(blk_folds_give(self.folds, version, NULL, 0) == BLK_OK);
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_DONE);
    TEST_CHECK(blk_folds_get(self.folds, 0, &fold) == BLK_OK && fold.start_line == 0);
    TEST_CHECK(blk_folds_settings_set(self.folds, 0, 0) == BLK_OK);
    TEST_CHECK(blk_folds_give(self.folds, version, ranges, 2) == BLK_INVALID);
    world_close(&self);
}

static void where_the_cursor_goes(void) {
    static folds_world self;
    world_open(&self, text, 0);
    (void)steps_run(self.folds);
    view_world_cursor(&self.world, 11); // In `d`.
    TEST_CHECK(run(&self, BLK_FOLDS_DO_GO_PARENT, 0) == BLK_OK);
    TEST_CHECK(cursor_at(&self) == 2);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_GO_NEXT, 0) == BLK_NOTHING_TO_DO); // Not inside of `a`.
    TEST_CHECK(run(&self, BLK_FOLDS_DO_GO_PARENT, 0) == BLK_OK);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_GO_NEXT, 0) == BLK_OK);
    TEST_CHECK(cursor_at(&self) == 18);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_GO_NEXT, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_GO_PREVIOUS, 0) == BLK_OK);
    // From the lines 5 and 6 on.
    const blk_selection some = {.anchor = 20, .cursor = 16};
    TEST_CHECK(blk_editor_select(self.world.editor, &some, 1, NULL) == BLK_OK);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_MAKE, 0) == BLK_OK);
    const uint32_t at = blk_folds_from(self.folds, 5);
    blk_fold fold;
    TEST_CHECK(blk_folds_get(self.folds, at, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 5 && fold.source == BLK_FOLD_MADE && fold.is_collapsed == 1);
    TEST_CHECK(cursor_at(&self) == 16);
    blk_fold_saved saved[2];
    TEST_CHECK(blk_folds_save(self.folds, saved, 2) == 1 && saved[0].source == BLK_FOLD_MADE);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_REMOVE_MADE, 0) == BLK_OK);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_REMOVE_MADE, 0) == BLK_BUSY); // Others may be found there.
    (void)steps_run(self.folds);
    // As in Monaco, they are found again even if there were none to remove.
    TEST_CHECK(run(&self, BLK_FOLDS_DO_REMOVE_MADE, 0) == BLK_OK);
    (void)steps_run(self.folds);
    TEST_CHECK(blk_folds_save(self.folds, NULL, 0) == 0);
    // Any number but zero is yes.
    TEST_CHECK(blk_folds_restore(self.folds, saved, 1, 2) == BLK_OK);
    blk_folds_info folds = {.size = sizeof(folds)};
    TEST_CHECK(blk_folds_info_get(self.folds, &folds) == BLK_OK);
    TEST_CHECK(folds.has_folded_imports == 1);
    TEST_CHECK(blk_folds_get(self.folds, blk_folds_from(self.folds, 5), &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == 5 && fold.is_collapsed == 1);
    saved[0].source = 3;
    TEST_CHECK(blk_folds_restore(self.folds, saved, 1, 0) == BLK_UNSUPPORTED);
    world_close(&self);
}

static void clicks(void) {
    static folds_world self;
    world_open(&self, text, 0);
    (void)steps_run(self.folds);
    blk_folds_press press = {.size = sizeof(press), .line = 1};
    TEST_CHECK(blk_folds_press_do(self.folds, &press) == BLK_OK);
    TEST_CHECK(rows_count(&self) == 7);
    press.where = BLK_FOLDS_PRESS_AFTER; // Without its flag it does nothing.
    TEST_CHECK(blk_folds_press_do(self.folds, &press) == BLK_NOTHING_TO_DO);
    press.where = BLK_FOLDS_PRESS_END;
    TEST_CHECK(blk_folds_press_do(self.folds, &press) == BLK_OK);
    TEST_CHECK(rows_count(&self) == 9);
    press.where = 3;
    TEST_CHECK(blk_folds_press_do(self.folds, &press) == BLK_UNSUPPORTED);
    // Someone puts the cursor in a line that is hidden.
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    view_world_cursor(&self.world, 7);
    TEST_CHECK(blk_folds_reveal(self.folds) == BLK_OK);
    TEST_CHECK(blk_folds_reveal(self.folds) == BLK_NOTHING_TO_DO);
    TEST_CHECK(rows_count(&self) == 8 && cursor_at(&self) == 7);
    world_close(&self);
}

// Going to a fold that is inside of a folded one opens what hides it.
static void nobody_goes_where_nothing_is_seen(void) {
    static folds_world self;
    uint32_t opened = 0;
    for (uint32_t kind = BLK_FOLDS_DO_GO_PARENT; kind <= BLK_FOLDS_DO_GO_NEXT; kind += 1) {
        world_open(&self, text, 0);
        (void)steps_run(self.folds);
        const uint64_t bytes = blk_text_end(blk_document_text(self.world.document)).byte;
        for (uint64_t byte = 0; byte <= bytes; byte += 1) {
            view_world_cursor(&self.world, byte);
            (void)run(&self, BLK_FOLDS_DO_FOLD_ALL, 0);
            (void)blk_folds_reveal(self.folds); // Where it starts.
            const uint64_t before = info_of(&self).version;
            if (run(&self, kind, 0) != BLK_OK) continue;
            opened += info_of(&self).version != before ? 1U : 0U;
            TEST_CHECK(blk_folds_reveal(self.folds) == BLK_NOTHING_TO_DO);
        }
        world_close(&self);
    }
    TEST_CHECK(opened > 0);
}

static void what_is_wrong(void) {
    static folds_world self;
    world_open(&self, text, 0);
    (void)steps_run(self.folds);
    const uint32_t backwards[] = {3, 1};
    blk_folds_command command = {
        .size = sizeof(command), .kind = BLK_FOLDS_DO_FOLD, .lines = backwards, .lines_count = 2};
    TEST_CHECK(blk_folds_do(self.folds, &command) == BLK_INVALID);
    command.lines = NULL;
    TEST_CHECK(blk_folds_do(self.folds, &command) == BLK_INVALID);
    command.lines_count = 0;
    command.kind = BLK_FOLDS_DO_GO_NEXT + 1U;
    TEST_CHECK(blk_folds_do(self.folds, &command) == BLK_UNSUPPORTED);
    // The first line that is not in the text, and the last number.
    const uint32_t after = (uint32_t)blk_text_end(blk_document_text(self.world.document)).line + 1U;
    const uint32_t missing[] = {after, UINT32_MAX};
    for (uint32_t at = 0; at < 2; at += 1) {
        command = (blk_folds_command){.size = sizeof(command),
            .kind = BLK_FOLDS_DO_TOGGLE,
            .lines = &missing[at],
            .lines_count = 1};
        TEST_CHECK(blk_folds_do(self.folds, &command) == BLK_INVALID);
        const blk_folds_press press = {.size = sizeof(press), .line = missing[at]};
        TEST_CHECK(blk_folds_press_do(self.folds, &press) == BLK_INVALID);
    }
    blk_folds_destroy(self.folds);
    self.folds = NULL;
    const blk_folds_options good = options_usual(&self);
    blk_folds_options wrong[7];
    for (uint32_t at = 0; at < 7; at += 1) {
        wrong[at] = good;
    }
    wrong[0].size -= 1;
    wrong[1].flags = 16;
    wrong[2].editor = NULL;
    wrong[3].limit = 65001;
    wrong[4].limit_max = 100; // Less than the usual limit.
    wrong[5].kept_max = 65000;
    wrong[6].allocator.release = NULL;
    blk_folds *folds = NULL;
    for (uint32_t at = 0; at < 7; at += 1) {
        const blk_result expected = at == 1 ? BLK_UNSUPPORTED : BLK_INVALID;
        TEST_CHECK(blk_folds_create(&wrong[at], &folds) == expected);
    }
    TEST_CHECK(folds == NULL);
    world_close(&self);
}

// The person turns folding off while a server looks for the ranges (#81).
static void ranges_that_come_after_it_is_off(void) {
    static folds_world self;
    world_open(&self, text, BLK_FOLDS_HAS_RANGES);
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_NEEDS_RANGES);
    TEST_CHECK(
        blk_folds_settings_set(self.folds, BLK_FOLDS_HAS_RANGES | BLK_FOLDS_OFF, 0) == BLK_OK);
    blk_fold_given range = {.start_line = 0, .end_line = 2};
    TEST_CHECK(blk_folds_give(self.folds, 0, &range, 1) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_folds_give(self.folds, 0, NULL, 0) == BLK_NOTHING_TO_DO);
    world_close(&self);
}

static void rows_are(folds_world *self, const char *expected) {
    const uint32_t count = rows_count(self);
    const blk_frame frame = view_world_frame(&self->world);
    TEST_CHECK(count == strlen(expected));
    // The screen is shorter than the text.
    for (uint32_t row = 0; row < count && row < frame.rows_count; row += 1) {
        const char line[] = {expected[row], '\0'};
        // The blanks before the letter are not what this looks at.
        const char *const wanted[] = {"a", " b", " c", " d", " e", "f"};
        view_world_row_is(&frame, row, wanted[(uint32_t)line[0] - 'a']);
    }
}

// An editor of differences hides what is equal, and a person folds around it (#110).
static void the_app_and_the_folds_hide_apart(void) {
    static folds_world self;
    world_open(&self, "a\n b\n c\n d\n e\nf", 0);
    blk_view *view = self.world.view;
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_DONE);
    TEST_CHECK(blk_view_lines_hide(view, 2, 2) == BLK_OK);
    rows_are(&self, "abef");
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    rows_are(&self, "af");
    TEST_CHECK(run(&self, BLK_FOLDS_DO_UNFOLD_ALL, 0) == BLK_OK);
    rows_are(&self, "abef");
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    // They are inside of a fold, and it does not open.
    TEST_CHECK(blk_view_lines_show(view, 2, 2) == BLK_OK);
    rows_are(&self, "af");
    TEST_CHECK(run(&self, BLK_FOLDS_DO_UNFOLD_ALL, 0) == BLK_OK);
    rows_are(&self, "abcdef");
    // The other order, and a part of the fold.
    TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_ALL, 0) == BLK_OK);
    TEST_CHECK(blk_view_lines_hide(view, 3, 2) == BLK_OK);
    TEST_CHECK(blk_view_lines_hide(view, 0, 6) == BLK_INVALID);
    TEST_CHECK(run(&self, BLK_FOLDS_DO_UNFOLD_ALL, 0) == BLK_OK);
    rows_are(&self, "abcf");
    world_close(&self);
}

static void fold_is(const blk_folds *folds, uint32_t at, uint32_t start, uint32_t end) {
    blk_fold fold;
    TEST_CHECK(blk_folds_get(folds, at, &fold) == BLK_OK);
    TEST_CHECK(fold.start_line == start && fold.end_line == end);
}

// Two editors of a document, each one with its own size of a tab and its own object (#303).
// The ranges that a cursor is in stay open, whatever the order in which the app gave the cursors.
static void the_order_of_the_cursors_says_nothing(void) {
    static folds_world self;
    static char blocks[(PARTS * 5U) + 1U];
    for (uint32_t at = 0; at < PARTS * 5U; at += 1) blocks[at] = "a\n b\n"[at % 5U];
    for (uint32_t step = 1; step < PARTS; step += 1) { // `PARTS` is a prime.
        world_open(&self, blocks, 0);
        TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_DONE);
        TEST_CHECK(info_of(&self).count == PARTS);
        blk_selection cursors[PARTS];
        bool has_cursor[PARTS] = {false};
        const uint32_t count = 1U + (step % 8U);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t block = (index * step) % PARTS;
            const uint64_t place = (uint64_t)block * 5U;
            cursors[index] = (blk_selection){.anchor = place, .cursor = place};
            has_cursor[block] = true;
        }
        TEST_CHECK(blk_editor_select(self.world.editor, cursors, count, NULL) == BLK_OK);
        TEST_CHECK(run(&self, BLK_FOLDS_DO_FOLD_LEVEL, 1) == BLK_OK);
        for (uint32_t block = 0; block < PARTS; block += 1) {
            blk_fold fold;
            TEST_CHECK(blk_folds_get(self.folds, block, &fold) == BLK_OK);
            TEST_CHECK(fold.start_line == 2U * block);
            TEST_CHECK((fold.is_collapsed == 0) == has_cursor[block]);
        }
        world_close(&self);
    }
}

static void two_sizes_of_a_tab(void) {
    static folds_world self;
    world_open(&self, "a\n\tb\n\t\tc\n    d\n\t\te\nf", 0);
    blk_editor_settings settings = {.size = sizeof(settings), .tab_size = 8};
    TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
    settings.tab_size = 2;
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self.world.memory),
        .document = self.world.document,
        .settings = &settings};
    blk_editor *other = NULL;
    TEST_CHECK(blk_editor_create(&options, &other) == BLK_OK);
    const blk_document_indents_options own = {.size = sizeof(own),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = app_allocator(&self.world.memory),
        .document = self.world.document};
    blk_document_indents *indents = NULL;
    TEST_CHECK(blk_document_indents_create(&own, &indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(other, indents) == BLK_OK);
    blk_folds_options of_other = options_usual(&self);
    of_other.editor = other;
    blk_folds *folds = NULL;
    TEST_CHECK(blk_folds_create(&of_other, &folds) == BLK_OK);
    TEST_CHECK(steps_run(folds) == BLK_FOLDS_DONE);
    TEST_CHECK(steps_run(self.folds) == BLK_FOLDS_DONE);
    TEST_CHECK(info_of(&self).count == 3);
    fold_is(self.folds, 0, 0, 4);
    fold_is(self.folds, 1, 1, 2);
    fold_is(self.folds, 2, 3, 4);
    blk_folds_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_folds_info_get(folds, &info) == BLK_OK && info.count == 2);
    fold_is(folds, 0, 0, 4);
    fold_is(folds, 1, 1, 4);
    blk_folds_destroy(folds);
    TEST_CHECK(blk_editor_indents_set(other, NULL) == BLK_OK);
    blk_document_indents_destroy(indents);
    blk_editor_destroy(other);
    world_close(&self);
}

// Nobody has measured the rows after a line, and their number is a guess. What walks over them
// measures them as it goes, and they may become fewer than when it started (#835).
static void rows_that_become_fewer_while_a_command_walks(void) {
    static folds_world self;
    static const char of[] = "word\nword {\n\tword word (1) word\n}\n\n\t\te\n";
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_ON;
    settings.width = 20U * (uint32_t)WORLD_COLUMN;
    view_world_open(&self.world, of, &settings);
    world_folds_open(&self, 0);
    (void)steps_run(self.folds);
    const uint32_t line = 1;
    const blk_folds_command fold_it = {
        .size = sizeof(fold_it), .kind = BLK_FOLDS_DO_TOGGLE, .lines = &line, .lines_count = 1};
    TEST_CHECK(blk_folds_do(self.folds, &fold_it) == BLK_OK);
    settings.width = 3U * (uint32_t)WORLD_COLUMN;
    settings.height = (uint32_t)WORLD_ROW;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_DOWN, NULL) == BLK_OK);
    settings.width = 12U * (uint32_t)WORLD_COLUMN;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    const uint64_t end = sizeof(of) - 1U;
    const blk_editor_command add = {
        .size = sizeof(add), .kind = BLK_DO_CREATE_CURSOR, .place = end};
    TEST_CHECK(blk_editor_do(self.world.editor, &add, NULL) == BLK_OK);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_BLANK_AFTER, NULL) == BLK_OK);
    blk_selection found[2];
    TEST_CHECK(blk_editor_selections(self.world.editor, found, 2) == 2);
    // The blank line after the brace, and the last one, where there is none after it.
    TEST_CHECK(found[0].cursor == 34 && found[1].cursor == end);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_folds_goes_out_of_the_view),
        TEST_CASE(what_an_edit_leaves_until_the_steps),
        TEST_CASE(what_edits_put_out_of_order),
        TEST_CASE(thousands_of_lines_that_are_joined),
        TEST_CASE(a_view_that_comes_and_goes),
        TEST_CASE(edits_and_steps),
        TEST_CASE(a_fold_that_reaches_a_cursor_opens),
        TEST_CASE(ranges_of_the_app),
        TEST_CASE(where_the_cursor_goes),
        TEST_CASE(clicks),
        TEST_CASE(nobody_goes_where_nothing_is_seen),
        TEST_CASE(what_is_wrong),
        TEST_CASE(ranges_that_come_after_it_is_off),
        TEST_CASE(the_app_and_the_folds_hide_apart),
        TEST_CASE(the_order_of_the_cursors_says_nothing),
        TEST_CASE(two_sizes_of_a_tab),
        TEST_CASE(rows_that_become_fewer_while_a_command_walks),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
