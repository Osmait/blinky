// Asks what `oracle/completion.mjs` asked Monaco, which says there how the file is.
//
// Usage: completion_replay [FILE]
#include "base/arena.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_picks.h"
#include "features/fuzzy_text.h"
#include "json.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/completion.jsonl"
#define TEXTS_BYTES_MAX (1U << 20U)
#define LINE_BYTES_MAX (1U << 21U)
#define NODES_MAX (1U << 17U)
#define ITEMS_MAX 4096U
#define ROOM_BYTES (4U << 20U)
#define WRONG_SHOWN_MAX 5U
// The tests of Monaco have columns before the start of the line.
#define COLUMN_ZERO 100U
#define SOURCES 32U

static const char *file_name = FILE_NAME;
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[ROOM_BYTES];
static char texts[TEXTS_BYTES_MAX];
static uint32_t texts_used;

static int64_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    return value;
}

static uint32_t column_of(const json *record, uint32_t list, uint32_t at) {
    const int64_t value = number_of(record, list, at) + COLUMN_ZERO;
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bk_name text_of(const json *record, uint32_t node) {
    if (record->nodes[node].kind == JSON_NULL) return (bk_name){.text = NULL};
    char *to = &texts[texts_used];
    const uint32_t size = json_text(record, node, to, TEXTS_BYTES_MAX - texts_used);
    TEST_CHECK(size < TEXTS_BYTES_MAX - texts_used);
    texts_used += size + 1U;
    return (bk_name){.text = (const uint8_t *)to, .size = size};
}

typedef struct replay {
    bk_completion_list list;
    bk_completion_model model;
    uint32_t distances[ITEMS_MAX];
    bk_completion_picks picks;
    uint32_t selected; // How many times one was selected that is not the first one.
} replay;

static void item_add(replay *state, const json *record, uint32_t item, uint32_t id) {
    const int64_t kind = number_of(record, item, 4);
    const int64_t flags = number_of(record, item, 6);
    const uint32_t place = column_of(record, item, 7);
    const uint32_t start = column_of(record, item, 8);
    // As many sources as fit: the tests of Monaco make one for each item.
    const bk_completion_add add = {.source = (uint32_t)number_of(record, item, 5) % SOURCES,
        .is_incomplete = (flags & 1) != 0,
        .place = place,
        .word_start = place,
        .word_end = place};
    const bk_completion_proposal proposal = {.label = text_of(record, json_item(record, item, 0)),
        .filter = text_of(record, json_item(record, item, 1)),
        .sort = text_of(record, json_item(record, item, 2)),
        .insert = text_of(record, json_item(record, item, 3)),
        .kind = (bk_completion_kind)kind,
        .range_insert = {.start = start, .end = column_of(record, item, 9)},
        .range_replace = {.start = start, .end = column_of(record, item, 10)},
        .has_range = true,
        .is_preselected = (flags & 2) != 0,
        .id = id};
    TEST_CHECK(bk_completion_list_add(&state->list, &add, &proposal));
}

static bool step_is_same(const replay *state, const json *record, uint32_t step) {
    const bk_completion_model *model = &state->model;
    const uint32_t shown = json_item(record, step, 2);
    const uint32_t scores = json_item(record, step, 3);
    if (record->nodes[shown].count != model->shown_count) return false;
    for (uint32_t at = 0; at < model->shown_count; at += 1) {
        const uint32_t id = state->list.items[bk_completion_model_item(model, at)].id;
        if ((int64_t)id != number_of(record, shown, at)) return false;
        if (bk_completion_model_score(model, at) != number_of(record, scores, at)) return false;
    }
    uint64_t incomplete = 0;
    const uint32_t sources = json_item(record, step, 4);
    for (uint32_t at = 0; at < record->nodes[sources].count; at += 1) {
        incomplete |= UINT64_C(1) << ((uint64_t)number_of(record, sources, at) % SOURCES);
    }
    if (incomplete != bk_completion_model_incomplete(model)) return false;
    const uint32_t counts = json_item(record, step, 5);
    uint32_t looked_at = 0;
    for (uint32_t at = 0; at < record->nodes[counts].count; at += 1) {
        const uint32_t count = json_item(record, counts, at);
        const uint64_t source = (uint64_t)number_of(record, count, 0) % SOURCES;
        if (model->sources[source].count != number_of(record, count, 1)) return false;
        looked_at += model->sources[source].count;
    }
    return looked_at == model->from_count;
}

static bool is_blank(bk_name text, uint32_t at) {
    static bk_fuzzy_text units;
    bk_fuzzy_read(&units, text);
    TEST_CHECK(units.count < BK_FUZZY_LETTERS_MAX);
    const uint32_t unit = bk_completion_picks_unit(at, units.count);
    return unit != BK_INDEX_NONE && bk_letter_is_space(units.units[unit]);
}

static bool saved_are_same(replay *state, const json *record, uint32_t saved, bool has_order) {
    bk_completion_picks *picks = &state->picks;
    const uint32_t count = record->nodes[saved].count;
    if (picks->count != count) return false;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t pick = json_item(record, saved, at);
        const bk_name key = text_of(record, json_item(record, pick, 0));
        const bk_name insert = text_of(record, json_item(record, pick, 2));
        bool is_found = false;
        for (uint32_t index = 0; index < count; index += 1) {
            if (has_order && index != at) continue;
            const bk_completion_pick own = bk_completion_picks_at(picks, index);
            is_found = is_found ||
                       (own.kind == number_of(record, pick, 1) && own.key.size == key.size &&
                           memcmp(own.key.text, key.text, key.size) == 0 &&
                           own.insert.size == insert.size &&
                           memcmp(own.insert.text, insert.text, insert.size) == 0);
        }
        if (!is_found) return false;
    }
    // From the file, as an app that starts again.
    const bk_completion_selection selection = picks->selection;
    bk_completion_picks_open(picks, BK_COMPLETION_SELECT_FIRST);
    bk_completion_picks_open(picks, selection);
    TEST_CHECK(picks->count == 0);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t node = json_item(record, saved, at);
        const bk_completion_pick pick = {.key = text_of(record, json_item(record, node, 0)),
            .kind = (uint32_t)number_of(record, node, 1),
            .insert = text_of(record, json_item(record, node, 2))};
        bk_completion_picks_restore(picks, &pick);
    }
    return true;
}

static uint32_t item_of(const replay *state, uint32_t id) {
    uint32_t item = 0;
    while (state->list.items[item].id != id) item += 1;
    TEST_CHECK(item < state->list.count);
    return item;
}

static bool picks_play(replay *state, const json *record) {
    static const bk_completion_selection selections[] = {BK_COMPLETION_SELECT_FIRST,
        BK_COMPLETION_SELECT_RECENT, BK_COMPLETION_SELECT_RECENT_BY_PREFIX};
    const uint32_t picks = json_member(record, 0, "picks");
    if (picks == JSON_NONE) return true;
    int64_t mode = 0;
    TEST_CHECK(json_integer(record, json_member(record, picks, "mode"), &mode));
    bk_completion_picks_open(&state->picks, BK_COMPLETION_SELECT_FIRST);
    bk_completion_picks_open(&state->picks, selections[mode]);
    const uint32_t steps = json_member(record, picks, "steps");
    const uint32_t used = texts_used;
    for (uint32_t at = 0; at < record->nodes[steps].count; at += 1) {
        const uint32_t step = json_item(record, steps, at);
        const int64_t kind = number_of(record, step, 0);
        texts_used = used;
        if (kind == 2) {
            // By prefix, Monaco saves them in an order that changes each time.
            if (!saved_are_same(state, record, json_item(record, step, 1), mode == 1)) return false;
            continue;
        }
        bk_completion_pick_place place = {.language = text_of(record, json_item(record, step, 1)),
            .word = text_of(record, json_item(record, step, kind == 0 ? 2 : 4))};
        if (kind == 0) {
            const uint32_t item = item_of(state, (uint32_t)number_of(record, step, 3));
            bk_completion_picks_add(&state->picks, &place, &state->list, item);
            continue;
        }
        place.is_after_blank = is_blank(
            text_of(record, json_item(record, step, 2)), (uint32_t)number_of(record, step, 3));
        const uint32_t selected = bk_completion_picks_select(&state->picks, &place, &state->model);
        if (selected != number_of(record, step, 5)) return false;
        state->selected += selected > 0 ? 1U : 0U;
    }
    return true;
}

static uint32_t list_play(replay *state, const json *record, uint32_t *steps_count) {
    const uint32_t items = json_member(record, 0, "items");
    const uint32_t count = record->nodes[items].count;
    state->list.count = 0;
    state->list.texts_used = 0;
    texts_used = 0;
    TEST_CHECK(count <= ITEMS_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        item_add(state, record, json_item(record, items, at), at);
    }
    static const bk_completion_snippets orders[] = {
        BK_COMPLETION_SNIPPETS_TOP, BK_COMPLETION_SNIPPETS_INLINE, BK_COMPLETION_SNIPPETS_BOTTOM};
    static const char *const names[] = {"top", "inline", "bottom"};
    const uint32_t sort = json_member(record, 0, "sort");
    if (record->nodes[sort].kind != JSON_NULL) {
        int64_t order = 0;
        TEST_CHECK(json_integer(record, sort, &order));
        bk_completion_list_sort(&state->list, orders[order]);
    }
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t item = json_item(record, items, state->list.items[at].id);
        state->distances[at] = (uint32_t)number_of(record, item, 11);
    }
    const uint32_t snippets = json_member(record, 0, "snippets");
    uint32_t order = 0;
    while (!json_is_text(record, snippets, names[order])) order += 1;
    const bk_completion_model_options options = {.snippets = orders[order],
        .is_graceful = record->nodes[json_member(record, 0, "graceful")].kind == JSON_TRUE,
        .is_weak_allowed = record->nodes[json_member(record, 0, "weak")].kind == JSON_TRUE};
    bk_completion_model_open(&state->model, &options, state->distances);
    int64_t column = 0;
    TEST_CHECK(json_integer(record, json_member(record, 0, "column"), &column));
    const uint32_t steps = json_member(record, 0, "steps");
    for (uint32_t at = 0; at < record->nodes[steps].count; at += 1) {
        const uint32_t step = json_item(record, steps, at);
        const int64_t now = COLUMN_ZERO + column + number_of(record, step, 1);
        const bk_completion_line line = {
            .text = text_of(record, json_item(record, step, 0)), .column = (uint32_t)now};
        bk_completion_model_filter(&state->model, &line);
        *steps_count += 1;
        if (!step_is_same(state, record, step)) return at + 1U;
    }
    return picks_play(state, record) ? 0 : UINT32_MAX;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static replay state;
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    state.list = bk_completion_list_create(&arena, ITEMS_MAX, 1U << 20U);
    bk_completion_model_create(&state.model, &arena, &state.list);
    state.picks = bk_completion_picks_create(&arena, 300, 1U << 16U);
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t played = 0;
    uint32_t steps = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        played += 1;
        const uint32_t step = list_play(&state, &record, &steps);
        if (step == 0) continue;
        wrong += 1;
        if (wrong <= WRONG_SHOWN_MAX) (void)printf("line %u, step %u\n", played, step);
    }
    (void)printf("%u lists with %u steps, %u wrong; %u times the first one was not selected\n",
        played, steps, wrong, state.selected);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(played > 0);
    TEST_CHECK(wrong == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
