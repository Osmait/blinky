#include "rules/pattern_parse.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/bytes.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "rules/pattern.h"
#include "rules/pattern_set.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REPEAT_MAX 1000U                          // Each turn is written apart.
#define REPEAT_SET_MAX (BK_PATTERN_NO_LIMIT - 1U) // Of one letter, which is only counted.
#define NUMBER_MAX 100000U
#define NO_LIMIT_READ UINT32_MAX // No number that is read is it.
// Each level is a sequence, a choice, a group and a repetition.

bk_pattern_workshop bk_pattern_workshop_create(bk_arena *arena, const bk_pattern_limits *limits) {
    BK_ASSERT(limits->nodes_max > 0);
    BK_ASSERT(limits->nodes_max < BK_NODE_NONE);
    BK_ASSERT(limits->sets_max < UINT16_MAX);
    BK_ASSERT(limits->ops_max > 0);
    bk_pattern_workshop shop = {.limits = *limits};
    shop.nodes = bk_arena_take(
        arena, (uint64_t)sizeof(bk_pattern_node) * limits->nodes_max, alignof(bk_pattern_node));
    shop.ops = bk_arena_take(
        arena, (uint64_t)sizeof(bk_pattern_op) * limits->ops_max, alignof(bk_pattern_op));
    shop.sets = bk_arena_take(
        arena, (uint64_t)sizeof(bk_pattern_set) * limits->sets_max, alignof(bk_pattern_set));
    shop.ranges = bk_arena_take(
        arena, (uint64_t)sizeof(bk_pattern_range) * limits->ranges_max, alignof(bk_pattern_range));
    shop.frames = bk_arena_take(arena, (uint64_t)sizeof(bk_pattern_frame) * BK_PATTERN_DEPTH_MAX,
        alignof(bk_pattern_frame));
    shop.tasks = bk_arena_take(
        arena, (uint64_t)sizeof(bk_pattern_task) * BK_PATTERN_TASKS_MAX, alignof(bk_pattern_task));
    shop.draft = bk_set_draft_create(arena, limits->drafts_max);
    shop.part = bk_set_draft_create(arena, limits->drafts_max);
    shop.other = bk_set_draft_create(arena, limits->drafts_max);
    return shop;
}

uint16_t bk_pattern_fail(bk_pattern_workshop *shop, bk_pattern_error error) {
    BK_ASSERT(error != BK_PATTERN_GOOD);
    BK_ASSERT(shop->at <= shop->source_bytes);
    if (shop->error == BK_PATTERN_GOOD) shop->error = error;
    return BK_NODE_NONE;
}

// Reading the text -------------------------------------------------------------------------------

static bool parse_is_end(const bk_pattern_workshop *shop) {
    BK_ASSERT(shop->at <= shop->source_bytes);
    return shop->at == shop->source_bytes;
}

// A byte from the place of now on, or zero after the end.
static uint8_t parse_look(const bk_pattern_workshop *shop, uint32_t after) {
    BK_ASSERT(shop->at <= shop->source_bytes);
    BK_ASSERT(after < 16);
    return shop->source_bytes - shop->at > after ? shop->source[shop->at + after] : 0;
}

// Goes over some letters if they come now.
static bool parse_skip(bk_pattern_workshop *shop, const char *letters) {
    BK_ASSERT(letters[0] != '\0');
    uint32_t size = 0;
    for (; letters[size] != '\0'; size += 1) {
        if (parse_look(shop, size) != (uint8_t)letters[size]) return false;
    }
    shop->at += size;
    BK_ASSERT(shop->at <= shop->source_bytes);
    return true;
}

static uint32_t parse_letter(bk_pattern_workshop *shop) {
    BK_ASSERT(!parse_is_end(shop));
    const uint8_t *letter = &shop->source[shop->at];
    const uint32_t rest_bytes = shop->source_bytes - shop->at;
    const uint32_t size = bk_utf8_letter_bytes(letter, rest_bytes);
    BK_ASSERT(size > 0);
    shop->at += size;
    return bk_utf8_point(letter);
}

// So many digits. If there are less, nothing moves.
static bool parse_hex(bk_pattern_workshop *shop, uint32_t count, uint32_t *value) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= 4);
    uint32_t sum = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t digit = bk_byte_hex(parse_look(shop, index));
        if (digit == BK_BYTE_NOT_HEX) return false;
        sum = (sum << 4U) | digit;
    }
    shop->at += count;
    *value = sum;
    return true;
}

static bool parse_number(bk_pattern_workshop *shop, uint32_t *value) {
    uint32_t sum = 0;
    const uint32_t start = shop->at;
    while (parse_look(shop, 0) >= '0' && parse_look(shop, 0) <= '9') {
        sum = (sum * 10U) + parse_look(shop, 0) - '0';
        if (sum > NUMBER_MAX) sum = NUMBER_MAX;
        shop->at += 1;
    }
    BK_ASSERT(sum <= NUMBER_MAX);
    BK_ASSERT(shop->at >= start);
    if (shop->at == start) return false;
    *value = sum;
    return true;
}

// Up to a `>` or a `}`, which it goes over. An empty name is wrong.
static bk_pattern_name parse_name(bk_pattern_workshop *shop, char end) {
    bk_pattern_name name = {.start = shop->at};
    BK_ASSERT(end == '>' || end == '}');
    while (!parse_is_end(shop) && parse_look(shop, 0) != (uint8_t)end) shop->at += 1;
    name.size = shop->at - name.start;
    if (parse_is_end(shop) || name.size == 0) {
        (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return name;
    }
    shop->at += 1;
    BK_ASSERT(shop->at <= shop->source_bytes);
    return name;
}

static bool names_are_equal(
    const bk_pattern_workshop *shop, const bk_pattern_name *one, const bk_pattern_name *other) {
    BK_ASSERT(one->start + one->size <= shop->source_bytes);
    BK_ASSERT(other->start + other->size <= shop->source_bytes);
    return one->size == other->size &&
           bk_memory_is_equal(&shop->source[one->start], &shop->source[other->start], one->size);
}

// The parenthesis at `at`, if it is a group.
static void group_found(bk_pattern_workshop *shop) {
    BK_ASSERT(parse_look(shop, 0) == '(');
    BK_ASSERT(shop->groups_total > 0);
    const uint8_t third = parse_look(shop, 3);
    const bool is_special = parse_look(shop, 1) == '?';
    const bool is_named = is_special && parse_look(shop, 2) == '<' && third != '=' && third != '!';
    if (is_special && !is_named) return;
    if (shop->groups_total < BK_PATTERN_GROUPS_MAX) {
        bk_pattern_name name = {.start = is_named ? shop->at + 3U : 0};
        while (is_named && name.start + name.size < shop->source_bytes &&
               shop->source[name.start + name.size] != '>') {
            name.size += 1;
        }
        shop->names[shop->groups_total] = name;
    }
    shop->groups_total += 1;
    shop->has_names = shop->has_names || is_named;
}

// Counts the groups in all of it and keeps their names, because a reference may come before its
// group. What is wrong in them is said later.
static void groups_find(bk_pattern_workshop *shop) {
    bool is_class = false;
    shop->groups_total = 1;
    shop->has_names = false;
    BK_ASSERT(shop->source != NULL || shop->source_bytes == 0);
    for (shop->at = 0; !parse_is_end(shop); shop->at += 1) {
        const uint8_t byte = parse_look(shop, 0);
        if (byte == '\\' && shop->source_bytes - shop->at > 1) shop->at += 1;
        if (byte == '[') is_class = true;
        if (byte == ']') is_class = false;
        if (byte == '(' && !is_class) group_found(shop);
    }
    shop->at = 0;
    BK_ASSERT(shop->groups_total >= 1);
}

// Nodes ------------------------------------------------------------------------------------------

static uint16_t node_add(bk_pattern_workshop *shop, const bk_pattern_node *node) {
    BK_ASSERT(shop->nodes_count <= shop->limits.nodes_max);
    if (shop->nodes_count == shop->limits.nodes_max) {
        return bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
    }
    const uint32_t index = shop->nodes_count;
    shop->nodes[index] = *node;
    shop->nodes[index].next = BK_NODE_NONE;
    shop->nodes_count += 1;
    BK_ASSERT(index < BK_NODE_NONE);
    return (uint16_t)index;
}

// The set that is in the draft, or the same one if it was already made.
static uint16_t set_add(bk_pattern_workshop *shop, bool takes_marks) {
    bk_set_draft *draft = &shop->draft;
    bk_set_draft_sort(draft);
    if (draft->is_full || draft->count > shop->limits.ranges_max - shop->ranges_count) {
        (void)bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
        return 0;
    }
    bk_pattern_set set = {.ranges_first = shop->ranges_count, .takes_marks = takes_marks};
    bk_pattern_range *ranges = &shop->ranges[set.ranges_first];
    for (uint32_t index = 0; index < draft->count; index += 1) {
        bk_pattern_range range = draft->ranges[index];
        for (; range.first <= range.last && range.first < 0x80; range.first += 1) {
            set.ascii[range.first >> 6U] |= UINT64_C(1) << (range.first & 63U);
        }
        if (range.first > range.last) continue;
        BK_ASSERT(set.ranges_count < UINT16_MAX);
        ranges[set.ranges_count] = range;
        set.ranges_count += 1;
    }
    // Without the line break.
    if ((shop->flags & BK_PATTERN_LINE_BY_LINE) != 0) set.ascii[0] &= ~(UINT64_C(1) << 10U);
    const uint64_t ranges_bytes = (uint64_t)sizeof(bk_pattern_range) * set.ranges_count;
    for (uint32_t index = 0; index < shop->sets_count; index += 1) {
        const bk_pattern_set *old = &shop->sets[index];
        if (old->ranges_count != set.ranges_count || old->ascii[0] != set.ascii[0]) continue;
        if (old->ascii[1] != set.ascii[1] || old->takes_marks != takes_marks) continue;
        if (bk_memory_is_equal(&shop->ranges[old->ranges_first], ranges, ranges_bytes)) {
            return (uint16_t)index;
        }
    }
    if (shop->sets_count == shop->limits.sets_max) {
        (void)bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
        return 0;
    }
    shop->sets[shop->sets_count] = set;
    shop->sets_count += 1;
    shop->ranges_count += set.ranges_count;
    BK_ASSERT(shop->ranges_count <= shop->limits.ranges_max);
    BK_ASSERT(shop->sets_count <= UINT16_MAX);
    return (uint16_t)(shop->sets_count - 1U);
}

// `is_letter` if the pattern has only a letter there, and not a class.
static uint16_t node_add_set(bk_pattern_workshop *shop, bool is_negated, bool is_letter) {
    bk_set_draft *draft = &shop->draft;
    if ((shop->flags & BK_PATTERN_IGNORES_CASE) != 0) {
        bk_set_draft_add_cases(draft, (shop->flags & BK_PATTERN_UNICODE) != 0);
    }
    if (is_negated) {
        bk_set_draft_clear(&shop->other);
        bk_set_draft_join(&shop->other, draft, true);
        const bk_set_draft negated = shop->other;
        shop->other = *draft;
        *draft = negated;
    }
    const bool is_whole = (shop->flags & BK_PATTERN_WHOLE_LETTERS) != 0;
    const uint16_t set = set_add(shop, is_whole && !is_letter);
    if (shop->error != BK_PATTERN_GOOD) return BK_NODE_NONE;
    BK_ASSERT(set < shop->sets_count);
    const bk_pattern_set *made = &shop->sets[set];
    BK_ASSERT(made->ranges_first + made->ranges_count <= shop->ranges_count);
    const bk_pattern_node node = {
        .kind = BK_NODE_SET,
        .inside = BK_NODE_NONE,
        .value = set,
        .is_first_wide = made->ranges_count > 0,
        .first = {made->ascii[0], made->ascii[1]},
    };
    return node_add(shop, &node);
}

static void node_join_first(bk_pattern_node *node, const bk_pattern_node *other) {
    BK_ASSERT(node != other);
    BK_ASSERT(node->kind <= BK_NODE_ASSERT);
    node->first[0] |= other->first[0];
    node->first[1] |= other->first[1];
    node->is_first_wide = node->is_first_wide || other->is_first_wide;
}

// Something that is open: a parenthesis, or the whole pattern.
static bk_pattern_frame *frame_top(const bk_pattern_workshop *shop) {
    BK_ASSERT(shop->frames_count > 0);
    BK_ASSERT(shop->frames_count <= BK_PATTERN_DEPTH_MAX);
    return &shop->frames[shop->frames_count - 1U];
}

static uint16_t node_add_sequence(bk_pattern_workshop *shop, uint16_t items_first) {
    bk_pattern_node node = {.kind = BK_NODE_SEQUENCE,
        .is_back = frame_top(shop)->is_back,
        .inside = items_first,
        .may_be_empty = true};
    BK_ASSERT(items_first == BK_NODE_NONE || items_first < shop->nodes_count);
    for (uint16_t item = items_first; item != BK_NODE_NONE; item = shop->nodes[item].next) {
        // Towards the start, the first one of the list is the one that is read first too.
        node_join_first(&node, &shop->nodes[item]);
        if (shop->nodes[item].may_be_empty) continue;
        node.may_be_empty = false;
        break;
    }
    BK_ASSERT(node.kind == BK_NODE_SEQUENCE);
    return node_add(shop, &node);
}

// What a frame had inside, as one node.
static uint16_t node_add_choice(bk_pattern_workshop *shop, bk_pattern_frame *frame) {
    const uint16_t last = node_add_sequence(shop, frame->items_first);
    if (last == BK_NODE_NONE || frame->choices_first == BK_NODE_NONE) return last;
    BK_ASSERT(frame->choices_last < shop->nodes_count);
    shop->nodes[frame->choices_last].next = last;
    bk_pattern_node node = {.kind = BK_NODE_CHOICE, .inside = frame->choices_first};
    for (uint16_t choice = node.inside; choice != BK_NODE_NONE; choice = shop->nodes[choice].next) {
        BK_ASSERT(shop->nodes[choice].kind == BK_NODE_SEQUENCE);
        node_join_first(&node, &shop->nodes[choice]);
        node.may_be_empty = node.may_be_empty || shop->nodes[choice].may_be_empty;
    }
    return node_add(shop, &node);
}

// Frames -----------------------------------------------------------------------------------------

static void frame_open(bk_pattern_workshop *shop, bk_pattern_frame frame) {
    BK_ASSERT(shop->frames_count <= BK_PATTERN_DEPTH_MAX);
    BK_ASSERT(frame.kind <= BK_NODE_ASSERT);
    if (shop->frames_count == BK_PATTERN_DEPTH_MAX) {
        (void)bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
        return;
    }
    frame.items_first = BK_NODE_NONE;
    frame.items_last = BK_NODE_NONE;
    frame.choices_first = BK_NODE_NONE;
    frame.choices_last = BK_NODE_NONE;
    frame.flags = shop->flags;
    shop->frames[shop->frames_count] = frame;
    shop->frames_count += 1;
}

static void frame_add_item(bk_pattern_workshop *shop, uint16_t item) {
    if (item == BK_NODE_NONE) return; // There was an error.
    bk_pattern_frame *frame = frame_top(shop);
    BK_ASSERT(shop->nodes[item].next == BK_NODE_NONE);
    BK_ASSERT(item < shop->nodes_count);
    if (frame->items_first == BK_NODE_NONE) {
        frame->items_first = item;
        frame->items_last = item;
    } else if (frame->is_back) {
        // What is at the end is read first.
        shop->nodes[item].next = frame->items_first;
        frame->items_first = item;
    } else {
        shop->nodes[frame->items_last].next = item;
        frame->items_last = item;
    }
}

static void frame_next_choice(bk_pattern_workshop *shop) {
    bk_pattern_frame *frame = frame_top(shop);
    const uint16_t sequence = node_add_sequence(shop, frame->items_first);
    if (sequence == BK_NODE_NONE) return;
    if (frame->choices_first == BK_NODE_NONE) {
        frame->choices_first = sequence;
    } else {
        shop->nodes[frame->choices_last].next = sequence;
    }
    frame->choices_last = sequence;
    frame->items_first = BK_NODE_NONE;
    frame->items_last = BK_NODE_NONE;
    BK_ASSERT(frame->choices_first != BK_NODE_NONE);
    BK_ASSERT(shop->nodes[sequence].next == BK_NODE_NONE);
}

// Closes the last parenthesis, and answers its node.
static uint16_t frame_close(bk_pattern_workshop *shop, uint16_t *groups_before) {
    bk_pattern_frame *frame = frame_top(shop);
    const uint16_t inside = node_add_choice(shop, frame);
    *groups_before = frame->groups_before;
    shop->flags = frame->flags;
    shop->frames_count -= 1;
    if (inside == BK_NODE_NONE || frame->kind == BK_NODE_SEQUENCE) return inside;
    BK_ASSERT(frame->kind == BK_NODE_GROUP || frame->kind == BK_NODE_LOOK);
    bk_pattern_node node = {
        .kind = frame->kind,
        .op = frame->op,
        .is_back = frame->is_back,
        .inside = inside,
        .value = frame->group,
        .may_be_empty = true,
    };
    if (frame->kind == BK_NODE_GROUP) {
        node.may_be_empty = shop->nodes[inside].may_be_empty;
        node_join_first(&node, &shop->nodes[inside]);
    }
    BK_ASSERT(shop->nodes[inside].next == BK_NODE_NONE);
    return node_add(shop, &node);
}

// The name of a group, as `(?<name>`. `names` has it already.
static void parse_group_name(bk_pattern_workshop *shop) {
    const bk_pattern_name name = parse_name(shop, '>');
    if (shop->error != BK_PATTERN_GOOD) return;
    BK_ASSERT(name.size > 0);
    BK_ASSERT(names_are_equal(shop, &name, &shop->names[shop->groups]));
    for (uint32_t index = 0; index < name.size; index += 1) {
        const uint8_t byte = shop->source[name.start + index];
        const bool is_number = byte >= '0' && byte <= '9';
        const bool is_letter = bk_byte_is_word(byte) || byte == '$' || byte >= 0x80;
        // JavaScript also lets a letter be written as `\u0061`.
        if (byte == '\\') (void)bk_pattern_fail(shop, BK_PATTERN_UNKNOWN);
        if (!is_letter || (is_number && index == 0)) (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
    }
    // It may be there twice, if it is in two options of a choice.
    for (uint32_t group = 1; group < shop->groups; group += 1) {
        if (!names_are_equal(shop, &name, &shop->names[group])) continue;
        (void)bk_pattern_fail(shop, BK_PATTERN_UNKNOWN);
    }
}

// A parenthesis with other flags inside, as `(?i:` or `(?i-s:`.
static void parse_modifiers(bk_pattern_workshop *shop) {
    static const char letters[] = "ims";
    static const uint32_t flags[] = {BK_PATTERN_IGNORES_CASE, BK_PATTERN_LINES, BK_PATTERN_DOT_ALL};
    const bool has_mark = parse_skip(shop, "?");
    BK_ASSERT(has_mark);
    bool is_off = false;
    uint32_t changed[2] = {0, 0}; // The ones that it puts, and the ones that it takes away.
    while (!parse_skip(shop, ":")) {
        const uint8_t byte = parse_look(shop, 0);
        uint32_t flag = 0;
        for (uint32_t index = 0; index + 1U < sizeof(letters); index += 1) {
            if (byte == (uint8_t)letters[index]) flag = flags[index];
        }
        const bool is_dash = byte == '-' && !is_off;
        const bool is_again = ((changed[0] | changed[1]) & flag) != 0;
        if ((flag == 0 && !is_dash) || is_again) {
            (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
            return;
        }
        changed[is_off ? 1 : 0] |= flag;
        is_off = is_off || is_dash;
        shop->at += 1;
    }
    if ((changed[0] | changed[1]) == 0) {
        (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return;
    }
    frame_open(shop, (bk_pattern_frame){.kind = BK_NODE_SEQUENCE,
                         .is_back = frame_top(shop)->is_back,
                         .groups_before = (uint16_t)shop->groups});
    // The frame gives the other ones back when it closes.
    shop->flags = (shop->flags | changed[0]) & ~changed[1];
}

// `(?<3=` and `(?<3!`, and also without a number. In JavaScript no name starts with a digit.
static bool parse_look_limit(bk_pattern_workshop *shop, bk_pattern_frame *frame) {
    const uint32_t start = shop->at;
    uint32_t limit = 0;
    BK_ASSERT(frame->group == 0);
    if ((shop->flags & BK_PATTERN_LOOK_LIMITS) == 0 || !parse_skip(shop, "?<")) return false;
    const bool is_number = parse_number(shop, &limit);
    const bool is_not = parse_look(shop, 0) == '!';
    if (!is_not && parse_look(shop, 0) != '=') {
        BK_ASSERT(shop->error == BK_PATTERN_GOOD);
        shop->at = start; // It is the name of a group.
        if (is_number) (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return is_number;
    }
    shop->at += 1;
    frame->kind = BK_NODE_LOOK;
    frame->op = is_not ? BK_OP_LOOK_NOT : BK_OP_LOOK;
    frame->is_back = true;
    const bool is_near = limit > 0 && limit < BK_PATTERN_LOOK_FAR;
    frame->group = is_near ? (uint16_t)limit : BK_PATTERN_LOOK_FAR;
    frame_open(shop, *frame);
    return true;
}

static void parse_open(bk_pattern_workshop *shop) {
    static const struct {
        char letters[4];
        uint8_t op;
        bool is_back;
    } looks[] = {{"?=", BK_OP_LOOK, false}, {"?!", BK_OP_LOOK_NOT, false},
        {"?<=", BK_OP_LOOK, true}, {"?<!", BK_OP_LOOK_NOT, true}};
    bk_pattern_frame frame = {.is_back = frame_top(shop)->is_back};
    BK_ASSERT(shop->groups <= BK_PATTERN_GROUPS_MAX);
    BK_ASSERT(shop->groups > 0);
    frame.groups_before = (uint16_t)shop->groups;
    if (parse_look_limit(shop, &frame)) return;
    for (uint32_t index = 0; index < sizeof(looks) / sizeof(looks[0]); index += 1) {
        if (!parse_skip(shop, looks[index].letters)) continue;
        frame.kind = BK_NODE_LOOK;
        frame.op = looks[index].op;
        frame.is_back = looks[index].is_back;
        frame_open(shop, frame);
        return;
    }
    if (parse_skip(shop, "?:")) {
        frame.kind = BK_NODE_SEQUENCE;
        frame_open(shop, frame);
        return;
    }
    if (parse_look(shop, 0) == '?' && parse_look(shop, 1) != '<') {
        parse_modifiers(shop);
        return;
    }
    if (shop->groups == BK_PATTERN_GROUPS_MAX) {
        (void)bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
        return;
    }
    if (parse_skip(shop, "?<")) parse_group_name(shop);
    frame.kind = BK_NODE_GROUP;
    frame.group = (uint16_t)shop->groups;
    shop->groups += 1;
    BK_ASSERT(shop->groups <= BK_PATTERN_GROUPS_MAX);
    frame_open(shop, frame);
}

// Letters ----------------------------------------------------------------------------------------

// `\uD83D\uDE00` is one letter, and so is `\u{1F600}` with the flag `u`.
static bool parse_unicode(bk_pattern_workshop *shop, uint32_t *letter) {
    BK_ASSERT(letter != NULL);
    if ((shop->flags & BK_PATTERN_UNICODE) != 0 && parse_skip(shop, "{")) {
        uint32_t value = 0;
        uint32_t digits = 0;
        for (; bk_byte_hex(parse_look(shop, 0)) != BK_BYTE_NOT_HEX; digits += 1) {
            value = (value << 4U) | bk_byte_hex(parse_look(shop, 0));
            shop->at += 1;
            if (value > BK_PATTERN_POINT_MAX) break;
        }
        if (digits == 0 || value > BK_PATTERN_POINT_MAX || !parse_skip(shop, "}")) return false;
        *letter = value;
        return true;
    }
    uint32_t high = 0;
    if (!parse_hex(shop, 4, &high)) return (shop->flags & BK_PATTERN_UNICODE) == 0;
    *letter = high;
    if (high < 0xD800 || high > 0xDBFF) return true;
    const uint32_t before = shop->at;
    uint32_t low = 0;
    if (parse_skip(shop, "\\u") && parse_hex(shop, 4, &low) && low >= 0xDC00 && low <= 0xDFFF) {
        *letter = 0x10000U + ((high - 0xD800U) << 10U) + (low - 0xDC00U);
        BK_ASSERT(*letter <= BK_PATTERN_POINT_MAX);
        return true;
    }
    shop->at = before;
    return true;
}

static void draft_add_property(bk_pattern_workshop *shop, bool is_negated) {
    if (!parse_skip(shop, "{")) {
        (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return;
    }
    const bk_pattern_name name = parse_name(shop, '}');
    if (shop->error != BK_PATTERN_GOOD) return;
    BK_ASSERT(name.size > 0);
    BK_ASSERT(name.start + name.size < shop->source_bytes);
    bk_set_draft_clear(&shop->part);
    if (!bk_set_draft_add_property(&shop->part, &shop->source[name.start], name.size)) {
        (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return;
    }
    bk_set_draft_join(&shop->draft, &shop->part, is_negated);
}

// `\101` is `A`, and `\8` is `8`. With the flag `u` there is only `\0`.
static bool parse_octal(bk_pattern_workshop *shop, uint32_t *letter) {
    const uint32_t digit = *letter - '0';
    BK_ASSERT(digit <= 9);
    BK_ASSERT(shop->at > 0);
    if ((shop->flags & BK_PATTERN_UNICODE) != 0) {
        *letter = 0;
        return digit == 0 && (parse_look(shop, 0) < '0' || parse_look(shop, 0) > '9');
    }
    if (digit >= 8) return true;
    *letter = digit;
    for (uint32_t count = 1; count < 3; count += 1) {
        const uint8_t next = parse_look(shop, 0);
        if (next < '0' || next > '7' || *letter >= 32U) return true;
        *letter = (*letter * 8U) + (next - '0');
        shop->at += 1;
    }
    return true;
}

// With the flag `u`, no other letter may have a backslash before it without a reason.
static bool letter_is_syntax(uint32_t letter) {
    static const char letters[] = "^$\\.*+?()[]{}|/";
    BK_ASSERT(letter <= BK_PATTERN_POINT_MAX);
    BK_ASSERT(sizeof(letters) == 16);
    for (uint32_t index = 0; index + 1U < sizeof(letters); index += 1) {
        if (letter == (uint8_t)letters[index]) return true;
    }
    return false;
}

// What follows a backslash, when it is one letter. The others are already gone.
static bool parse_escape_letter(bk_pattern_workshop *shop, bool is_class, uint32_t *letter) {
    static const char names[] = "nrtvf";
    static const char values[] = "\n\r\t\v\f";
    const uint32_t name = *letter;
    BK_ASSERT(sizeof(names) == sizeof(values));
    BK_ASSERT(name <= BK_PATTERN_POINT_MAX);
    for (uint32_t index = 0; index + 1U < sizeof(names); index += 1) {
        if (name != (uint32_t)names[index]) continue;
        *letter = (uint32_t)values[index];
        return true;
    }
    if (name == 'b' && is_class) {
        *letter = '\b';
    } else if (name >= '0' && name <= '9') {
        return parse_octal(shop, letter);
    } else if (name == 'x') {
        return parse_hex(shop, 2, letter) || (shop->flags & BK_PATTERN_UNICODE) == 0;
    } else if (name == 'u') {
        return parse_unicode(shop, letter);
    } else if (name == 'c') {
        const uint32_t control = parse_look(shop, 0) | 0x20U;
        const bool is_letter = control >= 'a' && control <= 'z';
        // In a class it may also be a number or `_`, if there is no `u`.
        const bool is_other = is_class && (shop->flags & BK_PATTERN_UNICODE) == 0 &&
                              bk_byte_is_word(parse_look(shop, 0));
        if (!is_letter && !is_other) {
            // The backslash is a letter, and the `c` comes later.
            if ((shop->flags & BK_PATTERN_UNICODE) != 0) return false;
            shop->at -= 1;
            *letter = '\\';
            return true;
        }
        *letter = parse_look(shop, 0) & 0x1FU;
        shop->at += 1;
    } else if ((shop->flags & BK_PATTERN_UNICODE) != 0) {
        return letter_is_syntax(name) || (name == '-' && is_class);
    }
    return true;
}

// What follows a backslash. False if it was many letters, which are already in the draft, or an
// error.
static bool parse_escape(bk_pattern_workshop *shop, bool is_class, uint32_t *letter) {
    if (parse_is_end(shop)) {
        (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return false;
    }
    *letter = parse_letter(shop);
    const uint32_t small = *letter | 0x20U;
    BK_ASSERT(shop->at > 0);
    if (small == 'd' || small == 'w' || small == 's') {
        bk_set_draft_clear(&shop->part);
        bk_set_draft_add_class(&shop->part, small);
        // `ſ` and the Kelvin sign are the same as letters of a word, so `\W` does not have them.
        const uint32_t folds = BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE;
        if (small == 'w' && (shop->flags & folds) == folds) {
            bk_set_draft_add_cases(&shop->part, true);
        }
        bk_set_draft_join(&shop->draft, &shop->part, *letter != small);
        return false;
    }
    if (small == 'p' && (shop->flags & BK_PATTERN_UNICODE) != 0) {
        draft_add_property(shop, *letter != small);
        return false;
    }
    if (!parse_escape_letter(shop, is_class, letter)) {
        (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return false;
    }
    BK_ASSERT(*letter <= BK_PATTERN_POINT_MAX);
    return true;
}

// One part of a class: a letter, or a backslash with what it means.
static bool parse_class_letter(bk_pattern_workshop *shop, uint32_t *letter) {
    if (parse_is_end(shop)) {
        (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
        return false;
    }
    if (parse_skip(shop, "\\")) return parse_escape(shop, true, letter);
    *letter = parse_letter(shop);
    BK_ASSERT(shop->at > 0);
    BK_ASSERT(*letter <= BK_PATTERN_POINT_MAX);
    return true;
}

static uint16_t parse_class(bk_pattern_workshop *shop) {
    bk_set_draft *draft = &shop->draft;
    bk_set_draft_clear(draft);
    const bool is_negated = parse_skip(shop, "^");
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    while (!parse_skip(shop, "]")) {
        uint32_t first = 0;
        const bool is_letter = parse_class_letter(shop, &first);
        if (shop->error != BK_PATTERN_GOOD) return BK_NODE_NONE;
        const uint8_t after = parse_look(shop, 1);
        if (parse_look(shop, 0) != '-' || after == ']' || after == 0) {
            if (is_letter) bk_set_draft_add(draft, first, first);
            continue;
        }
        shop->at += 1;
        uint32_t last = 0;
        const bool is_last_letter = parse_class_letter(shop, &last);
        if (shop->error != BK_PATTERN_GOOD) return BK_NODE_NONE;
        if (is_letter && is_last_letter) {
            if (first > last) return bk_pattern_fail(shop, BK_PATTERN_WRONG);
            bk_set_draft_add(draft, first, last);
            continue;
        }
        // `\w-x` is three things apart.
        if ((shop->flags & BK_PATTERN_UNICODE) != 0) {
            return bk_pattern_fail(shop, BK_PATTERN_WRONG);
        }
        if (is_letter) bk_set_draft_add(draft, first, first);
        if (is_last_letter) bk_set_draft_add(draft, last, last);
        bk_set_draft_add(draft, '-', '-');
    }
    BK_ASSERT(draft->count <= draft->count_max);
    return node_add_set(shop, is_negated, false);
}

static uint16_t parse_dot(bk_pattern_workshop *shop) {
    bk_set_draft *draft = &shop->draft;
    bk_set_draft_clear(draft);
    BK_ASSERT(draft->count == 0);
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    if ((shop->flags & BK_PATTERN_DOT_ALL) != 0) {
        bk_set_draft_add(draft, 0, BK_PATTERN_POINT_MAX);
        return node_add_set(shop, false, false);
    }
    bk_set_draft_add(draft, '\n', '\n');
    bk_set_draft_add(draft, '\r', '\r');
    bk_set_draft_add(draft, 0x2028, 0x2029);
    return node_add_set(shop, true, false);
}

// Atoms ------------------------------------------------------------------------------------------

static uint16_t node_add_reference(bk_pattern_workshop *shop, uint32_t group) {
    BK_ASSERT(group > 0);
    if (group >= BK_PATTERN_GROUPS_MAX) return bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
    shop->has_references = true;
    const bk_pattern_node node = {
        .kind = BK_NODE_REFERENCE,
        .is_back = frame_top(shop)->is_back,
        .inside = BK_NODE_NONE,
        .op = (shop->flags & BK_PATTERN_IGNORES_CASE) != 0,
        .value = (uint16_t)group,
        .may_be_empty = true,
        .is_first_wide = true,
        .first = {UINT64_MAX, UINT64_MAX},
    };
    BK_ASSERT(node.value == group);
    return node_add(shop, &node);
}

// After `\k`.
static uint16_t parse_reference_by_name(bk_pattern_workshop *shop) {
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    if (!parse_skip(shop, "<")) return bk_pattern_fail(shop, BK_PATTERN_WRONG);
    const bk_pattern_name name = parse_name(shop, '>');
    if (shop->error != BK_PATTERN_GOOD) return BK_NODE_NONE;
    BK_ASSERT(name.size > 0);
    BK_ASSERT(shop->groups <= shop->groups_total);
    for (uint32_t group = 1; group < shop->groups_total; group += 1) {
        if (group == BK_PATTERN_GROUPS_MAX) return bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
        if (names_are_equal(shop, &name, &shop->names[group])) {
            return node_add_reference(shop, group);
        }
    }
    return bk_pattern_fail(shop, BK_PATTERN_WRONG);
}

static uint16_t node_add_assert(bk_pattern_workshop *shop, bk_pattern_kind op, bool is_wide) {
    BK_ASSERT(op >= BK_OP_TEXT_START);
    BK_ASSERT(op <= BK_OP_WORD_END);
    const bk_pattern_node node = {.kind = BK_NODE_ASSERT,
        .op = (uint8_t)op,
        .inside = BK_NODE_NONE,
        .value = is_wide ? 1U : 0U,
        .may_be_empty = true};
    return node_add(shop, &node);
}

// Something that starts with a backslash and is not in a class.
static uint16_t parse_backslash(bk_pattern_workshop *shop, bool *may_repeat) {
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    const bool is_not = parse_skip(shop, "B");
    if (is_not || parse_skip(shop, "b")) {
        *may_repeat = false;
        // `ſ` and the Kelvin sign are letters of a word if `s` and `k` have no case.
        const uint32_t folds = BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE;
        const bool is_wide = (shop->flags & folds) == folds;
        return node_add_assert(shop, is_not ? BK_OP_NOT_EDGE : BK_OP_EDGE, is_wide);
    }
    const bool is_start = parse_look(shop, 0) == '<';
    if ((shop->flags & BK_PATTERN_WORDS) != 0 && (is_start || parse_look(shop, 0) == '>')) {
        shop->at += 1;
        *may_repeat = false;
        return node_add_assert(shop, is_start ? BK_OP_WORD_START : BK_OP_WORD_END, false);
    }
    if (parse_look(shop, 0) >= '1' && parse_look(shop, 0) <= '9') {
        const uint32_t before = shop->at;
        uint32_t group = 0;
        const bool is_number = parse_number(shop, &group);
        BK_ASSERT(is_number);
        if (group < shop->groups_total) return node_add_reference(shop, group);
        shop->at = before; // Without so many groups it is a letter.
    }
    const bool may_name = shop->has_names || (shop->flags & BK_PATTERN_UNICODE) != 0;
    if (may_name && parse_skip(shop, "k")) return parse_reference_by_name(shop);
    uint32_t letter = 0;
    bk_set_draft_clear(&shop->draft);
    const bool is_letter = parse_escape(shop, false, &letter);
    if (is_letter) bk_set_draft_add(&shop->draft, letter, letter);
    if (shop->error != BK_PATTERN_GOOD) return BK_NODE_NONE;
    return node_add_set(shop, false, is_letter);
}

static uint16_t parse_atom(bk_pattern_workshop *shop, bool *may_repeat) {
    BK_ASSERT(!parse_is_end(shop));
    *may_repeat = true;
    if (parse_skip(shop, "[")) return parse_class(shop);
    if (parse_skip(shop, ".")) return parse_dot(shop);
    if (parse_skip(shop, "\\")) return parse_backslash(shop, may_repeat);
    const uint32_t lines = BK_PATTERN_LINES | BK_PATTERN_LINE_BY_LINE;
    const bool has_lines = (shop->flags & lines) != 0;
    const bool is_start = parse_look(shop, 0) == '^';
    if (is_start || parse_look(shop, 0) == '$') {
        shop->at += 1;
        *may_repeat = false;
        const bool is_wide = (shop->flags & BK_PATTERN_LINES) != 0;
        const bk_pattern_kind start = has_lines ? BK_OP_LINE_START : BK_OP_TEXT_START;
        const bk_pattern_kind end = has_lines ? BK_OP_LINE_END : BK_OP_TEXT_END;
        return node_add_assert(shop, is_start ? start : end, is_wide);
    }
    const uint32_t letter = parse_letter(shop);
    const bool is_unicode = (shop->flags & BK_PATTERN_UNICODE) != 0;
    const bool is_lone = letter == '{' || letter == '}' || letter == ']';
    if (letter == '*' || letter == '+' || letter == '?' || (is_lone && is_unicode)) {
        return bk_pattern_fail(shop, BK_PATTERN_WRONG);
    }
    bk_set_draft_clear(&shop->draft);
    bk_set_draft_add(&shop->draft, letter, letter);
    BK_ASSERT(shop->draft.count == 1);
    return node_add_set(shop, false, true);
}

// Repetitions ------------------------------------------------------------------------------------

// False if nothing says how many times. Without `u`, a brace that is not a number is a letter.
static bool parse_times(bk_pattern_workshop *shop, uint32_t *least, uint32_t *most) {
    *least = 0;
    *most = NO_LIMIT_READ;
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    BK_ASSERT(shop->at <= shop->source_bytes);
    if (parse_skip(shop, "*")) return true;
    if (parse_skip(shop, "+")) {
        *least = 1;
        return true;
    }
    if (parse_skip(shop, "?")) {
        *most = 1;
        return true;
    }
    const uint32_t before = shop->at;
    if (parse_skip(shop, "{") && parse_number(shop, least)) {
        *most = *least;
        if (parse_skip(shop, ",") && !parse_number(shop, most)) *most = NO_LIMIT_READ;
        if (parse_skip(shop, "}")) return true;
    }
    shop->at = before;
    return false;
}

const bk_pattern_node *bk_pattern_node_set(const bk_pattern_workshop *shop, uint16_t node) {
    BK_ASSERT(node < shop->nodes_count);
    const bk_pattern_node *inside = &shop->nodes[node];
    for (uint32_t depth = 0; depth < BK_PATTERN_DEPTH_MAX; depth += 1) {
        if (inside->kind == BK_NODE_SET) return inside;
        if (inside->kind != BK_NODE_SEQUENCE || inside->inside == BK_NODE_NONE) return NULL;
        inside = &shop->nodes[inside->inside];
        if (inside->next != BK_NODE_NONE) return NULL;
        BK_ASSERT(inside->kind <= BK_NODE_ASSERT);
    }
    return NULL;
}

static uint16_t parse_repeat(
    bk_pattern_workshop *shop, uint16_t atom, bool may_repeat, uint16_t groups_before) {
    uint32_t least = 0;
    uint32_t most = 0;
    if (atom == BK_NODE_NONE || !parse_times(shop, &least, &most)) return atom;
    if (!may_repeat || most < least) return bk_pattern_fail(shop, BK_PATTERN_WRONG);
    const bool is_limited = most != NO_LIMIT_READ;
    const uint32_t largest = bk_pattern_node_set(shop, atom) != NULL ? REPEAT_SET_MAX : REPEAT_MAX;
    if (least > largest || (is_limited && most > largest)) {
        return bk_pattern_fail(shop, BK_PATTERN_TOO_LARGE);
    }
    BK_ASSERT(groups_before <= shop->groups);
    BK_ASSERT(shop->nodes[atom].next == BK_NODE_NONE);
    bk_pattern_node node = {
        .kind = BK_NODE_REPEAT,
        .is_lazy = parse_skip(shop, "?"),
        .is_back = frame_top(shop)->is_back,
        .inside = atom,
        .least = (uint16_t)least,
        .most = is_limited ? (uint16_t)most : BK_PATTERN_NO_LIMIT,
        .groups_first = groups_before,
        .groups_count = (uint16_t)(shop->groups - groups_before),
        .may_be_empty = least == 0 || shop->nodes[atom].may_be_empty,
    };
    node_join_first(&node, &shop->nodes[atom]);
    return node_add(shop, &node);
}

// The whole pattern ------------------------------------------------------------------------------

static void parse_next(bk_pattern_workshop *shop) {
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    if (parse_skip(shop, "(")) {
        parse_open(shop);
        return;
    }
    if (parse_skip(shop, "|")) {
        frame_next_choice(shop);
        return;
    }
    uint16_t atom = BK_NODE_NONE;
    bool may_repeat = true;
    uint16_t groups_before = (uint16_t)shop->groups;
    if (parse_skip(shop, ")")) {
        if (shop->frames_count == 1) {
            (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
            return;
        }
        const bk_pattern_frame *frame = frame_top(shop);
        // JavaScript lets a lookahead be repeated, if there is no `u`.
        const bool is_unicode = (shop->flags & BK_PATTERN_UNICODE) != 0;
        may_repeat = frame->kind != BK_NODE_LOOK || (!frame->is_back && !is_unicode);
        atom = frame_close(shop, &groups_before);
    } else {
        uint32_t least = 0;
        uint32_t most = 0;
        if (parse_look(shop, 0) == '{' && parse_times(shop, &least, &most)) {
            // There is nothing to repeat, as in `a{2}{3}`.
            (void)bk_pattern_fail(shop, BK_PATTERN_WRONG);
            return;
        }
        atom = parse_atom(shop, &may_repeat);
        if (atom != BK_NODE_NONE) shop->nodes[atom].is_back = frame_top(shop)->is_back;
    }
    BK_ASSERT(atom != BK_NODE_NONE || shop->error != BK_PATTERN_GOOD);
    frame_add_item(shop, parse_repeat(shop, atom, may_repeat, groups_before));
}

uint16_t bk_pattern_parse(
    bk_pattern_workshop *shop, const uint8_t *source, uint32_t source_bytes, uint32_t flags) {
    BK_ASSERT(source != NULL || source_bytes == 0);
    shop->source = source;
    shop->source_bytes = source_bytes;
    shop->flags = flags;
    shop->at = 0;
    shop->nodes_count = 0;
    shop->ops_count = 0;
    shop->sets_count = 0;
    shop->ranges_count = 0;
    shop->frames_count = 0;
    shop->tasks_count = 0;
    shop->groups = 1;
    shop->loops = 0;
    shop->has_references = false;
    shop->error = BK_PATTERN_GOOD;
    if (!bk_utf8_is_valid(source, source_bytes)) return bk_pattern_fail(shop, BK_PATTERN_WRONG);
    groups_find(shop);
    frame_open(shop, (bk_pattern_frame){.kind = BK_NODE_SEQUENCE});
    while (shop->error == BK_PATTERN_GOOD && !parse_is_end(shop)) parse_next(shop);
    if (shop->error != BK_PATTERN_GOOD) return BK_NODE_NONE;
    if (shop->frames_count != 1) return bk_pattern_fail(shop, BK_PATTERN_WRONG);
    uint16_t groups_before = 0;
    const uint16_t root = frame_close(shop, &groups_before);
    BK_ASSERT(root != BK_NODE_NONE || shop->error != BK_PATTERN_GOOD);
    shop->root = root;
    return root;
}

uint32_t bk_pattern_group_named(const bk_pattern_workshop *shop, const char *name) {
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    BK_ASSERT(shop->groups <= BK_PATTERN_GROUPS_MAX);
    for (uint32_t group = 1; group < shop->groups; group += 1) {
        const bk_pattern_name *own = &shop->names[group];
        uint32_t at = 0;
        while (
            at < own->size && name[at] != 0 && shop->source[own->start + at] == (uint8_t)name[at]) {
            at += 1;
        }
        if (at == own->size && at > 0 && name[at] == 0) return group;
    }
    return 0;
}
