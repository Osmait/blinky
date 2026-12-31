#include "view/spans.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/tree.h"
#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the tree adds up. The first one is the size of an item.
#define SUM_LINES 0U
#define SUM_ROWS 1U
#define SUM_EXTRA_ROWS 2U
#define SUM_EXTRA_HEIGHT 3U

// The tree joins two items when the slot of one is the slot of the other plus its lines. So the
// slot only uses the bits over the lines that a span may have, and it never happens.
#define EPOCH_SHIFT 16U
#define EPOCH_MAX ((1U << 14U) - 1U)
#define KIND_SHIFT 30U
_Static_assert(BK_SPAN_LINES_MAX < (1U << EPOCH_SHIFT), "the lines never reach the epoch");

// The tree keeps a third of each node full, so there are at most a seventh of nodes.
#define NODE_SPANS_MIN 7U
// To join many spans that are far, once there is little room.
#define SWEEP_SPANS_MAX 128U
#define SWEEP_NODES 32U
#define ROOM_CHANGES 4U

#define RUN_MAX 3U

typedef struct span_run {
    uint32_t count;
    bk_tree_item items[RUN_MAX];
} span_run;

// Items ------------------------------------------------------------------------------------------

static bk_tree_item span_item(
    const bk_spans *spans, bk_span_kind kind, uint32_t lines, uint32_t rows) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= BK_SPAN_LINES_MAX);
    BK_ASSERT(kind != BK_SPAN_HIDDEN);
    BK_ASSERT(rows >= lines);
    const bool has_epoch = kind == BK_SPAN_EVEN || kind == BK_SPAN_TOTAL;
    const uint32_t epoch = has_epoch ? spans->epoch : 0U;
    return (bk_tree_item){.slot = ((uint32_t)kind << KIND_SHIFT) | (epoch << EPOCH_SHIFT),
        .sums = {.of = {lines, rows, 0, 0}}};
}

// Nobody measures lines that are hidden, so who hides them is where the epoch of the others is.
static bk_tree_item span_item_hidden(uint32_t lines, uint32_t by) {
    _Static_assert(BK_SPAN_HIDDEN == 0, "the kind is in the slot already");
    BK_ASSERT(by > 0);
    BK_ASSERT(by <= BK_HIDDEN_BY_ALL);
    BK_ASSERT(lines <= BK_SPAN_LINES_MAX);
    return (bk_tree_item){.slot = by << EPOCH_SHIFT, .sums = {.of = {lines, 0, 0, 0}}};
}

static uint32_t item_hidden_by(const bk_tree_item *item) {
    BK_ASSERT(item->sums.of[SUM_LINES] > 0);
    if (item->slot >> KIND_SHIFT != BK_SPAN_HIDDEN) return 0;
    BK_ASSERT(item->slot >> EPOCH_SHIFT > 0);
    return item->slot >> EPOCH_SHIFT;
}

static bk_span_kind span_kind(const bk_spans *spans, const bk_tree_item *item) {
    const uint32_t kind = item->slot >> KIND_SHIFT;
    const uint32_t epoch = (item->slot >> EPOCH_SHIFT) & EPOCH_MAX;
    BK_ASSERT(kind <= BK_SPAN_GUESS);
    BK_ASSERT((item->slot & BK_SPAN_LINES_MAX) == 0);
    if (kind == BK_SPAN_HIDDEN) return BK_SPAN_HIDDEN;
    return epoch == spans->epoch ? (bk_span_kind)kind : BK_SPAN_GUESS;
}

static bk_span span_of(
    const bk_spans *spans, const bk_tree_item *item, const bk_tree_sums *before) {
    BK_ASSERT(item->sums.of[SUM_LINES] > 0);
    BK_ASSERT(item->sums.of[SUM_EXTRA_ROWS] <= item->sums.of[SUM_ROWS]);
    return (bk_span){
        .line = before->of[SUM_LINES],
        .lines = item->sums.of[SUM_LINES],
        .row = before->of[SUM_ROWS],
        .rows = item->sums.of[SUM_ROWS],
        .extra_before = {.rows = before->of[SUM_EXTRA_ROWS],
            .height = before->of[SUM_EXTRA_HEIGHT]},
        .extra = {.rows = item->sums.of[SUM_EXTRA_ROWS], .height = item->sums.of[SUM_EXTRA_HEIGHT]},
        .kind = span_kind(spans, item),
        .hidden_by = item_hidden_by(item),
    };
}

static bool item_has_extra(const bk_tree_item *item) {
    const bool has_extra = item->sums.of[SUM_EXTRA_ROWS] > 0 || item->sums.of[SUM_EXTRA_HEIGHT] > 0;
    BK_ASSERT(!has_extra || item->sums.of[SUM_LINES] == 1);
    return has_extra;
}

// The rows of some lines of a span, if they were shared out. Each line has at least one.
static uint32_t rows_share(uint32_t rows, uint32_t lines, uint32_t part) {
    BK_ASSERT(part < lines);
    BK_ASSERT(lines <= rows);
    const uint32_t each = rows / lines;
    const uint32_t rest = rows % lines;
    // Both are less than 65,536, so it fits.
    return (part * each) + (part * rest / lines);
}

// The first lines of a span. Nobody measures them: what is not known becomes a guess.
static bk_tree_item item_cut_at(const bk_spans *spans, const bk_tree_item *item, uint32_t part) {
    const uint32_t lines = item->sums.of[SUM_LINES];
    const uint32_t rows = item->sums.of[SUM_ROWS];
    const bk_span_kind kind = span_kind(spans, item);
    BK_ASSERT(part > 0);
    BK_ASSERT(!item_has_extra(item));
    if (part == lines) return *item;
    if (kind == BK_SPAN_HIDDEN) return span_item_hidden(part, item_hidden_by(item));
    if (kind == BK_SPAN_EVEN) return span_item(spans, kind, part, rows / lines * part);
    return span_item(spans, BK_SPAN_GUESS, part, rows_share(rows, lines, part));
}

static bk_tree_item item_cut_from(const bk_spans *spans, const bk_tree_item *item, uint32_t part) {
    const uint32_t lines = item->sums.of[SUM_LINES];
    BK_ASSERT(part < lines);
    if (part == 0) return *item;
    const bk_span_kind kind = span_kind(spans, item);
    if (kind == BK_SPAN_HIDDEN) return span_item_hidden(lines - part, item_hidden_by(item));
    const bk_tree_item left = item_cut_at(spans, item, part);
    const uint32_t rows = item->sums.of[SUM_ROWS] - left.sums.of[SUM_ROWS];
    BK_ASSERT(rows >= lines - part);
    return span_item(spans, kind == BK_SPAN_EVEN ? kind : BK_SPAN_GUESS, lines - part, rows);
}

// A guess of one line that was measured before, and has many rows.
static bool item_is_long_guess(const bk_spans *spans, const bk_tree_item *item) {
    BK_ASSERT(item->sums.of[SUM_LINES] > 0);
    if (span_kind(spans, item) != BK_SPAN_GUESS) return false;
    return item->sums.of[SUM_LINES] == 1 && item->sums.of[SUM_ROWS] > BK_SPAN_MIXED_ROWS_MAX;
}

// Makes `item` longer with the next one, if one span can say the same as both.
static bool item_join(const bk_spans *spans, bk_tree_item *item, const bk_tree_item *next) {
    BK_ASSERT(item != next);
    if (item_has_extra(item) || item_has_extra(next)) return false;
    const uint32_t lines = item->sums.of[SUM_LINES] + next->sums.of[SUM_LINES];
    const uint32_t rows = item->sums.of[SUM_ROWS] + next->sums.of[SUM_ROWS];
    BK_ASSERT(rows >= next->sums.of[SUM_ROWS]);
    if (lines > BK_SPAN_LINES_MAX) return false;
    const bk_span_kind kind = span_kind(spans, item);
    const bk_span_kind kind_next = span_kind(spans, next);
    if (kind == BK_SPAN_HIDDEN || kind_next == BK_SPAN_HIDDEN) {
        if (item->slot != next->slot) return false;
        *item = span_item_hidden(lines, item_hidden_by(item));
        return true;
    }
    if (kind == kind_next && kind == BK_SPAN_GUESS) {
        // The rows are shared by lines, so its own would stay with the others when it is measured
        // again.
        if (item_is_long_guess(spans, item) || item_is_long_guess(spans, next)) return false;
        *item = span_item(spans, kind, lines, rows);
        return true;
    }
    const bool is_known = kind == BK_SPAN_EVEN || kind == BK_SPAN_TOTAL;
    const bool is_known_next = kind_next == BK_SPAN_EVEN || kind_next == BK_SPAN_TOTAL;
    if (!is_known || !is_known_next) return false;
    if (kind == BK_SPAN_TOTAL && item->sums.of[SUM_LINES] == 1) return false;
    if (kind_next == BK_SPAN_TOTAL && next->sums.of[SUM_LINES] == 1) return false;
    const bool are_even = kind == BK_SPAN_EVEN && kind_next == BK_SPAN_EVEN;
    const uint32_t each = item->sums.of[SUM_ROWS] / item->sums.of[SUM_LINES];
    if (are_even && each == next->sums.of[SUM_ROWS] / next->sums.of[SUM_LINES]) {
        *item = span_item(spans, BK_SPAN_EVEN, lines, rows);
        return true;
    }
    if (lines > BK_SPAN_MIXED_LINES_MAX || rows > BK_SPAN_MIXED_ROWS_MAX) return false;
    *item = span_item(spans, BK_SPAN_TOTAL, lines, rows);
    return true;
}

// The tree ---------------------------------------------------------------------------------------

uint32_t bk_spans_rows(const bk_spans *spans) {
    BK_ASSERT(spans->root != BK_TREE_NONE);
    BK_ASSERT(spans->rows > 0 || spans->alone_count > 0);
    return spans->rows;
}

uint32_t bk_spans_lines(const bk_spans *spans) {
    BK_ASSERT(spans->root != BK_TREE_NONE);
    BK_ASSERT(spans->lines > 0);
    return spans->lines;
}

static bk_tree_found spans_find(const bk_spans *spans, uint32_t line) {
    _Static_assert(SUM_LINES == 0, "the size of a span is its lines");
    BK_ASSERT(spans->root != BK_TREE_NONE);
    BK_ASSERT(line < bk_tree_size(&spans->nodes, spans->root));
    const bk_tree_goal goal = {.sum = SUM_LINES, .target = line};
    return bk_tree_find(&spans->nodes, spans->root, &goal);
}

static bool item_is_alone(const bk_tree_item *item) {
    BK_ASSERT(item->sums.of[SUM_LINES] > 0);
    return item->slot >> KIND_SHIFT == BK_SPAN_HIDDEN || item_has_extra(item);
}

// How many of the spans of a tree are never joined.
static uint32_t tree_alone_count(const bk_spans *spans, uint32_t tree) {
    const uint32_t lines = bk_tree_total(&spans->nodes, tree).of[SUM_LINES];
    BK_ASSERT(lines > 0);
    uint32_t count = 0;
    uint32_t line = 0;
    while (line < lines) {
        const bk_tree_goal goal = {.sum = SUM_LINES, .target = line};
        const bk_tree_found found = bk_tree_find(&spans->nodes, tree, &goal);
        if (item_is_alone(&found.item)) count += 1;
        line += found.item.sums.of[SUM_LINES];
    }
    BK_ASSERT(line == lines);
    return count;
}

// Whole spans change for one, or for nothing.
static void spans_put(
    bk_spans *spans, const bk_tree_sums *start, const bk_tree_sums *end, const bk_tree_item *item) {
    BK_ASSERT(start->of[SUM_LINES] <= end->of[SUM_LINES]);
    BK_ASSERT(
        spans->nodes.count_free >= bk_tree_nodes_needed(&spans->nodes, spans->root, BK_TREE_NONE));
    if (item == NULL && start->of[SUM_LINES] == end->of[SUM_LINES]) return;
    spans->changes += 1;
    const bk_tree_change change = {
        .start = *start, .end = *end, .item = item, .tree = BK_TREE_NONE};
    bk_tree_run removed;
    const uint32_t tree = bk_tree_replace(&spans->nodes, &spans->root, &change, &removed);
    uint32_t count = 0;
    if (tree != BK_TREE_NONE) {
        count = tree_alone_count(spans, tree);
        bk_tree_release(&spans->nodes, tree);
    } else {
        for (uint32_t at = 0; at < removed.count; at += 1) {
            if (item_is_alone(&removed.items[at])) count += 1;
        }
    }
    BK_ASSERT(count <= spans->alone_count);
    spans->alone_count -= count;
    if (item != NULL && item_is_alone(item)) spans->alone_count += 1;
    const bool is_empty = spans->root == BK_TREE_NONE;
    const bk_tree_node *root = is_empty ? NULL : bk_tree_node_at(&spans->nodes, spans->root);
    spans->rows = is_empty ? 0 : bk_tree_node_sum(root, SUM_ROWS);
    spans->lines = is_empty ? 0 : bk_tree_node_sum(root, SUM_LINES);
    bk_tree_nodes_reclaim(&spans->nodes, UINT32_MAX);
}

static void run_add_span(const bk_spans *spans, span_run *run, const bk_tree_item *item) {
    BK_ASSERT(run->count <= RUN_MAX);
    BK_ASSERT(item->sums.of[SUM_LINES] > 0);
    if (run->count > 0 && item_join(spans, &run->items[run->count - 1U], item)) return;
    BK_ASSERT(run->count < RUN_MAX);
    run->items[run->count] = *item;
    run->count += 1;
}

static bool item_is_equal(const bk_tree_item *left, const bk_tree_item *right) {
    BK_ASSERT(left != right);
    BK_ASSERT(left->sums.of[SUM_LINES] > 0);
    // A neighbour never changes its extras.
    return left->slot == right->slot && left->sums.of[SUM_LINES] == right->sums.of[SUM_LINES] &&
           left->sums.of[SUM_ROWS] == right->sums.of[SUM_ROWS];
}

// The lines of a range change for a span, or for nothing. What is left of the spans at its ends
// stays, and the neighbours join it if they can.
static void spans_replace(bk_spans *spans, uint32_t from, uint32_t to, const bk_tree_item *item) {
    const bk_tree_sums total = bk_tree_total(&spans->nodes, spans->root);
    BK_ASSERT(from <= to);
    BK_ASSERT(to <= total.of[SUM_LINES]);
    span_run run = {.count = 0};
    bk_tree_sums start = {.of = {0}};
    bk_tree_sums end = total;
    bk_tree_found left = {.item = {.slot = 0}};
    bk_tree_found right = {.item = {.slot = 0}};
    if (from > 0) {
        left = spans_find(spans, from - 1U);
        start = left.before;
        const uint32_t part = from - start.of[SUM_LINES];
        const bool is_whole = part == left.item.sums.of[SUM_LINES];
        const bk_tree_item kept = is_whole ? left.item : item_cut_at(spans, &left.item, part);
        run_add_span(spans, &run, &kept);
    }
    if (item != NULL) run_add_span(spans, &run, item);
    if (to < total.of[SUM_LINES]) {
        right = spans_find(spans, to);
        end = bk_tree_sums_add(&right.before, &right.item.sums);
        const bk_tree_item kept = item_cut_from(
            spans, &right.item, to - right.before.of[SUM_LINES]);
        run_add_span(spans, &run, &kept);
    }
    // Often the neighbours are as they were.
    uint32_t first = 0;
    if (from > 0 && item_is_equal(&run.items[0], &left.item)) {
        start = bk_tree_sums_add(&start, &left.item.sums);
        first = 1;
    }
    const bool has_last = to < total.of[SUM_LINES] && run.count > first;
    if (has_last && item_is_equal(&run.items[run.count - 1U], &right.item)) {
        end = right.before;
        run.count -= 1;
    }
    spans_put(spans, &start, &end, run.count > first ? &run.items[first] : NULL);
    for (uint32_t index = first + 1U; index < run.count; index += 1) {
        start = bk_tree_sums_add(&start, &run.items[index - 1U].sums);
        spans_put(spans, &start, &start, &run.items[index]);
    }
    BK_ASSERT(spans->root != BK_TREE_NONE);
}

// Room -------------------------------------------------------------------------------------------

// Joins the spans from one on in one, which only knows the rows of all of them. Gives the next
// line.
static uint32_t spans_sweep(bk_spans *spans, uint32_t line, bool is_keeping) {
    const uint32_t lines_total = bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES];
    BK_ASSERT(line < lines_total);
    uint32_t lines = 0;
    uint32_t rows = 0;
    uint32_t count = 0;
    bool is_known = true;
    bk_tree_sums start = {.of = {0}};
    bk_tree_sums end = {.of = {0}};
    uint32_t next = line;
    while (next < lines_total && count < SWEEP_SPANS_MAX) {
        const bk_tree_found found = spans_find(spans, next);
        const bk_span span = span_of(spans, &found.item, &found.before);
        const bool is_seen = is_keeping && span.line < spans->keep_line + spans->keep_lines &&
                             span.line + span.lines > spans->keep_line;
        const bool is_alone = is_seen || span.kind == BK_SPAN_HIDDEN || item_has_extra(&found.item);
        const bool fits = lines + span.lines <= BK_SPAN_LINES_MAX;
        if (count > 0 && (is_alone || !fits)) break;
        next = span.line + span.lines;
        if (is_alone) return next;
        if (count == 0) start = found.before;
        end = bk_tree_sums_add(&found.before, &found.item.sums);
        const bool is_apart = span.kind == BK_SPAN_TOTAL && span.lines == 1;
        is_known = is_known && span.kind != BK_SPAN_GUESS && !is_apart;
        lines += span.lines;
        rows += span.rows;
        count += 1;
    }
    BK_ASSERT(count > 0);
    if (count > 1) {
        const bk_tree_item item = span_item(
            spans, is_known ? BK_SPAN_TOTAL : BK_SPAN_GUESS, lines, rows);
        spans_put(spans, &start, &end, &item);
        spans->sweep_count += 1;
    }
    return next;
}

// Before a change, which cannot fail. What is far from the screen forgets how each line wraps.
static void spans_make_room(bk_spans *spans) {
    const uint32_t needed = ROOM_CHANGES *
                            bk_tree_nodes_needed(&spans->nodes, spans->root, BK_TREE_NONE);
    if (spans->nodes.count_free >= needed) return;
    const uint32_t lines = bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES];
    BK_ASSERT(lines > 0);
    // The last turn also takes what is on the screen.
    uint32_t turns = 0;
    while (spans->nodes.count_free < needed + SWEEP_NODES && turns < 3) {
        if (spans->sweep_line >= lines) spans->sweep_line = 0;
        spans->sweep_line = spans_sweep(spans, spans->sweep_line, turns < 2);
        if (spans->sweep_line >= lines) turns += 1;
    }
    BK_ASSERT(spans->nodes.count_free >= needed);
}

// The object --------------------------------------------------------------------------------------

bk_spans bk_spans_create(bk_arena *arena, uint32_t spans_max) {
    BK_ASSERT(spans_max > 0);
    BK_ASSERT(spans_max <= BK_SPANS_MAX);
    bk_spans spans = {
        .nodes = bk_tree_nodes_empty(), .root = BK_TREE_NONE, .spans_max = spans_max, .epoch = 1};
    // The room for a change grows with the levels of the tree.
    uint32_t levels = 1;
    for (uint32_t left = spans_max; left > NODE_SPANS_MIN; left /= NODE_SPANS_MIN) levels += 1;
    BK_ASSERT(levels < BK_TREE_HEIGHT_MAX);
    const uint32_t room = (ROOM_CHANGES * (8U + (6U * (levels + 1U)))) + SWEEP_NODES;
    const uint32_t count = (spans_max / NODE_SPANS_MIN) + 1U + room;
    const uint32_t chunks = (count + BK_TREE_CHUNK_NODES - 1U) / BK_TREE_CHUNK_NODES;
    bk_tree_nodes_add(&spans.nodes, arena, chunks * BK_TREE_CHUNK_NODES);
    return spans;
}

// New lines after `line`, or at the start if there are none. Nobody measured them.
static void spans_insert(bk_spans *spans, uint32_t at, uint32_t lines, uint32_t hidden_by) {
    BK_ASSERT(hidden_by <= BK_HIDDEN_BY_ALL);
    BK_ASSERT(lines <= UINT32_MAX - at);
    uint32_t added = 0;
    while (added < lines) {
        const uint32_t left = lines - added;
        const uint32_t part = left < BK_SPAN_LINES_MAX ? left : BK_SPAN_LINES_MAX;
        const bk_tree_item item = hidden_by > 0 ? span_item_hidden(part, hidden_by)
                                                : span_item(spans, BK_SPAN_GUESS, part, part);
        spans_make_room(spans);
        spans_replace(spans, at + added, at + added, &item);
        added += part;
    }
}

void bk_spans_open(bk_spans *spans, uint32_t lines) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(spans->nodes.count_total > 0);
    if (spans->root != BK_TREE_NONE) bk_tree_release(&spans->nodes, spans->root);
    bk_tree_nodes_reclaim(&spans->nodes, UINT32_MAX);
    spans->root = BK_TREE_NONE;
    spans->rows = 0;
    spans->lines = 0;
    spans->alone_count = 0;
    spans->keep_line = 0;
    spans->keep_lines = 0;
    spans->sweep_line = 0;
    spans->hidden_by = 0;
    spans_insert(spans, 0, lines, 0);
}

bool bk_spans_has_room(const bk_spans *spans, uint32_t alone_more) {
    BK_ASSERT(alone_more <= BK_SPANS_MAX);
    BK_ASSERT(spans->alone_count <= BK_SPANS_MAX);
    // There may be another span between each two of them.
    const uint32_t alone = 2U * (spans->alone_count + alone_more);
    const uint32_t lines = bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES];
    return alone + (lines / BK_SPAN_LINES_MAX) + 1U <= spans->spans_max;
}

bk_span bk_spans_total(const bk_spans *spans) {
    BK_ASSERT(spans->root != BK_TREE_NONE);
    const bk_tree_sums total = bk_tree_total(&spans->nodes, spans->root);
    BK_ASSERT(total.of[SUM_LINES] > 0);
    return (bk_span){.lines = total.of[SUM_LINES],
        .rows = total.of[SUM_ROWS],
        .extra = {.rows = total.of[SUM_EXTRA_ROWS], .height = total.of[SUM_EXTRA_HEIGHT]},
        .kind = BK_SPAN_GUESS};
}

bk_span bk_spans_at_line(const bk_spans *spans, uint32_t line) {
    const bk_tree_found found = spans_find(spans, line);
    BK_ASSERT(found.before.of[SUM_LINES] <= line);
    BK_ASSERT(line - found.before.of[SUM_LINES] < found.item.sums.of[SUM_LINES]);
    return span_of(spans, &found.item, &found.before);
}

bk_span bk_spans_near_line(const bk_spans *spans, uint32_t line, bk_spans_near *near) {
    BK_ASSERT(spans->root != BK_TREE_NONE);
    BK_ASSERT(line < bk_tree_size(&spans->nodes, spans->root));
    if (line < near->line || line >= near->line_end) {
        near->leaf = bk_tree_leaf(&spans->nodes, spans->root, line, &near->before);
        near->line = near->before.of[SUM_LINES];
        near->line_end = near->line + bk_tree_node_size(near->leaf);
        near->at = 0;
    }
    BK_ASSERT(line < near->line_end);
    bk_tree_item item = bk_tree_node_item(near->leaf, near->at);
    while (line < near->before.of[SUM_LINES]) {
        near->at -= 1;
        item = bk_tree_node_item(near->leaf, near->at);
        near->before = bk_tree_sums_subtract(&near->before, &item.sums);
    }
    while (line - near->before.of[SUM_LINES] >= item.sums.of[SUM_LINES]) {
        near->before = bk_tree_sums_add(&near->before, &item.sums);
        near->at += 1;
        item = bk_tree_node_item(near->leaf, near->at);
    }
    return span_of(spans, &item, &near->before);
}

bk_span bk_spans_at_row(const bk_spans *spans, uint32_t row) {
    BK_ASSERT(spans->root != BK_TREE_NONE);
    BK_ASSERT(row < bk_spans_rows(spans));
    const bk_tree_goal goal = {.sum = SUM_ROWS, .target = row};
    const bk_tree_found found = bk_tree_find(&spans->nodes, spans->root, &goal);
    BK_ASSERT(row - found.before.of[SUM_ROWS] < found.item.sums.of[SUM_ROWS]);
    return span_of(spans, &found.item, &found.before);
}

bool bk_span_is_known(const bk_span *span) {
    BK_ASSERT(span->lines > 0);
    BK_ASSERT(span->kind != BK_SPAN_HIDDEN);
    if (span->kind == BK_SPAN_EVEN) return true;
    return span->kind == BK_SPAN_TOTAL && span->lines <= BK_SPAN_MIXED_LINES_MAX;
}

uint64_t bk_spans_height(uint32_t rows, bk_span_extra extra, uint32_t row_height) {
    BK_ASSERT(extra.rows <= rows);
    BK_ASSERT(row_height > 0);
    return ((uint64_t)(rows - extra.rows) * row_height) + extra.height;
}

// The child of a node, or the item of a leaf, where a height is. `height` stays inside of it.
static uint32_t node_at_height(const bk_tree_node *node, uint64_t *height, uint32_t row_height) {
    BK_ASSERT(node->count > 0);
    uint32_t at = 0;
    while (at < node->count) {
        const bk_span_extra extra = {
            .rows = node->sums[SUM_EXTRA_ROWS][at], .height = node->sums[SUM_EXTRA_HEIGHT][at]};
        const uint64_t own = bk_spans_height(node->sums[SUM_ROWS][at], extra, row_height);
        if (*height < own) break;
        *height -= own;
        at += 1;
    }
    BK_ASSERT(at < node->count);
    return at;
}

bk_span bk_spans_at_height(const bk_spans *spans, uint64_t height, uint32_t row_height) {
    BK_ASSERT(spans->root != BK_TREE_NONE);
    const bk_tree_node *node = bk_tree_node_at(&spans->nodes, spans->root);
    BK_ASSERT(node->level < BK_TREE_HEIGHT_MAX);
    bk_tree_sums before = {.of = {0}};
    uint64_t inside = height;
    uint32_t at = node_at_height(node, &inside, row_height);
    for (uint32_t level = node->level; level > 0; level -= 1) {
        const bk_tree_sums left = bk_tree_node_before(node, at);
        before = bk_tree_sums_add(&before, &left);
        node = bk_tree_node_at(&spans->nodes, node->slots[at]);
        at = node_at_height(node, &inside, row_height);
    }
    const bk_tree_sums left = bk_tree_node_before(node, at);
    before = bk_tree_sums_add(&before, &left);
    const bk_tree_item item = bk_tree_node_item(node, at);
    return span_of(spans, &item, &before);
}

void bk_spans_measured(bk_spans *spans, const bk_spans_measure *measure) {
    BK_ASSERT(measure->lines > 0);
    BK_ASSERT(measure->rows >= measure->lines);
    BK_ASSERT(!measure->is_even || measure->rows % measure->lines == 0);
    const uint32_t end = measure->line + measure->lines;
    spans_make_room(spans);
    const bk_span span = bk_spans_at_line(spans, measure->line);
    BK_ASSERT(span.kind != BK_SPAN_HIDDEN);
    BK_ASSERT(end <= span.line + span.lines);
    bk_tree_item item = span_item(
        spans, measure->is_even ? BK_SPAN_EVEN : BK_SPAN_TOTAL, measure->lines, measure->rows);
    item.sums.of[SUM_EXTRA_ROWS] = span.extra.rows;
    item.sums.of[SUM_EXTRA_HEIGHT] = span.extra.height;
    spans_replace(spans, measure->line, end, &item);
}

// One line of a span, as it is there.
static bk_tree_item span_one_line(const bk_spans *spans, const bk_span *span) {
    BK_ASSERT(span->lines > 0);
    BK_ASSERT(span->kind == BK_SPAN_HIDDEN || span->rows >= span->lines);
    const bool is_known = span->kind != BK_SPAN_TOTAL || span->lines == 1;
    const bk_span_kind kind = is_known ? span->kind : BK_SPAN_GUESS;
    bk_tree_item item = kind == BK_SPAN_HIDDEN
                            ? span_item_hidden(1, span->hidden_by)
                            : span_item(spans, kind, 1, span->rows / span->lines);
    item.sums.of[SUM_EXTRA_ROWS] = span->extra.rows;
    item.sums.of[SUM_EXTRA_HEIGHT] = span->extra.height;
    return item;
}

void bk_spans_line_set(bk_spans *spans, uint32_t line, uint32_t rows, bk_span_extra extra) {
    BK_ASSERT(extra.rows <= rows);
    BK_ASSERT(extra.rows == 0 || extra.height > 0);
    spans_make_room(spans);
    BK_ASSERT(bk_spans_at_line(spans, line).kind != BK_SPAN_HIDDEN);
    bk_tree_item item = span_item(spans, BK_SPAN_TOTAL, 1, rows);
    item.sums.of[SUM_EXTRA_ROWS] = extra.rows;
    item.sums.of[SUM_EXTRA_HEIGHT] = extra.height;
    spans_replace(spans, line, line + 1U, &item);
}

void bk_spans_extra_set(bk_spans *spans, uint32_t line, bk_span_extra extra) {
    spans_make_room(spans);
    const bk_span span = bk_spans_at_line(spans, line);
    bk_tree_item item = span_one_line(spans, &span);
    BK_ASSERT(extra.rows <= item.sums.of[SUM_ROWS]);
    BK_ASSERT(extra.rows == 0 || extra.height > 0);
    item.sums.of[SUM_EXTRA_ROWS] = extra.rows;
    item.sums.of[SUM_EXTRA_HEIGHT] = extra.height;
    spans_replace(spans, line, line + 1U, &item);
}

void bk_spans_lines_change(bk_spans *spans, uint32_t line, uint32_t removed, uint32_t added) {
    BK_ASSERT(removed < bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES] - line);
    spans_make_room(spans);
    const bk_span span = bk_spans_at_line(spans, line);
    const bool is_hidden = span.kind == BK_SPAN_HIDDEN;
    bk_tree_item item = span_one_line(spans, &span);
    if (!is_hidden) item.slot = span_item(spans, BK_SPAN_GUESS, 1, 1).slot;
    BK_ASSERT(item.sums.of[SUM_LINES] == 1);
    spans_replace(spans, line, line + 1U + removed, &item);
    spans_insert(spans, line + 1U, added, span.hidden_by);
}

void bk_spans_lines_guess(bk_spans *spans, uint32_t line, uint32_t lines) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= spans->lines - line);
    const uint32_t end = line + lines;
    uint32_t next = line;
    while (next < end) {
        spans_make_room(spans);
        const bk_span span = bk_spans_at_line(spans, next);
        const uint32_t first = next - span.line;
        const uint32_t last = (end - span.line < span.lines ? end - span.line : span.lines);
        next = span.line + last;
        if (span.kind != BK_SPAN_EVEN && span.kind != BK_SPAN_TOTAL) continue;
        const uint32_t rows_end = last == span.lines ? span.rows
                                                     : rows_share(span.rows, span.lines, last);
        const uint32_t rows = rows_end - rows_share(span.rows, span.lines, first);
        bk_tree_item item = span_item(spans, BK_SPAN_GUESS, last - first, rows);
        item.sums.of[SUM_EXTRA_ROWS] = span.extra.rows;
        item.sums.of[SUM_EXTRA_HEIGHT] = span.extra.height;
        spans_replace(spans, span.line + first, next, &item);
    }
}

// Whether all the lines that are hidden are hidden by the same one. Usually nobody else does.
static bool spans_are_of(const bk_spans *spans, uint32_t by) {
    BK_ASSERT(by > 0);
    BK_ASSERT(by <= BK_HIDDEN_BY_ALL);
    // Of two, one may hide some lines and the other one others.
    return spans->hidden_by == 0 || (spans->hidden_by == by && by != BK_HIDDEN_BY_ALL);
}

uint32_t bk_spans_hide_more(const bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES] - line);
    if (spans_are_of(spans, by)) return 1;
    // One for what is seen between each two that are hidden, and one for each end.
    uint32_t more = 2;
    bool was_seen = false;
    for (uint32_t next = line; next < line + lines;) {
        const bk_span span = bk_spans_at_line(spans, next);
        const bool is_seen = span.kind != BK_SPAN_HIDDEN;
        if (is_seen && !was_seen) more += 1;
        was_seen = is_seen;
        next = span.line + span.lines;
    }
    return more;
}

void bk_spans_hide(bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES] - line);
    const bool is_one = spans_are_of(spans, by);
    spans->hidden_by |= by;
    uint32_t done = 0;
    while (done < lines) {
        const uint32_t left = lines - done;
        uint32_t part = left < BK_SPAN_LINES_MAX ? left : BK_SPAN_LINES_MAX;
        uint32_t all = by;
        spans_make_room(spans);
        if (!is_one) {
            const bk_span span = bk_spans_at_line(spans, line + done);
            const uint32_t span_left = span.line + span.lines - (line + done);
            if (span_left < part) part = span_left;
            all |= span.hidden_by;
        }
        const bk_tree_item item = span_item_hidden(part, all);
        spans_replace(spans, line + done, line + done + part, &item);
        done += part;
    }
}

uint32_t bk_spans_show_more(const bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES] - line);
    const uint32_t end = line + lines;
    const bk_span first = bk_spans_at_line(spans, line);
    const bk_span last = bk_spans_at_line(spans, end - 1U);
    const bool is_cut = (first.hidden_by & by) != 0 && first.line < line;
    const bool is_cut_last = (last.hidden_by & by) != 0 && end < last.line + last.lines;
    // What nobody hides any more is not one of them.
    const bool is_seen = (first.hidden_by & ~by) == 0;
    const bool is_seen_last = (last.hidden_by & ~by) == 0;
    if (first.line == last.line && is_seen) return is_cut && is_cut_last ? 1U : 0U;
    return (is_cut && !is_seen ? 1U : 0U) + (is_cut_last && !is_seen_last ? 1U : 0U);
}

void bk_spans_show(bk_spans *spans, uint32_t line, uint32_t lines, uint32_t by) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES] - line);
    const uint32_t end = line + lines;
    uint32_t next = line;
    while (next < end) {
        spans_make_room(spans);
        const bk_span span = bk_spans_at_line(spans, next);
        const uint32_t span_end = span.line + span.lines;
        const uint32_t part_end = span_end < end ? span_end : end;
        const uint32_t part = part_end - next;
        if ((span.hidden_by & by) != 0) {
            const uint32_t rest = span.hidden_by & ~by;
            const bk_tree_item item = rest > 0 ? span_item_hidden(part, rest)
                                               : span_item(spans, BK_SPAN_GUESS, part, part);
            spans_replace(spans, next, part_end, &item);
        }
        next = part_end;
    }
}

// Every number was used, so the spans that still have an old one say now that they are a guess.
static void spans_epochs_start(bk_spans *spans) {
    const uint32_t lines = bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES];
    BK_ASSERT(spans->epoch == EPOCH_MAX);
    BK_ASSERT(lines > 0);
    uint32_t line = 0;
    while (line < lines) {
        spans_make_room(spans);
        const bk_tree_found found = spans_find(spans, line);
        const uint32_t kind = found.item.slot >> KIND_SHIFT;
        line = found.before.of[SUM_LINES] + found.item.sums.of[SUM_LINES];
        if (kind == BK_SPAN_HIDDEN || kind == BK_SPAN_GUESS) continue;
        bk_tree_item item = found.item;
        item.slot = (uint32_t)BK_SPAN_GUESS << KIND_SHIFT;
        const bk_tree_sums end = bk_tree_sums_add(&found.before, &found.item.sums);
        spans_put(spans, &found.before, &end, &item);
    }
    spans->epoch = 1;
}

void bk_spans_stale(bk_spans *spans) {
    BK_ASSERT(spans->epoch > 0);
    BK_ASSERT(spans->epoch <= EPOCH_MAX);
    spans->changes += 1;
    if (spans->epoch == EPOCH_MAX) {
        spans_epochs_start(spans);
    } else {
        spans->epoch += 1;
    }
}

void bk_spans_lines_stale(bk_spans *spans, uint32_t line, uint32_t lines) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= bk_tree_total(&spans->nodes, spans->root).of[SUM_LINES] - line);
    const uint32_t end = line + lines;
    uint32_t next = line;
    while (next < end) {
        spans_make_room(spans);
        const bk_span span = bk_spans_at_line(spans, next);
        next = span.line + span.lines;
        if (span.kind != BK_SPAN_EVEN && span.kind != BK_SPAN_TOTAL) continue;
        bk_tree_item item = span_item(spans, BK_SPAN_GUESS, span.lines, span.rows);
        item.sums.of[SUM_EXTRA_ROWS] = span.extra.rows;
        item.sums.of[SUM_EXTRA_HEIGHT] = span.extra.height;
        spans_replace(spans, span.line, next, &item);
    }
}

void bk_spans_keep(bk_spans *spans, uint32_t line, uint32_t lines) {
    BK_ASSERT(spans->root != BK_TREE_NONE);
    BK_ASSERT(lines <= UINT32_MAX - line);
    spans->keep_line = line;
    spans->keep_lines = lines;
}
