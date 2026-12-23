#include "rules/pattern_hint.h"

#include "base/assert.h"
#include "base/bytes.h"
#include "base/utf8.h"
#include "rules/pattern.h"
#include "rules/pattern_parse.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Bytes that are always at the same distance from each other.
#define SPOTS_MAX 24U
// Each level is a group and a sequence, and something after it.
#define WALK_MAX ((3U * BK_PATTERN_DEPTH_MAX) + 8U)
// Over this, a hint would stop too often to be worth it.
#define COST_MAX 400U
#define COST_ALONE 30U // Of the second byte, when there is only one.

// One byte of every match: any of a few, or nobody knows if `count` is zero.
typedef struct hint_spot {
    uint8_t bytes[BK_BYTE_WAYS_MAX];
    uint32_t count;
} hint_spot;

typedef struct hint_part {
    hint_spot spots[SPOTS_MAX];
    uint32_t count;
    bool is_fixed; // The first one is the first byte of the match.
} hint_part;

// The leaves of a sequence in order, going into the groups.
typedef struct hint_walk {
    const bk_pattern_workshop *shop;
    uint16_t nodes[WALK_MAX];
    uint32_t count;
} hint_walk;

static void walk_push(hint_walk *walk, uint16_t node) {
    BK_ASSERT(walk->count <= WALK_MAX);
    if (node == BK_NODE_NONE) return;
    BK_ASSERT(node < walk->shop->nodes_count);
    BK_ASSERT(walk->count < WALK_MAX);
    walk->nodes[walk->count] = node;
    walk->count += 1;
}

static hint_walk walk_open(const bk_pattern_workshop *shop, uint16_t sequence) {
    BK_ASSERT(sequence < shop->nodes_count);
    hint_walk walk = {.shop = shop};
    const bk_pattern_node *node = &shop->nodes[sequence];
    BK_ASSERT(node->kind <= BK_NODE_ASSERT);
    // What comes after a sequence may be the other options of a choice.
    walk_push(&walk, node->kind == BK_NODE_SEQUENCE ? node->inside : sequence);
    return walk;
}

static const bk_pattern_node *walk_next(hint_walk *walk) {
    for (uint32_t step = 0; walk->count > 0; step += 1) {
        BK_ASSERT(step <= walk->shop->nodes_count);
        walk->count -= 1;
        const bk_pattern_node *node = &walk->shop->nodes[walk->nodes[walk->count]];
        walk_push(walk, node->next);
        if (node->kind != BK_NODE_SEQUENCE && node->kind != BK_NODE_GROUP) return node;
        walk_push(walk, node->inside);
    }
    BK_ASSERT(walk->count == 0);
    return NULL;
}

// Spots ------------------------------------------------------------------------------------------

static void spot_add(hint_spot *spot, uint8_t byte) {
    BK_ASSERT(spot->count <= BK_BYTE_WAYS_MAX);
    for (uint32_t way = 0; way < spot->count; way += 1) {
        if (spot->bytes[way] == byte) return;
    }
    BK_ASSERT(spot->count < BK_BYTE_WAYS_MAX);
    spot->bytes[spot->count] = byte;
    spot->count += 1;
    BK_ASSERT(spot->count <= BK_BYTE_WAYS_MAX);
}

// The letters of a set, or zero if there are too many of them.
static uint32_t set_letters(const bk_pattern_workshop *shop, const bk_pattern_set *set,
    uint32_t letters[BK_BYTE_WAYS_MAX]) {
    uint32_t count = 0;
    for (uint32_t half = 0; half < 2; half += 1) {
        for (uint64_t bits = set->ascii[half]; bits != 0; bits &= bits - 1U) {
            if (count == BK_BYTE_WAYS_MAX) return 0;
            letters[count] = (half * 64U) + (uint32_t)__builtin_ctzll(bits);
            count += 1;
        }
    }
    for (uint32_t index = 0; index < set->ranges_count; index += 1) {
        const bk_pattern_range range = shop->ranges[set->ranges_first + index];
        BK_ASSERT(range.first <= range.last);
        for (uint32_t letter = range.first; letter <= range.last; letter += 1) {
            if (count == BK_BYTE_WAYS_MAX) return 0;
            letters[count] = letter;
            count += 1;
        }
    }
    BK_ASSERT(count <= BK_BYTE_WAYS_MAX);
    return count;
}

static uint32_t letter_write(uint32_t letter, uint8_t bytes[BK_UTF8_LETTER_BYTES_MAX]) {
    BK_ASSERT(letter <= BK_PATTERN_POINT_MAX);
    if (letter < 0x80) {
        bytes[0] = (uint8_t)letter;
        return 1;
    }
    const uint32_t size = letter < 0x800 ? 2U : letter < 0x10000 ? 3U : 4U;
    for (uint32_t index = size - 1U; index > 0; index -= 1) {
        bytes[index] = (uint8_t)(0x80U | (letter & 0x3FU));
        letter >>= 6U;
    }
    BK_ASSERT(letter < 0x20);
    bytes[0] = (uint8_t)((0xF00U >> size) | letter);
    return size;
}

// Adds the bytes of one letter of a set. False if the next letter may be at many distances.
static bool part_add_set(
    hint_part *part, const bk_pattern_workshop *shop, const bk_pattern_set *set) {
    uint32_t letters[BK_BYTE_WAYS_MAX];
    uint8_t bytes[BK_BYTE_WAYS_MAX][BK_UTF8_LETTER_BYTES_MAX];
    const uint32_t count = set_letters(shop, set, letters);
    BK_ASSERT(part->count <= SPOTS_MAX);
    if (count == 0) {
        if (set->ranges_count > 0 || part->count == SPOTS_MAX) return false;
        part->spots[part->count] = (hint_spot){.count = 0};
        part->count += 1;
        return true;
    }
    uint32_t size = 0;
    bool is_same = true;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t letter_size = letter_write(letters[index], bytes[index]);
        is_same = is_same && (index == 0 || letter_size == size);
        size = letter_size;
    }
    // If they have many sizes, at least the first byte is known.
    if (!is_same) size = 1;
    if (part->count + size > SPOTS_MAX) return false;
    for (uint32_t byte = 0; byte < size; byte += 1) {
        hint_spot spot = {.count = 0};
        for (uint32_t index = 0; index < count; index += 1) spot_add(&spot, bytes[index][byte]);
        part->spots[part->count] = spot;
        part->count += 1;
    }
    BK_ASSERT(part->count <= SPOTS_MAX);
    return is_same;
}

// The same for a repetition: only what is in it always.
static bool part_add_repeat(
    hint_part *part, const bk_pattern_workshop *shop, const bk_pattern_node *node) {
    BK_ASSERT(node->kind == BK_NODE_REPEAT);
    BK_ASSERT(node->inside < shop->nodes_count);
    const bk_pattern_node *inside = &shop->nodes[node->inside];
    if (inside->kind != BK_NODE_SET) return false;
    for (uint32_t turn = 0; turn < node->least; turn += 1) {
        if (!part_add_set(part, shop, &shop->sets[inside->value])) return false;
    }
    return node->least == node->most;
}

// The next bytes that go together. False if there are no more leaves. `choice` gets the choice
// where it ended, if it did.
static bool part_read(hint_walk *walk, hint_part *part, const bk_pattern_node **choice) {
    BK_ASSERT(choice != NULL);
    BK_ASSERT(part->count == 0);
    *choice = NULL;
    for (uint32_t leaf = 0; leaf <= walk->shop->nodes_count; leaf += 1) {
        const bk_pattern_node *node = walk_next(walk);
        if (node == NULL) return false;
        bool goes_on = false;
        if (node->kind == BK_NODE_SET) {
            goes_on = part_add_set(part, walk->shop, &walk->shop->sets[node->value]);
        } else if (node->kind == BK_NODE_REPEAT) {
            goes_on = part_add_repeat(part, walk->shop, node);
        } else if (node->kind == BK_NODE_CHOICE) {
            *choice = node;
        } else {
            // The others that take letters are the ones of a group, and nobody knows them.
            goes_on = node->kind != BK_NODE_REFERENCE;
        }
        if (!goes_on) return true;
    }
    return false;
}

// Adds to a part what all the options of a choice have.
static void part_add_choice(
    hint_part *part, const bk_pattern_workshop *shop, const bk_pattern_node *choice) {
    hint_part all = {.count = 0};
    uint16_t option = choice->inside;
    for (uint32_t index = 0; option != BK_NODE_NONE; index += 1) {
        BK_ASSERT(index < shop->nodes_count);
        BK_ASSERT(shop->nodes[option].kind == BK_NODE_SEQUENCE);
        hint_part one = {.count = 0};
        const bk_pattern_node *inner = NULL;
        hint_walk walk = walk_open(shop, option);
        (void)part_read(&walk, &one, &inner);
        if (index == 0) all = one;
        for (uint32_t at = 0; at < all.count; at += 1) {
            hint_spot *spot = &all.spots[at];
            const hint_spot *other = &one.spots[at];
            bool is_known = spot->count > 0 && other->count > 0;
            for (uint32_t way = 0; is_known && way < other->count; way += 1) {
                is_known = spot->count < BK_BYTE_WAYS_MAX;
                if (is_known) spot_add(spot, other->bytes[way]);
            }
            if (!is_known) spot->count = 0;
        }
        option = shop->nodes[option].next;
    }
    for (uint32_t at = 0; at < all.count && part->count < SPOTS_MAX; at += 1) {
        part->spots[part->count] = all.spots[at];
        part->count += 1;
    }
    BK_ASSERT(part->count <= SPOTS_MAX);
}

// Choosing ---------------------------------------------------------------------------------------

// How often a byte is in the texts that people write, more or less.
static uint32_t byte_cost(uint8_t byte) {
    BK_ASSERT(COST_ALONE > 12); // Two bytes are always better than one.
    BK_ASSERT(COST_MAX > COST_ALONE);
    if (byte == ' ') return 12;
    for (const char *letter = "etaoinrs"; *letter != '\0'; letter += 1) {
        if ((uint8_t)*letter == byte) return 6;
    }
    return byte >= 'a' && byte <= 'z' ? 2 : 1;
}

static uint32_t spot_cost(const hint_spot *spot) {
    uint32_t cost = 0;
    BK_ASSERT(spot->count > 0);
    BK_ASSERT(spot->count <= BK_BYTE_WAYS_MAX);
    for (uint32_t way = 0; way < spot->count; way += 1) cost += byte_cost(spot->bytes[way]);
    return cost;
}

static void ways_fill(uint8_t ways[BK_BYTE_WAYS_MAX], const hint_spot *spot) {
    BK_ASSERT(spot->count > 0);
    BK_ASSERT(spot->count <= BK_BYTE_WAYS_MAX);
    for (uint32_t way = 0; way < BK_BYTE_WAYS_MAX; way += 1) {
        ways[way] = spot->bytes[way < spot->count ? way : 0];
    }
}

// The two spots of a part that are in the fewest places, if they are better than what there is.
static void hint_improve(bk_pattern_hint *hint, uint32_t *cost_best, const hint_part *part) {
    uint32_t best = SPOTS_MAX;
    uint32_t second = SPOTS_MAX;
    BK_ASSERT(part->count <= SPOTS_MAX);
    for (uint32_t at = 0; at < part->count; at += 1) {
        const hint_spot *spot = &part->spots[at];
        if (spot->count == 0) continue;
        if (best == SPOTS_MAX || spot_cost(spot) < spot_cost(&part->spots[best])) {
            second = best;
            best = at;
        } else if (second == SPOTS_MAX || spot_cost(spot) < spot_cost(&part->spots[second])) {
            second = at;
        }
    }
    if (best == SPOTS_MAX) return;
    const uint32_t cost_second = second == SPOTS_MAX ? COST_ALONE : spot_cost(&part->spots[second]);
    // If the start of the match is known, there is less to try.
    const uint32_t cost = spot_cost(&part->spots[best]) * cost_second * (part->is_fixed ? 2U : 3U);
    if (cost >= *cost_best) return;
    *cost_best = cost;
    if (second == SPOTS_MAX) second = best;
    const uint32_t first = best < second ? best : second;
    const uint32_t last = best < second ? second : best;
    const uint32_t ways = part->spots[first].count > part->spots[last].count
                              ? part->spots[first].count
                              : part->spots[last].count;
    BK_ASSERT(ways > 0);
    BK_ASSERT(first <= last);
    hint->is_fixed = part->is_fixed;
    hint->offset = first;
    hint->pair.distance = last - first;
    hint->pair.ways = ways > 2 ? BK_BYTE_WAYS_MAX : ways;
    ways_fill(hint->pair.first, &part->spots[first]);
    ways_fill(hint->pair.last, &part->spots[last]);
}

// The first op, if it takes as many letters as it can. Then, if there is no match from one place,
// there is none from the other letters that it took, if nothing was compared with a group.
static uint32_t run_first(const bk_pattern *pattern) {
    uint32_t index = 0;
    BK_ASSERT(pattern->ops_count > 0);
    while (pattern->ops[index].kind == BK_OP_SAVE) index += 1;
    BK_ASSERT(index < pattern->ops_count);
    const bk_pattern_op *op = &pattern->ops[index];
    const bool is_run = op->kind == BK_OP_RUN || op->kind == BK_OP_RUN_ALL;
    const bool has_limit = (op->to & UINT16_MAX) != BK_PATTERN_NO_LIMIT;
    return is_run && !has_limit ? index : BK_PATTERN_NO_OP;
}

bk_pattern_hint bk_pattern_hint_find(const bk_pattern_workshop *shop, const bk_pattern *pattern) {
    BK_ASSERT(shop->error == BK_PATTERN_GOOD);
    BK_ASSERT(shop->root < shop->nodes_count);
    bk_pattern_hint hint = {.run = run_first(pattern)};
    uint32_t cost = COST_MAX;
    // The program of a choice starts with a branch, so the root may be one.
    hint_walk walk = walk_open(shop, shop->root);
    bool is_fixed = true;
    bool goes_on = true;
    for (uint32_t index = 0; goes_on; index += 1) {
        BK_ASSERT(index <= shop->nodes_count);
        hint_part part = {.is_fixed = is_fixed};
        const bk_pattern_node *choice = NULL;
        goes_on = part_read(&walk, &part, &choice);
        if (choice != NULL) part_add_choice(&part, shop, choice);
        hint_improve(&hint, &cost, &part);
        is_fixed = false;
    }
    return hint;
}
