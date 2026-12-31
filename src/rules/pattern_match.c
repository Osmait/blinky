#include "rules/pattern_match.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/bytes.h"
#include "base/grapheme.h"
#include "base/memory.h"
#include "base/seen.h"
#include "base/units.h"
#include "base/utf8.h"
#include "rules/pattern.h"
#include "rules/pattern_set.h"
#include "text/blocks.h"
#include "text/reader.h"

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
// Between two ways to go on there is little to put back. With more, it is not looked at.
#define KEPT_NEAR 8U
#define OPS_AHEAD 4U

// A match this long is being slow, and then the marks are worth it.
#define STEPS_BEFORE_MARKS 256U
#define STEPS_PER_LETTER 8U
#define MARKS_AREA 4096U
#define MARKS_PLACES_MIN 64U
#define STEPS_SLOW 64U      // Of a pattern that fails, to remember it for its next start.
#define KNOWN_LETTERS 16U   // Of a repetition, between two looks at what is known.
#define KNOWN_BYTES_MIN 64U // Of a repetition, to remember where it ends.

// How much it does before it looks at whether it has steps left.
#define TURN_LETTERS 4096U
#define SCAN_BYTES 65536U
#define EQUAL_BYTES_PER_STEP 64U
#define PIECES_STEPS 2U // Looking for two places in the tree.
#define SCAN_BYTES_PER_STEP 64U

#define NEEDLE_BYTES 262144U
#define NEEDLE_BYTES_PER_STEP 256U
#define LINE_BYTES_NEAR 256U

_Static_assert(TURN_LETTERS % KNOWN_LETTERS == 0, "A turn ends where it looks at what is known");

typedef bk_pattern_run matcher;

typedef enum scan_result {
    SCAN_GOOD, // A match may start at `start`.
    SCAN_MORE, // It looked at enough for now.
    SCAN_END,
} scan_result;

bk_pattern_room bk_pattern_room_create(bk_arena *arena, uint32_t ways_max, uint32_t marks_words) {
    BK_ASSERT(ways_max > 0);
    BK_ASSERT(marks_words > 0);
    return (bk_pattern_room){
        .ways = bk_arena_take(
            arena, (uint64_t)sizeof(bk_pattern_way) * ways_max, alignof(bk_pattern_way)),
        .marks = bk_arena_take(arena, (uint64_t)sizeof(uint64_t) * marks_words, alignof(uint64_t)),
        .ways_max = ways_max,
        .marks_words = marks_words,
        .run_shift = BK_RUN_SHIFT_USUAL,
    };
}

// What is known ----------------------------------------------------------------------------------

void bk_pattern_room_forget(bk_pattern_room *room) {
    BK_ASSERT(room->ways != NULL);
    BK_ASSERT(room->marks != NULL);
    room->kept = NULL;
    room->slow = NULL;
    room->slow_steps = 0;
    if (!room->has_known) return;
    for (uint32_t index = 0; index < BK_PATTERN_KNOWN_MAX; index += 1) room->known[index].op = NULL;
    room->has_known = false;
}

// After a match, what a pattern tried says nothing any more.
static void known_forget(bk_pattern_room *room, const bk_pattern *pattern) {
    BK_ASSERT(room->has_known);
    BK_ASSERT(pattern->ops_count > 0);
    // C only orders pointers of the same array, and these may be of another pattern, or NULL.
    const uintptr_t start = (uintptr_t)pattern->ops;
    const uintptr_t end = (uintptr_t)(pattern->ops + pattern->ops_count);
    for (uint32_t index = 0; index < BK_PATTERN_KNOWN_MAX; index += 1) {
        bk_pattern_known *known = &room->known[index];
        const uintptr_t op = (uintptr_t)known->op;
        if (known->op == NULL || op < start || op >= end) continue;
        known->has_tried = false;
    }
}

// What is known of the repetition where the match is now, or NULL.
static inline bk_pattern_known *known_find(matcher *self) {
    bk_pattern_known *known = &self->room->known[self->op % BK_PATTERN_KNOWN_MAX];
    BK_ASSERT(self->op < self->pattern->ops_count);
    BK_ASSERT(known->op == NULL || self->room->has_known);
    const bool is_here = known->op == &self->pattern->ops[self->op];
    // Its end may be before what is left of the text.
    return is_here && known->end <= self->size ? known : NULL;
}

// A repetition went from one place to another one, and it could not take more letters.
static bk_pattern_known *known_add(
    matcher *self, bk_pattern_known *known, uint32_t start, uint32_t end) {
    const uint32_t start_left = self->size - start;
    const uint32_t end_left = self->size - end;
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= self->size);
    if (known != NULL && known->end == end_left) {
        if (known->start < start_left) known->start = start_left;
        return known;
    }
    bk_pattern_known *added = &self->room->known[self->op % BK_PATTERN_KNOWN_MAX];
    *added = (bk_pattern_known){
        .op = &self->pattern->ops[self->op], .start = start_left, .end = end_left};
    self->room->has_known = true;
    return added;
}

// The window -------------------------------------------------------------------------------------

// How many bytes of the text go before the pieces.
static inline uint32_t before_bytes_of(const matcher *self) {
    return self->room->before.size_bytes;
}

// Takes the piece of the document that has the byte at a place, or the one before it.
static void window_move(matcher *self, uint32_t at, bool is_before) {
    BK_ASSERT(self->pieces != NULL);
    BK_ASSERT(is_before ? at > 0 : at < self->size);
    const uint32_t first = before_bytes_of(self);
    if ((is_before ? at - 1U : at) < first) {
        self->window = self->room->before.text;
        self->window_first = 0;
        self->window_bytes = first;
        return;
    }
    const bk_byte place = {self->pieces_start + at};
    const bk_chunk before = bk_reader_chunk_before(self->pieces, place);
    const bk_chunk after = bk_reader_chunk_after(self->pieces, place);
    const uint32_t most = at - first;
    const uint32_t before_bytes = before.size_bytes < most ? before.size_bytes : most;
    const uint32_t left = self->size - at;
    const uint32_t after_bytes = after.size_bytes < left ? after.size_bytes : left;
    const uint8_t *text = after.text;
    // Both are often two parts of the same piece. If not, the other one can wait.
    const bool is_joined = before_bytes > 0 && after_bytes > 0 &&
                           (uintptr_t)before.text + before.size_bytes == (uintptr_t)after.text;
    self->window_first = at;
    self->window_bytes = 0;
    if (is_before || is_joined) {
        text = &before.text[before.size_bytes - before_bytes];
        self->window_first = at - before_bytes;
        self->window_bytes = before_bytes;
    }
    if (!is_before || is_joined) self->window_bytes += after_bytes;
    self->window = text;
    BK_ASSERT(self->window_bytes > 0);
}

// The letter at a place, which is whole.
static inline const uint8_t *text_at(matcher *self, uint32_t at) {
    BK_ASSERT(at < self->size);
    if (at - self->window_first >= self->window_bytes) window_move(self, at, false);
    BK_ASSERT(at - self->window_first < self->window_bytes);
    return &self->window[at - self->window_first];
}

// The last byte of the letter before a place. The letter is whole.
static inline const uint8_t *text_before(matcher *self, uint32_t at) {
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= self->size);
    const uint32_t last = at - 1U;
    if (last - self->window_first >= self->window_bytes) window_move(self, at, true);
    return &self->window[last - self->window_first];
}

// Letters ----------------------------------------------------------------------------------------

static bool set_has_wide(const bk_pattern *pattern, const bk_pattern_set *set, uint32_t letter) {
    // A pattern of only ASCII has no ranges, and adding to NULL is not defined, not even zero.
    if (set->ranges_count == 0) return false;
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

static inline uint32_t letter_read(const uint8_t *text, uint32_t size) {
    BK_ASSERT(size > 1);
    BK_ASSERT(size <= BK_UTF8_LETTER_BYTES_MAX);
    uint32_t letter = text[0] & (0x7FU >> size);
    for (uint32_t index = 1; index < size; index += 1) {
        letter = (letter << 6U) | (text[index] & 0x3FU);
    }
    return letter;
}

// A place that it looked at. It only goes forward from one way back to the next one, so nobody else
// but them, and who looks further than where it is, has to say it.
static inline void reach_note(matcher *self, uint32_t at) {
    BK_ASSERT(at <= self->size);
    BK_ASSERT(self->room != NULL);
    if (at > self->room->reach) self->room->reach = at;
}

static uint32_t scan_point(matcher *self, uint32_t at) {
    const uint8_t *text = text_at(self, at);
    BK_ASSERT(at < self->size);
    BK_ASSERT(!bk_utf8_is_tail(*text));
    return *text < 0x80 ? *text : letter_read(text, letter_bytes(*text));
}

static inline uint32_t letter_before(matcher *self, uint32_t at) {
    const uint8_t *last = text_before(self, at);
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= self->size);
    uint32_t size = 1;
    while (size < at && bk_utf8_is_tail(*last)) {
        last -= 1;
        size += 1;
    }
    return at - size;
}

// How many bytes a letter has with all its marks.
static uint32_t whole_bytes(matcher *self, uint32_t at) {
    bk_grapheme state = {0};
    uint32_t end = at;
    BK_ASSERT(at < self->size);
    while (end < self->size) {
        if (bk_grapheme_next(&state, scan_point(self, end)) && end > at) break;
        end += letter_bytes(*text_at(self, end));
        self->steps += 1;
    }
    reach_note(self, end); // The letter after it had to be seen.
    BK_ASSERT(end > at);
    return end - at;
}

// Where the letter before a place starts, with its marks, and never before `least`.
static inline uint32_t whole_before(matcher *self, uint32_t at, uint32_t least) {
    BK_ASSERT(at > least);
    uint32_t start = letter_before(self, at);
    // Two letters of ASCII are never one, and this is nearly always so.
    if (start == least) return start;
    if (at - start == 1U && *text_before(self, start) < 0x80) return start;
    while (start > least) {
        const uint32_t before = letter_before(self, start);
        if (bk_grapheme_is_apart(scan_point(self, before), scan_point(self, start))) break;
        start = before;
        self->steps += 1;
    }
    BK_ASSERT(start >= least);
    while (true) {
        const uint32_t bytes = whole_bytes(self, start);
        if (start + bytes >= at) return start;
        start += bytes;
    }
}

// Whether a place is in the middle of what a person sees as one letter.
static bool place_is_inside(matcher *self, uint32_t at) {
    BK_ASSERT(at <= self->size);
    if (at == 0 || at == self->size || *text_at(self, at) < 0x80) return false;
    const uint32_t before = scan_point(self, letter_before(self, at));
    BK_ASSERT(before <= BK_PATTERN_POINT_MAX);
    if (bk_grapheme_is_apart(before, scan_point(self, at))) return false;
    // Two flags are four letters that go in pairs, so the ones before say which.
    const uint32_t start = whole_before(self, at, 0);
    return start + whole_bytes(self, start) > at;
}

// The same as `set_step`, with the marks of the letter. A match does not start with a set in the
// middle of one.
static uint32_t set_step_whole(matcher *self, const bk_pattern_set *set, uint32_t at) {
    const uint8_t *text = text_at(self, at);
    const uint8_t first = text[0];
    BK_ASSERT(set->takes_marks);
    if (first < 0x80) {
        if (!set_has_ascii(set, first)) return 0;
        // Two letters of ASCII are never one: a text has no `\r\n` inside.
        reach_note(self, at + 1U);
        const bool is_alone = at + 1U == self->size || *text_at(self, at + 1U) < 0x80;
        return is_alone ? 1U : whole_bytes(self, at);
    }
    if (set->ranges_count == 0) return 0;
    if (!set_has_wide(self->pattern, set, letter_read(text, letter_bytes(first)))) return 0;
    if (at == self->start && place_is_inside(self, at)) return 0;
    const uint32_t bytes = whole_bytes(self, at);
    BK_ASSERT(bytes >= letter_bytes(first));
    return bytes;
}

// How many bytes the letter at a place has if the set has it, or zero.
static inline uint32_t set_step(matcher *self, const bk_pattern_set *set, uint32_t at) {
    BK_ASSERT(at <= self->size);
    BK_ASSERT(set != NULL);
    if (at == self->size) return 0;
    if (set->takes_marks) return set_step_whole(self, set, at);
    const uint8_t *text = text_at(self, at);
    const uint8_t first = text[0];
    if (first < 0x80) return set_has_ascii(set, first) ? 1 : 0;
    if (set->ranges_count == 0) return 0;
    const uint32_t size = letter_bytes(first);
    return set_has_wide(self->pattern, set, letter_read(text, size)) ? size : 0;
}

static inline uint32_t set_step_to(
    matcher *self, const bk_pattern_set *set, uint32_t at, bool is_back) {
    BK_ASSERT(at <= self->size);
    BK_ASSERT(set != NULL);
    if (!is_back) return set_step(self, set, at);
    if (at == 0) return 0;
    if (!set->takes_marks) return set_step(self, set, letter_before(self, at));
    const uint32_t start = whole_before(self, at, 0);
    return set_step(self, set, start) > 0 ? at - start : 0;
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

// A way where it can go on later.
static inline bool way_open(matcher *self, uint32_t kind, uint32_t op, uint32_t at, uint32_t more) {
    BK_ASSERT(kind != WAY_GROUP);
    BK_ASSERT(kind != WAY_LOOP);
    if (!way_push(self, kind, op, at, more)) return false;
    self->ways_open = self->ways_count;
    return true;
}

static inline bool way_is_kept(const bk_pattern_way *way) {
    const uint32_t kind = way->op >> WAY_SHIFT;
    BK_ASSERT(kind <= WAY_LOOK);
    BK_ASSERT(WAY_GROUP + 1U == WAY_LOOP);
    return kind == WAY_GROUP || kind == WAY_LOOP;
}

// Something is going to change, and going back puts it as it was. That is only so if there is
// somewhere to go back to, and once after it: so a repetition of a group that never leaves a way
// open takes no room, however long it is.
static inline bool way_keep(matcher *self, uint32_t kind, uint32_t index, uint32_t value) {
    const uint32_t op = (kind << WAY_SHIFT) | index;
    BK_ASSERT(self->ways_open <= self->ways_count);
    BK_ASSERT(kind == WAY_GROUP || kind == WAY_LOOP);
    if (self->ways_open == 0) return true;
    for (uint32_t way = self->ways_open; way < self->ways_count; way += 1) {
        if (self->room->ways[way].op == op) return true;
    }
    return way_push(self, kind, index, value, 0);
}

// Finds the last way that is open again. If it is far, it is as if there were one here.
static inline void ways_settle(matcher *self) {
    uint32_t open = self->ways_count;
    BK_ASSERT(open <= self->room->ways_max);
    for (uint32_t step = 0; step < KEPT_NEAR && open > 0; step += 1) {
        if (!way_is_kept(&self->room->ways[open - 1U])) break;
        open -= 1;
    }
    self->ways_open = open;
    BK_ASSERT(self->ways_open <= self->ways_count);
}

// From now on, no step is tried twice in the same place. It is not possible if what happens later
// depends on more than the place. There is one bit for each step and place, from the start of the
// match as far as there is room.
static void marks_start(matcher *self) {
    BK_ASSERT(!self->is_marking);
    BK_ASSERT(self->can_mark);
    const uint32_t left = self->size - self->start + 1U;
    BK_ASSERT(self->room->marks_words <= UINT32_MAX >> 6U);
    const uint32_t places = (self->room->marks_words << 6U) / self->pattern->ops_count;
    self->marks_start = self->start;
    self->marks_size = places < left ? places : left;
    self->room->kept = NULL; // They were there.
    self->can_mark = self->marks_size > MARKS_PLACES_MIN || self->marks_size == left;
    if (!self->can_mark) return;
    const uint64_t bits = (uint64_t)self->pattern->ops_count * self->marks_size;
    bk_memory_zero(self->room->marks, ((bits + 63U) >> 6U) * sizeof(uint64_t));
    self->is_marking = true;
}

// Whether this step was never in this place. If it was, it already failed.
static inline bool mark_is_new(matcher *self, uint32_t op, uint32_t at) {
    if (!self->is_marking) {
        if (!self->can_mark || self->steps < self->steps_slow) return true;
        marks_start(self);
        if (!self->is_marking) return true;
    }
    // Inside of a lookahead, going on depends on where it started.
    if (self->look != BK_PLACE_NONE) return true;
    BK_ASSERT(at <= self->size);
    const uint32_t place = at - self->marks_start;
    if (place >= self->marks_size) return true;
    const uint64_t bit = ((uint64_t)op * self->marks_size) + place;
    BK_ASSERT(op < self->pattern->ops_count);
    BK_ASSERT((bit >> 6U) < self->room->marks_words);
    uint64_t *word = &self->room->marks[bit >> 6U];
    const uint64_t mask = UINT64_C(1) << (bit & 63U);
    if ((*word & mask) != 0) return false;
    *word |= mask;
    return true;
}

// Counts again from here how slow it is.
static void marks_forget(matcher *self) {
    const uint32_t letters = self->size < MARKS_AREA ? self->size : MARKS_AREA;
    BK_ASSERT(self->start <= self->size);
    BK_ASSERT(MARKS_AREA > MARKS_PLACES_MIN);
    self->is_marking = false;
    self->marks_start = self->start;
    self->steps_slow = self->steps + STEPS_BEFORE_MARKS + ((uint64_t)STEPS_PER_LETTER * letters);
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
        if (self->at == self->size || *text_at(self, self->at) != op->value) return false;
        self->at += 1;
        return true;
    }
    if (self->at == 0 || *text_before(self, self->at) != op->value) return false;
    self->at -= 1;
    return true;
}

static inline bool step_set(matcher *self, const bk_pattern_op *op) {
    const uint32_t size = set_step_to(self, &self->pattern->sets[op->value], self->at, op->is_back);
    BK_ASSERT(size <= self->size);
    if (size == 0) return false;
    self->at = op->is_back ? self->at - size : self->at + size;
    BK_ASSERT(self->at <= self->size);
    self->op += 1;
    return true;
}

// Remembers where a long repetition ends, and leaves open the letters that it can give back. What
// was tried before with the same end failed, so it goes on after that. False if it has to go back
// now.
static bool run_open_known(matcher *self, uint32_t at, uint32_t least_at) {
    const uint32_t least_left = self->size - least_at;
    bk_pattern_known *known = known_add(self, known_find(self), self->at, at);
    BK_ASSERT(least_at <= at);
    BK_ASSERT(at <= self->size);
    if (at == least_at || self->pattern->ops[self->op].kind == BK_OP_RUN_ALL) return true;
    // As with the marks: what comes later depends only on the place.
    if (!self->can_mark || self->look != BK_PLACE_NONE) {
        return way_open(self, WAY_RUN, self->op, at, least_at);
    }
    const bool has_tried = known->has_tried;
    const uint32_t tried = known->tried;
    if (has_tried && tried >= least_left) return false;
    known->has_tried = true;
    known->tried = least_left;
    self->has_tried = true;
    if (!has_tried) return way_open(self, WAY_RUN, self->op, at, least_at);
    (void)way_open(self, WAY_RUN, self->op, self->size - tried, least_at);
    return false;
}

// The end of the repetition, if it is known and all the letters up to it are of the set.
static uint32_t run_skip(const matcher *self, const bk_pattern_known *known, uint32_t at) {
    const uint32_t end = self->size - known->end;
    BK_ASSERT(known->end <= self->size);
    BK_ASSERT(at <= self->size);
    return at <= end && self->size - at <= known->start ? end : BK_PLACE_NONE;
}

// How many letters of ASCII a set has from a place on, up to some, in what is at hand of the text.
// Zero says nothing: who asks looks at the letter by itself.
static inline uint32_t run_ascii(
    matcher *self, const bk_pattern_set *set, uint32_t at, uint32_t letters_max) {
    BK_ASSERT(at <= self->size);
    BK_ASSERT(letters_max > 0);
    if (at == self->size) return 0;
    const uint8_t *text = text_at(self, at);
    const uint32_t left = self->window_first + self->window_bytes - at;
    const uint32_t limit = letters_max < left ? letters_max : left;
    uint32_t count = 0;
    while (count < limit && text[count] < 0x80 && set_has_ascii(set, text[count])) count += 1;
    if (!set->takes_marks || count == 0) return count;
    // The last one may have a mark after it.
    return count < left && text[count] < 0x80 ? count : count - 1U;
}

// As many letters as there are. A long text takes many turns, and all but the last one stay in the
// same op.
static inline bool step_run(matcher *self, const bk_pattern_op *op) {
    const bk_pattern_set *set = &self->pattern->sets[op->value];
    const uint32_t least = op->to >> 16U;
    const uint32_t limit = op->to & UINT16_MAX;
    const uint32_t most = limit == BK_PATTERN_NO_LIMIT ? UINT32_MAX : limit;
    uint32_t at = self->is_in_turn ? self->turn_at : self->at;
    uint32_t count = self->is_in_turn ? self->turn_count : 0;
    // It cannot give back what it has to have.
    uint32_t least_at = self->is_in_turn ? self->turn_least_at : at;
    BK_ASSERT(least <= most);
    const uint32_t count_before = count;
    const bool has_end = self->is_rest && most == UINT32_MAX && !op->is_back;
    const bk_pattern_known *known = has_end && self->room->has_known ? known_find(self) : NULL;
    // Where it looks at what is known, or where the turn ends.
    uint32_t count_stop = count + (known != NULL ? 0 : TURN_LETTERS);
    self->is_in_turn = false;
    while (count < most) {
        if (count == count_stop) {
            const bool can_skip = known != NULL && count >= least;
            const uint32_t end = can_skip ? run_skip(self, known, at) : BK_PLACE_NONE;
            if (end != BK_PLACE_NONE) {
                at = end;
                break;
            }
            self->is_in_turn = count - count_before == TURN_LETTERS;
            if (self->is_in_turn) break;
            count_stop += KNOWN_LETTERS;
        }
        if (!op->is_back) {
            // Up to where something else has to be done.
            uint32_t stop = count_stop < most ? count_stop : most;
            if (count < least && least < stop) stop = least;
            const uint32_t letters = run_ascii(self, set, at, stop - count);
            at += letters;
            count += letters;
            if (letters > 0 && count == least) least_at = at;
            if (count == stop) continue;
        }
        const uint32_t size = set_step_to(self, set, at, op->is_back);
        if (size == 0) break;
        at = op->is_back ? at - size : at + size;
        count += 1;
        if (count == least) least_at = at;
    }
    reach_note(self, at);
    self->steps += (count - count_before) >> self->room->run_shift;
    if (self->is_in_turn) {
        self->turn_at = at;
        self->turn_least_at = least_at;
        self->turn_count = count;
        return true;
    }
    if (self->pattern->has_hint && self->op == self->pattern->hint.run) self->first_end = at;
    if (count < least) return false;
    if (has_end && at - self->at >= KNOWN_BYTES_MIN) {
        if (!run_open_known(self, at, least_at)) return false;
    } else if (at != least_at && op->kind != BK_OP_RUN_ALL &&
               !way_open(self, WAY_RUN, self->op, at, least_at)) {
        return false;
    }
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
    uint32_t count = 0;
    BK_ASSERT(least <= most);
    for (; count < least; count += 1) {
        const uint32_t size = set_step_to(self, set, self->at, op->is_back);
        if (size == 0) break;
        self->at = op->is_back ? self->at - size : self->at + size;
    }
    BK_ASSERT(self->at <= self->size);
    self->steps += count >> self->room->run_shift;
    if (count < least) return false;
    const uint32_t more = most == BK_PATTERN_NO_LIMIT ? UINT32_MAX : most - least;
    if (more > 0 && !way_open(self, WAY_RUN, self->op, self->at, more)) return false;
    self->op += 1;
    return true;
}

// Whether something may match from an op on, by the letter at the place. If it says yes, nobody
// knows yet.
static inline bool op_may_go(matcher *self, uint32_t index) {
    const bk_pattern_op *op = &self->pattern->ops[index];
    for (uint32_t step = 0; step < OPS_AHEAD; step += 1) {
        if (op->kind == BK_OP_JUMP) {
            op = &self->pattern->ops[op->to];
        } else if (op->kind == BK_OP_SAVE || op->kind == BK_OP_CLEAR) {
            op += 1;
        } else {
            break;
        }
    }
    BK_ASSERT(op < self->pattern->ops + self->pattern->ops_count);
    BK_ASSERT(self->at <= self->size);
    if (op->is_back) return true;
    if (op->kind == BK_OP_BYTE) {
        return self->at < self->size && *text_at(self, self->at) == op->value;
    }
    if (op->kind == BK_OP_SET) return set_step(self, &self->pattern->sets[op->value], self->at) > 0;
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
    const uint32_t first = is_later ? op->to : self->op + 1U;
    const uint32_t second = is_later ? self->op + 1U : op->to;
    // A way that ends at its first letter is not left open. In most repetitions of a choice there
    // is only one that does not.
    if (!op_may_go(self, first)) {
        self->op = second;
        return true;
    }
    self->op = first;
    return !op_may_go(self, second) || way_open(self, WAY_OPEN, second, self->at, 0);
}

static inline bool step_save(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(self->at <= self->size);
    BK_ASSERT(op->value < 2U * BK_PATTERN_GROUPS_MAX);
    if (!way_keep(self, WAY_GROUP, op->value, self->places[op->value])) return false;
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
        if (!way_keep(self, WAY_GROUP, index, self->places[index])) return false;
        self->places[index] = BK_PLACE_NONE;
    }
    self->op += 1;
    return true;
}

// Whether the letter at a place is one of a word. Without looking at the case, `s` and `k` have
// one more way to be written.
static bool letter_is_word(const uint8_t *text, bool is_wide) {
    BK_ASSERT(!bk_utf8_is_tail(text[0]));
    if (text[0] < 0x80) return bk_byte_is_word(text[0]);
    if (!is_wide) return false;
    const uint32_t letter = letter_read(text, letter_bytes(text[0]));
    BK_ASSERT(letter >= 0x80);
    return letter == 0x17F || letter == 0x212A;
}

// Whether a line ends with a letter: only `\n`, as in the document, or all the ones of JavaScript.
static bool letter_is_break(const uint8_t *text, bool is_wide) {
    BK_ASSERT(!bk_utf8_is_tail(text[0]));
    BK_ASSERT(text[0] < 0xF8);
    if (text[0] == '\n') return true;
    if (!is_wide) return false;
    if (text[0] == '\r') return true;
    return text[0] == 0xE2 && text[1] == 0x80 && (text[2] == 0xA8 || text[2] == 0xA9);
}

// The kind of the letter that starts at a place, for the words of who runs the pattern.
static uint32_t letter_kind(matcher *self, uint32_t at) {
    const bk_pattern_words *words = &self->pattern->words;
    BK_ASSERT(at < self->size);
    BK_ASSERT(words->kind != NULL);
    return words->kind(words->context, scan_point(self, at));
}

// Whether a word starts or ends at a place. With whole letters, their marks are of no kind.
static bool step_word(matcher *self, const bk_pattern_op *op) {
    const uint32_t at = self->at;
    const bool is_whole = (self->pattern->flags & BK_PATTERN_WHOLE_LETTERS) != 0;
    BK_ASSERT(at <= self->size);
    BK_ASSERT(op->kind == BK_OP_WORD_START || op->kind == BK_OP_WORD_END);
    self->op += 1;
    if (is_whole && place_is_inside(self, at)) return false;
    const uint32_t after = at == self->size ? 0U : letter_kind(self, at);
    if (op->kind == BK_OP_WORD_START && after == 0) return false;
    uint32_t before = 0;
    if (at > 0) {
        const uint32_t start = is_whole ? whole_before(self, at, 0) : letter_before(self, at);
        before = letter_kind(self, start);
    }
    return before != after && (op->kind == BK_OP_WORD_START || before != 0);
}

static bool step_assert(matcher *self, const bk_pattern_op *op) {
    const uint32_t at = self->at;
    const bool is_start = at == 0;
    const bool is_end = at == self->size;
    const bool is_wide = op->value != 0;
    BK_ASSERT(at <= self->size);
    self->op += 1;
    switch (op->kind) {
    case BK_OP_TEXT_START:
        return is_start;
    case BK_OP_TEXT_END:
        return is_end;
    case BK_OP_LINE_START:
        return is_start || letter_is_break(text_at(self, letter_before(self, at)), is_wide);
    case BK_OP_LINE_END:
        return is_end || letter_is_break(text_at(self, at), is_wide);
    default:
        break;
    }
    BK_ASSERT(op->kind == BK_OP_EDGE || op->kind == BK_OP_NOT_EDGE);
    const bool before = !is_start &&
                        letter_is_word(text_at(self, letter_before(self, at)), is_wide);
    const bool after = !is_end && letter_is_word(text_at(self, at), is_wide);
    return (before != after) == (op->kind == BK_OP_EDGE);
}

// Whether both have the same bytes. The steps are of what was the same: most of the parts that a
// pattern compares are another text from the first letters on, however long they are.
static bool bytes_are_equal(
    matcher *self, const uint8_t *left, const uint8_t *right, uint32_t size) {
    BK_ASSERT(left != NULL);
    BK_ASSERT(right != NULL);
    for (uint32_t done = 0; done < size; done += EQUAL_BYTES_PER_STEP) {
        const uint32_t rest = size - done;
        const uint32_t part = rest < EQUAL_BYTES_PER_STEP ? rest : EQUAL_BYTES_PER_STEP;
        if (!bk_memory_is_equal(&left[done], &right[done], part)) return false;
        self->steps += 1;
    }
    return true;
}

// What follows a place, up to where its piece ends.
static bk_chunk chunk_after(const matcher *self, uint32_t at) {
    BK_ASSERT(self->pieces != NULL);
    BK_ASSERT(at <= self->size);
    const uint32_t first = before_bytes_of(self);
    if (at >= first) {
        return bk_reader_chunk_after(self->pieces, (bk_byte){self->pieces_start + at});
    }
    return (bk_chunk){.text = &self->room->before.text[at], .size_bytes = first - at};
}

// Whether two parts of the text have the same bytes.
static bool parts_are_equal(matcher *self, uint32_t left, uint32_t right, uint32_t size) {
    BK_ASSERT(left + size <= self->size);
    BK_ASSERT(right + size <= self->size);
    if (size == 0) return true;
    const uint32_t low = left < right ? left : right;
    const uint32_t high = left < right ? right : left;
    // Without pieces, the window is all the text.
    if (low >= self->window_first && high + size - self->window_first <= self->window_bytes) {
        return bytes_are_equal(self, &self->window[left - self->window_first],
            &self->window[right - self->window_first], size);
    }
    for (uint32_t done = 0; done < size;) {
        const bk_chunk one = chunk_after(self, left + done);
        const bk_chunk other = chunk_after(self, right + done);
        uint32_t part = one.size_bytes < other.size_bytes ? one.size_bytes : other.size_bytes;
        if (part > size - done) part = size - done;
        self->steps += PIECES_STEPS;
        if (!bytes_are_equal(self, one.text, other.text, part)) return false;
        done += part;
    }
    return true;
}

// Some letters of the text, as the window of the matcher.
typedef struct text_window {
    const uint8_t *text;
    uint32_t first;
    uint32_t bytes;
} text_window;

// For who goes over two parts of the text at the same time. They may be in two pieces, and one
// window would go from one to the other for each letter.
static void window_swap(matcher *self, text_window *other) {
    BK_ASSERT(other->text != NULL || other->bytes == 0);
    BK_ASSERT(self->window != NULL || self->window_bytes == 0);
    const text_window mine = {self->window, self->window_first, self->window_bytes};
    self->window = other->text;
    self->window_first = other->first;
    self->window_bytes = other->bytes;
    *other = mine;
}

static uint32_t letter_at(matcher *self, uint32_t at, uint32_t *size) {
    const uint8_t *text = text_at(self, at);
    BK_ASSERT(size != NULL);
    *size = letter_bytes(text[0]);
    BK_ASSERT(at + *size <= self->size);
    return *size == 1 ? text[0] : letter_read(text, *size);
}

// The text of a group again, in any case. The same letter may have another size.
static bool step_group_folded(matcher *self, uint32_t start, uint32_t end, bool is_back) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= self->size);
    uint32_t at = self->at;
    uint32_t group_at = is_back ? end : start;
    const bool is_unicode = (self->pattern->flags & BK_PATTERN_UNICODE) != 0;
    text_window of_group = {self->window, self->window_first, self->window_bytes};
    while (group_at != (is_back ? start : end)) {
        if (at == (is_back ? 0 : self->size)) return false;
        uint32_t group_size = 0;
        uint32_t size = 0;
        window_swap(self, &of_group);
        if (is_back) group_at = letter_before(self, group_at);
        const uint32_t wanted = letter_at(self, group_at, &group_size);
        window_swap(self, &of_group);
        if (is_back) at = letter_before(self, at);
        const uint32_t letter = letter_at(self, at, &size);
        if (!bk_set_letters_are_same(wanted, letter, is_unicode)) return false;
        self->steps += 1;
        if (!is_back) {
            group_at += group_size;
            at += size;
        }
    }
    self->at = at;
    return true;
}

static bool step_group(matcher *self, const bk_pattern_op *op) {
    const uint32_t place = op->value * 2U;
    const uint32_t start = self->places[place];
    const uint32_t end = self->places[place + 1U];
    self->op += 1;
    self->has_compared = true;
    // A group that did not take part is the same as nothing.
    if (start == BK_PLACE_NONE || end == BK_PLACE_NONE) return true;
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= self->size);
    const uint32_t size = end - start;
    reach_note(self, self->size);
    if (op->to != 0) {
        return step_group_folded(self, start, end, op->is_back);
    }
    if (op->is_back ? self->at < size : self->size - self->at < size) return false;
    const uint32_t from = op->is_back ? self->at - size : self->at;
    if (!parts_are_equal(self, start, from, size)) return false;
    self->at = op->is_back ? from : from + size;
    return true;
}

static bool step_loop(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(op->value < BK_PATTERN_LOOPS_MAX);
    uint32_t *start = &self->loops[op->value];
    self->op += 1;
    if (op->kind == BK_OP_LOOP_OUT) return *start != self->at;
    BK_ASSERT(op->kind == BK_OP_LOOP_IN);
    if (!way_keep(self, WAY_LOOP, op->value, *start)) return false;
    *start = self->at;
    return true;
}

// Lookahead and lookbehind -----------------------------------------------------------------------

static bool step_look(matcher *self, const bk_pattern_op *op) {
    BK_ASSERT(op->kind == BK_OP_LOOK || op->kind == BK_OP_LOOK_NOT);
    BK_ASSERT(op->to > self->op);
    reach_note(self, self->at);
    const uint32_t outer = self->look;
    self->look = self->ways_count;
    self->op += 1;
    return way_open(self, WAY_LOOK, self->op - 1U, self->at, outer);
}

// Whether a look that goes back from a place may start where it is now: the letter after the start
// is less than `limit` bytes back. As in Vim, the bytes start again from the end of the line
// before, and there is no line before that one.
static bool look_is_near(matcher *self, uint32_t from, uint32_t limit) {
    const bool is_whole = (self->pattern->flags & BK_PATTERN_WHOLE_LETTERS) != 0;
    uint32_t end = from;
    bool is_before = false;
    BK_ASSERT(limit > 0);
    BK_ASSERT(self->at <= from);
    for (uint32_t at = from; at > self->at;) {
        if (limit < BK_PATTERN_LOOK_FAR && end - at >= limit) return false;
        at = is_whole ? whole_before(self, at, 0) : letter_before(self, at);
        self->steps += 1;
        if (*text_at(self, at) != '\n') continue;
        if (is_before) return false;
        is_before = true;
        end = at;
    }
    return true;
}

// What is inside matched.
static bool step_look_end(matcher *self) {
    BK_ASSERT(self->look < self->ways_count);
    bk_pattern_way *ways = self->room->ways;
    const bk_pattern_way start = ways[self->look];
    const bk_pattern_op *op = &self->pattern->ops[start.op & OP_MASK];
    BK_ASSERT(start.op >> WAY_SHIFT == WAY_LOOK);
    if (op->value > 0 && !look_is_near(self, start.at, op->value)) return false;
    uint32_t kept = self->look;
    reach_note(self, self->at);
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
        if (!way_is_kept(&ways[index])) continue;
        ways[kept] = ways[index];
        kept += 1;
    }
    BK_ASSERT(kept < self->ways_count);
    self->ways_count = kept;
    ways_settle(self);
    self->look = start.more;
    self->at = start.at;
    self->op = op->to;
    return true;
}

// Going back -------------------------------------------------------------------------------------

// Where a run ends without its last letter. It never gives back what is before `least_at`.
static inline uint32_t run_give(
    matcher *self, const bk_pattern_op *op, uint32_t at, uint32_t least_at) {
    const bool is_whole = self->pattern->sets[op->value].takes_marks;
    BK_ASSERT(at != least_at);
    BK_ASSERT(op->kind == BK_OP_RUN);
    if (!op->is_back) {
        return is_whole ? whole_before(self, at, least_at) : letter_before(self, at);
    }
    const uint32_t bytes = is_whole ? whole_bytes(self, at) : letter_bytes(*text_at(self, at));
    return at + bytes < least_at ? at + bytes : least_at;
}

// A run gives one letter back, or a lazy one takes one more. False if it cannot, or if it has no
// steps left, and then the way is still there.
static bool back_run(matcher *self, bk_pattern_way *way) {
    const uint32_t index = way->op & OP_MASK;
    const bk_pattern_op *op = &self->pattern->ops[index];
    const bk_pattern_op *next = &self->pattern->ops[index + 1U];
    uint32_t at = way->at;
    BK_ASSERT(index + 1U < self->pattern->ops_count);
    if (op->kind == BK_OP_RUN) {
        BK_ASSERT(at != way->more);
        const bool is_known = next->kind == BK_OP_BYTE && !next->is_back && !op->is_back;
        bool is_there = false;
        do {
            at = run_give(self, op, at, way->more);
            self->steps += 1;
            // What comes next says at once where it makes no sense to go on.
            is_there = !is_known || at == way->more || *text_at(self, at) == next->value;
        } while (!is_there && self->steps < self->steps_max);
        way->at = at;
        if (!is_there) return false;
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
    if (!mark_is_new(self, index, at)) {
        self->steps += 1;
        // Who was here before took all the letters from here on, and failed.
        if (op->kind == BK_OP_RUN_LAZY && way->more == UINT32_MAX) self->ways_count -= 1;
        return false;
    }
    self->at = at;
    self->op = index + 1U;
    return true;
}

// Goes to the last way that was left open. False if there is none, or if it has no steps left and
// there still are some.
static bool step_back(matcher *self) {
    reach_note(self, self->at);
    while (self->ways_count > 0 && self->steps < self->steps_max) {
        bk_pattern_way *way = &self->room->ways[self->ways_count - 1U];
        const uint32_t kind = way->op >> WAY_SHIFT;
        const uint32_t index = way->op & OP_MASK;
        BK_ASSERT(kind <= WAY_LOOK);
        if (kind == WAY_RUN) {
            if (!back_run(self, way)) continue;
            ways_settle(self);
            return true;
        }
        self->ways_count -= 1;
        if (kind == WAY_OPEN) {
            self->op = index;
            self->at = way->at;
            ways_settle(self);
            return true;
        }
        if (kind == WAY_LOOK) {
            // What is inside did not match.
            const bk_pattern_op *op = &self->pattern->ops[index];
            self->look = way->more;
            if (op->kind == BK_OP_LOOK) continue;
            self->at = way->at;
            self->op = op->to;
            ways_settle(self);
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
    case BK_OP_RUN_ALL:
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
    case BK_OP_WORD_START:
    case BK_OP_WORD_END:
        return step_word(self, op);
    default:
        return step_assert(self, op);
    }
}

// Whether a match cannot end at a place: the letter before it has a mark there. The first letter of
// a line has none before.
static bool end_is_cut(matcher *self, uint32_t at) {
    BK_ASSERT(at <= self->size);
    if ((self->pattern->flags & BK_PATTERN_WHOLE_LETTERS) == 0) return false;
    reach_note(self, at);
    if (at == 0 || at == self->size || *text_at(self, at) < 0x80) return false;
    const bool is_mark = bk_grapheme_is_mark(scan_point(self, at));
    return is_mark && *text_before(self, at) != '\n';
}

// Whether a match cannot start where it did: in the middle of a letter. A set says so itself, but
// not inside of a `(?!`, so the ones of nothing are looked at here. The others start with a mark
// that the pattern has.
static bool start_is_cut(matcher *self) {
    BK_ASSERT(self->start <= self->size);
    BK_ASSERT(self->at <= self->size);
    if ((self->pattern->flags & BK_PATTERN_WHOLE_LETTERS) == 0) return false;
    return self->at == self->start && place_is_inside(self, self->start);
}

// Goes on with the match from one place.
static bk_match_result matcher_try(matcher *self) {
    BK_ASSERT(self->is_trying);
    BK_ASSERT(self->start <= self->size);
    const bk_pattern_op *ops = self->pattern->ops;
    while (true) {
        if (self->is_failing) {
            if (self->is_full) {
                BK_SEEN(PATTERN_FULL);
                return BK_MATCH_GAVE_UP;
            }
            if (!step_back(self)) return self->ways_count > 0 ? BK_MATCH_MORE : BK_MATCH_NONE;
            self->is_failing = false;
        }
        if (self->steps >= self->steps_max) return BK_MATCH_MORE;
        const bk_pattern_op *op = &ops[self->op];
        self->steps += 1;
        if (op->kind == BK_OP_END) {
            if (!start_is_cut(self) && !end_is_cut(self, self->at)) break;
            self->is_failing = true;
        } else if (op->kind == BK_OP_JUMP) {
            self->op = op->to;
        } else {
            self->is_failing = !step_one(self, op);
        }
    }
    BK_ASSERT(self->look == BK_PLACE_NONE);
    BK_ASSERT(self->op + 1U == self->pattern->ops_count);
    reach_note(self, self->at);
    self->places[0] = self->start;
    self->places[1] = self->at;
    return BK_MATCH_FOUND;
}

// Leaves behind the places where no match starts, not too many at once, and none from `limit` on.
static scan_result scan_first(matcher *self, uint32_t limit) {
    const uint64_t *first = self->pattern->first;
    const uint32_t left = limit - self->start;
    const uint32_t end = self->start + (left < SCAN_BYTES ? left : SCAN_BYTES);
    BK_ASSERT(self->start <= limit);
    BK_ASSERT(limit <= self->size);
    uint32_t at = self->start;
    while (at < end) {
        const uint8_t *text = text_at(self, at);
        const uint32_t window_left = self->window_first + self->window_bytes - at;
        const uint32_t count = window_left < end - at ? window_left : end - at;
        uint32_t index = 0;
        while (index < count && ((first[text[index] >> 6U] >> (text[index] & 63U)) & 1U) == 0) {
            if (self->is_anchored) return SCAN_END;
            index += 1;
        }
        at += index;
        if (index < count) break;
    }
    self->steps += (at - self->start) / SCAN_BYTES_PER_STEP;
    self->start = at;
    if (at < end) return SCAN_GOOD;
    if (at < limit) return SCAN_MORE;
    return at == self->size && self->pattern->may_be_empty ? SCAN_GOOD : SCAN_END;
}

// The first place before `end` that has the pair of the hint, or `end`.
static uint32_t needle_find(matcher *self, uint32_t from, uint32_t end) {
    const bk_byte_pair *pair = &self->pattern->hint.pair;
    BK_ASSERT(pair->ways > 0);
    BK_ASSERT(end + pair->distance <= self->size);
    uint32_t at = from;
    while (at < end) {
        const uint8_t *text = text_at(self, at);
        const uint32_t window_left = self->window_first + self->window_bytes - at;
        if (window_left > pair->distance) {
            const uint32_t places = window_left - pair->distance;
            const uint32_t count = places < end - at ? places : end - at;
            const uint32_t index = bk_bytes_find_pair(text, count, pair);
            at += index;
            if (index < count) return at;
            continue;
        }
        // The second byte is in another piece.
        const bool has_first = bk_bytes_have(pair->first, *text);
        if (has_first && bk_bytes_have(pair->last, *text_at(self, at + pair->distance))) return at;
        at += 1;
    }
    return end;
}

// Where the line of a place starts, or where it tries to match if that is later.
static uint32_t line_start(matcher *self, uint32_t place) {
    BK_ASSERT(place >= self->start);
    BK_ASSERT(place < self->size);
    BK_ASSERT(before_bytes_of(self) == 0);
    uint32_t at = place;
    while (at > self->start && *text_before(self, at) != '\n') {
        const bool is_far = place - at >= LINE_BYTES_NEAR && self->pieces != NULL;
        if (is_far && !bk_utf8_is_tail(*text_at(self, at))) {
            const bk_byte byte = {self->pieces_start + at};
            const uint32_t line = bk_reader_place(self->pieces, byte).of[BK_SUM_BREAKS];
            const bk_tree_sums sums = bk_reader_locate(self->pieces, BK_SUM_BREAKS, line);
            const uint32_t start = sums.of[BK_SUM_BYTES];
            BK_ASSERT(start <= byte.at);
            return start > self->pieces_start + self->start ? start - self->pieces_start
                                                            : self->start;
        }
        at -= 1;
    }
    return at;
}

// Looks for the pair of the hint from where it was. Then `is_needle` says whether it found one.
static scan_result scan_needle(matcher *self, uint32_t from) {
    const uint32_t distance = self->pattern->hint.pair.distance;
    BK_ASSERT(!self->is_needle);
    BK_ASSERT(from >= self->start);
    if (self->size < distance || from >= self->size - distance) return SCAN_END;
    const uint32_t end = self->size - distance;
    const uint32_t limit = end - from < NEEDLE_BYTES ? end : from + NEEDLE_BYTES;
    const uint32_t at = needle_find(self, from, limit);
    self->steps += 1U + ((at - from) / NEEDLE_BYTES_PER_STEP);
    self->needle_at = at;
    self->is_needle = at < limit;
    if (self->is_needle) return SCAN_GOOD;
    return at < end ? SCAN_MORE : SCAN_END;
}

// The next place where a match may start.
static scan_result matcher_scan(matcher *self) {
    const bk_pattern_hint *hint = &self->pattern->hint;
    BK_ASSERT(!self->is_trying);
    BK_ASSERT(self->start <= self->size);
    if (!self->pattern->has_hint || hint->pair.ways == 0 || self->is_anchored) {
        return scan_first(self, self->size);
    }
    if (hint->is_fixed) {
        self->is_needle = false;
        if (self->size - self->start < hint->offset) return SCAN_END;
        const scan_result result = scan_needle(self, self->start + hint->offset);
        if (result == SCAN_END) return SCAN_END;
        self->start = self->needle_at - hint->offset;
        if (result != SCAN_GOOD) return result;
        const uint8_t byte = *text_at(self, self->start);
        if (((self->pattern->first[byte >> 6U] >> (byte & 63U)) & 1U) != 0) return SCAN_GOOD;
        self->start += 1;
        return SCAN_MORE;
    }
    if (self->needle_at < self->start) {
        self->needle_at = self->start;
        self->is_needle = false;
    }
    if (!self->is_needle) {
        const scan_result result = scan_needle(self, self->needle_at);
        if (result != SCAN_GOOD) return result;
        const bool is_by_lines = (self->pattern->flags & BK_PATTERN_LINE_BY_LINE) != 0;
        if (is_by_lines) self->start = line_start(self, self->needle_at);
    }
    // No match starts after the pair that it has to have.
    const scan_result result = scan_first(self, self->needle_at + 1U);
    return result == SCAN_END ? SCAN_MORE : result;
}

static void matcher_start(matcher *self) {
    BK_ASSERT(!self->is_trying);
    BK_ASSERT(self->pattern->groups <= BK_PATTERN_GROUPS_MAX);
    for (uint32_t index = 0; index < 2U * self->pattern->groups; index += 1) {
        self->places[index] = BK_PLACE_NONE;
    }
    self->op = 0;
    self->at = self->start;
    self->ways_count = 0;
    self->ways_open = 0;
    self->look = BK_PLACE_NONE;
    self->is_trying = true;
    self->is_failing = false;
    self->is_in_turn = false;
    self->first_end = self->start;
    self->has_compared = false;
    const uint32_t area = self->is_marking ? self->marks_size : MARKS_AREA;
    if (self->start - self->marks_start >= area) marks_forget(self);
}

void bk_pattern_run_open(bk_pattern_run *run, const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text,
    // It is written later, through the run.
    // NOLINTNEXTLINE(readability-non-const-parameter)
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX]) {
    BK_ASSERT(text->from <= text->size_bytes);
    BK_ASSERT(text->text != NULL || text->pieces != NULL || text->size_bytes == 0);
    BK_ASSERT(text->text == NULL || text->pieces == NULL);
    const uint32_t before_bytes = text->before.size_bytes;
    BK_ASSERT(before_bytes <= text->size_bytes);
    BK_ASSERT(before_bytes == 0 || text->pieces != NULL);
    BK_ASSERT(before_bytes == 0 || (pattern->flags & BK_PATTERN_LINE_BY_LINE) == 0);
    BK_ASSERT(pattern->ops_count > 0);
    BK_ASSERT(pattern->groups <= BK_PATTERN_GROUPS_MAX);
    *run = (bk_pattern_run){
        .pattern = pattern,
        .room = room,
        .pieces = text->pieces,
        .places = places,
        .window = text->text,
        .window_bytes = text->pieces == NULL ? text->size_bytes : 0,
        .pieces_start = text->pieces_start - before_bytes,
        .size = text->size_bytes,
        .start = text->from,
        .is_anchored = text->is_anchored,
        .is_rest = text->is_rest,
        .can_mark = !pattern->has_references && pattern->loops == 0,
    };
    marks_forget(run);
    room->before = text->before;
    // Who looks for where it starts may go over all of it.
    room->reach = text->is_anchored ? text->from : text->size_bytes;
}

void bk_pattern_run_moved(bk_pattern_run *run) {
    BK_ASSERT(run->pattern != NULL);
    BK_ASSERT(run->pieces != NULL);
    run->window = NULL;
    run->window_first = 0;
    run->window_bytes = 0;
}

void bk_pattern_run_again(bk_pattern_run *run, uint32_t from) {
    BK_ASSERT(from >= run->start);
    BK_ASSERT(from <= run->size);
    run->start = from;
    run->is_trying = false;
    run->is_full = false;
    marks_forget(run);
}

bk_match_result bk_pattern_run_go(bk_pattern_run *run, uint64_t steps) {
    BK_ASSERT(steps > 0);
    BK_ASSERT(run->steps <= UINT64_MAX - steps);
    run->steps_max = run->steps + steps;
    while (run->steps < run->steps_max) {
        if (!run->is_trying) {
            const scan_result scanned = matcher_scan(run);
            if (scanned == SCAN_END) return BK_MATCH_NONE;
            if (scanned == SCAN_MORE) continue;
            matcher_start(run);
        }
        const bk_match_result result = matcher_try(run);
        if (result != BK_MATCH_NONE) return result;
        run->is_trying = false;
        if (run->is_anchored || run->start == run->size) return BK_MATCH_NONE;
        // From the other letters of a first repetition it would only do the same.
        const bool skips = run->first_end > run->start && !run->has_compared;
        run->start = skips ? run->first_end : run->start + 1U;
    }
    return BK_MATCH_MORE;
}

// The rest of a text ------------------------------------------------------------------------------

// Whether what a pattern does at a place is the same from any start before it. It sees nothing
// before its start, so only what it looks at there would change.
static bool pattern_is_free(const bk_pattern *pattern) {
    uint32_t first = 0;
    BK_ASSERT(pattern->ops_count > 0);
    // At the start of the pattern the start of the text is always there.
    while (pattern->ops[first].kind == BK_OP_SAVE || pattern->ops[first].kind == BK_OP_TEXT_START) {
        first += 1;
    }
    BK_ASSERT(first < pattern->ops_count);
    for (uint32_t index = first; index < pattern->ops_count; index += 1) {
        const bk_pattern_op *op = &pattern->ops[index];
        if (op->is_back || op->kind == BK_OP_TEXT_START || op->kind == BK_OP_LINE_START ||
            (op->kind >= BK_OP_EDGE && op->kind <= BK_OP_WORD_END)) {
            return false;
        }
    }
    return !pattern->has_references && pattern->loops == 0;
}

// Takes the marks that the pattern left at an earlier start.
static void run_rest_open(bk_pattern_run *run) {
    const bk_pattern_room *room = run->room;
    BK_ASSERT(run->is_rest);
    BK_ASSERT(!run->is_marking);
    BK_ASSERT(room->slow == run->pattern->ops);
    run->steps_slow = 0;
    // A rule may go back, to before the first place that has marks.
    if (room->kept != run->pattern->ops || room->kept_left < run->size) return;
    const uint32_t before = room->kept_left - run->size;
    if (before >= room->kept_size) return;
    run->marks_start = 0U - before;
    run->marks_size = room->kept_size;
    run->is_marking = true;
}

// Leaves them for the next start, if the pattern did not match.
static void run_rest_close(const bk_pattern_run *run, bk_match_result result) {
    bk_pattern_room *room = run->room;
    const bk_pattern *pattern = run->pattern;
    BK_ASSERT(run->is_rest);
    BK_ASSERT(run->start <= run->size);
    const bool is_slow = run->steps >= STEPS_SLOW;
    if (result != BK_MATCH_NONE || !pattern_is_free(pattern)) {
        if (room->has_known) known_forget(room, pattern);
        if (room->kept == pattern->ops) room->kept = NULL;
        if (room->slow == pattern->ops) room->slow = NULL;
        if (room->slow == NULL) room->slow_steps = 0;
        return;
    }
    if (run->is_marking) {
        room->kept = pattern->ops;
        room->kept_size = run->marks_size;
        room->kept_left = run->size - run->marks_start;
    }
    if (!is_slow || run->steps <= room->slow_steps || !run->can_mark) return;
    room->slow = pattern->ops;
    room->slow_steps = run->steps;
}

bk_match_result bk_pattern_match(const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text, uint32_t places[2U * BK_PATTERN_GROUPS_MAX]) {
    BK_ASSERT(room != NULL);
    bk_pattern_run run;
    BK_ASSERT(text->is_anchored || !text->is_rest);
    BK_ASSERT(text->from == 0 || !text->is_rest);
    BK_ASSERT(text->pieces == NULL || !text->is_rest);
    bk_pattern_run_open(&run, pattern, room, text, places);
    if (room->steps_left == 0) return BK_MATCH_GAVE_UP;
    if (text->is_rest && room->slow == pattern->ops) run_rest_open(&run);
    const bk_match_result result = bk_pattern_run_go(&run, room->steps_left);
    // Most of them end soon, and leave nothing.
    const bool leaves = run.steps >= STEPS_SLOW || run.has_tried || run.is_marking;
    if (text->is_rest && leaves) run_rest_close(&run, result);
    BK_ASSERT(result <= BK_MATCH_MORE);
    BK_ASSERT(room->reach <= text->size_bytes);
    room->steps_left -= run.steps < room->steps_left ? run.steps : room->steps_left;
    return result == BK_MATCH_MORE ? BK_MATCH_GAVE_UP : result;
}
