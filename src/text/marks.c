#include "text/marks.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NONE UINT32_MAX

#define NODE_BYTES sizeof(bk_mark_node)
#define NODE_AGE_BYTES offsetof(bk_mark_node, start)
_Static_assert(NODE_AGE_BYTES == sizeof(uint32_t), "a free node only has its age");

#define FLAGS_KEPT (BK_MARK_FLAGS | BK_MARK_IS_WIDE)

// Only during an edit: this end is as many units after its start.
#define START_IS_INSIDE 16U
#define END_IS_INSIDE 32U

// In the tree: this one or some below has `BK_MARK_IS_WIDE`.
#define HAS_WIDE 64U

// Nodes -------------------------------------------------------------------------------------------

static bk_mark_node *mark_at(const bk_marks *marks, uint32_t index) {
    BK_ASSERT(index < marks->count_top);
    BK_ASSERT(marks->count_top <= marks->count_max);
    return &marks->nodes[index];
}

static uint32_t mark_index(const bk_marks *marks, bk_mark mark) {
    BK_ASSERT(mark.index < marks->count_top);
    BK_ASSERT(mark.age % 2U == 1U);
    BK_ASSERT(marks->nodes[mark.index].age == mark.age);
    return mark.index;
}

static void mark_make_free(bk_marks *marks, uint32_t index) {
    bk_mark_node *node = mark_at(marks, index);
    BK_ASSERT(node->age % 2U == 0);
    BK_ASSERT(marks->free_first != index);
    bk_memory_allow(node, NODE_BYTES);
    node->parent = marks->free_first;
    marks->free_first = index;
    bk_memory_forbid(&node->start, NODE_BYTES - NODE_AGE_BYTES);
}

// Which of two nodes is above. It has nothing to do with their places, and that keeps the tree
// short: the chance that it is not is as small as in a list that somebody shuffled.
static uint32_t mark_rank(uint32_t index) {
    uint32_t mixed = (index + 1U) * 0x9E3779B1U;
    mixed = (mixed ^ (mixed >> 15U)) * 0x85EBCA77U;
    mixed = (mixed ^ (mixed >> 13U)) * 0xC2B2AE3DU;
    return mixed ^ (mixed >> 16U);
}

// By start, then by end, and then by index, so the order is always the same.
static bool mark_is_before(
    bk_mark_range left, uint32_t left_index, bk_mark_range right, uint32_t right_index) {
    BK_ASSERT(left_index != right_index);
    BK_ASSERT(left.start <= left.end);
    if (left.start != right.start) return left.start < right.start;
    if (left.end != right.end) return left.end < right.end;
    return left_index < right_index;
}

// Moves a node and all below.
static void mark_shift(bk_marks *marks, uint32_t index, uint32_t shift) {
    if (index == NONE || shift == 0) return;
    bk_mark_node *node = mark_at(marks, index);
    node->start += shift;
    node->end += shift;
    node->end_max += shift;
    node->shift += shift;
    BK_ASSERT(node->start <= node->end);
    BK_ASSERT(node->end <= node->end_max);
}

static void mark_push(bk_marks *marks, uint32_t index) {
    bk_mark_node *node = mark_at(marks, index);
    BK_ASSERT(node->left != index);
    BK_ASSERT(node->right != index);
    mark_shift(marks, node->left, node->shift);
    mark_shift(marks, node->right, node->shift);
    node->shift = 0;
}

static void mark_end_update(bk_marks *marks, uint32_t index) {
    bk_mark_node *node = mark_at(marks, index);
    uint32_t end_max = node->end;
    bool has_wide = (node->flags & BK_MARK_IS_WIDE) != 0;
    const uint32_t below[] = {node->left, node->right};
    for (uint32_t side = 0; side < 2; side += 1) {
        if (below[side] == NONE) continue;
        const bk_mark_node *own = mark_at(marks, below[side]);
        const uint32_t end = own->end_max + node->shift;
        if (end > end_max) end_max = end;
        has_wide = has_wide || (own->flags & HAS_WIDE) != 0;
    }
    BK_ASSERT(end_max >= node->end);
    node->end_max = end_max;
    node->flags = (node->flags & ~HAS_WIDE) | (has_wide ? HAS_WIDE : 0U);
}

// What is below `parent` in the place of `old`. Without parent, the root.
static void mark_link(bk_marks *marks, uint32_t parent, uint32_t old, uint32_t index) {
    BK_ASSERT(old != NONE);
    if (index != NONE) mark_at(marks, index)->parent = parent;
    if (parent == NONE) {
        BK_ASSERT(marks->root == old);
        marks->root = index;
        return;
    }
    bk_mark_node *node = mark_at(marks, parent);
    if (node->left == old) {
        node->left = index;
    } else {
        BK_ASSERT(node->right == old);
        node->right = index;
    }
}

// A node goes above its parent, and the order stays.
static void mark_rise(bk_marks *marks, uint32_t index) {
    const uint32_t parent = mark_at(marks, index)->parent;
    mark_push(marks, parent);
    mark_push(marks, index);
    bk_mark_node *node = mark_at(marks, index);
    bk_mark_node *above = mark_at(marks, parent);
    mark_link(marks, above->parent, parent, index);
    const bool is_left = above->left == index;
    const uint32_t between = is_left ? node->right : node->left;
    if (is_left) {
        above->left = between;
        node->right = parent;
    } else {
        BK_ASSERT(above->right == index);
        above->right = between;
        node->left = parent;
    }
    if (between != NONE) mark_at(marks, between)->parent = parent;
    above->parent = index;
    mark_end_update(marks, parent);
    mark_end_update(marks, index);
    BK_ASSERT(node->end_max >= above->end_max);
}

// The tree ----------------------------------------------------------------------------------------

// The places of a node are whole numbers here, without shifts.
static void marks_insert(bk_marks *marks, uint32_t index) {
    bk_mark_node *node = mark_at(marks, index);
    const bk_mark_range range = {.start = node->start, .end = node->end};
    BK_ASSERT(range.start <= range.end);
    const bool is_wide = (node->flags & BK_MARK_IS_WIDE) != 0;
    BK_ASSERT((node->flags & ~FLAGS_KEPT) == 0);
    if (is_wide) node->flags |= HAS_WIDE;
    node->end_max = range.end;
    node->shift = 0;
    node->left = NONE;
    node->right = NONE;
    node->parent = NONE;
    uint32_t next = marks->root;
    uint32_t *place = &marks->root;
    while (next != NONE) {
        mark_push(marks, next);
        bk_mark_node *above = mark_at(marks, next);
        if (range.end > above->end_max) above->end_max = range.end;
        if (is_wide) above->flags |= HAS_WIDE;
        node->parent = next;
        const bk_mark_range other = {.start = above->start, .end = above->end};
        place = mark_is_before(range, index, other, next) ? &above->left : &above->right;
        next = *place;
    }
    *place = index;
    const uint32_t rank = mark_rank(index);
    while (node->parent != NONE && mark_rank(node->parent) < rank) mark_rise(marks, index);
    BK_ASSERT(node->end_max >= range.end);
}

static uint32_t marks_shift_above(const bk_marks *marks, uint32_t index) {
    BK_ASSERT(index != NONE);
    uint32_t shift = 0;
    uint32_t parent = mark_at(marks, index)->parent;
    for (uint32_t steps = 0; parent != NONE; steps += 1) {
        BK_ASSERT(steps < marks->count_max);
        shift += mark_at(marks, parent)->shift;
        parent = mark_at(marks, parent)->parent;
    }
    return shift;
}

// Takes a node out, and leaves its places as whole numbers.
static void marks_take_out(bk_marks *marks, uint32_t index) {
    BK_ASSERT(marks->root != NONE);
    bk_mark_node *node = mark_at(marks, index);
    while (node->left != NONE || node->right != NONE) {
        uint32_t next = node->left;
        if (next == NONE) next = node->right;
        const bool has_both = node->left != NONE && node->right != NONE;
        if (has_both && mark_rank(node->right) > mark_rank(next)) next = node->right;
        mark_rise(marks, next);
    }
    const uint32_t shift = marks_shift_above(marks, index);
    node->start += shift;
    node->end += shift;
    node->flags &= ~HAS_WIDE;
    BK_ASSERT(node->start <= node->end);
    uint32_t parent = node->parent;
    mark_link(marks, parent, index, NONE);
    while (parent != NONE) {
        mark_end_update(marks, parent);
        parent = mark_at(marks, parent)->parent;
    }
}

// The ones that start after a place, all at once.
static void marks_shift_after(bk_marks *marks, uint32_t place, uint32_t shift) {
    BK_ASSERT(marks->count <= marks->count_max);
    uint32_t next = marks->root;
    uint32_t last = NONE;
    while (next != NONE) {
        mark_push(marks, next);
        bk_mark_node *node = mark_at(marks, next);
        last = next;
        if (node->start > place) {
            node->start += shift;
            node->end += shift;
            mark_shift(marks, node->right, shift);
            next = node->left;
        } else {
            BK_ASSERT(node->end <= place);
            next = node->right;
        }
    }
    while (last != NONE) {
        mark_end_update(marks, last);
        last = mark_at(marks, last)->parent;
    }
}

// Searching ---------------------------------------------------------------------------------------

bk_marks_walk bk_marks_search(const bk_marks *marks, bk_mark_range range) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(marks->touched == NONE);
    return (bk_marks_walk){.range = range, .node = marks->root, .is_going_down = true};
}

bk_marks_walk bk_marks_search_wide(const bk_marks *marks, bk_mark_range range) {
    bk_marks_walk walk = bk_marks_search(marks, range);
    walk.is_wide = true;
    BK_ASSERT(walk.is_going_down);
    BK_ASSERT(walk.shift == 0);
    return walk;
}

// Whether something below may touch the range.
static bool walk_may_enter(const bk_marks *marks, const bk_marks_walk *walk, uint32_t below) {
    BK_ASSERT(walk->node != NONE);
    if (below == NONE) return false;
    const bk_mark_node *above = mark_at(marks, walk->node);
    BK_ASSERT(above->left == below || above->right == below);
    const bk_mark_node *node = mark_at(marks, below);
    if (walk->is_wide && (node->flags & HAS_WIDE) == 0) return false;
    return node->end_max + above->shift + walk->shift >= walk->range.start;
}

static void walk_enter(const bk_marks *marks, bk_marks_walk *walk, uint32_t below) {
    BK_ASSERT(below != NONE);
    BK_ASSERT(below != walk->node);
    walk->shift += mark_at(marks, walk->node)->shift;
    walk->node = below;
}

// To the next one in order, after the node and all to its left.
static void walk_leave(const bk_marks *marks, bk_marks_walk *walk) {
    const bk_mark_node *node = mark_at(marks, walk->node);
    BK_ASSERT(!walk->is_going_down);
    if (walk_may_enter(marks, walk, node->right)) {
        walk_enter(marks, walk, node->right);
        walk->is_going_down = true;
        return;
    }
    uint32_t below = walk->node;
    uint32_t parent = node->parent;
    while (parent != NONE) {
        const bk_mark_node *above = mark_at(marks, parent);
        walk->shift -= above->shift;
        if (above->left == below) break;
        BK_ASSERT(above->right == below);
        below = parent;
        parent = above->parent;
    }
    walk->node = parent;
}

bool bk_marks_next(const bk_marks *marks, bk_marks_walk *walk, bk_mark_found *found) {
    BK_ASSERT(found != NULL);
    BK_ASSERT(marks->touched == NONE);
    while (walk->node != NONE) {
        const bk_mark_node *node = mark_at(marks, walk->node);
        if (walk->is_going_down && walk_may_enter(marks, walk, node->left)) {
            walk_enter(marks, walk, node->left);
            continue;
        }
        walk->is_going_down = false;
        const bk_mark_range range = {
            .start = node->start + walk->shift, .end = node->end + walk->shift};
        if (range.start > walk->range.end) {
            walk->node = NONE;
            break;
        }
        const bool is_asked = !walk->is_wide || (node->flags & BK_MARK_IS_WIDE) != 0;
        const bool touches = is_asked && range.end >= walk->range.start;
        if (touches) {
            *found = (bk_mark_found){.mark = {.index = walk->node, .age = node->age},
                .range = range,
                .value = node->value};
        }
        walk_leave(marks, walk);
        if (touches) return true;
    }
    return false;
}

// Following the text ------------------------------------------------------------------------------

static uint32_t end_leave(
    const bk_reader *reader, const bk_change *change, uint32_t place, bool is_after, bool all) {
    BK_ASSERT(place >= change->start.of[BK_SUM_BYTES]);
    BK_ASSERT(place <= change->end_old.of[BK_SUM_BYTES]);
    const bk_anchor_move move = {.reader = reader, .change = change, .moves_all = all};
    return bk_anchor_leave(&move, (bk_byte){place}, is_after ? BK_SIDE_AFTER : BK_SIDE_BEFORE);
}

static void mark_leave(
    bk_mark_node *node, const bk_reader *reader, const bk_change *change, bool moves_all) {
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end = change->end_old.of[BK_SUM_BYTES];
    BK_ASSERT(node->start <= end);
    BK_ASSERT(node->end >= start);
    BK_ASSERT((node->flags & ~FLAGS_KEPT) == 0);
    const bool is_covered = node->start >= start && node->end <= end;
    if (is_covered && (node->flags & BK_MARK_COLLAPSES) != 0) {
        node->start = 0;
        node->end = 0;
        node->flags |= START_IS_INSIDE | END_IS_INSIDE;
        return;
    }
    if (node->start >= start) {
        const bool is_after = (node->flags & BK_MARK_START_AFTER) != 0;
        node->start = end_leave(reader, change, node->start, is_after, moves_all);
        node->flags |= START_IS_INSIDE;
    }
    if (node->end <= end) {
        const bool is_after = (node->flags & BK_MARK_END_AFTER) != 0;
        node->end = end_leave(reader, change, node->end, is_after, moves_all);
        node->flags |= END_IS_INSIDE;
    }
}

// The ones that the change touches go out of the tree, in a list.
static void marks_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    bk_marks *marks = context;
    BK_ASSERT(marks->touched == NONE);
    const bk_mark_range range = {
        .start = change->start.of[BK_SUM_BYTES], .end = change->end_old.of[BK_SUM_BYTES]};
    BK_ASSERT(range.start <= range.end);
    uint32_t first = NONE;
    for (uint32_t steps = 0; steps < marks->count; steps += 1) {
        bk_marks_walk walk = bk_marks_search(marks, range);
        bk_mark_found found;
        if (!bk_marks_next(marks, &walk, &found)) break;
        marks_take_out(marks, found.mark.index);
        bk_mark_node *node = mark_at(marks, found.mark.index);
        mark_leave(node, reader, change, moves_all);
        node->parent = first;
        first = found.mark.index;
    }
    marks->touched = first;
}

static void marks_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_marks *marks = context;
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t shift = change->end_new.of[BK_SUM_BYTES] - end_old;
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= end_old);
    if (shift != 0) marks_shift_after(marks, end_old, shift);
    uint32_t next = marks->touched;
    for (uint32_t steps = 0; next != NONE; steps += 1) {
        BK_ASSERT(steps < marks->count);
        bk_mark_node *node = mark_at(marks, next);
        const uint32_t index = next;
        next = node->parent;
        if ((node->flags & START_IS_INSIDE) != 0) {
            node->start = bk_anchor_follow(reader, change, node->start).at;
        }
        if ((node->flags & END_IS_INSIDE) != 0) {
            node->end = bk_anchor_follow(reader, change, node->end).at;
        } else {
            node->end += shift;
        }
        node->flags &= FLAGS_KEPT;
        // An empty one whose start goes after the new text, and its end before.
        if (node->end < node->start) node->end = node->start;
        marks_insert(marks, index);
    }
    marks->touched = NONE;
}

// The object --------------------------------------------------------------------------------------

bk_marks bk_marks_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(count_max <= BK_MARKS_MAX);
    const uint64_t nodes_bytes = (uint64_t)count_max * NODE_BYTES;
    bk_mark_node *nodes = bk_arena_take(arena, nodes_bytes, alignof(bk_mark_node));
    if (!bk_arena_is_measuring(arena)) bk_memory_forbid(nodes, nodes_bytes);
    return (bk_marks){
        .nodes = nodes,
        .count_max = count_max,
        .free_first = NONE,
        .root = NONE,
        .touched = NONE,
    };
}

bk_follower bk_marks_follower(bk_marks *marks) {
    BK_ASSERT(marks != NULL);
    BK_ASSERT(marks->count == 0);
    return (bk_follower){.context = marks, .leave = marks_leave, .follow = marks_follow};
}

bk_result bk_marks_attach(bk_marks *marks, bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(marks->touched == NONE);
    const bk_follower follower = bk_marks_follower(marks);
    return bk_followers_add(document, &follower);
}

void bk_marks_detach(bk_marks *marks, bk_document *document) {
    BK_ASSERT(marks != NULL);
    BK_ASSERT(marks->touched == NONE);
    bk_followers_remove(document, marks);
}

bk_result bk_marks_add(bk_marks *marks, const bk_mark_options *options, bk_mark *added) {
    BK_ASSERT(options->range.start <= options->range.end);
    BK_ASSERT((options->flags & ~FLAGS_KEPT) == 0);
    BK_ASSERT(marks->touched == NONE);
    if (marks->count == marks->count_max) return BK_LIMIT_REACHED;
    uint32_t index = marks->free_first;
    const bool is_new = index == NONE;
    if (is_new) {
        index = marks->count_top;
        marks->count_top += 1;
    }
    bk_mark_node *node = mark_at(marks, index);
    bk_memory_allow(node, NODE_BYTES);
    const uint32_t age = is_new ? 0 : node->age;
    if (!is_new) marks->free_first = node->parent;
    bk_memory_undefined(node, NODE_BYTES);
    BK_ASSERT(age % 2U == 0);
    node->start = options->range.start;
    node->end = options->range.end;
    node->age = age + 1U;
    node->value = options->value;
    node->flags = options->flags;
    marks->count += 1;
    marks_insert(marks, index);
    *added = (bk_mark){.index = index, .age = node->age};
    return BK_OK;
}

void bk_marks_remove(bk_marks *marks, bk_mark mark) {
    BK_ASSERT(marks->touched == NONE);
    BK_ASSERT(marks->count > 0);
    const uint32_t index = mark_index(marks, mark);
    marks_take_out(marks, index);
    mark_at(marks, index)->age += 1;
    mark_make_free(marks, index);
    marks->count -= 1;
}

void bk_marks_change(bk_marks *marks, bk_mark mark, const bk_mark_options *options) {
    BK_ASSERT(options->range.start <= options->range.end);
    BK_ASSERT((options->flags & ~FLAGS_KEPT) == 0);
    BK_ASSERT(marks->touched == NONE);
    const uint32_t index = mark_index(marks, mark);
    marks_take_out(marks, index);
    bk_mark_node *node = mark_at(marks, index);
    node->start = options->range.start;
    node->end = options->range.end;
    node->value = options->value;
    node->flags = options->flags;
    marks_insert(marks, index);
}

void bk_marks_clear(bk_marks *marks) {
    BK_ASSERT(marks->touched == NONE);
    marks->free_first = NONE;
    // The ages stay, so that an old number is still known.
    for (uint32_t index = marks->count_top; index > 0; index -= 1) {
        bk_mark_node *node = mark_at(marks, index - 1U);
        if (node->age % 2U == 1U) node->age += 1;
        mark_make_free(marks, index - 1U);
    }
    marks->root = NONE;
    marks->count = 0;
    BK_ASSERT(marks->free_first == NONE || marks->free_first == 0);
}

bk_mark bk_marks_at(const bk_marks *marks, uint32_t index) {
    BK_ASSERT(index < marks->count_top);
    const bk_mark mark = {.index = index, .age = marks->nodes[index].age};
    BK_ASSERT(bk_marks_is_used(marks, mark));
    return mark;
}

bool bk_marks_is_used(const bk_marks *marks, bk_mark mark) {
    BK_ASSERT(marks != NULL);
    BK_ASSERT(marks->count_top <= marks->count_max);
    if (mark.index >= marks->count_top || mark.age % 2U == 0) return false;
    return marks->nodes[mark.index].age == mark.age;
}

bk_mark_range bk_marks_range(const bk_marks *marks, bk_mark mark) {
    const uint32_t index = mark_index(marks, mark);
    BK_ASSERT(marks->touched == NONE);
    const uint32_t shift = marks_shift_above(marks, index);
    const bk_mark_node *node = mark_at(marks, index);
    return (bk_mark_range){.start = node->start + shift, .end = node->end + shift};
}

uint32_t bk_marks_flags(const bk_marks *marks, bk_mark mark) {
    BK_ASSERT(marks->count > 0);
    BK_ASSERT(marks->touched == NONE);
    return mark_at(marks, mark_index(marks, mark))->flags & BK_MARK_FLAGS;
}

uint32_t bk_marks_value(const bk_marks *marks, bk_mark mark) {
    BK_ASSERT(marks->count > 0);
    return mark_at(marks, mark_index(marks, mark))->value;
}
