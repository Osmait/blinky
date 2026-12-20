#include "rules/pattern_match.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "rules/pattern.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What a way is, in the high bits of its op.
#define WAY_SHIFT 29U
#define WAY_OPEN 0U  // Go on from that op and that place.
#define WAY_GROUP 1U // A place of a group had this value.
#define WAY_LOOP 2U  // And so did the start of a loop.
#define WAY_RUN 3U   // A run that can give one letter back, or take one more.
#define WAY_LOOK 4U  // Where a lookahead started. `more` is the one that it is in.
#define OP_MASK ((1U << WAY_SHIFT) - 1U)

// A match this long is being slow, and then the marks are worth it.
#define STEPS_BEFORE_MARKS 256U
#define STEPS_PER_LETTER 8U

typedef struct matcher {
    const bk_pattern *pattern;
    const uint8_t *text;
    uint32_t size;
    uint32_t op;
    uint32_t at;
    uint32_t ways_count;
    uint32_t look; // The way of the lookahead where it is, or `BK_PLACE_NONE`.
    bool is_marking;
    bool can_mark;
    bool is_full; // There was no room for one more way.
    uint64_t steps;
    uint64_t steps_max;
    bk_pattern_room *room;
    uint32_t *places;
    uint32_t loops[BK_PATTERN_LOOPS_MAX];
} matcher;

bk_pattern_room bk_pattern_room_create(bk_arena *arena, uint32_t ways_max, uint32_t marks_words) {
    BK_ASSERT(ways_max > 0);
    BK_ASSERT(marks_words > 0);
    return (bk_pattern_room){
        .ways = bk_arena_take(
            arena, (uint64_t)sizeof(bk_pattern_way) * ways_max, alignof(bk_pattern_way)),
        .marks = bk_arena_take(arena, (uint64_t)sizeof(uint64_t) * marks_words, alignof(uint64_t)),
        .ways_max = ways_max,
        .marks_words = marks_words,
    };
}

// Letters ----------------------------------------------------------------------------------------

static bool set_has_wide(const bk_pattern *pattern, const bk_pattern_set *set, uint32_t letter) {
    const bk_pattern_range *ranges = &pattern->ranges[set->ranges_first];
    uint32_t low = 0;
    uint32_t high = set->ranges_count;
    BK_ASSERT(letter >= 0x80);
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (ranges[middle].last < letter) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= set->ranges_count);
    return low < set->ranges_count && ranges[low].first <= letter;
}

static inline bool set_has_ascii(const bk_pattern_set *set, uint8_t byte) {
    BK_ASSERT(byte < 0x80);
    BK_ASSERT(set != NULL);
    return ((set->ascii[byte >> 6U] >> (byte & 63U)) & 1U) != 0;
}

bool bk_pattern_byte_is_word(uint8_t byte) {
    const uint32_t small = byte | 0x20U;
    return (byte >= '0' && byte <= '9') || (small >= 'a' && small <= 'z') || byte == '_';
}

bool bk_pattern_set_has(const bk_pattern *pattern, uint32_t set, uint32_t letter) {
    BK_ASSERT(letter <= BK_PATTERN_POINT_MAX);
    BK_ASSERT(pattern->sets != NULL);
    const bk_pattern_set *letters = &pattern->sets[set];
    return letter < 0x80 ? set_has_ascii(letters, (uint8_t)letter)
                         : set_has_wide(pattern, letters, letter);
}

static inline uint32_t letter_bytes(uint8_t first) {
    BK_ASSERT(!bk_utf8_is_tail(first));
    BK_ASSERT(first < 0xF8);
    if (first < 0x80) return 1;
    return first < 0xE0 ? 2U : first < 0xF0 ? 3U : 4U;
}

// How many bytes the letter at a place has if the set has it, or zero.
static inline uint32_t set_step(const matcher *self, const bk_pattern_set *set, uint32_t at) {
    BK_ASSERT(at <= self->size);
    if (at == self->size) return 0;
    const uint8_t first = self->text[at];
    if (first < 0x80) return set_has_ascii(set, first) ? 1 : 0;
    if (set->ranges_count == 0) return 0;
    const uint32_t size = letter_bytes(first);
    uint32_t letter = first & (0x7FU >> size);
    for (uint32_t index = 1; index < size; index += 1) {
        letter = (letter << 6U) | (self->text[at + index] & 0x3FU);
    }
    BK_ASSERT(at + size <= self->size);
    return set_has_wide(self->pattern, set, letter) ? size : 0;
}

static inline uint32_t letter_before(const matcher *self, uint32_t at) {
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= self->size);
    uint32_t start = at - 1U;
    while (start > 0 && bk_utf8_is_tail(self->text[start])) start -= 1;
    return start;
}

static inline uint32_t set_step_to(
    const matcher *self, const bk_pattern_set *set, uint32_t at, bool is_back) {
    BK_ASSERT(at <= self->size);
    BK_ASSERT(set != NULL);
    if (!is_back) return set_step(self, set, at);
    return at == 0 ? 0 : set_step(self, set, letter_before(self, at));
}

// Ways -------------------------------------------------------------------------------------------

static inline bool way_push(matcher *self, uint32_t kind, uint32_t op, uint32_t at, uint32_t more) {
    BK_ASSERT(op <= OP_MASK);
    BK_ASSERT(self->ways_count <= self->room->ways_max);
    if (self->ways_count == self->room->ways_max) {
        self->is_full = true;
        return false;
    }
    self->room->ways[self->ways_count] = (bk_pattern_way){
        .op = (kind << WAY_SHIFT) | op, .at = at, .more = more};
    self->ways_count += 1;
    return true;
}

// From now on, no step is tried twice in the same place. It is not possible if what happens later
// depends on more than the place, and it needs one bit for each step and place.
static void marks_start(matcher *self) {
    const uint64_t bits = (uint64_t)self->pattern->ops_count * ((uint64_t)self->size + 1U);
    BK_ASSERT(!self->is_marking);
    BK_ASSERT(self->can_mark);
    const uint64_t words = (bits >> 6U) + 1U;
    self->can_mark = words <= self->room->marks_words;
    if (!self->can_mark) return;
    bk_memory_zero(self->room->marks, words * sizeof(uint64_t));
    self->is_marking = true;
}

// Whether this step was never in this place. If it was, it already failed.
static inline bool mark_is_new(matcher *self, uint32_t op, uint32_t at) {
    if (!self->is_marking) {
        const uint64_t slow = STEPS_BEFORE_MARKS + ((uint64_t)STEPS_PER_LETTER * self->size);
        if (!self->can_mark || self->steps < slow) return true;
        marks_start(self);
        if (!self->is_marking) return true;
    }
    // Inside of a lookahead, going on depends on where it started.
    if (self->look != BK_PLACE_NONE) return true;
    const uint64_t bit = ((uint64_t)op * (self->size + 1U)) + at;
    BK_ASSERT(op < self->pattern->ops_count);
    BK_ASSERT((bit >> 6U) < self->room->marks_words);
    uint64_t *word = &self->room->marks[bit >> 6U];
    const uint64_t mask = UINT64_C(1) << (bit & 63U);
    if ((*word & mask) != 0) return false;
    *word |= mask;
    return true;
}

static void way_undo(matcher *self, const bk_pattern_way *way) {
    const uint32_t kind = way->op >> WAY_SHIFT;
    const uint32_t index = way->op & OP_MASK;
    if (kind == WAY_GROUP) {
        BK_ASSERT(index < 2U * BK_PATTERN_GROUPS_MAX);
        self->places[index] = way->at;
    } else if (kind == WAY_LOOP) {
        BK_ASSERT(index < BK_PATTERN_LOOPS_MAX);
        self->loops[index] = way->at;
    }
}

// Steps. Each one says whether it goes on --------------------------------------------------------

static inline bool step_byte(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(self->at <= self->size);
    BK_ASSERT(op->value < 0x80);
    self->op += 1;
    if (!op->is_back) {
        if (self->at == self->size || self->text[self->at] != op->value) return false;
        self->at += 1;
        return true;
    }
    if (self->at == 0 || self->text[self->at - 1U] != op->value) return false;
    self->at -= 1;
    return true;
}

static inline bool step_set(matcher *self, const bk_pattern_op *op) {
    const uint32_t size = set_step_to(self, &self->pattern->sets[op->value], self->at, op->is_back);
    BK_ASSERT(size <= BK_UTF8_LETTER_BYTES_MAX);
    if (size == 0) return false;
    self->at = op->is_back ? self->at - size : self->at + size;
    BK_ASSERT(self->at <= self->size);
    self->op += 1;
    return true;
}

static inline bool step_run(matcher *self, const bk_pattern_op *op) {
    const bk_pattern_set *set = &self->pattern->sets[op->value];
    const uint32_t least = op->to >> 16U;
    const uint32_t limit = op->to & UINT16_MAX;
    const uint32_t most = limit == BK_PATTERN_NO_LIMIT ? UINT32_MAX : limit;
    uint32_t at = self->at;
    uint32_t count = 0;
    uint32_t least_at = at; // It cannot give back what it has to have.
    BK_ASSERT(least <= most);
    while (count < most) {
        const uint32_t size = set_step_to(self, set, at, op->is_back);
        if (size == 0) break;
        at = op->is_back ? at - size : at + size;
        count += 1;
        if (count == least) least_at = at;
    }
    self->steps += count / 8U;
    if (count < least) return false;
    if (at != least_at && !way_push(self, WAY_RUN, self->op, at, least_at)) return false;
    if (!mark_is_new(self, self->op, at)) return false;
    BK_ASSERT(at <= self->size);
    self->at = at;
    self->op += 1;
    return true;
}

static bool step_run_lazy(matcher *self, const bk_pattern_op *op) {
    const bk_pattern_set *set = &self->pattern->sets[op->value];
    const uint32_t least = op->to >> 16U;
    const uint32_t most = op->to & UINT16_MAX;
    BK_ASSERT(least <= most);
    for (uint32_t count = 0; count < least; count += 1) {
        const uint32_t size = set_step_to(self, set, self->at, op->is_back);
        if (size == 0) return false;
        self->at = op->is_back ? self->at - size : self->at + size;
    }
    BK_ASSERT(self->at <= self->size);
    const uint32_t more = most == BK_PATTERN_NO_LIMIT ? UINT32_MAX : most - least;
    if (more > 0 && !way_push(self, WAY_RUN, self->op, self->at, more)) return false;
    self->op += 1;
    return true;
}

static inline bool step_split(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(op->to <= self->pattern->ops_count);
    BK_ASSERT(self->op < self->pattern->ops_count);
    if (op->kind == BK_OP_BRANCH &&
        set_step(self, &self->pattern->sets[op->value], self->at) == 0) {
        self->op = op->to;
        return true;
    }
    if (!mark_is_new(self, self->op, self->at)) return false;
    const bool is_later = op->kind == BK_OP_SPLIT_LATER;
    const uint32_t next = self->op + 1U;
    self->op = is_later ? op->to : next;
    return way_push(self, WAY_OPEN, is_later ? next : op->to, self->at, 0);
}

static inline bool step_save(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(self->at <= self->size);
    BK_ASSERT(op->value < 2U * BK_PATTERN_GROUPS_MAX);
    if (!way_push(self, WAY_GROUP, op->value, self->places[op->value], 0)) return false;
    self->places[op->value] = self->at;
    self->op += 1;
    return true;
}

static bool step_clear(matcher *self, const bk_pattern_op *op) {
    const uint32_t end = 2U * (op->value + op->to);
    BK_ASSERT(end <= 2U * BK_PATTERN_GROUPS_MAX);
    BK_ASSERT(op->to > 0);
    for (uint32_t index = 2U * op->value; index < end; index += 1) {
        if (self->places[index] == BK_PLACE_NONE) continue;
        if (!way_push(self, WAY_GROUP, index, self->places[index], 0)) return false;
        self->places[index] = BK_PLACE_NONE;
    }
    self->op += 1;
    return true;
}

static bool step_assert(matcher *self, const bk_pattern_op *op) {
    const uint32_t at = self->at;
    const bool is_start = at == 0;
    const bool is_end = at == self->size;
    BK_ASSERT(at <= self->size);
    self->op += 1;
    switch (op->kind) {
    case BK_OP_TEXT_START:
        return is_start;
    case BK_OP_TEXT_END:
        return is_end;
    case BK_OP_LINE_START:
        return is_start || self->text[at - 1U] == '\n';
    case BK_OP_LINE_END:
        return is_end || self->text[at] == '\n';
    default:
        break;
    }
    BK_ASSERT(op->kind == BK_OP_EDGE || op->kind == BK_OP_NOT_EDGE);
    const bool before = !is_start && bk_pattern_byte_is_word(self->text[at - 1U]);
    const bool after = !is_end && bk_pattern_byte_is_word(self->text[at]);
    return (before != after) == (op->kind == BK_OP_EDGE);
}

static bool bytes_are_same(uint8_t left, uint8_t right, bool ignores_case) {
    if (left == right) return true;
    const uint32_t small = left | 0x20U;
    return ignores_case && small == (right | 0x20U) && small >= 'a' && small <= 'z';
}

static bool step_group(matcher *self, const bk_pattern_op *op) {
    const uint32_t place = op->value * 2U;
    const uint32_t start = self->places[place];
    const uint32_t end = self->places[place + 1U];
    self->op += 1;
    // A group that did not take part is the same as nothing.
    if (start == BK_PLACE_NONE || end == BK_PLACE_NONE) return true;
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= self->size);
    const uint32_t size = end - start;
    self->steps += size / 8U;
    if (op->is_back ? self->at < size : self->size - self->at < size) return false;
    const uint32_t from = op->is_back ? self->at - size : self->at;
    const bool ignores_case = (self->pattern->flags & BK_PATTERN_IGNORES_CASE) != 0;
    for (uint32_t index = 0; index < size; index += 1) {
        const uint8_t left = self->text[start + index];
        if (!bytes_are_same(left, self->text[from + index], ignores_case)) return false;
    }
    self->at = op->is_back ? from : from + size;
    return true;
}

static bool step_loop(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(op->value < BK_PATTERN_LOOPS_MAX);
    uint32_t *start = &self->loops[op->value];
    self->op += 1;
    if (op->kind == BK_OP_LOOP_OUT) return *start != self->at;
    BK_ASSERT(op->kind == BK_OP_LOOP_IN);
    if (!way_push(self, WAY_LOOP, op->value, *start, 0)) return false;
    *start = self->at;
    return true;
}

// Lookahead and lookbehind -----------------------------------------------------------------------

static bool step_look(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(op->kind == BK_OP_LOOK || op->kind == BK_OP_LOOK_NOT);
    BK_ASSERT(op->to > self->op);
    const uint32_t outer = self->look;
    self->look = self->ways_count;
    self->op += 1;
    return way_push(self, WAY_LOOK, self->op - 1U, self->at, outer);
}

// What is inside matched.
static bool step_look_end(matcher *self) {
    BK_ASSERT(self->look < self->ways_count);
    bk_pattern_way *ways = self->room->ways;
    const bk_pattern_way start = ways[self->look];
    const bk_pattern_op *op = &self->pattern->ops[start.op & OP_MASK];
    BK_ASSERT(start.op >> WAY_SHIFT == WAY_LOOK);
    uint32_t kept = self->look;
    self->steps += (self->ways_count - kept) / 8U;
    if (op->kind == BK_OP_LOOK_NOT) {
        for (uint32_t index = self->ways_count; index > self->look + 1U; index -= 1) {
            way_undo(self, &ways[index - 1U]);
        }
        self->ways_count = self->look;
        self->look = start.more;
        return false;
    }
    // It is not tried again, but if what comes later fails, its groups go back.
    for (uint32_t index = self->look + 1U; index < self->ways_count; index += 1) {
        const uint32_t kind = ways[index].op >> WAY_SHIFT;
        if (kind != WAY_GROUP && kind != WAY_LOOP) continue;
        ways[kept] = ways[index];
        kept += 1;
    }
    BK_ASSERT(kept < self->ways_count);
    self->ways_count = kept;
    self->look = start.more;
    self->at = start.at;
    self->op = op->to;
    return true;
}

// Going back -------------------------------------------------------------------------------------

// A run gives one letter back, or a lazy one takes one more. False if it cannot.
static bool back_run(matcher *self, bk_pattern_way *way) {
    const uint32_t index = way->op & OP_MASK;
    const bk_pattern_op *op = &self->pattern->ops[index];
    const bk_pattern_op *next = &self->pattern->ops[index + 1U];
    uint32_t at = way->at;
    BK_ASSERT(index + 1U < self->pattern->ops_count);
    if (op->kind == BK_OP_RUN) {
        BK_ASSERT(at != way->more);
        const bool is_known = next->kind == BK_OP_BYTE && !next->is_back && !op->is_back;
        do {
            at = op->is_back ? at + letter_bytes(self->text[at]) : letter_before(self, at);
            self->steps += 1;
            // What comes next says at once where it makes no sense to go on.
        } while (is_known && at != way->more && self->text[at] != next->value);
        way->at = at;
        if (at == way->more) self->ways_count -= 1;
    } else {
        const uint32_t size = set_step_to(self, &self->pattern->sets[op->value], at, op->is_back);
        if (size == 0) {
            self->ways_count -= 1;
            return false;
        }
        at = op->is_back ? at - size : at + size;
        way->at = at;
        if (way->more != UINT32_MAX) way->more -= 1;
        if (way->more == 0) self->ways_count -= 1;
    }
    if (!mark_is_new(self, index, at)) return false;
    self->at = at;
    self->op = index + 1U;
    return true;
}

// Goes to the last way that was left open. False if there is none.
static bool step_back(matcher *self) {
    while (self->ways_count > 0 && self->steps <= self->steps_max) {
        bk_pattern_way *way = &self->room->ways[self->ways_count - 1U];
        const uint32_t kind = way->op >> WAY_SHIFT;
        const uint32_t index = way->op & OP_MASK;
        BK_ASSERT(kind <= WAY_LOOK);
        if (kind == WAY_RUN) {
            if (back_run(self, way)) return true;
            continue;
        }
        self->ways_count -= 1;
        if (kind == WAY_OPEN) {
            self->op = index;
            self->at = way->at;
            return true;
        }
        if (kind == WAY_LOOK) {
            // What is inside did not match.
            const bk_pattern_op *op = &self->pattern->ops[index];
            self->look = way->more;
            if (op->kind == BK_OP_LOOK) continue;
            self->at = way->at;
            self->op = op->to;
            return true;
        }
        way_undo(self, way);
    }
    BK_ASSERT(self->ways_count <= self->room->ways_max);
    return false;
}

// Running ----------------------------------------------------------------------------------------

static inline bool step_one(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(op->kind != BK_OP_END);
    BK_ASSERT(op->kind != BK_OP_JUMP);
    switch (op->kind) {
    case BK_OP_BYTE:
        return step_byte(self, op);
    case BK_OP_SET:
        return step_set(self, op);
    case BK_OP_RUN:
        return step_run(self, op);
    case BK_OP_RUN_LAZY:
        return step_run_lazy(self, op);
    case BK_OP_SPLIT:
    case BK_OP_SPLIT_LATER:
    case BK_OP_BRANCH:
        return step_split(self, op);
    case BK_OP_SAVE:
        return step_save(self, op);
    case BK_OP_CLEAR:
        return step_clear(self, op);
    case BK_OP_LOOK:
    case BK_OP_LOOK_NOT:
        return step_look(self, op);
    case BK_OP_LOOK_END:
        return step_look_end(self);
    case BK_OP_GROUP:
        return step_group(self, op);
    case BK_OP_LOOP_IN:
    case BK_OP_LOOP_OUT:
        return step_loop(self, op);
    default:
        return step_assert(self, op);
    }
}

// Tries to match from one place.
static bk_match_result matcher_run(matcher *self, uint32_t start) {
    BK_ASSERT(start <= self->size);
    self->op = 0;
    self->at = start;
    self->ways_count = 0;
    self->look = BK_PLACE_NONE;
    const bk_pattern_op *ops = self->pattern->ops;
    while (true) {
        const bk_pattern_op *op = &ops[self->op];
        self->steps += 1;
        if (self->steps > self->steps_max) return BK_MATCH_GAVE_UP;
        if (op->kind == BK_OP_END) break;
        if (op->kind == BK_OP_JUMP) {
            self->op = op->to;
            continue;
        }
        if (step_one(self, op)) continue;
        if (self->is_full) return BK_MATCH_GAVE_UP;
        if (step_back(self)) continue;
        return self->steps > self->steps_max ? BK_MATCH_GAVE_UP : BK_MATCH_NONE;
    }
    BK_ASSERT(self->look == BK_PLACE_NONE);
    BK_ASSERT(self->op + 1U == self->pattern->ops_count);
    self->places[0] = start;
    self->places[1] = self->at;
    return BK_MATCH_FOUND;
}

static bool may_start(const matcher *self, uint32_t at) {
    BK_ASSERT(self->pattern->groups > 0);
    BK_ASSERT(at <= self->size);
    if (at == self->size) return self->pattern->may_be_empty;
    const uint8_t byte = self->text[at];
    if (bk_utf8_is_tail(byte)) return false;
    if (self->pattern->may_be_empty) return true;
    return ((self->pattern->first[byte >> 6U] >> (byte & 63U)) & 1U) != 0;
}

bk_match_result bk_pattern_match(const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text, uint32_t places[2U * BK_PATTERN_GROUPS_MAX]) {
    BK_ASSERT(text->from <= text->size_bytes);
    BK_ASSERT(text->text != NULL || text->size_bytes == 0);
    BK_ASSERT(pattern->ops_count > 0);
    BK_ASSERT(pattern->groups <= BK_PATTERN_GROUPS_MAX);
    matcher self = {
        .pattern = pattern,
        .text = text->text,
        .size = text->size_bytes,
        .can_mark = !pattern->has_references && pattern->loops == 0,
        .steps_max = room->steps_left,
        .room = room,
        .places = places,
    };
    bk_match_result result = BK_MATCH_NONE;
    for (uint32_t at = text->from; at <= self.size; at += 1) {
        if (may_start(&self, at)) {
            for (uint32_t index = 0; index < 2U * pattern->groups; index += 1) {
                places[index] = BK_PLACE_NONE;
            }
            result = matcher_run(&self, at);
            if (result != BK_MATCH_NONE) break;
        }
        if (text->is_anchored) break;
    }
    room->steps_left -= self.steps < room->steps_left ? self.steps : room->steps_left;
    return result;
}
