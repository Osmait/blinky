#include "base/bidi_model.h"

#include "base/arena.h"
#include "base/bidi.h"
#include "base/utf8.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LETTERS_MAX BIDI_MODEL_LETTERS_MAX
#define TEXT_MAX (LETTERS_MAX * 4U)
// Each part may be an isolate, which is two letters more, and some to close what it opened.
#define ITEMS_MAX (LETTERS_MAX * 4U)
#define PAIRS_MAX 63U
#define NONE UINT32_MAX
#define VIRTUAL UINT32_MAX
#define DEEP 40U // Letters that open something, all together.

typedef struct item {
    uint32_t point;
    uint32_t letter; // Of the text, or `VIRTUAL`.
    uint32_t level;
    bk_bidi_class first; // `Bidi_Class`.
    bk_bidi_class now;
    bool is_bracket;
    uint32_t deep_start; // Of the letters that have the level of this one.
    uint32_t deep;
} item;

typedef struct model {
    uint32_t points[LETTERS_MAX];
    uint32_t bytes[LETTERS_MAX]; // Where each letter starts.
    bool cuts[LETTERS_MAX + 1U];
    uint32_t count;
    uint8_t text[TEXT_MAX];
    uint32_t text_bytes;
    bool is_control_shown;
    uint32_t base;
    item items[ITEMS_MAX];
    uint32_t items_count;
    uint32_t sequence[ITEMS_MAX]; // The items of one isolating run sequence.
    uint32_t sequence_count;
    uint32_t levels[LETTERS_MAX]; // The answer, or `NONE` for what X9 takes away.
} model;

static const uint32_t letters[] = {'a', 'b', 0x05D0, 0x05D1, 0x0627, 0x0628, '1', '2', 0x0663, '+',
    '-', '$', '%', ',', ':', 0x0300, 0x200B, 0x2029, '\t', ' ', ' ', '!', '=', '(', ')', '[', ']',
    0x2329, 0x232A, 0x3008, 0x3009, 0x202A, 0x202B, 0x202C, 0x202C, 0x202D, 0x202E, 0x2066, 0x2067,
    0x2068, 0x2069, 0x2069, 0x061C, 0x200E, 0x200F, 0x4E00, 0x1F600, 0x01, 0x10A00, 0x1E900};
#define LETTERS (sizeof(letters) / sizeof(letters[0]))
#define ACTION_CUT 0U
#define ACTION_DEEP 1U
#define ACTIONS 2U

static bool is_isolate(bk_bidi_class kind) {
    return kind == BK_BIDI_LRI || kind == BK_BIDI_RLI || kind == BK_BIDI_FSI;
}

static bool is_embedding(bk_bidi_class kind) {
    return kind == BK_BIDI_LRE || kind == BK_BIDI_RLE || kind == BK_BIDI_LRO || kind == BK_BIDI_RLO;
}

static bool is_neutral(bk_bidi_class kind) {
    return kind == BK_BIDI_B || kind == BK_BIDI_S || kind == BK_BIDI_WS || kind == BK_BIDI_ON ||
           is_isolate(kind) || kind == BK_BIDI_PDI;
}

// The letters that move others are a box with a name in it when they are shown.
static bk_bidi_class class_of(const model *self, uint32_t point) {
    const bool is_mark = point == 0x061CU || point == 0x200EU || point == 0x200FU;
    const bool is_other = (point >= 0x202AU && point <= 0x202EU) ||
                          (point >= 0x2066U && point <= 0x2069U);
    if (self->is_control_shown && (is_mark || is_other)) return BK_BIDI_L;
    if (self->is_control_shown && point < ' ' && point != '\t') return BK_BIDI_ON;
    return bk_bidi_classify(point);
}

static void item_add(model *self, uint32_t point, uint32_t letter, bk_bidi_class kind) {
    TEST_CHECK(self->items_count < ITEMS_MAX);
    self->items[self->items_count] = (item){
        .point = point, .letter = letter, .first = kind, .now = kind};
    self->items_count += 1;
}

// BD9: the PDI of an isolate, or the end.
static uint32_t match_find(const model *self, uint32_t at) {
    uint32_t depth = 1;
    for (uint32_t next = at + 1U; next < self->items_count; next += 1) {
        if (is_isolate(self->items[next].first)) depth += 1;
        if (self->items[next].first == BK_BIDI_PDI) depth -= 1;
        if (self->items[next].first == BK_BIDI_B) return NONE;
        if (depth == 0) return next;
    }
    return NONE;
}

// A part from one letter to another. What it leaves open is closed in it, and what closes nothing
// of it does nothing.
static void part_add(model *self, uint32_t start, uint32_t end, bool has_cuts) {
    bool has_right = false;
    for (uint32_t at = start; at < end; at += 1) {
        const bk_bidi_class kind = class_of(self, self->points[at]);
        if (kind == BK_BIDI_R || kind == BK_BIDI_AL) has_right = true;
    }
    const bool is_apart = has_cuts && has_right;
    if (is_apart) item_add(self, 0, VIRTUAL, self->base == 0 ? BK_BIDI_LRI : BK_BIDI_RLI);
    uint32_t open = 0;
    for (uint32_t at = start; at < end; at += 1) {
        bk_bidi_class kind = class_of(self, self->points[at]);
        if (is_isolate(kind)) open += 1;
        if (kind == BK_BIDI_PDI && open == 0 && is_apart) {
            kind = BK_BIDI_ON;
        } else if (kind == BK_BIDI_PDI && open > 0) {
            open -= 1;
        }
        // Nothing in a part ends the paragraph of the others.
        if (kind == BK_BIDI_B && is_apart) kind = BK_BIDI_S;
        item_add(self, self->points[at], at, kind);
    }
    if (!is_apart) return;
    for (uint32_t index = 0; index <= open; index += 1) item_add(self, 0, VIRTUAL, BK_BIDI_PDI);
}

static void items_make(model *self) {
    bool has_cuts = false;
    for (uint32_t at = 1; at < self->count; at += 1) has_cuts = has_cuts || self->cuts[at];
    uint32_t start = 0;
    for (uint32_t at = 1; at <= self->count; at += 1) {
        if (at < self->count && !self->cuts[at]) continue;
        part_add(self, start, at, has_cuts);
        start = at;
    }
}

// Explicit levels ---------------------------------------------------------------------------------

typedef struct status {
    uint32_t level;
    bk_bidi_class override; // `BK_BIDI_ON` for none.
    bool is_isolate;
} status;

typedef struct explicit_state {
    status stack[BK_BIDI_DEPTH_MAX + 2U];
    uint32_t count;
    uint32_t isolates_over;
    uint32_t embeddings_over;
    uint32_t isolates;
} explicit_state;

static uint32_t level_next(uint32_t level, bool is_right) {
    const uint32_t next = level + 1U;
    return next % 2U == (is_right ? 1U : 0U) ? next : next + 1U;
}

static bool fsi_is_right(const model *self, uint32_t at) {
    uint32_t end = match_find(self, at);
    if (end == NONE) end = self->items_count;
    for (uint32_t next = at + 1U; next < end; next += 1) {
        const bk_bidi_class kind = self->items[next].first;
        if (kind == BK_BIDI_B) return false;
        if (kind == BK_BIDI_L) return false;
        if (kind == BK_BIDI_R || kind == BK_BIDI_AL) return true;
        if (is_isolate(kind)) {
            next = match_find(self, next);
            if (next == NONE) return false;
        }
    }
    return false;
}

static void x_open(explicit_state *state, item *found, bool is_right) {
    const uint32_t level = level_next(state->stack[state->count - 1U].level, is_right);
    const bool is_isolating = is_isolate(found->first);
    if (level <= BK_BIDI_DEPTH_MAX && state->isolates_over == 0 && state->embeddings_over == 0) {
        status next = {.level = level, .override = BK_BIDI_ON, .is_isolate = is_isolating};
        if (found->first == BK_BIDI_LRO) next.override = BK_BIDI_L;
        if (found->first == BK_BIDI_RLO) next.override = BK_BIDI_R;
        if (is_isolating) state->isolates += 1;
        state->stack[state->count] = next;
        state->count += 1;
    } else if (is_isolating) {
        state->isolates_over += 1;
    } else if (state->isolates_over == 0) {
        state->embeddings_over += 1;
    }
}

static void x_close_isolate(explicit_state *state) {
    if (state->isolates_over > 0) {
        state->isolates_over -= 1;
    } else if (state->isolates > 0) {
        state->embeddings_over = 0;
        while (!state->stack[state->count - 1U].is_isolate) state->count -= 1;
        state->count -= 1;
        state->isolates -= 1;
    }
}

static void x_close(explicit_state *state) {
    if (state->isolates_over > 0) return;
    if (state->embeddings_over > 0) {
        state->embeddings_over -= 1;
    } else if (state->count >= 2 && !state->stack[state->count - 1U].is_isolate) {
        state->count -= 1;
    }
}

// All of a part that is too deep has one level, and nothing in it is ordered.
static bool x_is_deep(model *self, const explicit_state *state, uint32_t at, uint32_t *close) {
    item *open = &self->items[at];
    if (open->letter != VIRTUAL || open->first == BK_BIDI_PDI) return false;
    const uint32_t level = level_next(
        state->stack[state->count - 1U].level, open->first == BK_BIDI_RLI);
    const bool is_over = state->isolates_over > 0 || state->embeddings_over > 0;
    if (level <= BK_BIDI_DEPTH_MAX && !is_over) return false;
    *close = match_find(self, at);
    TEST_CHECK(*close != NONE);
    for (uint32_t next = at + 1U; next < *close; next += 1) {
        if (self->items[next].letter != VIRTUAL) open->deep += 1;
        self->items[next].first = BK_BIDI_BN;
    }
    open->deep_start = self->items[at + 1U].letter;
    return true;
}

static void x_level(const explicit_state *state, item *found) {
    const status *last = &state->stack[state->count - 1U];
    found->level = last->level;
    if (last->override != BK_BIDI_ON) found->now = last->override;
}

// X1 to X8.
static void explicit_levels(model *self) {
    explicit_state state = {.count = 1};
    state.stack[0] = (status){.level = self->base, .override = BK_BIDI_ON};
    for (uint32_t at = 0; at < self->items_count; at += 1) {
        item *found = &self->items[at];
        const bk_bidi_class kind = found->first;
        uint32_t close = 0;
        if (x_is_deep(self, &state, at, &close)) {
            x_level(&state, found);
            x_level(&state, &self->items[close]);
            at = close;
        } else if (is_embedding(kind)) {
            x_open(&state, found, kind == BK_BIDI_RLE || kind == BK_BIDI_RLO);
        } else if (is_isolate(kind)) {
            x_level(&state, found);
            const bool is_right = kind == BK_BIDI_FSI ? fsi_is_right(self, at)
                                                      : kind == BK_BIDI_RLI;
            x_open(&state, found, is_right);
        } else if (kind == BK_BIDI_PDI) {
            x_close_isolate(&state);
            x_level(&state, found);
        } else if (kind == BK_BIDI_PDF) {
            x_close(&state);
        } else if (kind == BK_BIDI_B) {
            state.count = 1;
            state.isolates = 0;
            state.isolates_over = 0;
            state.embeddings_over = 0;
            found->level = self->base;
        } else if (kind != BK_BIDI_BN) {
            x_level(&state, found);
        }
    }
}

// X9.
static void explicit_remove(model *self) {
    uint32_t kept = 0;
    for (uint32_t at = 0; at < self->items_count; at += 1) {
        const bk_bidi_class kind = self->items[at].first;
        if (is_embedding(kind) || kind == BK_BIDI_PDF || kind == BK_BIDI_BN) continue;
        self->items[kept] = self->items[at];
        kept += 1;
    }
    self->items_count = kept;
}

// One sequence ------------------------------------------------------------------------------------

static item *item_at(model *self, uint32_t index) {
    TEST_CHECK(index < self->sequence_count);
    return &self->items[self->sequence[index]];
}

static bk_bidi_class direction_of(uint32_t level) {
    return level % 2U == 0 ? BK_BIDI_L : BK_BIDI_R;
}

static void weak_rules(model *self, bk_bidi_class before) {
    const uint32_t count = self->sequence_count;
    for (uint32_t at = 0; at < count; at += 1) { // W1
        item *own = item_at(self, at);
        if (own->now != BK_BIDI_NSM) continue;
        const bk_bidi_class last = at == 0 ? before : item_at(self, at - 1U)->now;
        own->now = is_isolate(last) || last == BK_BIDI_PDI ? BK_BIDI_ON : last;
    }
    for (uint32_t at = 0; at < count; at += 1) { // W2
        if (item_at(self, at)->now != BK_BIDI_EN) continue;
        for (uint32_t back = at; back > 0; back -= 1) {
            const bk_bidi_class kind = item_at(self, back - 1U)->now;
            if (kind == BK_BIDI_AL) item_at(self, at)->now = BK_BIDI_AN;
            if (kind == BK_BIDI_L || kind == BK_BIDI_R || kind == BK_BIDI_AL) break;
        }
    }
    for (uint32_t at = 0; at < count; at += 1) { // W3
        if (item_at(self, at)->now == BK_BIDI_AL) item_at(self, at)->now = BK_BIDI_R;
    }
    for (uint32_t at = 1; at + 1U < count; at += 1) { // W4
        item *own = item_at(self, at);
        const bk_bidi_class last = item_at(self, at - 1U)->now;
        if (last != item_at(self, at + 1U)->now) continue;
        if (last == BK_BIDI_EN && (own->now == BK_BIDI_ES || own->now == BK_BIDI_CS)) {
            own->now = BK_BIDI_EN;
        }
        if (last == BK_BIDI_AN && own->now == BK_BIDI_CS) own->now = BK_BIDI_AN;
    }
    for (uint32_t at = 0; at < count; at += 1) { // W5
        if (item_at(self, at)->now != BK_BIDI_ET) continue;
        uint32_t end = at;
        while (end < count && item_at(self, end)->now == BK_BIDI_ET) end += 1;
        const bool is_after = at > 0 && item_at(self, at - 1U)->now == BK_BIDI_EN;
        const bool is_before = end < count && item_at(self, end)->now == BK_BIDI_EN;
        if (is_after || is_before) item_at(self, at)->now = BK_BIDI_EN;
    }
    for (uint32_t at = 0; at < count; at += 1) { // W6
        item *own = item_at(self, at);
        const bk_bidi_class kind = own->now;
        if (kind == BK_BIDI_ES || kind == BK_BIDI_ET || kind == BK_BIDI_CS) {
            own->now = BK_BIDI_ON;
        }
    }
    bk_bidi_class strong = before; // W7
    for (uint32_t at = 0; at < count; at += 1) {
        item *own = item_at(self, at);
        if (own->now == BK_BIDI_L || own->now == BK_BIDI_R) strong = own->now;
        if (own->now == BK_BIDI_EN && strong == BK_BIDI_L) own->now = BK_BIDI_L;
    }
}

// For N0 to N2, the numbers go from right to left.
static bk_bidi_class strong_of(bk_bidi_class kind) {
    if (kind == BK_BIDI_EN || kind == BK_BIDI_AN) return BK_BIDI_R;
    return kind == BK_BIDI_L || kind == BK_BIDI_R ? kind : BK_BIDI_ON;
}

typedef struct bracket_pair {
    uint32_t open;
    uint32_t close;
} bracket_pair;

static int pair_compare(const void *left, const void *right) {
    const uint32_t a = ((const bracket_pair *)left)->open;
    const uint32_t b = ((const bracket_pair *)right)->open;
    if (a == b) return 0;
    return a < b ? -1 : 1;
}

// BD16.
static uint32_t pairs_find(model *self, bracket_pair pairs[LETTERS_MAX]) {
    struct {
        uint32_t key;
        uint32_t at;
    } stack[PAIRS_MAX];
    uint32_t depth = 0;
    uint32_t count = 0;
    for (uint32_t at = 0; at < self->sequence_count; at += 1) {
        const item *own = item_at(self, at);
        bk_bidi_bracket found;
        if (own->now != BK_BIDI_ON || own->letter == VIRTUAL) continue;
        if (!bk_bidi_bracket_find(own->point, &found)) continue;
        if (found.is_open) {
            if (depth == PAIRS_MAX) break;
            stack[depth].key = found.key;
            stack[depth].at = at;
            depth += 1;
            continue;
        }
        for (uint32_t open = depth; open > 0; open -= 1) {
            if (stack[open - 1U].key != found.key) continue;
            pairs[count] = (bracket_pair){.open = stack[open - 1U].at, .close = at};
            count += 1;
            depth = open - 1U;
            break;
        }
    }
    qsort(pairs, count, sizeof(pairs[0]), pair_compare);
    return count;
}

static void bracket_set(model *self, uint32_t at, bk_bidi_class kind) {
    item_at(self, at)->now = kind;
    for (uint32_t next = at + 1U; next < self->sequence_count; next += 1) {
        if (item_at(self, next)->first != BK_BIDI_NSM) return;
        item_at(self, next)->now = kind;
    }
}

static void bracket_rule(model *self, bk_bidi_class before, bk_bidi_class own) {
    static bracket_pair pairs[LETTERS_MAX];
    const uint32_t count = pairs_find(self, pairs);
    const bk_bidi_class other = own == BK_BIDI_L ? BK_BIDI_R : BK_BIDI_L;
    for (uint32_t index = 0; index < count; index += 1) {
        const bracket_pair *pair = &pairs[index];
        bool has_own = false;
        bool has_other = false;
        for (uint32_t at = pair->open + 1U; at < pair->close; at += 1) {
            const bk_bidi_class strong = strong_of(item_at(self, at)->now);
            if (strong == own) has_own = true;
            if (strong == other) has_other = true;
        }
        if (!has_own && !has_other) continue;
        bk_bidi_class kind = own;
        if (!has_own) {
            bk_bidi_class context = before;
            for (uint32_t back = pair->open; back > 0; back -= 1) {
                const bk_bidi_class strong = strong_of(item_at(self, back - 1U)->now);
                if (strong == BK_BIDI_ON) continue;
                context = strong;
                break;
            }
            if (context == other) kind = other;
        }
        bracket_set(self, pair->open, kind);
        bracket_set(self, pair->close, kind);
    }
}

// N1 and N2.
static void neutral_rules(
    model *self, bk_bidi_class before, bk_bidi_class after, bk_bidi_class own) {
    for (uint32_t at = 0; at < self->sequence_count; at += 1) {
        if (!is_neutral(item_at(self, at)->now)) continue;
        uint32_t end = at;
        while (end < self->sequence_count && is_neutral(item_at(self, end)->now)) end += 1;
        const bk_bidi_class left = at == 0 ? before : strong_of(item_at(self, at - 1U)->now);
        const bk_bidi_class right = end == self->sequence_count
                                        ? after
                                        : strong_of(item_at(self, end)->now);
        for (uint32_t set = at; set < end; set += 1) {
            item_at(self, set)->now = left == right ? left : own;
        }
    }
}

static uint32_t larger(uint32_t a, uint32_t b) {
    return a > b ? a : b;
}

// X10, from the first item of a sequence, whose items are chosen. `levels` are the explicit ones.
static void sequence_resolve(model *self, const uint32_t *levels) {
    const uint32_t first = self->sequence[0];
    const uint32_t last = self->sequence[self->sequence_count - 1U];
    const uint32_t level = levels[first];
    const uint32_t level_before = first == 0 ? self->base : levels[first - 1U];
    uint32_t level_after = last + 1U == self->items_count ? self->base : levels[last + 1U];
    if (is_isolate(self->items[last].first) && match_find(self, last) == NONE) {
        level_after = self->base;
    }
    const bk_bidi_class before = direction_of(larger(level, level_before));
    const bk_bidi_class after = direction_of(larger(level, level_after));
    weak_rules(self, before);
    bracket_rule(self, before, direction_of(level));
    neutral_rules(self, before, after, direction_of(level));
    for (uint32_t at = 0; at < self->sequence_count; at += 1) { // I1 and I2
        item *own = item_at(self, at);
        if (level % 2U == 0) {
            if (own->now == BK_BIDI_R) own->level = level + 1U;
            if (own->now == BK_BIDI_AN || own->now == BK_BIDI_EN) own->level = level + 2U;
        } else if (own->now != BK_BIDI_R) {
            own->level = level + 1U;
        }
    }
}

// The level runs, joined over what is inside of each isolate (BD13).
static void sequences_resolve(model *self) {
    static uint32_t levels[ITEMS_MAX];
    static bool is_taken[ITEMS_MAX];
    for (uint32_t at = 0; at < self->items_count; at += 1) {
        levels[at] = self->items[at].level;
        is_taken[at] = false;
    }
    for (uint32_t first = 0; first < self->items_count; first += 1) {
        if (is_taken[first]) continue;
        self->sequence_count = 0;
        uint32_t at = first;
        while (at != NONE) {
            uint32_t end = at;
            while (end < self->items_count && levels[end] == levels[at]) {
                self->sequence[self->sequence_count] = end;
                self->sequence_count += 1;
                is_taken[end] = true;
                end += 1;
            }
            at = is_isolate(self->items[end - 1U].first) ? match_find(self, end - 1U) : NONE;
        }
        sequence_resolve(self, levels);
    }
}

// The answer --------------------------------------------------------------------------------------

// L1, for the blanks before a tab. The ones at the end of a row are asked apart.
static void separators_reset(model *self) {
    for (uint32_t at = 0; at < self->count; at += 1) {
        const bk_bidi_class kind = class_of(self, self->points[at]);
        if (kind != BK_BIDI_S && kind != BK_BIDI_B) continue;
        self->levels[at] = self->base;
        for (uint32_t back = at; back > 0; back -= 1) {
            const bk_bidi_class blank = class_of(self, self->points[back - 1U]);
            const bool is_removed = is_embedding(blank) || blank == BK_BIDI_PDF ||
                                    blank == BK_BIDI_BN;
            if (is_removed) continue;
            if (blank != BK_BIDI_WS && !is_isolate(blank) && blank != BK_BIDI_PDI) break;
            self->levels[back - 1U] = self->base;
        }
    }
}

static void model_resolve(model *self) {
    self->items_count = 0;
    items_make(self);
    explicit_levels(self);
    explicit_remove(self);
    sequences_resolve(self);
    for (uint32_t at = 0; at < self->count; at += 1) self->levels[at] = NONE;
    for (uint32_t at = 0; at < self->items_count; at += 1) {
        const item *own = &self->items[at];
        if (own->letter != VIRTUAL) self->levels[own->letter] = own->level;
        for (uint32_t deep = 0; deep < own->deep; deep += 1) {
            const uint32_t letter = own->deep_start + deep;
            const bk_bidi_class kind = class_of(self, self->points[letter]);
            const bool is_removed = is_embedding(kind) || kind == BK_BIDI_PDF || kind == BK_BIDI_BN;
            if (!is_removed) self->levels[letter] = own->level;
        }
    }
    separators_reset(self);
}

static void letter_add(model *self, uint32_t point) {
    if (self->count == LETTERS_MAX) return;
    self->points[self->count] = point;
    self->bytes[self->count] = self->text_bytes;
    self->count += 1;
    self->text_bytes += bk_utf8_write(point, &self->text[self->text_bytes]);
}

static void letters_read(model *self, const uint8_t *actions, uint32_t action_count) {
    self->is_control_shown = (actions[0] & 6U) == 6U;
    self->base = actions[0] & 1U;
    for (uint32_t at = 1; at < action_count; at += 1) {
        const uint32_t action = actions[at] % (LETTERS + ACTIONS);
        if (action < LETTERS) letter_add(self, letters[action]);
        if (action == LETTERS + ACTION_CUT) self->cuts[self->count] = true;
        for (uint32_t deep = 0; action == LETTERS + ACTION_DEEP && deep < DEEP; deep += 1) {
            letter_add(self, deep % 2U == 0 ? 0x202AU : 0x2067U);
        }
    }
}

// The end of a row that is the whole line, and of the first half of it.
static void rows_check(const model *self, bk_bidi *bidi) {
    const uint32_t half = self->count / 2U;
    const uint32_t middle = self->bytes[half];
    bk_bidi_row_end(bidi, middle, self->text_bytes);
    bk_bidi_row_end(bidi, 0, middle);
    bool is_end = true;
    for (uint32_t at = self->count; at > 0; at -= 1) {
        if (at == half) is_end = true;
        const bk_bidi_class kind = class_of(self, self->points[at - 1U]);
        const bool is_blank = kind == BK_BIDI_WS || is_isolate(kind) || kind == BK_BIDI_PDI;
        const uint32_t level = self->levels[at - 1U];
        if (level != NONE && !is_blank) is_end = false;
        if (level == NONE) continue;
        const uint32_t expected = is_end ? self->base : level;
        TEST_CHECK(bk_bidi_level(bidi, self->bytes[at - 1U]) == expected);
    }
}

void bidi_model_run(const uint8_t *actions, uint32_t action_count) {
    if (action_count < 2) return;
    static model self;
    (void)memset(&self, 0, sizeof(self));
    letters_read(&self, actions, action_count);
    if (self.count == 0) return;
    model_resolve(&self);
    static _Alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[TEXT_MAX * 12U];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_bidi bidi = bk_bidi_create(&arena, TEXT_MAX);
    bk_bidi_open(&bidi, self.text, self.text_bytes, self.is_control_shown);
    for (uint32_t at = 0; at < self.count; at += 1) {
        if (self.cuts[at]) bk_bidi_cut(&bidi, self.bytes[at]);
    }
    // Who asks first may leave a line alone, and then nothing in it is turned around.
    if (self.base == 0 && !bk_bidi_is_needed(self.text, self.text_bytes)) {
        for (uint32_t at = 0; at < self.count; at += 1) {
            TEST_CHECK(self.levels[at] == NONE || self.levels[at] % 2U == 0);
        }
    }
    bk_bidi_resolve(&bidi, self.base);
    uint32_t before = self.base;
    for (uint32_t at = 0; at < self.count; at += 1) {
        const uint32_t level = bk_bidi_level(&bidi, self.bytes[at]);
        if (self.levels[at] != NONE) TEST_CHECK(level == self.levels[at]);
        // What X9 takes away goes with the letter before it, and so does the rest of a letter.
        if (self.levels[at] == NONE) TEST_CHECK(level == before);
        before = level;
        const uint32_t end = at + 1U < self.count ? self.bytes[at + 1U] : self.text_bytes;
        for (uint32_t byte = self.bytes[at]; byte < end; byte += 1) {
            TEST_CHECK(bk_bidi_level(&bidi, byte) == level);
        }
    }
    rows_check(&self, &bidi);
}

void bidi_model_levels(const bidi_model_line *line, uint32_t *levels) {
    static model self;
    (void)memset(&self, 0, sizeof(self));
    TEST_CHECK(line->count <= LETTERS_MAX);
    self.is_control_shown = line->is_control_shown;
    self.base = line->base;
    for (uint32_t at = 0; at < line->count; at += 1) {
        letter_add(&self, line->points[at]);
        self.cuts[at] = line->cuts[at];
    }
    model_resolve(&self);
    uint32_t last = self.base;
    for (uint32_t at = 0; at < line->count; at += 1) {
        if (self.levels[at] != NONE) last = self.levels[at];
        levels[at] = last;
    }
}
