// How long a key takes with a list of proposals open, and how long a new list. Only what the
// proposals do: the edit has its own benchmark. The protocol is the one of section 10 of PLAN.md.
//
// Usage: completion_bench PROPOSALS PERCENT
//
// PERCENT of the samples are taken. One process is one run.
#include "features/completion.h"
#include "base/result.h"
#include "edit/editor.h"
#include "features/completion_accept.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_session.h"
#include "features/completion_world.h"
#include "report.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLES 200U
#define LABEL_BYTES 64U
#define PROPOSALS_MAX 100000U
#define BATCH 1000U // As many as an app would give at once.

typedef struct bench {
    completion_world world;
    report_about about;
    char (*labels)[LABEL_BYTES];
    uint32_t count;
    uint32_t samples;
} bench;

static bench self;

// Names as the ones of a program: `getBufferItem1234`. All of them are different.
static void labels_make(void) {
    static const char *const first[] = {
        "get", "set", "create", "is", "on", "find", "read", "to", "add", "Event"};
    static const char *const second[] = {"Element", "Buffer", "Text", "Range", "Model", "Cursor",
        "Line", "Selection", "Token", "Gutter", "Style"};
    static const char *const third[] = {
        "", "Item", "Provider", "Listener", "Options", "AtOffset", "Of"};
    test_random random = {.state = 3};
    for (uint32_t index = 0; index < self.count; index += 1) {
        const char *one = first[test_random_next(&random) % (sizeof(first) / sizeof(first[0]))];
        const char *two = second[test_random_next(&random) % (sizeof(second) / sizeof(second[0]))];
        const char *three = third[test_random_next(&random) % (sizeof(third) / sizeof(third[0]))];
        (void)snprintf(self.labels[index], LABEL_BYTES, "%s%s%s%u", one, two, three, index);
    }
}

static int label_compare(const void *one, const void *other) {
    return strcmp(one, other);
}

static void answer(void) {
    bk_completion *completion = &self.world.completion;
    static bk_completion_proposal batch[BATCH];
    TEST_CHECK(bk_completion_open(completion, completion->request.number));
    for (uint32_t at = 0; at < self.count; at += BATCH) {
        const uint32_t count = self.count - at < BATCH ? self.count - at : BATCH;
        for (uint32_t index = 0; index < count; index += 1) {
            const bk_name label = completion_world_name(self.labels[at + index]);
            batch[index] = (bk_completion_proposal){
                .label = label, .insert = label, .id = at + index, .kind = BK_COMPLETION_FUNCTION};
        }
        TEST_CHECK(bk_completion_add_some(completion, 0, false, batch, count) == 0);
    }
    bk_completion_show(completion, NULL, 0);
}

// One key, and the time of what the proposals do with it.
static uint64_t key(const char *letter) {
    bk_completion *completion = &self.world.completion;
    uint64_t time = report_now();
    bk_do command = {.kind = BK_DO_DELETE_LEFT, .is_without_tokens = true};
    bk_completion_event event = BK_COMPLETION_EVENT_DELETED_LEFT;
    if (letter != NULL) {
        const bk_name name = completion_world_name(letter);
        command = (bk_do){.kind = BK_DO_TYPE,
            .text = name.text,
            .text_bytes = name.size,
            .is_keyboard = true,
            .is_without_tokens = true};
        event = BK_COMPLETION_EVENT_TYPED;
        (void)bk_completion_will_type(completion, name, (bk_name){.text = NULL});
    }
    const uint64_t before = report_now() - time;
    TEST_CHECK(bk_editor_do(&self.world.editor, &command).result == BK_OK);
    completion_world_tokens(&self.world);
    time = report_now();
    bk_completion_did(completion, event);
    return before + (report_now() - time);
}

static void bench_answers(const char *name) {
    for (uint32_t sample = 0; sample < self.samples; sample += 1) {
        bk_completion_ask(&self.world.completion);
        const uint64_t time = report_now();
        answer();
        report_add(report_now() - time);
        TEST_CHECK(self.world.completion.model.shown_count == self.count);
        bk_completion_cancel(&self.world.completion);
    }
    report_times(&self.about, name);
}

// `gebuit`, letter by letter, and back to nothing. Each letter has its own line.
static void bench_keys(void) {
    static const char *const letters[] = {"g", "e", "b", "u", "i", "t"};
    static const char *const names[] = {"letter 1 of gebuit", "letter 2 of gebuit",
        "letter 3 of gebuit", "letter 4 of gebuit", "letter 5 of gebuit", "letter 6 of gebuit"};
    const uint32_t count = sizeof(letters) / sizeof(letters[0]);
    bk_completion_ask(&self.world.completion);
    answer();
    for (uint32_t letter = 0; letter < count; letter += 1) {
        for (uint32_t sample = 0; sample < self.samples; sample += 1) {
            for (uint32_t before = 0; before < letter; before += 1) (void)key(letters[before]);
            report_add(key(letters[letter]));
            for (uint32_t after = 0; after <= letter; after += 1) (void)key(NULL);
        }
        report_times(&self.about, names[letter]);
    }
    for (uint32_t sample = 0; sample < self.samples; sample += 1) {
        (void)key("g");
        (void)key("e");
        report_add(key(NULL));
        (void)key(NULL);
    }
    report_times(&self.about, "Backspace, to one letter");
    TEST_CHECK(self.world.completion.seen == BK_COMPLETION_OPEN);
    bk_completion_cancel(&self.world.completion);
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 3);
    self.count = (uint32_t)strtoul(argv[1], NULL, 10);
    const uint32_t percent = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(self.count > 0 && self.count <= PROPOSALS_MAX);
    TEST_CHECK(percent > 0 && percent <= 100);
    self.samples = SAMPLES * percent / 100U;
    self.about = (report_about){.kind = argv[1], .state = "new"};
    self.labels = calloc(self.count, sizeof(self.labels[0]));
    TEST_CHECK(self.labels != NULL);
    labels_make();
    const bk_completion_limits limits = bk_completion_usual_limits(self.count);
    completion_world_open(&self.world, "", &limits);
    static const char *const letters[] = {"."};
    completion_world_sources(&self.world, 1, letters);
    bench_answers("a list in any order");
    qsort(self.labels, self.count, sizeof(self.labels[0]), label_compare);
    bench_answers("a list almost in order");
    bench_keys();
    completion_world_close(&self.world);
    free(self.labels);
    return 0;
}
