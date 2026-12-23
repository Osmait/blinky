#include "treesitter/paint.h"

#include "base/assert.h"
#include "language/given_tokens.h"
#include "rules/pattern_match.h"
#include "text/reader.h"
#include "treesitter/block.h"
#include "treesitter/colours.h"
#include "treesitter/names.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tree_sitter/api.h>

// Patterns that are open at once in one place. More of them leave the oldest one.
#define MATCHES_MAX 1024U

void ts_flat_open(ts_flat *flat, ts_part part, bk_given_token *tokens, uint32_t max) {
    BK_ASSERT(max > 0);
    BK_ASSERT(part.start <= part.end);
    flat->tokens = tokens;
    flat->max = max;
    flat->count = 0;
    flat->place = part.start;
    flat->end = part.end;
    flat->nested_count = 0;
    flat->is_full = false;
}

static void flat_write(ts_flat *flat, uint32_t end, uint32_t value) {
    BK_ASSERT(!flat->is_full);
    BK_ASSERT(flat->tokens != NULL);
    BK_ASSERT(end >= flat->place);
    if (end == flat->place) return;
    bk_given_token *last = flat->count == 0 ? NULL : &flat->tokens[flat->count - 1U];
    if (last != NULL && last->end == flat->place && last->value == value) {
        last->end = end;
    } else if (flat->count == flat->max) {
        flat->is_full = true;
        return;
    } else {
        flat->tokens[flat->count] = (bk_given_token){
            .start = flat->place, .end = end, .value = value};
        flat->count += 1;
    }
    flat->place = end;
}

// Writes up to a place: first what ends before it, from the inside out.
static void flat_go(ts_flat *flat, uint32_t to) {
    BK_ASSERT(to <= flat->end);
    BK_ASSERT(flat->nested_count <= TS_NESTED_MAX);
    while (flat->nested_count > 0 && !flat->is_full) {
        const ts_nested *top = &flat->nested[flat->nested_count - 1U];
        const uint32_t end = top->end < to ? top->end : to;
        if (end > flat->place) flat_write(flat, end, top->value);
        if (top->end > to) return;
        flat->nested_count -= 1;
    }
    if (!flat->is_full && to > flat->place) flat->place = to;
}

void ts_flat_add(ts_flat *flat, ts_part node, uint32_t value) {
    BK_ASSERT(node.start <= node.end);
    BK_ASSERT(value != TS_NO_VALUE);
    if (flat->is_full) return;
    const uint32_t start = node.start > flat->place ? node.start : flat->place;
    const uint32_t end = node.end < flat->end ? node.end : flat->end;
    if (start >= end) return;
    flat_go(flat, start);
    if (flat->is_full) return;
    // A longer one may come after a shorter one, and it goes below.
    uint32_t at = flat->nested_count;
    while (at > 0 && flat->nested[at - 1U].end < end) at -= 1;
    if (at > 0 && flat->nested[at - 1U].end == end) {
        flat->nested[at - 1U].value = value;
        return;
    }
    if (flat->nested_count == TS_NESTED_MAX) return;
    for (uint32_t index = flat->nested_count; index > at; index -= 1) {
        flat->nested[index] = flat->nested[index - 1U];
    }
    flat->nested[at] = (ts_nested){.end = end, .value = value};
    flat->nested_count += 1;
}

void ts_flat_close(ts_flat *flat) {
    BK_ASSERT(flat->place <= flat->end);
    BK_ASSERT(flat->count <= flat->max);
    if (!flat->is_full) flat_go(flat, flat->end);
    BK_ASSERT(flat->is_full || flat->place == flat->end);
}

typedef struct paint_work {
    const ts_parse *parse;
    const ts_colours *colours;
    const bk_reader *text;
    bk_pattern_room *room;
    ts_part part;
    ts_flat *flat;
} paint_work;

static void paint_go(void *context) {
    const paint_work *work = context;
    BK_ASSERT(work->parse->tree != NULL);
    BK_ASSERT(work->part.end > 0); // Zero would be the whole text for tree-sitter.
    TSQueryCursor *cursor = ts_query_cursor_new();
    ts_query_cursor_set_match_limit(cursor, MATCHES_MAX);
    (void)ts_query_cursor_set_byte_range(cursor, work->part.start, work->part.end);
    ts_query_cursor_exec(cursor, work->colours->query, ts_tree_root_node(work->parse->tree));
    TSQueryMatch match;
    uint32_t index = 0;
    while (!work->flat->is_full && ts_query_cursor_next_capture(cursor, &match, &index)) {
        BK_ASSERT(index < match.capture_count);
        const TSQueryCapture capture = match.captures[index];
        const uint32_t value = work->colours->values[capture.index];
        if (value == TS_NO_VALUE) continue;
        if (!ts_colours_hold(work->colours, &match, work->text, work->room)) continue;
        const ts_part node = {
            .start = ts_node_start_byte(capture.node), .end = ts_node_end_byte(capture.node)};
        ts_flat_add(work->flat, node, value);
    }
    ts_query_cursor_delete(cursor);
}

ts_painted ts_paint(ts_parse *parse, const ts_colours *colours, const bk_reader *text, ts_part part,
    const ts_paint_room *room) {
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(part.start < part.end);
    ts_flat flat;
    ts_flat_open(&flat, part, room->tokens, room->tokens_max);
    paint_work work = {.parse = parse,
        .colours = colours,
        .text = text,
        .room = room->patterns,
        .part = part,
        .flat = &flat};
    if (ts_block_run(&parse->block, paint_go, &work) != TS_BLOCK_DONE) {
        return (ts_painted){.part = part, .is_lost = true};
    }
    ts_flat_close(&flat);
    BK_ASSERT(flat.place > part.start);
    return (ts_painted){
        .part = {.start = part.start, .end = flat.place}, .count = flat.count, .is_lost = false};
}
