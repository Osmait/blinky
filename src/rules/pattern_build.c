#include "rules/pattern_build.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "rules/pattern.h"
#include "rules/pattern_parse.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define OP_NONE UINT32_MAX
// Each level is a sequence, a choice, a group and a repetition.

static uint32_t op_add(bk_pattern_workshop *shop, bk_pattern_op op) {
    BK_ASSERT(op.kind <= BK_OP_END);
    BK_ASSERT(shop->ops_count <= shop->limits.ops_max);
    if (shop->ops_count == shop->limits.ops_max) {
        (void)bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
        return 0;
    }
    shop->ops[shop->ops_count] = op;
    shop->ops_count += 1;
    return shop->ops_count - 1U;
}

// Makes an op go to what comes next.
static void op_land(bk_pattern_workshop *shop, uint32_t index) {
    BK_ASSERT(index < shop->ops_count || shop->error != BK_PATTERN_GOOD);
    BK_ASSERT(shop->ops_count > 0);
    shop->ops[index].to = shop->ops_count;
}

static void ops_land(bk_pattern_workshop *shop, uint32_t list) {
    BK_ASSERT(list == OP_NONE || list < shop->ops_count);
    uint32_t index = list;
    for (uint32_t count = 0; index != OP_NONE && count < shop->ops_count; count += 1) {
        const uint32_t next = shop->ops[index].to;
        op_land(shop, index);
        index = next;
    }
    BK_ASSERT(index == OP_NONE);
}

static void task_push(bk_pattern_workshop *shop, uint16_t node) {
    BK_ASSERT(node < shop->nodes_count);
    BK_ASSERT(shop->tasks_count < BK_PATTERN_TASKS_MAX); // The parser limits how deep it is.
    shop->tasks[shop->tasks_count] = (bk_pattern_task){
        .node = node, .child = shop->nodes[node].inside, .mark = OP_NONE, .jumps = OP_NONE};
    shop->tasks_count += 1;
}

static void task_end(bk_pattern_workshop *shop) {
    BK_ASSERT(shop->tasks_count > 0);
    BK_ASSERT(shop->tasks_count <= BK_PATTERN_TASKS_MAX);
    shop->tasks_count -= 1;
}

// Leaves -----------------------------------------------------------------------------------------

// True if a set is one letter of ASCII, which is the fastest thing to compare.
static bool set_is_byte(const bk_pattern_set *set, uint16_t *byte) {
    BK_ASSERT(byte != NULL);
    BK_ASSERT(set != NULL);
    if (set->ranges_count > 0 || set->takes_marks) return false;
    const uint32_t half = set->ascii[0] != 0 ? 0 : 1;
    const uint64_t bits = set->ascii[half];
    if (bits == 0 || (bits & (bits - 1U)) != 0) return false;
    if (half == 0 && set->ascii[1] != 0) return false;
    *byte = (uint16_t)((half * 64U) + (uint32_t)__builtin_ctzll(bits));
    return true;
}

static void build_set(bk_pattern_workshop *shop, const bk_pattern_node *node) {
    BK_ASSERT(node->kind == BK_NODE_SET);
    BK_ASSERT(node->value < shop->sets_count);
    uint16_t byte = 0;
    const bool is_byte = set_is_byte(&shop->sets[node->value], &byte);
    (void)op_add(shop, (bk_pattern_op){.kind = is_byte ? BK_OP_BYTE : BK_OP_SET,
                           .is_back = node->is_back,
                           .value = is_byte ? byte : node->value});
}

// A set with the letters where a node may start. The ones that are not ASCII are all or none.
static uint16_t first_set_add(bk_pattern_workshop *shop, const bk_pattern_node *node) {
    const uint32_t ranges_count = node->is_first_wide ? 1U : 0U;
    BK_ASSERT(shop->sets_count <= shop->limits.sets_max);
    BK_ASSERT(shop->ranges_count <= shop->limits.ranges_max);
    for (uint32_t index = 0; index < shop->sets_count; index += 1) {
        const bk_pattern_set *set = &shop->sets[index];
        if (set->ascii[0] != node->first[0] || set->ascii[1] != node->first[1]) continue;
        if (set->ranges_count != ranges_count) continue;
        if (ranges_count == 0) return (uint16_t)index;
        const bk_pattern_range *range = &shop->ranges[set->ranges_first];
        if (range->first == 0x80 && range->last == BK_PATTERN_POINT_MAX) return (uint16_t)index;
    }
    if (shop->sets_count == shop->limits.sets_max ||
        shop->ranges_count + ranges_count > shop->limits.ranges_max) {
        (void)bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
        return 0;
    }
    shop->sets[shop->sets_count] = (bk_pattern_set){.ascii = {node->first[0], node->first[1]},
        .ranges_first = shop->ranges_count,
        .ranges_count = (uint16_t)ranges_count};
    if (ranges_count > 0) {
        shop->ranges[shop->ranges_count] = (bk_pattern_range){
            .first = 0x80, .last = BK_PATTERN_POINT_MAX};
    }
    shop->ranges_count += ranges_count;
    shop->sets_count += 1;
    return (uint16_t)(shop->sets_count - 1U);
}

// Nodes with others inside. Each call does one part, and then what is inside has its turn --------

static void build_sequence(bk_pattern_workshop *shop, bk_pattern_task *task) {
    const uint16_t child = task->child;
    BK_ASSERT(shop->nodes[task->node].kind == BK_NODE_SEQUENCE);
    BK_ASSERT(child == BK_NODE_NONE || child < shop->nodes_count);
    if (child == BK_NODE_NONE) {
        task_end(shop);
        return;
    }
    task->child = shop->nodes[child].next;
    task_push(shop, child);
}

static void build_choice(bk_pattern_workshop *shop, bk_pattern_task *task) {
    BK_ASSERT(shop->nodes[task->node].kind == BK_NODE_CHOICE);
    BK_ASSERT(task->turn <= 1);
    if (task->turn > 0) {
        // One has just ended.
        if (task->child == BK_NODE_NONE) {
            ops_land(shop, task->jumps);
            task_end(shop);
            return;
        }
        task->jumps = op_add(shop, (bk_pattern_op){.kind = BK_OP_JUMP, .to = task->jumps});
        if (shop->error != BK_PATTERN_GOOD) return;
        op_land(shop, task->mark);
    }
    const uint16_t child = task->child;
    const bk_pattern_node *choice = &shop->nodes[child];
    if (choice->next != BK_NODE_NONE) {
        // If the next letter cannot start it, there is nothing to go back to.
        const bool is_known = !choice->is_back && !choice->may_be_empty;
        const uint16_t set = is_known ? first_set_add(shop, choice) : 0;
        task->mark = op_add(
            shop, (bk_pattern_op){.kind = is_known ? BK_OP_BRANCH : BK_OP_SPLIT, .value = set});
    }
    task->turn = 1;
    task->child = choice->next;
    task_push(shop, child);
}

static void build_group(bk_pattern_workshop *shop, bk_pattern_task *task) {
    const bk_pattern_node *node = &shop->nodes[task->node];
    BK_ASSERT(node->kind == BK_NODE_GROUP);
    BK_ASSERT(node->value < BK_PATTERN_GROUPS_MAX);
    // Towards the start, the end of the group comes first.
    const bool is_end = node->is_back == (task->turn == 0);
    const uint32_t place = (node->value * 2U) + (is_end ? 1U : 0U);
    (void)op_add(shop, (bk_pattern_op){.kind = BK_OP_SAVE, .value = (uint16_t)place});
    if (task->turn > 0) {
        task_end(shop);
        return;
    }
    task->turn = 1;
    task_push(shop, node->inside);
}

static void build_look(bk_pattern_workshop *shop, bk_pattern_task *task) {
    const bk_pattern_node *node = &shop->nodes[task->node];
    BK_ASSERT(node->kind == BK_NODE_LOOK);
    BK_ASSERT(node->op == BK_OP_LOOK || node->op == BK_OP_LOOK_NOT);
    if (task->turn > 0) {
        (void)op_add(shop, (bk_pattern_op){.kind = BK_OP_LOOK_END});
        op_land(shop, task->mark);
        task_end(shop);
        return;
    }
    BK_ASSERT(node->value == 0 || node->is_back);
    task->mark = op_add(shop, (bk_pattern_op){.kind = node->op, .value = node->value});
    task->turn = 1;
    task_push(shop, node->inside);
}

// The set inside of a repetition, if there is nothing more. `(?:a)` is the same as `a`.
static const bk_pattern_node *repeat_set(
    const bk_pattern_workshop *shop, const bk_pattern_node *node) {
    BK_ASSERT(node->kind == BK_NODE_REPEAT);
    const bk_pattern_node *inside = &shop->nodes[node->inside];
    for (uint32_t depth = 0; depth < BK_PATTERN_DEPTH_MAX; depth += 1) {
        if (inside->kind == BK_NODE_SET) return inside;
        if (inside->kind != BK_NODE_SEQUENCE || inside->inside == BK_NODE_NONE) return NULL;
        inside = &shop->nodes[inside->inside];
        if (inside->next != BK_NODE_NONE) return NULL;
        BK_ASSERT(inside->kind <= BK_NODE_ASSERT);
    }
    return NULL;
}

static void repeat_open_turn(bk_pattern_workshop *shop, bk_pattern_task *task) {
    const bk_pattern_node *node = &shop->nodes[task->node];
    const bool is_empty = shop->nodes[node->inside].may_be_empty;
    BK_ASSERT(task->turn >= node->least);
    BK_ASSERT(node->most > node->least);
    const uint32_t split = op_add(
        shop, (bk_pattern_op){
                  .kind = node->is_lazy ? BK_OP_SPLIT_LATER : BK_OP_SPLIT, .to = task->jumps});
    task->mark = split;
    task->jumps = split;
    if (!is_empty) return;
    if (task->turn == node->least) {
        if (shop->loops == BK_PATTERN_LOOPS_MAX) {
            (void)bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
            return;
        }
        task->loop = (uint16_t)shop->loops;
        shop->loops += 1;
    }
    (void)op_add(shop, (bk_pattern_op){.kind = BK_OP_LOOP_IN, .value = task->loop});
}

// What is inside, so many times as it has to be there, and then as many as it may be.
static void build_repeat(bk_pattern_workshop *shop, bk_pattern_task *task) {
    const bk_pattern_node *node = &shop->nodes[task->node];
    const bool has_limit = node->most != BK_PATTERN_NO_LIMIT;
    BK_ASSERT(node->kind == BK_NODE_REPEAT);
    BK_ASSERT(task->turn <= node->most);
    if (task->child == BK_NODE_NONE) {
        // A turn has just ended.
        const bool is_empty = shop->nodes[node->inside].may_be_empty;
        if (task->turn >= node->least && is_empty) {
            (void)op_add(shop, (bk_pattern_op){.kind = BK_OP_LOOP_OUT, .value = task->loop});
        }
        task->turn += 1;
        // What adds no op the first time never does, so the turns that have to be there are done.
        const bool is_nothing = shop->ops_count == task->ops;
        if (is_nothing && task->turn < node->least) task->turn = node->least;
        task->child = node->inside;
        if (!has_limit && task->turn > node->least) {
            (void)op_add(shop, (bk_pattern_op){.kind = BK_OP_JUMP, .to = task->mark});
            op_land(shop, task->mark);
            task_end(shop);
            return;
        }
    }
    if (has_limit && task->turn == node->most) {
        ops_land(shop, task->jumps);
        task_end(shop);
        return;
    }
    if (task->turn >= node->least) repeat_open_turn(shop, task);
    if (shop->error != BK_PATTERN_GOOD) return;
    task->ops = shop->ops_count;
    if (node->groups_count > 0 && (task->turn > 0 || node->least == 0)) {
        (void)op_add(
            shop, (bk_pattern_op){
                      .kind = BK_OP_CLEAR, .value = node->groups_first, .to = node->groups_count});
    }
    task->child = BK_NODE_NONE;
    task_push(shop, node->inside);
}

static void build_run(
    bk_pattern_workshop *shop, const bk_pattern_node *node, const bk_pattern_node *set) {
    BK_ASSERT(set->kind == BK_NODE_SET);
    BK_ASSERT(node->least <= node->most);
    (void)op_add(shop, (bk_pattern_op){.kind = node->is_lazy ? BK_OP_RUN_LAZY : BK_OP_RUN,
                           .is_back = node->is_back,
                           .value = set->value,
                           .to = ((uint32_t)node->least << 16U) | node->most});
    task_end(shop);
}

static void build_next(bk_pattern_workshop *shop) {
    BK_ASSERT(shop->tasks_count > 0);
    bk_pattern_task *task = &shop->tasks[shop->tasks_count - 1U];
    const bk_pattern_node *node = &shop->nodes[task->node];
    BK_ASSERT(node->kind <= BK_NODE_ASSERT);
    if (node->kind == BK_NODE_SEQUENCE) {
        build_sequence(shop, task);
    } else if (node->kind == BK_NODE_CHOICE) {
        build_choice(shop, task);
    } else if (node->kind == BK_NODE_GROUP) {
        build_group(shop, task);
    } else if (node->kind == BK_NODE_LOOK) {
        build_look(shop, task);
    } else if (node->kind == BK_NODE_REPEAT) {
        const bk_pattern_node *set = repeat_set(shop, node);
        if (set != NULL) {
            build_run(shop, node, set);
        } else {
            build_repeat(shop, task);
        }
    } else {
        if (node->kind == BK_NODE_SET) build_set(shop, node);
        if (node->kind == BK_NODE_ASSERT) {
            (void)op_add(shop, (bk_pattern_op){.kind = node->op, .value = node->value});
        }
        if (node->kind == BK_NODE_REFERENCE) {
            (void)op_add(shop, (bk_pattern_op){.kind = BK_OP_GROUP,
                                   .is_back = node->is_back,
                                   .value = node->value,
                                   .to = node->op});
        }
        task_end(shop);
    }
}

// Whether two sets have no letter in common.
static bool sets_are_apart(
    const bk_pattern_workshop *shop, const bk_pattern_set *left, const bk_pattern_set *right) {
    BK_ASSERT(left->ranges_first + left->ranges_count <= shop->ranges_count);
    BK_ASSERT(right->ranges_first + right->ranges_count <= shop->ranges_count);
    if (((left->ascii[0] & right->ascii[0]) | (left->ascii[1] & right->ascii[1])) != 0)
        return false;
    const bk_pattern_range *one = &shop->ranges[left->ranges_first];
    const bk_pattern_range *other = &shop->ranges[right->ranges_first];
    uint32_t at = 0;
    uint32_t at_other = 0;
    while (at < left->ranges_count && at_other < right->ranges_count) {
        if (one[at].last < other[at_other].first) {
            at += 1;
        } else if (other[at_other].last < one[at].first) {
            at_other += 1;
        } else {
            return false;
        }
    }
    return true;
}

// Whether what comes after a run cannot start with one of its letters. Then giving one back is
// never worth it.
static bool run_is_all(const bk_pattern_workshop *shop, uint32_t index) {
    const bk_pattern_set *set = &shop->sets[shop->ops[index].value];
    BK_ASSERT(index < shop->ops_count);
    for (uint32_t next = index + 1U; next < shop->ops_count; next += 1) {
        const bk_pattern_op *op = &shop->ops[next];
        // Only what is inside of a look goes back, and a look is never next to a run.
        BK_ASSERT(!op->is_back || op->kind >= BK_OP_LOOK);
        if (op->kind == BK_OP_SAVE) continue;
        if (op->kind == BK_OP_TEXT_END) return true;
        // Line by line no set has a line break.
        const bool is_by_lines = (shop->flags & BK_PATTERN_LINE_BY_LINE) != 0;
        if (op->kind == BK_OP_LINE_END) return is_by_lines && op->value == 0;
        if (op->kind == BK_OP_BYTE) {
            return ((set->ascii[op->value >> 6U] >> (op->value & 63U)) & 1U) == 0;
        }
        const bool is_run = op->kind == BK_OP_RUN || op->kind == BK_OP_RUN_ALL;
        if (op->kind != BK_OP_SET && !is_run) return false;
        if (!sets_are_apart(shop, set, &shop->sets[op->value])) return false;
        // A run that may take nothing leaves the letter to what is after it.
        if (!is_run || op->to >> 16U > 0) return true;
    }
    return false;
}

static void runs_judge(bk_pattern_workshop *shop) {
    BK_ASSERT(shop->ops_count > 0);
    BK_ASSERT(shop->ops[shop->ops_count - 1U].kind == BK_OP_END);
    for (uint32_t index = 0; index < shop->ops_count; index += 1) {
        bk_pattern_op *op = &shop->ops[index];
        if (op->kind != BK_OP_RUN || op->is_back) continue;
        if (run_is_all(shop, index)) op->kind = BK_OP_RUN_ALL;
    }
}

bk_pattern_error bk_pattern_compile(bk_pattern_workshop *shop, const uint8_t *source,
    uint32_t source_bytes, uint32_t flags, bk_pattern *made) {
    BK_ASSERT(made != NULL);
    const uint16_t root = bk_pattern_parse(shop, source, source_bytes, flags);
    if (root == BK_NODE_NONE) return shop->error;
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    task_push(shop, root);
    while (shop->tasks_count > 0 && shop->error == BK_PATTERN_GOOD) build_next(shop);
    if (shop->error == BK_PATTERN_GOOD) (void)op_add(shop, (bk_pattern_op){.kind = BK_OP_END});
    if (shop->error != BK_PATTERN_GOOD) return shop->error;
    runs_judge(shop);
    const bk_pattern_node *node = &shop->nodes[root];
    const uint64_t all = node->may_be_empty ? UINT64_MAX : 0;
    const uint64_t wide = node->is_first_wide ? UINT64_MAX : all;
    *made = (bk_pattern){
        .ops = shop->ops,
        .sets = shop->sets,
        .ranges = shop->ranges,
        .first = {node->first[0] | all, node->first[1] | all, 0, wide},
        .ops_count = shop->ops_count,
        .flags = flags,
        .groups = shop->groups,
        .loops = shop->loops,
        .may_be_empty = node->may_be_empty,
        .has_references = shop->has_references,
    };
    return BK_PATTERN_GOOD;
}

bk_pattern bk_pattern_copy(bk_arena *arena, const bk_pattern *pattern) {
    BK_ASSERT(pattern->ops_count > 0);
    uint32_t sets_count = 0;
    uint32_t ranges_count = 0;
    for (uint32_t index = 0; index < pattern->ops_count; index += 1) {
        const bk_pattern_op *op = &pattern->ops[index];
        const bool has_set = op->kind == BK_OP_SET || op->kind == BK_OP_RUN ||
                             op->kind == BK_OP_RUN_ALL || op->kind == BK_OP_RUN_LAZY ||
                             op->kind == BK_OP_BRANCH;
        if (has_set && op->value >= sets_count) sets_count = op->value + 1U;
    }
    for (uint32_t index = 0; index < sets_count; index += 1) {
        const bk_pattern_set *set = &pattern->sets[index];
        const uint32_t end = set->ranges_first + set->ranges_count;
        if (end > ranges_count) ranges_count = end;
    }
    const uint64_t ops_bytes = (uint64_t)sizeof(bk_pattern_op) * pattern->ops_count;
    const uint64_t sets_bytes = (uint64_t)sizeof(bk_pattern_set) * sets_count;
    const uint64_t ranges_bytes = (uint64_t)sizeof(bk_pattern_range) * ranges_count;
    bk_pattern_op *ops = bk_arena_take(arena, ops_bytes, alignof(bk_pattern_op));
    bk_pattern copy = *pattern;
    copy.ops = ops;
    bk_pattern_set *sets = NULL;
    bk_pattern_range *ranges = NULL;
    if (sets_count > 0) sets = bk_arena_take(arena, sets_bytes, alignof(bk_pattern_set));
    if (ranges_count > 0) ranges = bk_arena_take(arena, ranges_bytes, alignof(bk_pattern_range));
    if (bk_arena_is_measuring(arena)) return copy;
    bk_memory_copy(ops, pattern->ops, ops_bytes);
    bk_memory_copy(sets, pattern->sets, sets_bytes);
    bk_memory_copy(ranges, pattern->ranges, ranges_bytes);
    copy.sets = sets;
    copy.ranges = ranges;
    BK_ASSERT(copy.ops[copy.ops_count - 1U].kind == BK_OP_END);
    return copy;
}
