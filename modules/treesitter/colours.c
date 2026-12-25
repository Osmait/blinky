#include "treesitter/colours.h"

#include "api/convert.h"
#include "base/arena.h"
#include "base/assert.h"
#include "blinky.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "treesitter/block.h"
#include "treesitter/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <tree_sitter/api.h>

#define MATCH_STEPS_MAX 100000U // For one node.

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

// ------------------------------------------------------------------------- Its conditions

typedef struct node_bytes {
    uint32_t start;
    uint32_t end;
    bool is_there;
} node_bytes;

// The next node that a capture has in a match, from `at` on. One that repeats has several.
static node_bytes node_next(const TSQueryMatch *match, uint32_t capture, uint32_t *at) {
    BK_ASSERT(match->captures != NULL || match->capture_count == 0);
    BK_ASSERT(*at <= match->capture_count);
    while (*at < match->capture_count) {
        const TSQueryCapture *one = &match->captures[*at];
        *at += 1;
        if (one->index != capture) continue;
        const node_bytes bytes = {.start = ts_node_start_byte(one->node),
            .end = ts_node_end_byte(one->node),
            .is_there = true};
        BK_ASSERT(bytes.start <= bytes.end);
        return bytes;
    }
    return (node_bytes){.is_there = false};
}

// Some letters in a row, at least one: a node is inside of the text.
static query_name letters_at(const blk_text *text, uint32_t byte) {
    const uint8_t *letters = NULL;
    uint64_t count = 0;
    const blk_result found = blk_text_chunk(text, byte, &letters, &count);
    BK_ASSERT(found == BLK_OK);
    BK_ASSERT(count > 0);
    return (query_name){.text = (const char *)letters, .bytes = (uint32_t)count};
}

static bool text_is(const blk_text *text, node_bytes node, query_name word) {
    BK_ASSERT(node.is_there);
    BK_ASSERT(word.text != NULL);
    if (node.end - node.start != word.bytes) return false;
    uint32_t done = 0;
    while (done < word.bytes) {
        const query_name chunk = letters_at(text, node.start + done);
        const uint32_t left = word.bytes - done;
        const uint32_t bytes = chunk.bytes < left ? chunk.bytes : left;
        if (memcmp(chunk.text, &word.text[done], bytes) != 0) return false;
        done += bytes;
    }
    return true;
}

static bool text_is_same(const blk_text *text, node_bytes one, node_bytes other) {
    BK_ASSERT(one.is_there);
    BK_ASSERT(other.is_there);
    if (one.end - one.start != other.end - other.start) return false;
    uint32_t done = 0;
    while (done < one.end - one.start) {
        const query_name first = letters_at(text, one.start + done);
        const query_name second = letters_at(text, other.start + done);
        uint32_t bytes = one.end - one.start - done;
        if (first.bytes < bytes) bytes = first.bytes;
        if (second.bytes < bytes) bytes = second.bytes;
        if (memcmp(first.text, second.text, bytes) != 0) return false;
        done += bytes;
    }
    return true;
}

static bool match_holds(const bk_ts_condition *condition, const blk_text *text, node_bytes node,
    bk_pattern_room *room) {
    BK_ASSERT(condition->kind == TS_CONDITION_MATCH);
    BK_ASSERT(node.is_there);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    // The patterns of the core read a text as the core does.
    const bk_pattern_text part = {.pieces = bk_api_reader(text),
        .pieces_start = node.start,
        .size_bytes = node.end - node.start};
    room->steps_left = MATCH_STEPS_MAX;
    const bk_match_result found = bk_pattern_match(&condition->match, room, &part, places);
    // Nobody knows whether it is there, so neither `#match?` nor `#not-match?` holds.
    if (found == BK_MATCH_GAVE_UP) return false;
    return (found == BK_MATCH_FOUND) != condition->is_not;
}

static bool node_is_one_of(const bk_ts_colours *colours, const bk_ts_condition *condition,
    const blk_text *text, node_bytes node) {
    BK_ASSERT(colours->query != NULL);
    BK_ASSERT(condition->other <= TS_WORDS_MAX);
    for (uint32_t index = 0; index < condition->other; index += 1) {
        if (text_is(text, node, string_of(colours->query, condition->words[index]))) return true;
    }
    return false;
}

// Two captures: the first node of one with the first of the other, and so on. As in the libraries
// of tree-sitter, it does not hold if one has more, and it does if one is not there.
static bool condition_is_same(
    const bk_ts_condition *condition, const TSQueryMatch *match, const blk_text *text) {
    BK_ASSERT(condition->kind == TS_CONDITION_SAME);
    BK_ASSERT(match->capture_count > 0);
    uint32_t at = 0;
    uint32_t there = 0;
    node_bytes node = node_next(match, condition->capture, &at);
    node_bytes other = node_next(match, condition->other, &there);
    if (!node.is_there || !other.is_there) return true;
    while (node.is_there && other.is_there) {
        if (text_is_same(text, node, other) == condition->is_not) return false;
        node = node_next(match, condition->capture, &at);
        other = node_next(match, condition->other, &there);
    }
    return node.is_there == other.is_there;
}

// For each node of its capture. Without any it holds, as in every program with tree-sitter.
static bool condition_holds(const bk_ts_colours *colours, const bk_ts_condition *condition,
    const TSQueryMatch *match, const blk_text *text, bk_pattern_room *room) {
    BK_ASSERT(colours->query != NULL);
    BK_ASSERT(match->capture_count > 0);
    if (condition->kind == TS_CONDITION_SAME) return condition_is_same(condition, match, text);
    uint32_t at = 0;
    node_bytes node = node_next(match, condition->capture, &at);
    while (node.is_there) {
        const bool is_good = condition->kind == TS_CONDITION_MATCH
                                 ? match_holds(condition, text, node, room)
                                 : node_is_one_of(colours, condition, text, node) !=
                                       condition->is_not;
        if (!is_good) return false;
        node = node_next(match, condition->capture, &at);
    }
    return true;
}

bool bk_ts_colours_hold(const bk_ts_colours *colours, const TSQueryMatch *match,
    const blk_text *text, bk_pattern_room *room) {
    BK_ASSERT(colours->query != NULL);
    BK_ASSERT(colours->conditions_count <= TS_CONDITIONS_MAX);
    // They are in the order of the patterns, and there are few.
    for (uint32_t index = 0; index < colours->conditions_count; index += 1) {
        const bk_ts_condition *condition = &colours->conditions[index];
        if (condition->pattern > match->pattern_index) return true;
        if (condition->pattern < match->pattern_index) continue;
        if (!condition_holds(colours, condition, match, text, room)) return false;
    }
    return true;
}

bool bk_ts_colours_are_far(const bk_ts_colours *colours, uint32_t pattern) {
    BK_ASSERT(colours->query != NULL);
    BK_ASSERT(colours->conditions_count <= TS_CONDITIONS_MAX);
    for (uint32_t index = 0; index < colours->conditions_count; index += 1) {
        if (colours->conditions[index].pattern == pattern) return colours->conditions[index].is_far;
    }
    return false;
}
