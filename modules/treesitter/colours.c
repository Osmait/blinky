#include "treesitter/colours.h"

#include "base/arena.h"
#include "base/assert.h"
#include "blinky.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"
#include "treesitter/block.h"
#include "treesitter/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <tree_sitter/api.h>

// ----------------------------------------------------------------------------- Making it

typedef struct query_work {
    bk_ts_colours *colours;
    const bk_ts_colours_source *source;
    bk_pattern_workshop *shop;
    bk_arena *patterns;
    bk_ts_query_result result;
} query_work;

// Some letters of the query, or of the text.
typedef struct query_name {
    const char *text;
    uint32_t bytes;
} query_name;

static query_name string_of(const TSQuery *query, uint32_t id) {
    BK_ASSERT(query != NULL);
    query_name name = {.bytes = 0};
    name.text = ts_query_string_value_for_id(query, id, &name.bytes);
    BK_ASSERT(name.text != NULL);
    return name;
}

static bool name_is(query_name name, const char *expected) {
    BK_ASSERT(name.text != NULL);
    BK_ASSERT(expected != NULL);
    return strlen(expected) == name.bytes && memcmp(name.text, expected, name.bytes) == 0;
}

// `function.method.builtin`, then `function.method`, then `function`.
static uint32_t value_of_name(const bk_ts_colours_source *source, query_name name) {
    BK_ASSERT(name.text != NULL);
    BK_ASSERT(source->value_of != NULL);
    uint32_t bytes = name.bytes;
    while (bytes > 0) {
        const uint32_t value = source->value_of(source->context, name.text, bytes);
        if (value != TS_NO_VALUE) return value;
        bytes -= 1;
        while (bytes > 0 && name.text[bytes] != '.') bytes -= 1;
    }
    return TS_NO_VALUE;
}

static bk_ts_query_result query_names(query_work *work) {
    bk_ts_colours *colours = work->colours;
    const uint32_t count = ts_query_capture_count(colours->query);
    if (count > TS_NAMES_MAX) return TS_QUERY_FULL;
    for (uint32_t index = 0; index < count; index += 1) {
        query_name name = {.bytes = 0};
        name.text = ts_query_capture_name_for_id(colours->query, index, &name.bytes);
        BK_ASSERT(name.text != NULL);
        colours->values[index] = value_of_name(work->source, name);
    }
    BK_ASSERT(count <= TS_NAMES_MAX);
    return TS_QUERY_GOOD;
}

static bk_ts_query_result condition_match(
    query_work *work, bk_ts_condition *made, query_name source) {
    BK_ASSERT(made->kind == TS_CONDITION_MATCH);
    BK_ASSERT(source.text != NULL);
    bk_pattern compiled = {.ops_count = 0};
    const bk_pattern_error error = bk_pattern_compile(
        work->shop, (const uint8_t *)source.text, source.bytes, BK_PATTERN_UNICODE, &compiled);
    if (error != BK_PATTERN_GOOD) return TS_QUERY_UNKNOWN;
    // First it is only measured, because an arena stops the program if something does not fit.
    bk_arena measure = bk_arena_measure();
    (void)bk_pattern_copy(&measure, &compiled);
    const uint64_t left = work->patterns->size_bytes - work->patterns->used_bytes;
    if (measure.used_bytes + BK_ARENA_ALIGNMENT_BYTES_MAX > left) return TS_QUERY_FULL;
    made->match = bk_pattern_copy(work->patterns, &compiled);
    return TS_QUERY_GOOD;
}

// Whether a match of a pattern may have more than one node with a name.
static bool pattern_is_far(const TSQuery *query, uint32_t pattern) {
    BK_ASSERT(query != NULL);
    BK_ASSERT(pattern < ts_query_pattern_count(query));
    const uint32_t count = ts_query_capture_count(query);
    uint32_t nodes = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const TSQuantifier times = ts_query_capture_quantifier_for_id(query, pattern, index);
        if (times == TSQuantifierZero) continue;
        const bool is_one = times == TSQuantifierOne || times == TSQuantifierZeroOrOne;
        nodes += is_one ? 1U : 2U;
    }
    return nodes > 1U;
}

// The steps of one condition: its name, a capture, and what it is compared with.
static bk_ts_query_result condition_make(
    query_work *work, uint32_t pattern, const TSQueryPredicateStep *steps, uint32_t count) {
    bk_ts_colours *colours = work->colours;
    BK_ASSERT(count > 0);
    BK_ASSERT(pattern < ts_query_pattern_count(colours->query));
    if (steps[0].type != TSQueryPredicateStepTypeString) return TS_QUERY_UNKNOWN;
    const query_name name = string_of(colours->query, steps[0].value_id);
    // It needs the file of locals, which our queries do not bring. `docs/budgets/tree-sitter.md`.
    if (name_is(name, "is-not?")) return TS_QUERY_GOOD;
    if (count < 3 || steps[1].type != TSQueryPredicateStepTypeCapture) return TS_QUERY_UNKNOWN;
    if (colours->conditions_count == TS_CONDITIONS_MAX) return TS_QUERY_FULL;
    bk_ts_condition *made = &colours->conditions[colours->conditions_count];
    *made = (bk_ts_condition){.is_far = pattern_is_far(colours->query, pattern),
        .pattern = pattern,
        .capture = steps[1].value_id};
    colours->is_far = colours->is_far || made->is_far;
    colours->conditions_count += 1;
    made->is_not = name_is(name, "not-match?") || name_is(name, "not-eq?");
    const bool is_text = steps[2].type == TSQueryPredicateStepTypeString;
    if (name_is(name, "match?") || name_is(name, "not-match?")) {
        if (!is_text || count != 3) return TS_QUERY_UNKNOWN;
        made->kind = TS_CONDITION_MATCH;
        return condition_match(work, made, string_of(colours->query, steps[2].value_id));
    }
    const bool is_equal = name_is(name, "eq?") || name_is(name, "not-eq?");
    if (is_equal && count != 3) return TS_QUERY_UNKNOWN;
    if (!is_equal && !name_is(name, "any-of?")) return TS_QUERY_UNKNOWN;
    if (is_equal && !is_text) {
        made->kind = TS_CONDITION_SAME;
        made->other = steps[2].value_id;
        return TS_QUERY_GOOD;
    }
    made->kind = TS_CONDITION_WORDS;
    made->other = count - 2U;
    if (made->other > TS_WORDS_MAX) return TS_QUERY_FULL;
    for (uint32_t index = 0; index < made->other; index += 1) {
        if (steps[index + 2U].type != TSQueryPredicateStepTypeString) return TS_QUERY_UNKNOWN;
        made->words[index] = steps[index + 2U].value_id;
    }
    return TS_QUERY_GOOD;
}

static bk_ts_query_result query_conditions(query_work *work) {
    const TSQuery *query = work->colours->query;
    BK_ASSERT(query != NULL);
    const uint32_t patterns = ts_query_pattern_count(query);
    for (uint32_t pattern = 0; pattern < patterns; pattern += 1) {
        uint32_t count = 0;
        const TSQueryPredicateStep *steps = ts_query_predicates_for_pattern(query, pattern, &count);
        uint32_t first = 0;
        for (uint32_t index = 0; index < count; index += 1) {
            if (steps[index].type != TSQueryPredicateStepTypeDone) continue;
            BK_ASSERT(index > first);
            const bk_ts_query_result result = condition_make(
                work, pattern, &steps[first], index - first);
            if (result != TS_QUERY_GOOD) return result;
            first = index + 1U;
        }
    }
    return TS_QUERY_GOOD;
}

static void query_make(void *context) {
    query_work *work = context;
    bk_ts_colours *colours = work->colours;
    BK_ASSERT(colours->query == NULL);
    TSQueryError error = TSQueryErrorNone;
    colours->query = ts_query_new(work->source->grammar, work->source->query,
        work->source->query_bytes, &colours->error_at, &error);
    if (colours->query == NULL) {
        BK_ASSERT(error != TSQueryErrorNone);
        work->result = TS_QUERY_WRONG;
        return;
    }
    work->result = query_names(work);
    if (work->result == TS_QUERY_GOOD) work->result = query_conditions(work);
}

bk_ts_query_result bk_ts_colours_open(bk_ts_colours *colours, const bk_ts_colours_source *source,
    bk_pattern_workshop *shop, bk_arena *patterns) {
    BK_ASSERT(source->grammar != NULL);
    BK_ASSERT(source->query != NULL);
    colours->grammar = source->grammar;
    colours->query = NULL;
    colours->conditions_count = 0;
    colours->is_far = false;
    colours->error_at = 0;
    query_work work = {.colours = colours, .source = source, .shop = shop, .patterns = patterns};
    const bk_ts_block_end end = bk_ts_block_run(&colours->block, query_make, &work);
    if (end != TS_BLOCK_DONE) {
        colours->query = NULL;
        return TS_QUERY_FULL;
    }
    return work.result;
}

bool bk_ts_colours_are_far(const bk_ts_colours *colours, uint32_t pattern) {
    BK_ASSERT(colours->query != NULL);
    BK_ASSERT(colours->conditions_count <= TS_CONDITIONS_MAX);
    for (uint32_t index = 0; index < colours->conditions_count; index += 1) {
        if (colours->conditions[index].pattern == pattern) return colours->conditions[index].is_far;
    }
    return false;
}
