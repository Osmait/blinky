// What `.` does when there are several windows of one engine, and some of them stay in Insert mode
// while another one gets the keys. Against a slow model, which keeps what each window typed.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "text/app.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PANES 2U
#define TEXT_MAX 4096U
#define TYPED_MAX 192U
#define ROUNDS 240U
#define STEPS_MAX 24U

typedef struct pane {
    blk_document *document;
    blk_editor *editor;
    uint32_t window;
    bool is_open; // In Insert mode, also while another one gets the keys.
} pane;

/// The keys of a change, without its Escape.
typedef struct change {
    char keys[TYPED_MAX];
} change;

typedef struct desk {
    app_memory memory;
    blk_vim *vim;
    pane panes[PANES];
    bool is_shared; // Both windows are of one document.
    uint64_t time;
    // The model: the change that a window is typing, and the last one that ended.
    change now;
    change last;
    uint32_t owner; // The window of `now`, or PANES.
} desk;

static void desk_open(desk *self, bool is_shared) {
    static const char text[] = "one two\n  three four\n\nfive six\nseven";
    *self = (desk){.is_shared = is_shared, .owner = PANES};
    const blk_vim_options options = {
        .size = sizeof(options), .allocator = app_allocator(&self->memory)};
    TEST_CHECK(blk_vim_create(&options, &self->vim) == BLK_OK);
    for (uint32_t index = 0; index < PANES; index += 1) {
        pane *one = &self->panes[index];
        const blk_document_options document = {.size = sizeof(document),
            .allocator = app_allocator(&self->memory),
            .text = (const uint8_t *)text,
            .text_bytes = sizeof(text) - 1U,
            .text_bytes_max = (uint64_t)TEXT_MAX * 4U,
            .undo_steps_max = 256,
            .anchors_max = 1024};
        one->document = self->panes[0].document;
        if (index == 0 || !is_shared) {
            TEST_CHECK(blk_document_create(&document, &one->document) == BLK_OK);
        }
        const blk_editor_options editor = {.size = sizeof(editor),
            .allocator = app_allocator(&self->memory),
            .document = one->document};
        TEST_CHECK(blk_editor_create(&editor, &one->editor) == BLK_OK);
        TEST_CHECK(blk_vim_window_open(self->vim, one->document, one->editor, NULL, &one->window) ==
                   BLK_OK);
    }
}

static void desk_close(desk *self) {
    for (uint32_t index = 0; index < PANES; index += 1) {
        TEST_CHECK(blk_vim_window_close(self->vim, self->panes[index].window) == BLK_OK);
        blk_editor_destroy(self->panes[index].editor);
    }
    blk_vim_destroy(self->vim);
    for (uint32_t index = 0; index < (self->is_shared ? 1U : PANES); index += 1) {
        TEST_CHECK(blk_document_destroy(self->panes[index].document) == BLK_OK);
    }
}

static void desk_keys(desk *self, uint32_t which, const char *keys) {
    self->time += 1;
    const blk_piece piece = vim_piece(keys);
    (void)blk_vim_keys(self->vim, self->panes[which].window, piece, 0, self->time);
}

static void pane_text(const pane *one, char *bytes) {
    const blk_text *text = blk_document_text(one->document);
    const uint64_t size = blk_text_end(text).byte;
    TEST_CHECK(size < TEXT_MAX);
    uint64_t copied = 0;
    TEST_CHECK(blk_text_read(text, 0, (uint8_t *)bytes, size, &copied) == BLK_OK);
    TEST_CHECK(copied == size);
    bytes[size] = 0;
}

static uint32_t below(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(random) % limit;
}

/// A window starts to type a change. The one that another window was typing ends there.
static void model_start(desk *self, uint32_t which, const char *command) {
    if (self->owner != PANES && self->owner != which) self->last = self->now;
    (void)snprintf(self->now.keys, sizeof(self->now.keys), "%s", command);
    self->owner = which;
}

/// Starts a change in a window, or types some letters if it is in Insert mode.
static void desk_step(desk *self, uint32_t which, test_random *random) {
    static const char *const motions[] = {"", "", "j", "k", "w", "gg", "$"};
    static const char *const commands[] = {"i", "a", "o", "O", "cw", "R", "A", "S", "cc"};
    static const char *const texts[] = {"x", "Yz", " ", "é", "<CR>", "b<BS>", ".", "u"};
    pane *one = &self->panes[which];
    if (!one->is_open) {
        desk_keys(self, which, motions[below(random, sizeof(motions) / sizeof(motions[0]))]);
        const char *command = commands[below(random, sizeof(commands) / sizeof(commands[0]))];
        desk_keys(self, which, command);
        model_start(self, which, command);
        one->is_open = true;
        return;
    }
    const char *text = texts[below(random, sizeof(texts) / sizeof(texts[0]))];
    desk_keys(self, which, text);
    if (self->owner != which) model_start(self, which, "i");
    test_text_add(self->now.keys, sizeof(self->now.keys), text);
}

static void desk_escape(desk *self, uint32_t which) {
    if (!self->panes[which].is_open) return;
    desk_keys(self, which, "<Esc>");
    self->panes[which].is_open = false;
    if (self->owner != which) return; // It typed nothing since the other one changed something.
    self->last = self->now;
    self->owner = PANES;
}

/// `.` does the last change of the model, as somebody who types it in a window that is alone.
static void dot_is_checked(desk *self, uint32_t which) {
    static char before[TEXT_MAX];
    static char now[TEXT_MAX];
    static char wanted[TEXT_MAX];
    if (self->last.keys[0] == 0) return;
    const pane *one = &self->panes[which];
    pane_text(one, before);
    blk_selection main = {0};
    TEST_CHECK(blk_editor_selections(one->editor, &main, 1) == 1);
    desk_keys(self, which, ".");
    pane_text(one, now);
    vim_world alone;
    vim_world_open(&alone, vim_piece(before), main.cursor, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&alone, self->last.keys) == BLK_OK);
    TEST_CHECK(vim_world_keys(&alone, "<Esc>") == BLK_OK);
    (void)vim_world_text(&alone, wanted, sizeof(wanted));
    if (strcmp(now, wanted) != 0) {
        (void)fprintf(stderr, "`.` after %s over [%s] at %u\n  wanted [%s]\n  and it is [%s]\n",
            self->last.keys, before, (uint32_t)main.cursor, wanted, now);
    }
    TEST_CHECK(strcmp(now, wanted) == 0);
    vim_world_close(&alone);
    // It is a change of this window too, and it ends the one that the other was typing.
    const change done = self->last;
    model_start(self, which, "");
    self->last = done;
    self->owner = PANES;
}

/// A window that stays in Insert mode while another one changes something goes on with another
/// insert for `.`, as after a click.
static void each_window_repeats_its_own(void) {
    const test_part part = test_part_asked();
    for (uint32_t round = part.at; round < ROUNDS; round += part.count) {
        // Its own, so that a round is the same in any part.
        test_random random = {.state = 736U + round};
        desk all;
        desk_open(&all, round % 2U == 0);
        const uint32_t steps = 2U + below(&random, STEPS_MAX);
        uint32_t which = 0;
        for (uint32_t step = 0; step < steps; step += 1) {
            if (below(&random, 3) == 0) which = PANES - 1U - which;
            desk_step(&all, which, &random);
            if (below(&random, 6) != 0) continue;
            desk_escape(&all, which);
            dot_is_checked(&all, which);
        }
        desk_escape(&all, which);
        dot_is_checked(&all, which);
        desk_close(&all);
    }
}

typedef struct dot_row {
    const char *keys[4]; // Of the first window and of the second one, by turns.
    const char *after;   // The text of the first one, after `.` in it.
} dot_row;

/// The changes of the report, over two documents.
static void what_the_other_window_types_is_not_repeated(void) {
    static const dot_row rows[] = {
        {{"iXY ", "iw", "z<Esc>gg0", ""}, "zXY zone two"},
        {{"oXY ", "iw", "z<Esc>gg0", ""}, "zone two\nXY z"},
        {{"cwXY ", "iw", "z<Esc>gg0", ""}, "zXY z two"},
        {{"RXY ", "x", "z<Esc>gg0", ""}, "zXY ztwo"},
        // Nothing was typed after the other one: it is the change of before.
        {{"iXY ", "iw", "<Esc>gg0", ""}, "XY XY one two"},
        {{"iXY ", "iw<Esc>", "<Esc>gg0", ""}, "wXY one two"},
        // A window that only moves changes nothing.
        {{"oXY ", "jw", "z<Esc>gg0", ""}, "one two\nXY z\nXY z"},
    };
    static char now[TEXT_MAX];
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        desk all;
        desk_open(&all, false);
        for (uint32_t turn = 0; turn < 4U; turn += 1) {
            desk_keys(&all, turn % 2U, rows[index].keys[turn]);
        }
        desk_keys(&all, 0, ".");
        pane_text(&all.panes[0], now);
        const size_t size = strlen(rows[index].after);
        if (strncmp(now, rows[index].after, size) != 0 || now[size] != '\n') {
            (void)fprintf(stderr, "%s, %s: [%s]\n", rows[index].keys[0], rows[index].keys[1], now);
            wrong += 1;
        }
        desk_close(&all);
    }
    TEST_CHECK(wrong == 0);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(what_the_other_window_types_is_not_repeated),
        TEST_CASE(each_window_repeats_its_own)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
