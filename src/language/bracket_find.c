#include "language/bracket_find.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "edit/brackets.h"
#include "language/bracket_pairs.h"
#include "language/bracket_rest.h"
#include "language/bracket_tree.h"
#include "language/bracket_walk.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const bk_bracket_kind *find_kind(const bk_bracket_pairs *pairs, uint32_t kind) {
    BK_ASSERT(kind != BK_BRACKET_NONE);
    BK_ASSERT(pairs->languages != NULL);
    return bk_bracket_kind_at(pairs->languages, kind);
}

static bk_bracket_at find_at(const bk_bracket_pairs *pairs, uint32_t key, uint32_t kind) {
    BK_ASSERT(key > 0);
    const uint32_t size = find_kind(pairs, kind)->size;
    BK_ASSERT(size > 0);
    return (bk_bracket_at){.start = key - 1U, .end = key - 1U + size, .kind = kind};
}

// Before the first bracket that may touch a byte: the ones before it end before.
static bk_bracket_walk find_near(bk_bracket_pairs *pairs, uint32_t byte) {
    BK_ASSERT(byte < UINT32_MAX);
    bk_bracket_pairs_ready(pairs);
    bk_bracket_walk walk = bk_bracket_walk_start(&pairs->tree);
    const uint32_t key = byte + 1U;
    BK_ASSERT(pairs->text_max > 0);
    const bk_bracket_goal goal = {.key = key > pairs->text_max ? key - pairs->text_max : 1U};
    (void)bk_bracket_walk_to(&walk, &goal);
    return walk;
}

// How many of the first open brackets have the same text as a kind.
static uint32_t find_same(const bk_bracket_walk *walk, uint32_t depth, uint32_t kind) {
    BK_ASSERT(depth <= walk->depth);
    const bk_languages *languages = walk->tree->languages;
    const uint32_t name = bk_bracket_kind_at(languages, kind)->name;
    uint32_t count = 0;
    for (uint32_t index = 0; index < depth; index += 1) {
        if (bk_bracket_kind_at(languages, walk->opens[index].kind)->name == name) count += 1;
    }
    BK_ASSERT(count <= depth);
    return count;
}

// The pair of an open bracket, without its end.
static bk_bracket_pair find_pair(
    const bk_bracket_pairs *pairs, const bk_bracket_walk *walk, uint32_t index) {
    BK_ASSERT(index < walk->depth);
    const uint32_t kind = walk->opens[index].kind;
    BK_ASSERT(!find_kind(pairs, kind)->is_close);
    return (bk_bracket_pair){.open = find_at(pairs, bk_bracket_left_key(walk, index), kind),
        .is_closed = false,
        .level = index,
        .level_same = find_same(walk, index, kind)};
}

// The end of a pair that `step` takes out of the stack. The ones above what it closes stay without
// closing, up to where it starts.
static void find_end(const bk_bracket_pairs *pairs, const bk_bracket_step *step, uint32_t index,
    bk_bracket_pair *pair) {
    BK_ASSERT(step->role == BK_BRACKET_CLOSES);
    BK_ASSERT(index >= step->closed);
    pair->end = step->key - 1U;
    if (index > step->closed) return;
    pair->close = find_at(pairs, step->key, step->kind);
    pair->is_closed = true;
    pair->end = pair->close.end;
}

// Goes up to the bracket that takes the open one at `index` out of the stack. False if none does.
static bool find_closer(bk_bracket_walk *walk, uint32_t index, bk_bracket_step *step) {
    BK_ASSERT(index < walk->depth);
    const bk_bracket_goal goal = {.key = UINT32_MAX, .floor = index + 1U};
    if (!bk_bracket_walk_to(walk, &goal)) return false;
    *step = bk_bracket_walk_step(walk);
    BK_ASSERT(step->role == BK_BRACKET_CLOSES);
    BK_ASSERT(step->closed <= index);
    return true;
}

static uint32_t find_text_end(const bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    const bk_reader reader = bk_document_reader(pairs->document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

// Pairs ------------------------------------------------------------------------------------------

// The pairs of a range while they are found, with the place in the answer of each open bracket of
// the stack.
typedef struct find_list {
    const bk_bracket_pairs *pairs;
    bk_bracket_found_pairs *found;
    uint32_t places[BK_BRACKETS_DEPTH_MAX]; // `BK_INDEX_NONE` if it did not fit.
    uint32_t depth; // How many are there. The ones above opened after the range.
} find_list;

static uint32_t find_list_add(find_list *list, const bk_bracket_pair *pair) {
    bk_bracket_found_pairs *found = list->found;
    BK_ASSERT(found->count <= found->max);
    BK_ASSERT(found->pairs != NULL || found->max == 0);
    if (found->count == found->max) {
        found->has_more = true;
        return BK_INDEX_NONE;
    }
    found->pairs[found->count] = *pair;
    found->count += 1;
    return found->count - 1U;
}

static void find_list_close(find_list *list, const bk_bracket_step *step) {
    BK_ASSERT(step->role == BK_BRACKET_CLOSES);
    BK_ASSERT(list->depth <= BK_BRACKETS_DEPTH_MAX);
    for (uint32_t index = step->closed; index < list->depth; index += 1) {
        const uint32_t place = list->places[index];
        if (place != BK_INDEX_NONE) {
            find_end(list->pairs, step, index, &list->found->pairs[place]);
        }
    }
    if (step->closed < list->depth) list->depth = step->closed;
}

// The pairs that start before a range and touch it.
static void find_list_before(find_list *list, bk_bracket_walk *walk, uint32_t start) {
    BK_ASSERT(list->found->count == 0);
    BK_ASSERT(start < UINT32_MAX);
    // One bracket at most starts before the range and touches it. If it closes a pair, that one is
    // the last of these.
    bk_bracket_pair last = {.end = 0};
    while (!walk->is_end) {
        const bk_bracket_step step = bk_bracket_walk_step(walk);
        if (step.key > start) break;
        if (step.role == BK_BRACKET_CLOSES &&
            find_at(list->pairs, step.key, step.kind).end >= start) {
            last = find_pair(list->pairs, walk, step.closed);
            find_end(list->pairs, &step, step.closed, &last);
        }
        bk_bracket_walk_over(walk, &step);
    }
    for (uint32_t index = 0; index < walk->depth; index += 1) {
        const bk_bracket_pair pair = find_pair(list->pairs, walk, index);
        list->places[index] = find_list_add(list, &pair);
    }
    list->depth = walk->depth;
    if (last.is_closed) (void)find_list_add(list, &last);
}

void bk_bracket_find_pairs(
    bk_bracket_pairs *pairs, bk_bracket_range range, bk_bracket_found_pairs *found) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(range.end <= find_text_end(pairs));
    found->count = 0;
    found->has_more = false;
    if (pairs->language == BK_INDEX_NONE) return;
    find_list list;
    list.pairs = pairs;
    list.found = found;
    bk_bracket_walk walk = find_near(pairs, range.start);
    find_list_before(&list, &walk, range.start);
    while (!walk.is_end && !found->has_more) {
        const bk_bracket_step step = bk_bracket_walk_step(&walk);
        if (step.key > range.end + 1U) break;
        if (step.role == BK_BRACKET_CLOSES) find_list_close(&list, &step);
        bk_bracket_walk_over(&walk, &step);
        if (step.role != BK_BRACKET_OPENS) continue;
        const bk_bracket_pair pair = find_pair(pairs, &walk, walk.depth - 1U);
        list.places[walk.depth - 1U] = find_list_add(&list, &pair);
        list.depth = walk.depth;
    }
    bk_bracket_step step;
    while (list.depth > 0 && find_closer(&walk, list.depth - 1U, &step)) {
        find_list_close(&list, &step);
        bk_bracket_walk_over(&walk, &step);
    }
    const uint32_t end = find_text_end(pairs);
    for (uint32_t index = 0; index < list.depth; index += 1) {
        if (list.places[index] != BK_INDEX_NONE) found->pairs[list.places[index]].end = end;
    }
}

// Marks ------------------------------------------------------------------------------------------

typedef struct find_level {
    uint32_t level; // How many pairs with colours are around it.
    uint32_t mark;  // Its place in the answer, or `BK_INDEX_NONE`.
    bool has_colour;
} find_level;

typedef struct find_marks {
    const bk_bracket_pairs *pairs;
    bk_bracket_found_marks *found;
    bool only_coloured;
    find_level levels[BK_BRACKETS_DEPTH_MAX]; // Of the stack.
    uint32_t depth; // How many are there. The ones above opened after the range.
} find_marks;

// Whether the pair of an open bracket has colours. Without a closing one it has.
static bool find_marks_colour(
    const find_marks *marks, const bk_bracket_walk *walk, uint32_t index) {
    BK_ASSERT(index < walk->depth);
    const bk_bracket_kind *open = find_kind(marks->pairs, walk->opens[index].kind);
    BK_ASSERT(!open->is_close);
    if (!marks->only_coloured || !open->is_doubtful) return true;
    bk_bracket_walk ahead = *walk;
    bk_bracket_step step;
    if (!find_closer(&ahead, index, &step) || step.closed < index) return true;
    return bk_bracket_closes_coloured(find_kind(marks->pairs, step.kind), open);
}

// The level of the last open bracket of the stack, once it is there.
static void find_marks_push(find_marks *marks, const bk_bracket_walk *walk, uint32_t index) {
    BK_ASSERT(index < walk->depth);
    find_level *own = &marks->levels[index];
    own->level = 0;
    if (index > 0) {
        const find_level *around = &marks->levels[index - 1U];
        own->level = around->level + (around->has_colour ? 1U : 0U);
    }
    BK_ASSERT(own->level <= index);
    own->mark = BK_INDEX_NONE;
    own->has_colour = find_marks_colour(marks, walk, index);
    marks->depth = index + 1U;
}

static uint32_t find_marks_add(find_marks *marks, const bk_bracket_mark *mark) {
    bk_bracket_found_marks *found = marks->found;
    BK_ASSERT(found->count <= found->max);
    BK_ASSERT(mark->at.start < mark->at.end);
    if (found->count == found->max) {
        found->has_more = true;
        return BK_INDEX_NONE;
    }
    found->marks[found->count] = *mark;
    found->count += 1;
    return found->count - 1U;
}

// The mark of a bracket of the pair at `index`.
static bk_bracket_mark find_marks_of(const find_marks *marks, const bk_bracket_walk *walk,
    const bk_bracket_step *step, uint32_t index) {
    BK_ASSERT(index < walk->depth);
    const uint32_t name = find_kind(marks->pairs, walk->opens[index].kind)->name;
    uint32_t same = 0;
    for (uint32_t around = 0; around < index; around += 1) {
        if (!marks->levels[around].has_colour) continue;
        if (find_kind(marks->pairs, walk->opens[around].kind)->name == name) same += 1;
    }
    BK_ASSERT(same <= marks->levels[index].level);
    return (bk_bracket_mark){.at = find_at(marks->pairs, step->key, step->kind),
        .level = (int32_t)marks->levels[index].level,
        .level_same = same};
}

// The open brackets that `step` leaves without a closing one.
static void find_marks_unclosed(find_marks *marks, const bk_bracket_step *step) {
    BK_ASSERT(step->role == BK_BRACKET_CLOSES);
    BK_ASSERT(marks->depth <= BK_BRACKETS_DEPTH_MAX);
    for (uint32_t index = step->closed + 1U; index < marks->depth; index += 1) {
        const uint32_t mark = marks->levels[index].mark;
        if (mark != BK_INDEX_NONE) marks->found->marks[mark].is_unexpected = true;
    }
    if (step->closed < marks->depth) marks->depth = step->closed;
}

// Goes over a bracket, which is in the range if `is_inside`.
static void find_marks_step(
    find_marks *marks, bk_bracket_walk *walk, const bk_bracket_step *step, bool is_inside) {
    BK_ASSERT(!walk->is_end);
    BK_ASSERT(!marks->found->has_more);
    if (step->role == BK_BRACKET_CLOSES) {
        find_marks_unclosed(marks, step);
        BK_ASSERT(step->closed < BK_BRACKETS_DEPTH_MAX);
        if (is_inside && marks->levels[step->closed].has_colour) {
            const bk_bracket_mark mark = find_marks_of(marks, walk, step, step->closed);
            (void)find_marks_add(marks, &mark);
        }
    }
    if (step->role == BK_BRACKET_UNEXPECTED && is_inside) {
        const find_level *around = walk->depth > 0 ? &marks->levels[walk->depth - 1U] : NULL;
        const uint32_t level = around == NULL ? 0U : around->level + (around->has_colour ? 1U : 0U);
        const bk_bracket_mark mark = {.at = find_at(marks->pairs, step->key, step->kind),
            .level = (int32_t)level - 1,
            .is_unexpected = true};
        (void)find_marks_add(marks, &mark);
    }
    bk_bracket_walk_over(walk, step);
    if (step->role != BK_BRACKET_OPENS) return;
    const uint32_t index = walk->depth - 1U;
    find_marks_push(marks, walk, index);
    if (!is_inside || !marks->levels[index].has_colour) return;
    const bk_bracket_mark mark = find_marks_of(marks, walk, step, index);
    marks->levels[index].mark = find_marks_add(marks, &mark);
}

void bk_bracket_find_marks(bk_bracket_pairs *pairs, bk_bracket_range range, bool only_coloured,
    bk_bracket_found_marks *found) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(range.end <= find_text_end(pairs));
    found->count = 0;
    found->has_more = false;
    if (pairs->language == BK_INDEX_NONE) return;
    find_marks marks;
    marks.pairs = pairs;
    marks.found = found;
    marks.only_coloured = only_coloured;
    marks.depth = 0;
    bk_bracket_walk walk = find_near(pairs, range.start);
    for (uint32_t index = 0; index < walk.depth; index += 1) find_marks_push(&marks, &walk, index);
    uint32_t open_end = 0; // Where the last bracket that opens a pair ends.
    while (!walk.is_end && !found->has_more) {
        const bk_bracket_step step = bk_bracket_walk_step(&walk);
        // Monaco stops at the first thing that gets to the end of the range, but not at a bracket
        // that opens: what comes just after that one is there too, unless it closes a pair around
        // it.
        const uint32_t start = step.key - 1U;
        if (start > range.end) break;
        if (start == range.end && start > 0) {
            if (open_end != start) break;
            if (step.role == BK_BRACKET_CLOSES && step.closed + 1U < walk.depth) break;
        }
        const uint32_t end = step.kind == BK_BRACKET_NONE ? start
                                                          : find_at(pairs, step.key, step.kind).end;
        find_marks_step(&marks, &walk, &step, end >= range.start);
        if (step.role == BK_BRACKET_OPENS) open_end = end;
    }
    // The ones that are still open: whether they close.
    bk_bracket_step step;
    for (;;) {
        uint32_t last = marks.depth;
        while (last > 0 && marks.levels[last - 1U].mark == BK_INDEX_NONE) last -= 1;
        if (last == 0) return;
        if (!find_closer(&walk, last - 1U, &step)) break;
        find_marks_unclosed(&marks, &step);
        bk_bracket_walk_over(&walk, &step);
    }
    if (!bk_bracket_pairs_is_complete(pairs)) return;
    for (uint32_t index = 0; index < marks.depth; index += 1) {
        const uint32_t mark = marks.levels[index].mark;
        if (mark != BK_INDEX_NONE) found->marks[mark].is_unexpected = true;
    }
}

// One place --------------------------------------------------------------------------------------

bool bk_bracket_find_match(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_pair *found) {
    BK_ASSERT(place <= find_text_end(pairs));
    BK_ASSERT(found != NULL);
    if (pairs->language == BK_INDEX_NONE) return false;
    bk_bracket_walk walk = find_near(pairs, place);
    bk_bracket_pair closed = {.is_closed = false};
    // The open brackets of the stack from here on touch the place, and start after `closed`.
    uint32_t touches = BK_INDEX_NONE;
    while (!walk.is_end) {
        const bk_bracket_step step = bk_bracket_walk_step(&walk);
        if (step.key > place + 1U) break;
        const bool is_near = step.kind != BK_BRACKET_NONE &&
                             find_at(pairs, step.key, step.kind).end >= place;
        if (is_near && step.role == BK_BRACKET_CLOSES) {
            closed = find_pair(pairs, &walk, step.closed);
            find_end(pairs, &step, step.closed, &closed);
        }
        if (step.role == BK_BRACKET_CLOSES && step.closed <= touches) touches = BK_INDEX_NONE;
        if (is_near && step.role == BK_BRACKET_OPENS && touches > walk.depth) touches = walk.depth;
        bk_bracket_walk_over(&walk, &step);
    }
    for (uint32_t depth = walk.depth; depth > touches; depth -= 1) {
        bk_bracket_walk ahead = walk;
        bk_bracket_step step;
        if (!find_closer(&ahead, depth - 1U, &step) || step.closed != depth - 1U) continue;
        *found = find_pair(pairs, &walk, depth - 1U);
        find_end(pairs, &step, depth - 1U, found);
        return true;
    }
    if (closed.is_closed) *found = closed;
    return closed.is_closed;
}

bool bk_bracket_find_enclosing(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_pair *found) {
    BK_ASSERT(place <= find_text_end(pairs));
    BK_ASSERT(found != NULL);
    if (pairs->language == BK_INDEX_NONE) return false;
    bk_bracket_walk walk = find_near(pairs, place);
    while (!walk.is_end) {
        const bk_bracket_step step = bk_bracket_walk_step(&walk);
        const bool is_before = step.key <= place;
        // The first one that closes what is open here, or one with the place inside.
        const bool closes = step.role == BK_BRACKET_CLOSES;
        if (closes && !is_before) break;
        if (closes && find_at(pairs, step.key, step.kind).end > place) {
            *found = find_pair(pairs, &walk, step.closed);
            find_end(pairs, &step, step.closed, found);
            return true;
        }
        if (!is_before) break;
        bk_bracket_walk_over(&walk, &step);
    }
    bk_bracket_step step;
    if (walk.depth == 0 || !find_closer(&walk, walk.depth - 1U, &step)) return false;
    *found = find_pair(pairs, &walk, step.closed);
    find_end(pairs, &step, step.closed, found);
    return true;
}

bool bk_bracket_find_around(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_pair *found) {
    BK_ASSERT(place <= find_text_end(pairs));
    BK_ASSERT(found != NULL);
    if (pairs->language == BK_INDEX_NONE) return false;
    bk_bracket_walk walk = find_near(pairs, place);
    bk_bracket_step step;
    while (!walk.is_end) {
        step = bk_bracket_walk_step(&walk);
        if (step.key > place) break;
        const bool closes = step.role == BK_BRACKET_CLOSES;
        if (closes && find_at(pairs, step.key, step.kind).end > place) {
            *found = find_pair(pairs, &walk, step.closed);
            find_end(pairs, &step, step.closed, found);
            return true;
        }
        bk_bracket_walk_over(&walk, &step);
    }
    if (walk.depth == 0) return false;
    const uint32_t last = walk.depth - 1U;
    if (!find_closer(&walk, last, &step)) {
        *found = find_pair(pairs, &walk, last);
        found->end = find_text_end(pairs);
        return found->end > place;
    }
    // Without a closing one it ends where the one around it closes, which may be the place.
    const uint32_t index = step.key - 1U > place ? last : step.closed;
    *found = find_pair(pairs, &walk, index);
    find_end(pairs, &step, index, found);
    return true;
}

bool bk_bracket_find_previous(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_at *found) {
    BK_ASSERT(place <= find_text_end(pairs));
    BK_ASSERT(found != NULL);
    if (pairs->language == BK_INDEX_NONE) return false;
    bk_bracket_pairs_ready(pairs);
    bk_bracket_rest_settle(&pairs->tree);
    const bk_bracket_tree *tree = &pairs->tree;
    // Leaf by leaf, from the one of the place to the first one.
    uint32_t key_last = place < tree->size ? place : tree->size;
    while (key_last > 0) {
        const bk_bracket_path path = bk_bracket_tree_seek(tree, key_last);
        const bk_bracket_node *leaf = bk_bracket_path_leaf(tree, &path);
        uint32_t before = path.before; // The leaf.
        for (uint32_t at = path.at[tree->levels - 1U]; at > 0; at -= 1) {
            before -= bk_bracket_item_gap(leaf->of.leaf.items[at - 1U]);
        }
        BK_ASSERT(before < key_last);
        bool is_found = false;
        if (leaf->height > 0 || bk_bracket_rest_count(leaf) > 0) {
            bk_bracket_walk walk = bk_bracket_walk_start(&pairs->tree);
            (void)bk_bracket_walk_to(&walk, &(bk_bracket_goal){.key = before + 1U});
            while (!walk.is_end) {
                const bk_bracket_step step = bk_bracket_walk_step(&walk);
                if (step.key > key_last) break;
                bk_bracket_walk_over(&walk, &step);
                if (step.role != BK_BRACKET_OPENS && step.role != BK_BRACKET_CLOSES) continue;
                *found = find_at(pairs, step.key, step.kind);
                is_found = true;
            }
        }
        if (is_found) return true;
        key_last = before;
    }
    return false;
}

bool bk_bracket_find_next(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_at *found) {
    BK_ASSERT(place <= find_text_end(pairs));
    BK_ASSERT(found != NULL);
    if (pairs->language == BK_INDEX_NONE) return false;
    bk_bracket_walk walk = find_near(pairs, place);
    const bk_bracket_goal goal = {.key = UINT32_MAX, .is_paired = true};
    while (bk_bracket_walk_to(&walk, &goal)) {
        const bk_bracket_step step = bk_bracket_walk_step(&walk);
        *found = find_at(pairs, step.key, step.kind);
        if (found->end > place) return true;
        bk_bracket_walk_over(&walk, &step);
    }
    return false;
}
