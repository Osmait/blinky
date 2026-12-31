#include "simulator/run.h"

#include "base/assert.h"
#include "simulator/simulator.h"
#include "test.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STEPS_LEAST 20U
#define STEPS_MORE 200U
#define STEP_BYTES 6U
#define ROOM_TURNS 10U
#define UNDO_MAX 40000U

// From where it comes -----------------------------------------------------------------------------

static uint64_t run_number(test_random *random) {
    const uint64_t high = test_random_next(random);
    return (high << 32U) | test_random_next(random);
}

/// In each run some actions come often and others never do: with all of them always, what needs
/// several of one kind hardly happens.
static void run_weights(test_random *random, uint32_t *weights) {
    static const uint32_t times[] = {0, 1, 1, 2, 6};
    for (uint32_t index = 0; index < sim_actions_count; index += 1) {
        weights[index] = sim_actions[index].weight * times[test_random_next(random) % 5U];
    }
    weights[0] += 1; // There is always one.
}

sim_run sim_run_of_seed(uint64_t seed) {
    test_random random = {.state = seed};
    sim_run run = {.setup = run_number(&random)};
    uint32_t weights[SIM_ACTIONS_MAX] = {0};
    TEST_CHECK(sim_actions_count <= SIM_ACTIONS_MAX);
    run_weights(&random, weights);
    uint32_t sum = 0;
    for (uint32_t index = 0; index < sim_actions_count; index += 1) sum += weights[index];
    run.steps_count = STEPS_LEAST + (test_random_next(&random) % STEPS_MORE);
    for (uint32_t step = 0; step < run.steps_count; step += 1) {
        uint32_t left = test_random_next(&random) % (sum > 0 ? sum : 1U);
        uint32_t action = 0;
        while (left >= weights[action]) {
            left -= weights[action];
            action += 1;
        }
        run.steps[step] = (sim_step){.action = action, .choices = run_number(&random)};
    }
    return run;
}

static uint32_t run_action_named(const char *name) {
    uint32_t found = 0;
    while (strcmp(sim_actions[found].name, name) != 0) {
        found += 1;
        TEST_CHECK(found < sim_actions_count);
    }
    return found;
}

uint32_t sim_run_pairs(void) {
    return sim_actions_count * sim_actions_count;
}

sim_run sim_run_of_pair(uint32_t pair, uint64_t seed) {
    TEST_CHECK(pair < sim_run_pairs());
    test_random random = {.state = (seed * sim_run_pairs()) + pair};
    const uint32_t first = pair / sim_actions_count;
    const uint32_t second = pair % sim_actions_count;
    const uint32_t edit = run_action_named("edit");
    // The second one comes twice: what it finds open the first time, it may close, and then not
    // see.
    const uint32_t actions[] = {edit, first, second, second, first, run_action_named("wait")};
    sim_run run = {.setup = run_number(&random)};
    for (uint32_t step = 0; step < sizeof(actions) / sizeof(actions[0]); step += 1) {
        run.steps[step] = (sim_step){.action = actions[step], .choices = run_number(&random)};
        run.steps_count += 1;
    }
    return run;
}

static uint64_t run_bytes_take(const uint8_t *bytes, size_t bytes_count, size_t at, size_t count) {
    uint64_t number = 0;
    for (size_t index = 0; index < count && at + index < bytes_count; index += 1) {
        number |= (uint64_t)bytes[at + index] << (8U * index);
    }
    return number;
}

/// The bytes of a step are less than the choices that it has, and a number that ends early is the
/// first one of everything from there on. So the bytes that lack come from the other ones.
static uint64_t run_choices_fill(uint64_t choices) {
    test_random random = {.state = choices};
    if (choices == 0) return 0;
    return choices | (run_number(&random) << (8U * (STEP_BYTES - 1U)));
}

sim_run sim_run_of_bytes(const uint8_t *bytes, size_t bytes_count) {
    sim_run run = {.setup = run_bytes_take(bytes, bytes_count, 0, 8)};
    for (size_t at = 8; at < bytes_count && run.steps_count < SIM_STEPS_MAX; at += STEP_BYTES) {
        run.steps[run.steps_count] = (sim_step){.action = bytes[at] % sim_actions_count,
            .choices = run_choices_fill(
                run_bytes_take(bytes, bytes_count, at + 1U, STEP_BYTES - 1U))};
        run.steps_count += 1;
    }
    return run;
}

static bool run_step_read(sim_run *run, const char *word, size_t word_bytes) {
    const char *colon = memchr(word, ':', word_bytes);
    if (colon == NULL || run->steps_count == SIM_STEPS_MAX) return false;
    const size_t name_bytes = (size_t)(colon - word);
    for (uint32_t index = 0; index < sim_actions_count; index += 1) {
        const char *name = sim_actions[index].name;
        if (strlen(name) != name_bytes || memcmp(name, word, name_bytes) != 0) continue;
        char *end = NULL;
        const uint64_t choices = strtoull(colon + 1, &end, 16);
        if (end != word + word_bytes) return false;
        run->steps[run->steps_count] = (sim_step){.action = index, .choices = choices};
        run->steps_count += 1;
        return true;
    }
    return false;
}

bool sim_run_read(sim_run *run, const char *text) {
    char *end = NULL;
    if (text[0] != 'x') return false;
    *run = (sim_run){.setup = strtoull(text + 1, &end, 16)};
    if (end == text + 1) return false;
    const char *word = end + strspn(end, " \n");
    while (*word != 0) {
        const size_t word_bytes = strcspn(word, " \n");
        if (!run_step_read(run, word, word_bytes)) return false;
        word += word_bytes;
        word += strspn(word, " \n");
    }
    return true;
}

void sim_run_write(const sim_run *run, char *text, size_t text_max) {
    int32_t wrote = snprintf(text, text_max, "x%" PRIx64, run->setup);
    TEST_CHECK(wrote > 0 && (size_t)wrote < text_max);
    size_t size = (size_t)wrote;
    for (uint32_t step = 0; step < run->steps_count; step += 1) {
        const sim_step *one = &run->steps[step];
        wrote = snprintf(&text[size], text_max - size, " %s:%" PRIx64,
            sim_actions[one->action].name, one->choices);
        TEST_CHECK(wrote > 0 && (size_t)wrote < text_max - size);
        size += (size_t)wrote;
    }
}

// Doing it ----------------------------------------------------------------------------------------

/// Nothing waits any more: no question, no sequence, and nobody replaces.
static void run_quiet(sim *self) {
    sim_choices_set(self, 0, UINT64_MAX);
    sim_background_end(self);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL) continue;
        if (editor->is_open) sim_sequence_cancel(self, editor);
        if (editor->window != 0) sim_vim_escape(self, editor);
    }
}

/// Undo or redo, with as much room as it asks for: somebody closes the file, and takes his time.
static blk_result run_undo_one(sim *self, sim_document *of, bool is_redo, blk_answer *answer) {
    blk_result fits = BLK_LIMIT_REACHED;
    for (uint32_t turn = 0; turn < ROOM_TURNS && fits != BLK_OK; turn += 1) {
        *answer = (blk_answer){.size = sizeof(*answer)};
        // What is seen first does not forget what can be redone.
        fits = blk_document_undo_room(of->document, is_redo ? 1U : 0U, answer);
        if (answer->undo_forgotten > 0) of->may_forget = true;
        if (fits == BLK_OK) break;
        if (fits == BLK_NOTHING_TO_DO) return fits;
        TEST_CHECK((SIM_BIT(fits) & SIM_LIMITS) != 0);
        if (!sim_reserve(self, of, answer->missing_bytes)) return BLK_LIMIT_REACHED;
    }
    *answer = (blk_answer){.size = sizeof(*answer)};
    const blk_result done = is_redo ? blk_document_redo(of->document, answer)
                                    : blk_document_undo(of->document, answer);
    TEST_CHECK(done == BLK_OK || fits != BLK_OK);
    if (answer->undo_forgotten > 0) of->may_forget = true;
    return done;
}

/// All that was done goes away, and comes again.
static void run_undo_all(sim *self, sim_document *of) {
    sim_say(self, "undo and redo all of document %u", of->number);
    static uint8_t last[SIM_TEXT_MAX];
    const uint32_t last_bytes = of->model.text_bytes;
    (void)memcpy(last, of->model.text, last_bytes);
    uint32_t steps = 0;
    blk_answer answer = {.size = sizeof(answer)};
    blk_result done = run_undo_one(self, of, false, &answer);
    for (; done == BLK_OK; steps += 1) {
        TEST_CHECK(steps < UNDO_MAX);
        TEST_CHECK(answer.undo_forgotten == 0);
        sim_model_follow(&of->model, of->document);
        if (of->model.is_too_long) return;
        done = run_undo_one(self, of, false, &answer);
    }
    sim_say(self, "  %u steps, and then %s", steps, blk_result_name(done));
    if ((SIM_BIT(done) & SIM_LIMITS) != 0) return; // There is no more memory for it.
    TEST_CHECK(done == BLK_NOTHING_TO_DO);
    if (!of->may_forget) {
        TEST_CHECK(of->model.text_bytes == of->model.first_bytes);
        TEST_CHECK(of->model.first_bytes == 0 ||
                   memcmp(of->model.text, of->model.first, of->model.first_bytes) == 0);
    }
    of->may_forget = false;
    for (; steps > 0; steps -= 1) {
        done = run_undo_one(self, of, true, &answer);
        if ((SIM_BIT(done) & SIM_LIMITS) != 0) return;
        // To redo one, the ones that are furthest away may go, and the answer says it.
        if (done == BLK_NOTHING_TO_DO && of->may_forget) return;
        TEST_CHECK(done == BLK_OK);
        sim_model_follow(&of->model, of->document);
        if (of->model.is_too_long) return;
    }
    TEST_CHECK(of->model.text_bytes == last_bytes);
    TEST_CHECK(memcmp(of->model.text, last, last_bytes) == 0);
}

static _Noreturn void run_assert(
    void *context, const char *condition, const char *file, uint32_t line) {
    (void)context;
    test_fail(condition, file, line);
}

static void run_step(sim *self, const sim_step *step) {
    const sim_action *action = &sim_actions[step->action];
    sim_say(self, "%s:%" PRIx64, action->name, step->choices);
    sim_choices_set(self, step->choices, UINT64_MAX);
    action->run(self);
    if (self->has_ended) return;
    sim_events_run(self);
    if (self->has_ended) return;
    sim_requests_follow(self);
}

void sim_run_do(const sim_run *run, bool is_said, void (*before)(void)) {
    static sim self;
    self.is_said = is_said;
    bk_assert_handler_set(run_assert, NULL);
    if (before != NULL) before();
    sim_open(&self, run->setup);
    for (uint32_t step = 0; step < run->steps_count && !self.has_ended; step += 1) {
        if (before != NULL) before();
        run_step(&self, &run->steps[step]);
    }
    if (before != NULL) before();
    if (!self.has_ended) run_quiet(&self);
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX && !self.has_ended; index += 1) {
        if (self.documents[index].document == NULL) continue;
        // Each one is as an action: all of them together have no more time than one of them.
        if (before != NULL) before();
        run_undo_all(&self, &self.documents[index]);
    }
    if (before != NULL) before();
    if (!self.has_ended) sim_look(&self);
    sim_close(&self);
}
