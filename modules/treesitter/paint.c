#include "treesitter/paint.h"

#include "base/assert.h"
#include "blinky.h"
#include "treesitter/block.h"
#include "treesitter/colours.h"
#include "treesitter/conditions.h"
#include "treesitter/names.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tree_sitter/api.h>

#define BESIDE_BYTES_MAX 1024U // Blanks between an edit and what is beside it.
#define LONG_PART_BYTES 4096U

void bk_ts_flat_open(bk_ts_flat *flat, bk_ts_part part, blk_given_token *tokens, uint32_t max) {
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
    blk_given_token *last = flat->count == 0 ? NULL : &flat->tokens[flat->count - 1U];
    if (last != NULL && last->end == flat->place && last->value == value) {
        last->end = end;
    } else if (flat->count == flat->max) {
        flat->is_full = true;
        return;
    } else {
        flat->tokens[flat->count] = (blk_given_token){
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
    // Not cut to the part: which of two nodes is longer does not depend on it.
    const uint32_t end = node.end;
    if (start >= end || start >= flat->end) return;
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
    const blk_text *text;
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
    ts_query_cursor_set_match_limit(cursor, TS_MATCHES_MAX);
    (void)ts_query_cursor_set_byte_range(cursor, work->part.start, work->part.end);
    parse->painting = (TSQueryCursorOptions){.payload = parse, .progress_callback = paint_stops};
    ts_query_cursor_exec_with_options(
        cursor, work->colours->query, ts_tree_root_node(parse->tree), &parse->painting);
    parse->cursor = cursor;
}

static void paint_add(const paint_work *work, const TSQueryMatch *match, uint32_t index) {
    BK_ASSERT(index < match->capture_count);
    const TSQueryCapture capture = match->captures[index];
    const uint32_t value = work->colours->values[capture.index];
    if (value == TS_NO_VALUE) return;
    bk_ts_paint_room *room = work->room;
    BK_ASSERT(!room->is_waiting);
    const bk_ts_conditions conditions = {.colours = work->colours,
        .text = work->text,
        .patterns = room->patterns,
        .checks = room->checks,
        .parse = work->parse};
    const bk_ts_holds holds = bk_ts_conditions_hold(&conditions, match, index);
    if (holds == TS_HOLDS_LATER) {
        // The cursor does not move until then, so what it gave is still there.
        room->is_waiting = true;
        room->match = *match;
        room->match_index = index;
        work->parse->is_paused = true;
    }
    if (holds != TS_HOLDS) return;
    const bk_ts_part node = {
        .start = ts_node_start_byte(capture.node), .end = ts_node_end_byte(capture.node)};
    bk_ts_flat_add(&room->flat, node, value);
}

static void paint_go(void *context) {
    const paint_work *work = context;
    bk_ts_parse *parse = work->parse;
    bk_ts_paint_room *room = work->room;
    if (parse->cursor == NULL) {
        paint_begin(work);
        bk_ts_conditions_clear(room->checks);
        room->is_waiting = false;
    }
    BK_ASSERT(parse->cursor != NULL);
    BK_ASSERT(!parse->is_paused);
    if (room->is_waiting) {
        room->is_waiting = false;
        paint_add(work, &room->match, room->match_index);
    }
    TSQueryMatch match;
    uint32_t index = 0;
    // After a pause it says that there is nothing more, and goes on when it is asked again.
    while (!room->flat.is_full && !parse->is_paused &&
           ts_query_cursor_next_capture(parse->cursor, &match, &index)) {
        paint_add(work, &match, index);
        // A match has all of its nodes at once, so tree-sitter does not ask between them.
        bk_ts_parse_spend(parse, 1);
        if (parse->steps_left == 0) parse->is_paused = true;
    }
    if (parse->is_paused && !room->flat.is_full) return;
    parse->is_paused = false;
    ts_query_cursor_delete(parse->cursor);
    parse->cursor = NULL;
}

// Does some steps of one of the two, inside of the block.
static bk_ts_paint_result paint_run(paint_work *work, void (*go)(void *context), uint32_t steps) {
    bk_ts_parse *parse = work->parse;
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(steps > 0);
    parse->steps_left = steps;
    parse->is_paused = false;
    if (bk_ts_block_run(&parse->block, go, work) != TS_BLOCK_DONE) return TS_PAINT_GAVE_UP;
    if (!parse->is_paused) return TS_PAINT_DONE;
    if (parse->steps_total < parse->steps_most) return TS_PAINT_MORE;
    bk_ts_block_drop(&parse->block);
    return TS_PAINT_GAVE_UP;
}

static void reach_go(void *context) {
    const paint_work *work = context;
    bk_ts_parse *parse = work->parse;
    if (parse->cursor == NULL) paint_begin(work);
    BK_ASSERT(parse->cursor != NULL);
    BK_ASSERT(!parse->is_paused);
    TSQueryMatch match;
    // Not the captures, as in `paint_go`: one match is enough to know where all of its nodes are.
    while (ts_query_cursor_next_match(parse->cursor, &match)) {
        if (!bk_ts_colours_are_far(work->colours, match.pattern_index)) continue;
        bk_ts_part all = {.start = UINT32_MAX, .end = 0};
        for (uint32_t index = 0; index < match.capture_count; index += 1) {
            const uint32_t start = ts_node_start_byte(match.captures[index].node);
            const uint32_t end = ts_node_end_byte(match.captures[index].node);
            if (start < all.start) all.start = start;
            if (end > all.end) all.end = end;
        }
        // The cursor also gives the ones of other nodes that are beside these ones.
        if (all.start >= work->part.end || all.end <= work->part.start) continue;
        if (all.start < parse->reach.start) parse->reach.start = all.start;
        if (all.end > parse->reach.end) parse->reach.end = all.end;
    }
    if (parse->is_paused) return;
    ts_query_cursor_delete(parse->cursor);
    parse->cursor = NULL;
}

// A blank, or the end of a line.
static bool is_blank_at(const blk_text *text, uint32_t byte) {
    const uint8_t *letters = NULL;
    uint64_t count = 0;
    const blk_result found = blk_text_chunk(text, byte, &letters, &count);
    BK_ASSERT(found == BLK_OK);
    BK_ASSERT(count > 0);
    return letters[0] == ' ' || letters[0] == '\t' || letters[0] == '\n' || letters[0] == '\r';
}

// With a letter of what is before and after it. A group may start or end now beside an edit.
static bk_ts_part part_beside(const blk_text *text, bk_ts_part part) {
    const uint32_t size = (uint32_t)blk_text_end(text).byte;
    BK_ASSERT(part.start < part.end);
    BK_ASSERT(part.end <= size);
    const uint32_t first = part.start > BESIDE_BYTES_MAX ? part.start - BESIDE_BYTES_MAX : 0;
    const uint32_t last = size - part.end > BESIDE_BYTES_MAX ? part.end + BESIDE_BYTES_MAX : size;
    while (part.start > first && is_blank_at(text, part.start - 1U)) part.start -= 1;
    if (part.start > first) part.start -= 1;
    while (part.end < last && is_blank_at(text, part.end)) part.end += 1;
    if (part.end < last) part.end += 1;
    return part;
}

// Where to look for what goes on out of a part. It crosses one of its ends, so in a long part only
// they count: the whole of it would take as long as its colours.
static bk_ts_part part_look(const blk_text *text, bk_ts_part part, bool is_at_end) {
    bk_ts_part look = part_beside(text, part);
    BK_ASSERT(look.start <= part.start);
    BK_ASSERT(look.end >= part.end);
    const bool is_long = part.end - part.start > LONG_PART_BYTES;
    if (is_long && is_at_end) look.start = part.end - 1U;
    if (is_long && !is_at_end) look.end = part.start + 1U;
    return look;
}

bk_ts_paint_result bk_ts_paint_reach(
    bk_ts_parse *parse, const bk_ts_colours *colours, const blk_text *text, uint32_t steps) {
    BK_ASSERT(parse->parts_count > 0);
    BK_ASSERT(!parse->is_reach_done);
    bk_ts_part *last = &parse->parts[parse->parts_count - 1U];
    if (parse->cursor == NULL && !parse->is_reach_at_end) parse->reach = *last;
    paint_work work = {.parse = parse,
        .colours = colours,
        .text = text,
        .part = part_look(text, *last, parse->is_reach_at_end)};
    const bk_ts_paint_result result = paint_run(&work, reach_go, steps);
    if (result != TS_PAINT_DONE) return result;
    if (last->end - last->start > LONG_PART_BYTES && !parse->is_reach_at_end) {
        parse->is_reach_at_end = true;
        return TS_PAINT_MORE;
    }
    BK_ASSERT(parse->reach.start <= last->start);
    BK_ASSERT(parse->reach.end >= last->end);
    *last = parse->reach;
    parse->is_reach_at_end = false;
    parse->is_reach_done = true;
    return TS_PAINT_DONE;
}

bk_ts_paint_result bk_ts_paint(bk_ts_parse *parse, const bk_ts_colours *colours,
    const blk_text *text, bk_ts_part part, bk_ts_paint_room *room, uint32_t steps) {
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(part.start < part.end);
    BK_ASSERT(steps > 0);
    if (parse->cursor == NULL) bk_ts_flat_open(&room->flat, part, room->tokens, room->tokens_max);
    BK_ASSERT(room->flat.end == part.end);
    paint_work work = {
        .parse = parse, .colours = colours, .text = text, .room = room, .part = part};
    const bk_ts_paint_result result = paint_run(&work, paint_go, steps);
    if (result != TS_PAINT_DONE) return result;
    bk_ts_flat_close(&room->flat);
    BK_ASSERT(room->flat.place > part.start);
    return TS_PAINT_DONE;
}
