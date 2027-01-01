// What a collector of garbage does: the parts of a document are left in any order and by any
// thread, while the app goes on with the others. A sanitizer sees what is used after its end, and
// at the end all the memory has to be back.
#include "bridge/bridge.h"
#include "help.h"
#include "test.h"

#include <blinky.h>

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define ROUNDS 60U
#define EDITORS 4U
#define STEPS 60U
#define LEFT_MAX 64U

// What the other thread leaves. One of the three is there.
typedef struct part {
    blk_bridge_view *view;
    blk_bridge_editor *editor;
    blk_bridge_snapshot *snapshot;
    blk_bridge_document *document;
} part;

typedef struct parts {
    // Another header of libc gives this type before `pthread.h` does.
    // NOLINTNEXTLINE(misc-include-cleaner)
    pthread_mutex_t lock;
    part left[LEFT_MAX];
    uint32_t count;
    bool is_over;
} parts;

static void part_leave(part one) {
    if (one.view != NULL) blk_bridge_view_leave(one.view);
    if (one.editor != NULL) blk_bridge_editor_leave(one.editor);
    if (one.snapshot != NULL) blk_bridge_snapshot_leave(one.snapshot);
    if (one.document != NULL) blk_bridge_document_leave(one.document);
}

static void *collector_run(void *context) {
    parts *self = context;
    bool is_over = false;
    while (!is_over) {
        part one = {.view = NULL};
        TEST_CHECK(pthread_mutex_lock(&self->lock) == 0);
        if (self->count > 0) {
            self->count -= 1;
            one = self->left[self->count];
        } else {
            is_over = self->is_over;
        }
        TEST_CHECK(pthread_mutex_unlock(&self->lock) == 0);
        part_leave(one);
    }
    return NULL;
}

// This thread or the other one.
static void leave(parts *self, test_random *random, part one) {
    if (test_random_next(random) % 3U == 0) {
        part_leave(one);
        return;
    }
    TEST_CHECK(pthread_mutex_lock(&self->lock) == 0);
    TEST_CHECK(self->count < LEFT_MAX);
    // Not always the last one, so that a document goes before its views.
    const uint32_t at = test_random_next(random) % (self->count + 1U);
    self->left[self->count] = self->left[at];
    self->left[at] = one;
    self->count += 1;
    TEST_CHECK(pthread_mutex_unlock(&self->lock) == 0);
}

typedef struct app {
    blk_bridge_document *document;
    blk_bridge_editor *editors[EDITORS];
    blk_bridge_view *views[EDITORS];
    blk_bridge_snapshot *snapshot;
} app;

// What was left and waits is still there for the core, which takes `BLK_FOLLOWERS_MAX` of them.
static bool is_opened(blk_result result) {
    TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
    return result == BLK_OK;
}

static blk_bridge_editor *editor_try(blk_bridge_document *document) {
    blk_bridge_editor *editor = NULL;
    const blk_editor_settings settings = blk_bridge_settings_of(document);
    return is_opened(blk_bridge_editor_open(document, &settings, &editor)) ? editor : NULL;
}

// What measures has memory of its own, which goes when nobody can be using it: not when its view is
// left, as the app may be measuring in that moment.
static bool measure(void *context, blk_letter_width *letters, uint32_t count) {
    const uint32_t *width = context;
    for (uint32_t index = 0; index < count; index += 1) letters[index].width = *width;
    return true;
}

static blk_bridge_view *view_try(blk_bridge_editor *editor) {
    blk_bridge_view *view = NULL;
    blk_view_settings look = blk_bridge_look(1, 0);
    look.width = 40;
    look.height = 10;
    uint32_t *width = malloc(sizeof(*width));
    TEST_CHECK(width != NULL);
    *width = 1;
    const blk_bridge_view_options options = {
        .settings = &look, .measure = measure, .context = width, .forget = free};
    const blk_result result = blk_bridge_view_open(editor, &options, &view);
    if (result == BLK_OK) return view;
    free(width);
    // The one of before waits too, and an editor has one.
    TEST_CHECK(result == BLK_LIMIT_REACHED ||
               (result == BLK_BUSY && blk_bridge_editor_view(editor) != NULL));
    return NULL;
}

// Opens or uses the parts of one editor.
static void editor_step(app *self, test_random *random, uint32_t at) {
    enter(self->document);
    if (self->editors[at] == NULL) {
        self->editors[at] = editor_try(self->document);
    } else if (self->views[at] == NULL && test_random_next(random) % 2U == 0) {
        self->views[at] = view_try(self->editors[at]);
    } else {
        TEST_CHECK(run(self->editors[at], BLK_DO_TYPE, "x\n") == BLK_OK);
        (void)is_opened(blk_bridge_find(self->editors[at], 0, piece_of("x"), piece_of("")));
        (void)blk_bridge_editor_rest(self->editors[at]);
    }
    if (self->views[at] != NULL) {
        const blk_frame *frame = NULL;
        TEST_CHECK(blk_bridge_view_frame(self->views[at], &frame) == BLK_OK);
    }
    if (self->snapshot == NULL) {
        TEST_CHECK(blk_bridge_snapshot_take(self->document, &self->snapshot) == BLK_OK);
    }
    blk_bridge_exit(self->document);
}

static void app_step(app *self, parts *collector, test_random *random) {
    const uint32_t at = test_random_next(random) % EDITORS;
    const uint32_t what = test_random_next(random) % 8U;
    if (what == 0 && self->views[at] != NULL) {
        leave(collector, random, (part){.view = self->views[at]});
        self->views[at] = NULL;
    } else if (what == 1U && self->editors[at] != NULL) {
        // Both of them go, in any order, as the app has neither.
        const part editor = {.editor = self->editors[at]};
        const part view = {.view = self->views[at]};
        const bool is_first = test_random_next(random) % 2U == 0;
        leave(collector, random, is_first ? editor : view);
        leave(collector, random, is_first ? view : editor);
        self->editors[at] = NULL;
        self->views[at] = NULL;
    } else if (what == 2U && self->snapshot != NULL) {
        leave(collector, random, (part){.snapshot = self->snapshot});
        self->snapshot = NULL;
    } else {
        editor_step(self, random, at);
    }
}

static void any_order_gives_everything_back(void) {
    test_random random = {.state = 7};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        parts collector = {.count = 0};
        TEST_CHECK(pthread_mutex_init(&collector.lock, NULL) == 0);
        // As above.
        // NOLINTNEXTLINE(misc-include-cleaner)
        pthread_t thread;
        TEST_CHECK(pthread_create(&thread, NULL, collector_run, &collector) == 0);
        app self = {.document = round % 2U == 0
                                    ? document_of("int a;\n{\n  b;\n}\n", "c", round % 3U)
                                    : shared_document_of("int a;\n{\n  b;\n}\n", "c", round % 3U)};
        for (uint32_t step = 0; step < STEPS; step += 1) app_step(&self, &collector, &random);
        const uint32_t first = test_random_next(&random) % EDITORS;
        const bool is_document_first = test_random_next(&random) % 2U == 0;
        if (is_document_first) leave(&collector, &random, (part){.document = self.document});
        for (uint32_t index = 0; index < EDITORS; index += 1) {
            const uint32_t at = (first + index) % EDITORS;
            leave(&collector, &random, (part){.editor = self.editors[at]});
            leave(&collector, &random, (part){.view = self.views[at]});
        }
        leave(&collector, &random, (part){.snapshot = self.snapshot});
        if (!is_document_first) leave(&collector, &random, (part){.document = self.document});
        TEST_CHECK(pthread_mutex_lock(&collector.lock) == 0);
        collector.is_over = true;
        TEST_CHECK(pthread_mutex_unlock(&collector.lock) == 0);
        TEST_CHECK(pthread_join(thread, NULL) == 0);
        TEST_CHECK(pthread_mutex_destroy(&collector.lock) == 0);
        memory_is_back();
    }
}

int main(void) {
    const test_case cases[] = {TEST_CASE(any_order_gives_everything_back)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
