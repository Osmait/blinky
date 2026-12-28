// Snippets inside of others, and their undo. Two editors get the same snippet and the same steps.
// One of them opens more inside, goes over their places, and undoes all that. From there on both
// have to be the same: the text, the cursors, the places and what each step does.
//
// Of a place that had others inside, only their numbers are compared: what is written over a text
// cuts the places in it, as in Monaco, and the undo does not give them back.
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_session.h"
#include "edit/snippet_variables.h"
#include "edit/snippet_world.h"
#include "edit/snippets.h"
#include "test.h"
#include "text/anchors.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define ROUNDS 3000U
#define UNDOS_MAX 64U
#define TEXT_BYTES 2048U
#define SELECTIONS_MAX 16U
#define CURSORS_FEW 2U

static const char *const templates[] = {
    "a(${1:x}, ${2:y}, ${3:z})",
    "f(${1:p}, ${2:q})",
    "${1:p} ${1/(.*)/<$1>/} $2",
    "get${1:name} ${1/(^.*$)/${1:/capitalize}!/}",
    "f()",
    "f($0)",
    "$1-$1 ${2:n}",
    "${1|m,n|}($2)$3",
    "${1:one ${3:two} ${2:three}} $4",
    "${2:b${1:a}}$1$0;",
};
#define TEMPLATES_COUNT ((uint32_t)(sizeof(templates) / sizeof(templates[0])))
#define NESTED_FROM 8U // The ones with places inside of others.

static bk_snippet_values values;
static uint64_t inside_seen;
static uint64_t steps_after;

static bk_result snippet_insert(snippet_world *self, uint32_t which) {
    const char *text = templates[which];
    const bk_snippet_insert one = {
        .text = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)}, .values = &values};
    const bk_do command = {.kind = BK_DO_SNIPPET, .snippet = &one};
    return bk_editor_do(&self->editor, &command).result;
}

static void step_run(snippet_world *self, uint32_t which) {
    static const uint8_t letters[] = "kl";
    bk_do command = {.kind = BK_DO_TYPE, .text = &letters[which % 2U], .text_bytes = 1};
    if (which == 2U || which == 3U) command = (bk_do){.kind = BK_DO_SNIPPET_NEXT};
    if (which == 4U) command = (bk_do){.kind = BK_DO_SNIPPET_PREVIOUS};
    const bk_result result = bk_editor_do(&self->editor, &command).result;
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
}

static void text_check(const snippet_world *one, const snippet_world *other) {
    uint8_t texts[2][TEXT_BYTES];
    const bk_reader first = bk_document_reader(one->document);
    const bk_reader second = bk_document_reader(other->document);
    const uint64_t bytes = bk_reader_copy(&first, (bk_byte){0}, texts[0], TEXT_BYTES);
    TEST_CHECK(bytes < TEXT_BYTES);
    TEST_CHECK(bk_reader_copy(&second, (bk_byte){0}, texts[1], TEXT_BYTES) == bytes);
    TEST_CHECK(memcmp(texts[0], texts[1], (size_t)bytes) == 0);
}

// Where each place is, which ones are of the same number, and which one is active.
static void places_check(const snippet_world *one, const snippet_world *other, bool is_nested) {
    const bk_snippets *first = &one->editor.snippets;
    const bk_snippets *second = &other->editor.snippets;
    TEST_CHECK(first->ones_count == second->ones_count);
    for (uint32_t at = 0; at < first->ones_count; at += 1U) {
        const bk_snippet_one *a = &first->ones[at];
        const bk_snippet_one *b = &second->ones[at];
        TEST_CHECK(a->stops_from == b->stops_from && a->stops_to == b->stops_to);
        TEST_CHECK(a->active_from == b->active_from && a->active_to == b->active_to);
        for (uint32_t stop = a->stops_from; stop < a->stops_to; stop += 1U) {
            TEST_CHECK(first->stops[stop].is_growing == second->stops[stop].is_growing);
            if (is_nested) continue;
            const bk_snippet_range here = bk_snippet_stop_range(one->document, &first->stops[stop]);
            const bk_snippet_range there = bk_snippet_stop_range(
                other->document, &second->stops[stop]);
            TEST_CHECK(here.start == there.start && here.end == there.end);
        }
    }
}

static void worlds_check(snippet_world *one, snippet_world *other, bool is_nested) {
    text_check(one, other);
    bk_selection here[SELECTIONS_MAX];
    bk_selection there[SELECTIONS_MAX];
    const uint32_t count = bk_editor_selections(&one->editor, here, SELECTIONS_MAX);
    TEST_CHECK(count <= SELECTIONS_MAX);
    TEST_CHECK(bk_editor_selections(&other->editor, there, SELECTIONS_MAX) == count);
    for (uint32_t index = 0; index < count; index += 1U) {
        TEST_CHECK(bk_spot_is_same(here[index].anchor, there[index].anchor));
        TEST_CHECK(bk_spot_is_same(here[index].place, there[index].place));
    }
    const bk_snippet_state first = bk_snippets_state(&one->editor);
    const bk_snippet_state second = bk_snippets_state(&other->editor);
    TEST_CHECK(first.is_open == second.is_open);
    TEST_CHECK(first.has_previous == second.has_previous);
    TEST_CHECK(first.has_next == second.has_next);
    TEST_CHECK((first.choice == BK_MARKER_NONE) == (second.choice == BK_MARKER_NONE));
    if (first.is_open) places_check(one, other, is_nested);
}

// Opens some inside, moves over them, and undoes until the text is the one that there was.
static void inside_play(snippet_world *self, test_random *random) {
    const uint64_t content = self->document->content;
    const uint32_t count = 1U + test_random_next(random) % 3U;
    for (uint32_t index = 0; index < count; index += 1U) {
        // Undo of this editor keeps few selections, and forgets the ones of many cursors.
        if (self->editor.cursors.count > CURSORS_FEW) break;
        const uint32_t which = test_random_next(random) % TEMPLATES_COUNT;
        TEST_CHECK(snippet_insert(self, which) == BK_OK);
        const uint32_t steps = test_random_next(random) % 3U;
        for (uint32_t step = 0; step < steps; step += 1U) {
            // One without places is only a text, and undo of a text never changes the active place.
            const bool may_move = self->editor.snippets.inside_count > 0;
            step_run(self, test_random_next(random) % (may_move ? 5U : 2U));
        }
        if (test_random_next(random) % 4U == 0) {
            (void)bk_editor_do(&self->editor, &(bk_do){.kind = BK_DO_UNDO});
            if (self->document->content == content) return;
        }
    }
    for (uint32_t undo = 0; self->document->content != content; undo += 1U) {
        TEST_CHECK(undo < UNDOS_MAX);
        TEST_CHECK(bk_editor_do(&self->editor, &(bk_do){.kind = BK_DO_UNDO}).result == BK_OK);
    }
}

static void round_play(uint64_t seed) {
    static snippet_world with;
    static snippet_world without;
    test_random random = {.state = seed};
    snippet_world_open(&with, "one two");
    snippet_world_open(&without, "one two");
    bk_editor_focus(&with.editor, true);
    bk_editor_focus(&without.editor, true);
    const uint32_t outer = test_random_next(&random) % TEMPLATES_COUNT;
    const bool is_nested = outer >= NESTED_FROM;
    TEST_CHECK(snippet_insert(&with, outer) == BK_OK);
    TEST_CHECK(snippet_insert(&without, outer) == BK_OK);
    for (uint32_t turn = 0; turn < 3U; turn += 1U) {
        const uint32_t before = test_random_next(&random) % 3U;
        for (uint32_t step = 0; step < before; step += 1U) {
            const uint32_t which = test_random_next(&random) % 5U;
            step_run(&with, which);
            step_run(&without, which);
        }
        worlds_check(&with, &without, is_nested);
        // One that ends with a step of the ones inside does not open again with their undo.
        if (!bk_snippets_state(&with.editor).is_open) break;
        inside_play(&with, &random);
        if (!bk_snippets_state(&with.editor).is_open) break;
        inside_seen += 1U;
        worlds_check(&with, &without, is_nested);
        steps_after += before;
        if (is_nested) break;
    }
    snippet_world_close(&with);
    snippet_world_close(&without);
}

static void the_undo_of_one_inside_is_as_if_it_never_was(void) {
    for (uint64_t seed = 1; seed <= ROUNDS; seed += 1U) round_play(seed);
    TEST_CHECK(inside_seen > ROUNDS / 4U);
    TEST_CHECK(steps_after > ROUNDS / 8U);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_undo_of_one_inside_is_as_if_it_never_was)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
