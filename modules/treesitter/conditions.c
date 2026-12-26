#include "treesitter/conditions.h"

#include "api/convert.h"
#include "base/assert.h"
#include "blinky.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "treesitter/colours.h"
#include "treesitter/names.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <tree_sitter/api.h>

#define MATCH_STEPS_MAX 100000U // For one node.

typedef struct query_word {
    const char *text;
    uint32_t bytes;
} query_word;

static query_word word_of(const TSQuery *query, uint32_t id) {
    BK_ASSERT(query != NULL);
    query_word word = {.bytes = 0};
    word.text = ts_query_string_value_for_id(query, id, &word.bytes);
    BK_ASSERT(word.text != NULL);
    return word;
}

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
static query_word letters_at(const blk_text *text, uint32_t byte) {
    const uint8_t *letters = NULL;
    uint64_t count = 0;
    const blk_result found = blk_text_chunk(text, byte, &letters, &count);
    BK_ASSERT(found == BLK_OK);
    BK_ASSERT(count > 0);
    return (query_word){.text = (const char *)letters, .bytes = (uint32_t)count};
}

static bool text_is(const blk_text *text, node_bytes node, query_word word) {
    BK_ASSERT(node.is_there);
    BK_ASSERT(word.text != NULL);
    if (node.end - node.start != word.bytes) return false;
    uint32_t done = 0;
    while (done < word.bytes) {
        const query_word chunk = letters_at(text, node.start + done);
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
        const query_word first = letters_at(text, one.start + done);
        const query_word second = letters_at(text, other.start + done);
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
        if (text_is(text, node, word_of(colours->query, condition->words[index]))) return true;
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

// The conditions of one pattern.
typedef struct pattern_conditions {
    uint32_t first;
    uint32_t end;
} pattern_conditions;

static pattern_conditions conditions_of(const bk_ts_colours *colours, uint32_t pattern) {
    BK_ASSERT(colours->query != NULL);
    BK_ASSERT(colours->conditions_count <= TS_CONDITIONS_MAX);
    // They are in the order of the patterns, and there are few.
    pattern_conditions found = {.first = 0};
    while (found.first < colours->conditions_count &&
           colours->conditions[found.first].pattern < pattern) {
        found.first += 1;
    }
    found.end = found.first;
    while (found.end < colours->conditions_count &&
           colours->conditions[found.end].pattern == pattern) {
        found.end += 1;
    }
    return found;
}

// The conditions that look at each node by itself.
static bool capture_holds(
    const bk_ts_conditions *self, pattern_conditions which, const TSQueryCapture *capture) {
    BK_ASSERT(which.end <= self->colours->conditions_count);
    const node_bytes node = {.start = ts_node_start_byte(capture->node),
        .end = ts_node_end_byte(capture->node),
        .is_there = true};
    BK_ASSERT(node.start <= node.end);
    uint32_t operations = 1;
    bool is_good = true;
    for (uint32_t index = which.first; index < which.end && is_good; index += 1) {
        const bk_ts_condition *condition = &self->colours->conditions[index];
        if (condition->kind == TS_CONDITION_SAME || condition->capture != capture->index) continue;
        if (condition->kind == TS_CONDITION_MATCH) {
            is_good = match_holds(condition, self->text, node, self->patterns);
            operations += (uint32_t)(MATCH_STEPS_MAX - self->patterns->steps_left);
        } else {
            is_good = node_is_one_of(self->colours, condition, self->text, node) !=
                      condition->is_not;
            operations += condition->other;
        }
    }
    bk_ts_parse_spend(self->parse, operations);
    return is_good;
}

static bool nodes_are_same(
    const bk_ts_conditions *self, pattern_conditions which, const TSQueryMatch *match) {
    BK_ASSERT(which.end <= self->colours->conditions_count);
    BK_ASSERT(match->capture_count > 0);
    for (uint32_t index = which.first; index < which.end; index += 1) {
        const bk_ts_condition *condition = &self->colours->conditions[index];
        if (condition->kind != TS_CONDITION_SAME) continue;
        bk_ts_parse_spend(self->parse, match->capture_count);
        if (!condition_is_same(condition, match, self->text)) return false;
    }
    return true;
}

void bk_ts_conditions_clear(bk_ts_check *checks) {
    BK_ASSERT(checks != NULL);
    for (uint32_t index = 0; index < TS_MATCHES_MAX; index += 1) {
        checks[index] = (bk_ts_check){.node = NULL};
    }
    BK_ASSERT(checks[0].count == 0);
}

// What is known of a match, or nothing. The cursor may split one in two when it has given a node of
// it already, and then both have its number. The nodes of each one come in order, so a place that
// comes again, or that has another node now, is of the other one. From there on nothing is known of
// that number, and each time everything is looked at.
static bk_ts_check *check_of(
    const bk_ts_conditions *self, const TSQueryMatch *match, uint32_t index) {
    BK_ASSERT(index < match->capture_count);
    bk_ts_check *check = &self->checks[match->id % TS_MATCHES_MAX];
    if (check->is_waiting && check->match == match->id) return check;
    if (check->node == NULL || check->match != match->id) {
        *check = (bk_ts_check){.match = match->id};
        return check;
    }
    BK_ASSERT(check->count > 0);
    const bool is_next = index > check->index && check->count <= match->capture_count &&
                         match->captures[check->index].node.id == check->node;
    if (check->is_split || !is_next) *check = (bk_ts_check){.match = match->id, .is_split = true};
    return check;
}

bk_ts_holds bk_ts_conditions_hold(
    const bk_ts_conditions *self, const TSQueryMatch *match, uint32_t index) {
    BK_ASSERT(match->capture_count > 0);
    BK_ASSERT(match->captures != NULL);
    const pattern_conditions which = conditions_of(self->colours, match->pattern_index);
    if (which.first == which.end) return TS_HOLDS;
    bk_ts_check *check = check_of(self, match, index);
    // There may be more nodes than the last time: tree-sitter gives the first ones before it knows
    // the others.
    const bool is_new = check->count < match->capture_count;
    while (!check->is_wrong && check->count < match->capture_count) {
        check->is_waiting = self->parse->steps_left == 0;
        if (check->is_waiting) return TS_HOLDS_LATER;
        check->is_wrong = !capture_holds(self, which, &match->captures[check->count]);
        check->count += 1;
    }
    check->index = index;
    check->node = match->captures[index].node.id;
    if (check->is_wrong) return TS_HOLDS_NOT;
    if (is_new) check->is_same = nodes_are_same(self, which, match);
    return check->is_same ? TS_HOLDS : TS_HOLDS_NOT;
}
