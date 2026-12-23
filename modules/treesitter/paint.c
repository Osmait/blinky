#include "treesitter/paint.h"

#include "base/assert.h"
#include "language/given_tokens.h"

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

void bk_ts_flat_open(bk_ts_flat *flat, bk_ts_part part, bk_given_token *tokens, uint32_t max) {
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

static void flat_write(bk_ts_flat *flat, uint32_t end, uint32_t value) {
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
static void flat_go(bk_ts_flat *flat, uint32_t to) {
    BK_ASSERT(to <= flat->end);
    BK_ASSERT(flat->nested_count <= TS_NESTED_MAX);
    while (flat->nested_count > 0 && !flat->is_full) {
        const bk_ts_nested *top = &flat->nested[flat->nested_count - 1U];
        const uint32_t end = top->end < to ? top->end : to;
        if (end > flat->place) flat_write(flat, end, top->value);
        if (top->end > to) return;
        flat->nested_count -= 1;
    }
    if (!flat->is_full && to > flat->place) flat->place = to;
}

void bk_ts_flat_add(bk_ts_flat *flat, bk_ts_part node, uint32_t value) {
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
    flat->nested[at] = (bk_ts_nested){.end = end, .value = value};
    flat->nested_count += 1;
}

void bk_ts_flat_close(bk_ts_flat *flat) {
    BK_ASSERT(flat->place <= flat->end);
    BK_ASSERT(flat->count <= flat->max);
    if (!flat->is_full) flat_go(flat, flat->end);
    BK_ASSERT(flat->is_full || flat->place == flat->end);
}

typedef struct paint_work {
    bk_ts_parse *parse;
    const bk_ts_colours *colours;
    const bk_reader *text;
    bk_ts_paint_room *room;
    bk_ts_part part;
} paint_work;

static bool paint_stops(TSQueryCursorState *state) {
    bk_ts_parse *parse = state->payload;
    BK_ASSERT(parse->cursor != NULL);
    BK_ASSERT(!parse->is_running);
    return bk_ts_parse_pauses(parse);
}

static void paint_begin(const paint_work *work) {
    bk_ts_parse *parse = work->parse;
    BK_ASSERT(parse->tree != NULL);
    BK_ASSERT(work->part.end > 0); // Zero would be the whole text for tree-sitter.
    TSQueryCursor *cursor = ts_query_cursor_new();
    ts_query_cursor_set_match_limit(cursor, MATCHES_MAX);
    (void)ts_query_cursor_set_byte_range(cursor, work->part.start, work->part.end);
    parse->painting = (TSQueryCursorOptions){.payload = parse, .progress_callback = paint_stops};
    ts_query_cursor_exec_with_options(
        cursor, work->colours->query, ts_tree_root_node(parse->tree), &parse->painting);
    parse->cursor = cursor;
}

static void paint_go(void *context) {
    const paint_work *work = context;
    bk_ts_parse *parse = work->parse;
    bk_ts_flat *flat = &work->room->flat;
    if (parse->cursor == NULL) paint_begin(work);
    BK_ASSERT(parse->cursor != NULL);
    BK_ASSERT(!parse->is_paused);
    TSQueryMatch match;
    uint32_t index = 0;
    // After a pause it says that there is nothing more, and goes on when it is asked again.
    while (!flat->is_full && ts_query_cursor_next_capture(parse->cursor, &match, &index)) {
        BK_ASSERT(index < match.capture_count);
        const TSQueryCapture capture = match.captures[index];
        const uint32_t value = work->colours->values[capture.index];
        if (value == TS_NO_VALUE) continue;
        if (!bk_ts_colours_hold(work->colours, &match, work->text, work->room->patterns)) continue;
        const bk_ts_part node = {
            .start = ts_node_start_byte(capture.node), .end = ts_node_end_byte(capture.node)};
        bk_ts_flat_add(flat, node, value);
    }
    if (parse->is_paused && !flat->is_full) return;
    parse->is_paused = false;
    ts_query_cursor_delete(parse->cursor);
    parse->cursor = NULL;
}

bk_ts_paint_result bk_ts_paint(bk_ts_parse *parse, const bk_ts_colours *colours,
    const bk_reader *text, bk_ts_part part, bk_ts_paint_room *room, uint32_t steps) {
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(part.start < part.end);
    BK_ASSERT(steps > 0);
    if (parse->cursor == NULL) bk_ts_flat_open(&room->flat, part, room->tokens, room->tokens_max);
    BK_ASSERT(room->flat.end == part.end);
    paint_work work = {
        .parse = parse, .colours = colours, .text = text, .room = room, .part = part};
    parse->steps_left = steps;
    parse->is_paused = false;
    if (bk_ts_block_run(&parse->block, paint_go, &work) != TS_BLOCK_DONE) return TS_PAINT_GAVE_UP;
    if (parse->is_paused) {
        if (parse->steps_total < parse->steps_max) return TS_PAINT_MORE;
        bk_ts_block_drop(&parse->block);
        return TS_PAINT_GAVE_UP;
    }
    bk_ts_flat_close(&room->flat);
    BK_ASSERT(room->flat.place > part.start);
    return TS_PAINT_DONE;
}
