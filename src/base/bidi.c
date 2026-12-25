#include "base/bidi.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/unicode_bidi.h"
#include "base/utf8.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NONE UINT32_MAX
#define PAIRS_MAX 63U // BD16.

// Something that is not letters for who orders them: a part that is an isolate, or a hint with a
// width of its own. It is its first byte, and as neutral as a blank.
#define CLASS_OBJECT BK_BIDI_CLASSES
#define CLASSES_ALL (BK_BIDI_CLASSES + 1U)

// A class takes five bits, and these are over it.
#define CLASS_MASK 31U
#define MARK_APART (1U << 5U) // A part that is an isolate starts here.
#define MARK_FIRST (1U << 6U) // Of its sequence.
#define MARK_CUT (1U << 7U)

#define CLASS_BIT(kind) (1U << (uint32_t)(kind))
#define CLASSES_ISOLATE (CLASS_BIT(BK_BIDI_LRI) | CLASS_BIT(BK_BIDI_RLI) | CLASS_BIT(BK_BIDI_FSI))
#define CLASSES_EMBEDDING                                                                          \
    (CLASS_BIT(BK_BIDI_LRE) | CLASS_BIT(BK_BIDI_RLE) | CLASS_BIT(BK_BIDI_LRO) |                    \
        CLASS_BIT(BK_BIDI_RLO))
#define CLASSES_NEUTRAL                                                                            \
    (CLASS_BIT(BK_BIDI_B) | CLASS_BIT(BK_BIDI_S) | CLASS_BIT(BK_BIDI_WS) | CLASS_BIT(BK_BIDI_ON) | \
        CLASS_BIT(BK_BIDI_PDI) | CLASS_BIT(CLASS_OBJECT) | CLASSES_ISOLATE)
#define CLASSES_BLANK (CLASS_BIT(BK_BIDI_WS) | CLASS_BIT(BK_BIDI_PDI) | CLASSES_ISOLATE)
// What X9 takes away. The other bytes of a letter are as these.
#define CLASSES_REMOVED (CLASS_BIT(BK_BIDI_BN) | CLASS_BIT(BK_BIDI_PDF) | CLASSES_EMBEDDING)
// What opens a level or closes one.
#define CLASSES_MOVING                                                                             \
    (CLASSES_EMBEDDING | CLASSES_ISOLATE | CLASS_BIT(BK_BIDI_PDF) | CLASS_BIT(BK_BIDI_PDI))

_Static_assert(CLASSES_ALL <= CLASS_MASK + 1U, "a class does not fit");

static bool class_is(uint32_t kind, uint32_t classes) {
    BK_ASSERT(kind < CLASSES_ALL);
    BK_ASSERT(classes != 0);
    return (classes & (1U << kind)) != 0;
}

bk_bidi_class bk_bidi_classify(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const uint32_t high = unicode_bidi_high[point >> 12U];
    const uint32_t middle = unicode_bidi_middle[(high * 64U) + ((point >> 6U) % 64U)];
    const uint32_t kind = unicode_bidi_low[(middle * 64U) + (point % 64U)];
    BK_ASSERT(kind < BK_BIDI_CLASSES);
    return (bk_bidi_class)kind;
}

bool bk_bidi_bracket_find(uint32_t point, bk_bidi_bracket *bracket) {
    uint32_t low = 0;
    uint32_t high = sizeof(unicode_bidi_brackets) / sizeof(unicode_bidi_brackets[0]);
    BK_ASSERT(bracket != NULL);
    BK_ASSERT(unicode_bidi_brackets[low][0] == '(');
    // Almost every letter that is asked for is a blank or a sign of code.
    if (point < 0x80U && ((point & 0x5FU) < 0x5BU || (point & 0x5FU) > 0x5DU) && point != '(' &&
        point != ')') {
        return false;
    }
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const uint32_t *found = unicode_bidi_brackets[middle];
        if (found[0] == point) {
            *bracket = (bk_bidi_bracket){.key = found[1], .is_open = found[2] == 1U};
            return true;
        }
        if (found[0] < point) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return false;
}

// A letter of the text, which is well formed. The short ones are read here, as this is what takes
// the most time.
static uint32_t point_at(const uint8_t *text) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(!bk_utf8_is_tail(text[0]));
    if (text[0] < 0x80U) return text[0];
    if (text[0] < 0xE0U) return ((text[0] & 0x1FU) << 6U) | (text[1] & 0x3FU);
    return bk_utf8_point(text);
}

bool bk_bidi_is_needed(const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    const uint32_t asked = CLASS_BIT(BK_BIDI_R) | CLASS_BIT(BK_BIDI_AL) | CLASS_BIT(BK_BIDI_AN) |
                           CLASS_BIT(BK_BIDI_RLE) | CLASS_BIT(BK_BIDI_RLO) | CLASS_BIT(BK_BIDI_RLI);
    uint32_t at = 0;
    while (at < bytes) {
        at += bk_utf8_forward_bytes(&text[at], bytes - at);
        if (at == bytes) return false;
        BK_ASSERT(!bk_utf8_is_tail(text[at]));
        if (class_is(bk_bidi_classify(point_at(&text[at])), asked)) return true;
        const uint32_t letter = bk_utf8_letter_bytes(&text[at], bytes - at);
        BK_ASSERT(letter > 0);
        at += letter;
    }
    return false;
}

void bk_bidi_seek_add(bk_bidi_seek *seek, uint32_t point) {
    BK_ASSERT(seek->isolates < UINT32_MAX);
    if (seek->is_found) return;
    const bk_bidi_class kind = bk_bidi_classify(point);
    if (class_is(kind, CLASSES_ISOLATE)) {
        seek->isolates += 1;
    } else if (kind == BK_BIDI_PDI) {
        if (seek->isolates > 0) seek->isolates -= 1;
    } else if (seek->isolates == 0) {
        seek->is_from_right = kind == BK_BIDI_R || kind == BK_BIDI_AL;
        seek->is_found = kind == BK_BIDI_L || seek->is_from_right;
    }
    BK_ASSERT(!seek->is_found || seek->isolates == 0);
}

// The line ----------------------------------------------------------------------------------------

bk_bidi bk_bidi_create(bk_arena *arena, uint32_t bytes_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(bytes_max < NONE / 2U);
    if (bytes_max == 0) return (bk_bidi){.bytes_max = 0};
    const uint64_t numbers = (uint64_t)bytes_max * sizeof(uint32_t);
    return (bk_bidi){.classes = bk_arena_take(arena, bytes_max, 1),
        .levels = bk_arena_take(arena, bytes_max, 1),
        .links = bk_arena_take(arena, numbers, alignof(uint32_t)),
        .pairs = bk_arena_take(arena, numbers, alignof(uint32_t)),
        .bytes_max = bytes_max};
}

// A control character that is shown is a box with its name in it. A tab is not one.
static bk_bidi_class shown_class(uint32_t point, bk_bidi_class kind) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(kind < BK_BIDI_CLASSES);
    if (class_is(kind, CLASSES_MOVING)) return BK_BIDI_L;
    if (point == 0x061CU || point == 0x200EU || point == 0x200FU) return BK_BIDI_L;
    return point < ' ' && point != '\t' ? BK_BIDI_ON : kind;
}

// The class that the letter at a byte had at the start.
static bk_bidi_class class_first(const bk_bidi *own, uint32_t at) {
    BK_ASSERT(at < own->bytes);
    BK_ASSERT(!bk_utf8_is_tail(own->text[at]));
    const uint32_t point = point_at(&own->text[at]);
    const bk_bidi_class kind = bk_bidi_classify(point);
    return own->is_control_shown ? shown_class(point, kind) : kind;
}

static uint32_t class_now(const bk_bidi *own, uint32_t at) {
    BK_ASSERT(at < own->bytes);
    const uint32_t kind = own->classes[at] & CLASS_MASK;
    BK_ASSERT(kind < CLASSES_ALL);
    return kind;
}

// The marks stay.
static void class_set(bk_bidi *own, uint32_t at, uint32_t kind) {
    BK_ASSERT(at < own->bytes);
    BK_ASSERT(kind < CLASSES_ALL);
    own->classes[at] = (uint8_t)((own->classes[at] & ~CLASS_MASK) | kind);
}

static void classes_read(bk_bidi *own, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= own->bytes);
    for (uint32_t at = start; at < end; at += 1) {
        if (bk_utf8_is_tail(own->text[at])) {
            own->classes[at] = BK_BIDI_BN;
            continue;
        }
        const bk_bidi_class kind = class_first(own, at);
        own->classes[at] = (uint8_t)kind;
        own->seen |= CLASS_BIT(kind);
        if (kind != BK_BIDI_ON || own->has_brackets) continue;
        bk_bidi_bracket found;
        own->has_brackets = bk_bidi_bracket_find(point_at(&own->text[at]), &found);
    }
}

void bk_bidi_open(bk_bidi *own, const uint8_t *text, uint32_t bytes, bool is_control_shown) {
    BK_ASSERT(bytes <= own->bytes_max);
    BK_ASSERT(text != NULL || bytes == 0);
    own->text = text;
    own->bytes = bytes;
    own->is_control_shown = is_control_shown;
    own->has_cuts = false;
    own->has_brackets = false;
    own->seen = 0;
    classes_read(own, 0, bytes);
}

void bk_bidi_cut(bk_bidi *own, uint32_t at) {
    BK_ASSERT(at <= own->bytes);
    if (at == 0 || at == own->bytes) return;
    BK_ASSERT(!bk_utf8_is_tail(own->text[at]));
    own->classes[at] |= MARK_CUT;
    own->has_cuts = true;
}

bool bk_bidi_is_cut(const bk_bidi *own, uint32_t at) {
    BK_ASSERT(at <= own->bytes);
    BK_ASSERT(own->bytes <= own->bytes_max);
    return at == 0 || at == own->bytes || (own->classes[at] & MARK_CUT) != 0;
}

// Explicit levels (X1 to X8) ----------------------------------------------------------------------

typedef struct explicit_entry {
    uint32_t isolate; // Where it was opened, or `NONE` for what is not one.
    uint8_t level;
    uint8_t override; // The class of what is inside, or `BK_BIDI_ON` for its own.
} explicit_entry;

typedef struct explicit_walk {
    bk_bidi *own;
    uint32_t start; // Of the part, and its end.
    uint32_t end;
    uint32_t count;
    uint32_t isolates; // That are open, and the ones that were too deep.
    uint32_t isolates_over;
    uint32_t embeddings_over;
    explicit_entry entries[BK_BIDI_DEPTH_MAX + 2U];
} explicit_walk;

static uint32_t level_after(uint32_t level, bool is_from_right) {
    BK_ASSERT(level <= BK_BIDI_DEPTH_MAX);
    const uint32_t next = level + 1U;
    const uint32_t found = next + ((next % 2U) ^ (is_from_right ? 1U : 0U));
    BK_ASSERT((found % 2U == 1U) == is_from_right);
    return found;
}

// The direction of an isolate that asks for the one of its first strong letter (X5c).
static bool isolate_is_from_right(const explicit_walk *walk, uint32_t at) {
    const bk_bidi *own = walk->own;
    uint32_t isolates = 0;
    BK_ASSERT(at < walk->end);
    BK_ASSERT(class_first(own, at) == BK_BIDI_FSI);
    for (uint32_t next = at + 1U; next < walk->end; next += 1) {
        const uint32_t kind = class_now(own, next);
        if (kind == BK_BIDI_B) return false;
        if (class_is(kind, CLASSES_ISOLATE)) {
            isolates += 1;
        } else if (kind == BK_BIDI_PDI) {
            if (isolates == 0) return false;
            isolates -= 1;
        } else if (isolates == 0) {
            if (kind == BK_BIDI_R || kind == BK_BIDI_AL) return true;
            if (kind == BK_BIDI_L) return false;
        }
    }
    return false;
}

static void explicit_open(explicit_walk *walk, uint32_t at, uint32_t kind) {
    const bool is_isolate = class_is(kind, CLASSES_ISOLATE);
    BK_ASSERT(walk->count > 0);
    BK_ASSERT(is_isolate || class_is(kind, CLASSES_EMBEDDING));
    if (walk->isolates_over > 0 || walk->embeddings_over > 0) {
        if (is_isolate) walk->isolates_over += 1;
        // Inside of an isolate that is too deep, nothing counts.
        if (!is_isolate && walk->isolates_over == 0) walk->embeddings_over += 1;
        return;
    }
    bool is_from_right = kind == BK_BIDI_RLE || kind == BK_BIDI_RLO || kind == BK_BIDI_RLI;
    if (kind == BK_BIDI_FSI) is_from_right = isolate_is_from_right(walk, at);
    const uint32_t level = level_after(walk->entries[walk->count - 1U].level, is_from_right);
    if (level > BK_BIDI_DEPTH_MAX) {
        walk->isolates_over += is_isolate ? 1U : 0U;
        walk->embeddings_over += is_isolate ? 0U : 1U;
        return;
    }
    explicit_entry entry = {
        .isolate = is_isolate ? at : NONE, .level = (uint8_t)level, .override = BK_BIDI_ON};
    if (kind == BK_BIDI_LRO) entry.override = BK_BIDI_L;
    if (kind == BK_BIDI_RLO) entry.override = BK_BIDI_R;
    walk->isolates += is_isolate ? 1U : 0U;
    walk->entries[walk->count] = entry;
    walk->count += 1;
}

// X6a. The letter that closes an isolate goes on with the sequence of the one that opened it.
static void explicit_close_isolate(explicit_walk *walk, uint32_t at) {
    BK_ASSERT(walk->count > 0);
    if (walk->isolates_over > 0) {
        walk->isolates_over -= 1;
        return;
    }
    if (walk->isolates == 0) return;
    walk->embeddings_over = 0;
    while (walk->entries[walk->count - 1U].isolate == NONE) walk->count -= 1;
    BK_ASSERT(walk->count > 1);
    const uint32_t opened = walk->entries[walk->count - 1U].isolate;
    walk->own->links[opened] = at;
    walk->own->pairs[at] = opened;
    walk->count -= 1;
    walk->isolates -= 1;
}

// X7.
static void explicit_close(explicit_walk *walk) {
    BK_ASSERT(walk->count > 0);
    BK_ASSERT(walk->isolates < walk->count);
    if (walk->isolates_over > 0) return;
    if (walk->embeddings_over > 0) {
        walk->embeddings_over -= 1;
    } else if (walk->count > 1 && walk->entries[walk->count - 1U].isolate == NONE) {
        walk->count -= 1;
    }
}

static void explicit_level(const explicit_walk *walk, uint32_t at, uint32_t kind) {
    const explicit_entry *last = &walk->entries[walk->count - 1U];
    bk_bidi *own = walk->own;
    BK_ASSERT(!class_is(kind, CLASSES_REMOVED));
    BK_ASSERT(last->level <= BK_BIDI_DEPTH_MAX);
    own->levels[at] = last->level;
    if (last->override != BK_BIDI_ON) {
        class_set(own, at, last->override);
    } else if (class_is(kind, CLASSES_NEUTRAL)) {
        // The blanks and the others are the same from here on, but for the ones of an isolate (W1).
        const bool is_isolate = class_is(kind, CLASSES_ISOLATE) || kind == BK_BIDI_PDI;
        if (!is_isolate && kind != CLASS_OBJECT) class_set(own, at, BK_BIDI_ON);
    }
}

// What is inside of a part goes one level more, in the direction of the line. If that is too deep,
// all the part has the level that the others give to it, and nothing in it is ordered.
static void explicit_apart(explicit_walk *walk, uint32_t at) {
    bk_bidi *own = walk->own;
    const explicit_entry *last = &walk->entries[walk->count - 1U];
    const uint32_t inside = level_after(last->level, own->base == 1U);
    const bool is_over = walk->isolates_over > 0 || walk->embeddings_over > 0;
    BK_ASSERT(class_now(own, at) == CLASS_OBJECT);
    BK_ASSERT(last->override < CLASSES_ALL);
    explicit_level(walk, at, CLASS_OBJECT);
    own->pairs[at] = is_over || inside > BK_BIDI_DEPTH_MAX ? NONE : inside;
}

static void explicit_run(explicit_walk *walk) {
    bk_bidi *own = walk->own;
    BK_ASSERT(walk->count == 1);
    BK_ASSERT(walk->start < walk->end);
    for (uint32_t at = walk->start; at < walk->end; at += 1) {
        const uint32_t kind = class_now(own, at);
        own->links[at] = NONE;
        if (kind == BK_BIDI_BN) continue;
        if ((own->classes[at] & MARK_APART) != 0) {
            explicit_apart(walk, at);
            continue;
        }
        own->pairs[at] = NONE;
        if (class_is(kind, CLASSES_EMBEDDING)) {
            explicit_open(walk, at, kind);
            class_set(own, at, BK_BIDI_BN);
        } else if (class_is(kind, CLASSES_ISOLATE)) {
            explicit_level(walk, at, kind);
            explicit_open(walk, at, kind);
        } else if (kind == BK_BIDI_PDI) {
            explicit_close_isolate(walk, at);
            explicit_level(walk, at, kind);
        } else if (kind == BK_BIDI_PDF) {
            explicit_close(walk);
            class_set(own, at, BK_BIDI_BN);
        } else if (kind == BK_BIDI_B) {
            // It ends a paragraph, and with it all that is open (X8).
            walk->count = 1;
            walk->isolates = 0;
            walk->isolates_over = 0;
            walk->embeddings_over = 0;
            explicit_level(walk, at, kind);
        } else {
            explicit_level(walk, at, kind);
        }
    }
}

// Sequences (BD13) --------------------------------------------------------------------------------

typedef struct sequence {
    bk_bidi *own;
    uint32_t first;
    uint32_t level;
    bk_bidi_class before; // The direction at its start, and at its end.
    bk_bidi_class after;
    bk_bidi_class inside; // Of its level.
} sequence;

// The letters of a level that are together are one sequence, which goes on after each isolate.
static void sequences_link(bk_bidi *own, uint32_t start, uint32_t end) {
    uint32_t last = NONE;
    BK_ASSERT(start < end);
    BK_ASSERT(end <= own->bytes);
    for (uint32_t at = start; at < end; at += 1) {
        const uint32_t kind = class_now(own, at);
        if (kind == BK_BIDI_BN) continue;
        const bool is_near = last != NONE && own->levels[last] == own->levels[at] &&
                             own->links[last] == NONE;
        // One that closes an isolate has its link already, and its class may be another by now.
        const uint32_t opened = own->pairs[at];
        const bool is_apart = (own->classes[at] & MARK_APART) != 0;
        const bool is_closing = !is_apart && opened != NONE && own->links[opened] == at;
        if (is_closing) {
            BK_ASSERT(own->levels[opened] == own->levels[at]);
        } else if (is_near) {
            own->links[last] = at;
        } else {
            own->classes[at] |= MARK_FIRST;
        }
        last = at;
    }
}

static bk_bidi_class direction_of(uint32_t level) {
    BK_ASSERT(level <= BK_BIDI_DEPTH_MAX + 1U);
    return level % 2U == 0 ? BK_BIDI_L : BK_BIDI_R;
}

// Numbers go from right to left here.
static bk_bidi_class strong_of(uint32_t kind) {
    BK_ASSERT(kind < CLASSES_ALL);
    BK_ASSERT(kind != BK_BIDI_AL); // W3.
    if (kind == BK_BIDI_EN || kind == BK_BIDI_AN) return BK_BIDI_R;
    return kind == BK_BIDI_L || kind == BK_BIDI_R ? (bk_bidi_class)kind : BK_BIDI_ON;
}

// W1, W2 and W3.
static void weak_marks(const sequence *all) {
    bk_bidi *own = all->own;
    uint32_t last = all->before;
    uint32_t strong = all->before;
    BK_ASSERT(all->first < own->bytes);
    for (uint32_t at = all->first; at != NONE; at = own->links[at]) {
        uint32_t kind = class_now(own, at);
        const bool is_after_isolate = class_is(last, CLASSES_ISOLATE) || last == BK_BIDI_PDI;
        if (kind == BK_BIDI_NSM) kind = is_after_isolate ? BK_BIDI_ON : last;
        last = kind;
        if (kind == BK_BIDI_L || kind == BK_BIDI_R || kind == BK_BIDI_AL) strong = kind;
        if (kind == BK_BIDI_EN && strong == BK_BIDI_AL) kind = BK_BIDI_AN;
        if (kind == BK_BIDI_AL) kind = BK_BIDI_R;
        class_set(own, at, kind);
        BK_ASSERT(kind != BK_BIDI_NSM);
    }
}

// W4 and W5.
static void weak_separators(const sequence *all) {
    bk_bidi *own = all->own;
    uint32_t last = BK_BIDI_ON; // As W4 left it, and then as W5 did.
    uint32_t last_sign = BK_BIDI_ON;
    uint32_t signs = NONE; // The first `ET` of the ones that are together.
    BK_ASSERT(all->first < own->bytes);
    BK_ASSERT(all->before == BK_BIDI_L || all->before == BK_BIDI_R);
    for (uint32_t at = all->first; at != NONE; at = own->links[at]) {
        uint32_t kind = class_now(own, at);
        const uint32_t next = own->links[at];
        const bool is_common = kind == BK_BIDI_CS;
        const bool is_joining = last == BK_BIDI_EN ? is_common || kind == BK_BIDI_ES
                                                   : last == BK_BIDI_AN && is_common;
        if (is_joining && next != NONE && class_now(own, next) == last) kind = last;
        last = kind;
        if (kind == BK_BIDI_ET && last_sign == BK_BIDI_EN) kind = BK_BIDI_EN;
        if (kind == BK_BIDI_ET && signs == NONE) signs = at;
        if (kind == BK_BIDI_EN && signs != NONE) {
            for (uint32_t sign = signs; sign != at; sign = own->links[sign]) {
                class_set(own, sign, BK_BIDI_EN);
            }
        }
        if (kind != BK_BIDI_ET) signs = NONE;
        class_set(own, at, kind);
        last_sign = kind;
    }
}

// W6 and W7.
static void weak_rest(const sequence *all) {
    bk_bidi *own = all->own;
    const uint32_t others = CLASS_BIT(BK_BIDI_ES) | CLASS_BIT(BK_BIDI_ET) | CLASS_BIT(BK_BIDI_CS);
    uint32_t strong = all->before;
    BK_ASSERT(strong == BK_BIDI_L || strong == BK_BIDI_R);
    for (uint32_t at = all->first; at != NONE; at = own->links[at]) {
        const uint32_t kind = class_now(own, at);
        if (kind == BK_BIDI_L || kind == BK_BIDI_R) strong = kind;
        if (kind == BK_BIDI_EN && strong == BK_BIDI_L) class_set(own, at, BK_BIDI_L);
        if (class_is(kind, others)) class_set(own, at, BK_BIDI_ON);
    }
    BK_ASSERT(all->first < own->bytes);
}

// Brackets (N0) -----------------------------------------------------------------------------------

// BD16: each one that opens a pair gets where it is closed. False if there is none.
static bool bidi_brackets_find(const sequence *all) {
    bk_bidi *own = all->own;
    struct {
        uint32_t key;
        uint32_t at;
    } open[PAIRS_MAX];
    uint32_t depth = 0;
    bool has_pairs = false;
    BK_ASSERT(all->first < own->bytes);
    for (uint32_t at = all->first; at != NONE; at = own->links[at]) {
        if (class_now(own, at) != BK_BIDI_ON) continue;
        bk_bidi_bracket found;
        if (!bk_bidi_bracket_find(point_at(&own->text[at]), &found)) continue;
        if (found.is_open) {
            if (depth == PAIRS_MAX) return has_pairs;
            open[depth].key = found.key;
            open[depth].at = at;
            depth += 1;
            continue;
        }
        BK_ASSERT(depth <= PAIRS_MAX);
        uint32_t last = depth;
        while (last > 0 && open[last - 1U].key != found.key) last -= 1;
        if (last == 0) continue;
        depth = last - 1U;
        BK_ASSERT(open[depth].at < at);
        own->pairs[open[depth].at] = at;
        has_pairs = true;
    }
    return has_pairs;
}

// The marks over a bracket go with it.
static void bracket_set(bk_bidi *own, uint32_t at, bk_bidi_class kind) {
    BK_ASSERT(kind == BK_BIDI_L || kind == BK_BIDI_R);
    class_set(own, at, kind);
    for (uint32_t next = own->links[at]; next != NONE; next = own->links[next]) {
        if (class_now(own, next) == CLASS_OBJECT) return;
        if (class_first(own, next) != BK_BIDI_NSM) return;
        class_set(own, next, kind);
    }
    BK_ASSERT(at < own->bytes);
}

static void brackets_resolve(const sequence *all) {
    bk_bidi *own = all->own;
    bk_bidi_class strong = all->before;
    BK_ASSERT(all->first < own->bytes);
    for (uint32_t at = all->first; at != NONE; at = own->links[at]) {
        const uint32_t close = own->pairs[at];
        if (class_now(own, at) == BK_BIDI_ON && close != NONE) {
            bool has_inside = false;
            bool has_other = false;
            for (uint32_t next = own->links[at]; next != close; next = own->links[next]) {
                BK_ASSERT(next != NONE);
                const bk_bidi_class found = strong_of(class_now(own, next));
                has_inside = has_inside || found == all->inside;
                has_other = has_other || (found != all->inside && found != BK_BIDI_ON);
                if (has_inside) break;
            }
            // What is inside goes the other way, and so does what is before.
            const bool is_other = !has_inside && has_other && strong != all->inside;
            const bk_bidi_class kind = is_other ? strong : all->inside;
            if (has_inside || has_other) bracket_set(own, at, kind);
            if (has_inside || has_other) bracket_set(own, close, kind);
        }
        const bk_bidi_class now = strong_of(class_now(own, at));
        if (now != BK_BIDI_ON) strong = now;
    }
}

// Neutrals (N1 and N2), and the levels ------------------------------------------------------------

static void neutrals_resolve(const sequence *all) {
    bk_bidi *own = all->own;
    bk_bidi_class strong = all->before;
    uint32_t first = NONE; // Of the neutrals that are together.
    uint32_t at = all->first;
    BK_ASSERT(at < own->bytes);
    bool is_over = false;
    while (!is_over) {
        is_over = at == NONE;
        const uint32_t kind = is_over ? (uint32_t)all->after : class_now(own, at);
        if (class_is(kind, CLASSES_NEUTRAL)) {
            if (first == NONE) first = at;
        } else {
            const bk_bidi_class next = strong_of(kind);
            const bk_bidi_class between = strong == next ? next : all->inside;
            while (first != NONE && first != at) {
                class_set(own, first, between);
                first = own->links[first];
            }
            first = NONE;
            strong = next;
        }
        if (!is_over) at = own->links[at];
    }
    BK_ASSERT(first == NONE);
}

// Each step is only for some classes, and most lines have few of them.
static void sequence_resolve(const sequence *all) {
    const uint32_t separators = CLASS_BIT(BK_BIDI_ES) | CLASS_BIT(BK_BIDI_ET) |
                                CLASS_BIT(BK_BIDI_CS);
    const uint32_t seen = all->own->seen;
    BK_ASSERT(all->first < all->own->bytes);
    BK_ASSERT(seen != 0);
    if ((seen & (CLASS_BIT(BK_BIDI_NSM) | CLASS_BIT(BK_BIDI_AL))) != 0) weak_marks(all);
    if ((seen & separators) != 0) weak_separators(all);
    if ((seen & (separators | CLASS_BIT(BK_BIDI_EN))) != 0) weak_rest(all);
    if (all->own->has_brackets && bidi_brackets_find(all)) brackets_resolve(all);
    neutrals_resolve(all);
}

// The explicit level of what comes after the last letter of a sequence, or the one of the part.
static uint32_t bidi_level_next(const bk_bidi *own, uint32_t last, uint32_t end, uint32_t base) {
    BK_ASSERT(last < end);
    // An isolate that nobody closed goes on to the end (X10).
    const bool is_apart = (own->classes[last] & MARK_APART) != 0;
    if (!is_apart && class_is(class_first(own, last), CLASSES_ISOLATE)) return base;
    for (uint32_t at = last + 1U; at < end; at += 1) {
        if (class_now(own, at) != BK_BIDI_BN) return own->levels[at];
    }
    BK_ASSERT(end <= own->bytes);
    return base;
}

static void sequences_resolve(bk_bidi *own, uint32_t start, uint32_t end, uint32_t base) {
    uint32_t before = base;
    BK_ASSERT(start < end);
    BK_ASSERT(base <= BK_BIDI_DEPTH_MAX);
    for (uint32_t at = start; at < end; at += 1) {
        if (class_now(own, at) == BK_BIDI_BN) continue;
        const uint32_t level = own->levels[at];
        if ((own->classes[at] & MARK_FIRST) != 0) {
            uint32_t last = at;
            while (own->links[last] != NONE) last = own->links[last];
            const uint32_t after = bidi_level_next(own, last, end, base);
            const sequence all = {.own = own,
                .first = at,
                .level = level,
                .before = direction_of(level > before ? level : before),
                .after = direction_of(level > after ? level : after),
                .inside = direction_of(level)};
            sequence_resolve(&all);
        }
        before = level;
    }
}

// I1 and I2. What was taken away goes with the letter before it.
static void levels_finish(bk_bidi *own, uint32_t start, uint32_t end, uint32_t before) {
    BK_ASSERT(start < end);
    BK_ASSERT(before <= BK_BIDI_DEPTH_MAX + 1U);
    for (uint32_t at = start; at < end; at += 1) {
        const uint32_t kind = class_now(own, at);
        if (kind == BK_BIDI_BN) {
            own->levels[at] = (uint8_t)before;
            continue;
        }
        uint32_t level = own->levels[at];
        if (level % 2U == 1U) {
            level += kind == BK_BIDI_R ? 0U : 1U;
        } else {
            level += kind == BK_BIDI_R ? 1U : 0U;
            level += kind == BK_BIDI_EN || kind == BK_BIDI_AN ? 2U : 0U;
        }
        own->levels[at] = (uint8_t)level;
        before = level;
    }
}

// Parts -------------------------------------------------------------------------------------------

static uint32_t part_end(const bk_bidi *own, uint32_t start) {
    BK_ASSERT(start < own->bytes);
    uint32_t end = start + 1U;
    while (end < own->bytes && (own->classes[end] & MARK_CUT) == 0) end += 1;
    BK_ASSERT(end > start);
    return end;
}

// Each part with a letter from right to left is one thing for the others.
static void parts_mark(bk_bidi *own) {
    uint32_t start = 0;
    BK_ASSERT(own->has_cuts);
    while (start < own->bytes) {
        const uint32_t end = part_end(own, start);
        bool is_apart = false;
        for (uint32_t at = start; at < end && !is_apart; at += 1) {
            const uint32_t kind = class_now(own, at);
            is_apart = kind == BK_BIDI_R || kind == BK_BIDI_AL;
        }
        if (is_apart) {
            class_set(own, start, CLASS_OBJECT);
            own->classes[start] |= MARK_APART;
            for (uint32_t at = start + 1U; at < end; at += 1) class_set(own, at, BK_BIDI_BN);
        }
        start = end;
    }
    BK_ASSERT(start == own->bytes);
}

// The first step and the links of a part where no letter opens a level: all of it is one sequence.
// Most lines are so, and this is one look at each letter in place of three.
static void part_flat(bk_bidi *own, uint32_t start, uint32_t end, uint32_t base) {
    const uint32_t inside = level_after(base, own->base == 1U);
    uint32_t last = NONE;
    uint32_t first = NONE;
    BK_ASSERT(start < end);
    BK_ASSERT((own->seen & CLASSES_MOVING) == 0);
    for (uint32_t at = start; at < end; at += 1) {
        const uint32_t kind = class_now(own, at);
        if (kind == BK_BIDI_BN) continue;
        const bool is_apart = (own->classes[at] & MARK_APART) != 0;
        own->pairs[at] = is_apart && inside <= BK_BIDI_DEPTH_MAX ? inside : NONE;
        own->levels[at] = (uint8_t)base;
        if (!is_apart && class_is(kind, CLASSES_NEUTRAL)) class_set(own, at, BK_BIDI_ON);
        if (last == NONE) first = at;
        if (last != NONE) own->links[last] = at;
        last = at;
    }
    if (last == NONE) return;
    own->links[last] = NONE;
    const bk_bidi_class direction = direction_of(base);
    const sequence all = {.own = own,
        .first = first,
        .level = base,
        .before = direction,
        .after = direction,
        .inside = direction};
    sequence_resolve(&all);
}

static void part_resolve(bk_bidi *own, uint32_t start, uint32_t end, uint32_t base) {
    BK_ASSERT(start < end);
    BK_ASSERT(base <= BK_BIDI_DEPTH_MAX);
    if ((own->seen & CLASSES_MOVING) == 0) {
        part_flat(own, start, end, base);
        return;
    }
    explicit_walk walk = {.own = own, .start = start, .end = end, .count = 1};
    walk.entries[0] = (explicit_entry){
        .isolate = NONE, .level = (uint8_t)base, .override = BK_BIDI_ON};
    explicit_run(&walk);
    sequences_link(own, start, end);
    sequences_resolve(own, start, end, base);
}

// L1, for the blanks before a tab.
static void separators_reset(bk_bidi *own) {
    uint32_t blanks = NONE; // Where they start.
    BK_ASSERT(own->base <= 1U);
    if ((own->seen & (CLASS_BIT(BK_BIDI_S) | CLASS_BIT(BK_BIDI_B))) == 0) return;
    for (uint32_t at = 0; at < own->bytes; at += 1) {
        const bk_bidi_class kind = bk_utf8_is_tail(own->text[at]) ? BK_BIDI_BN
                                                                  : class_first(own, at);
        if (class_is(kind, CLASSES_REMOVED)) {
            own->levels[at] = at == 0 ? (uint8_t)own->base : own->levels[at - 1U];
            continue;
        }
        const bool is_blank = class_is(kind, CLASSES_BLANK);
        if (is_blank && blanks == NONE) blanks = at;
        if (kind == BK_BIDI_S || kind == BK_BIDI_B) {
            const uint32_t first = blanks == NONE ? at : blanks;
            for (uint32_t set = first; set <= at; set += 1) own->levels[set] = (uint8_t)own->base;
        }
        if (!is_blank) blanks = NONE;
    }
    BK_ASSERT(blanks == NONE || blanks < own->bytes);
}

// A part that is too deep is still one thing. What X9 takes away at its start goes with the letter
// before the part, so its class and its level go to the first letter that stays.
static void part_whole(bk_bidi *own, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(own->pairs[start] == NONE);
    uint32_t first = start;
    while (
        bk_utf8_is_tail(own->text[first]) || class_is(class_first(own, first), CLASSES_REMOVED)) {
        first += 1;
        BK_ASSERT(first < end); // Some letter of it goes from right to left.
    }
    if (first == start) return;
    class_set(own, first, class_now(own, start));
    own->levels[first] = own->levels[start];
    class_set(own, start, BK_BIDI_BN);
}

// What is inside of a part that is an isolate, after the others know their explicit levels.
static void part_apart(bk_bidi *own, uint32_t start, uint32_t end) {
    const uint32_t inside = own->pairs[start];
    const uint32_t cut = own->classes[start] & MARK_CUT;
    BK_ASSERT((own->classes[start] & MARK_APART) != 0);
    if (inside == NONE) {
        part_whole(own, start, end);
        return;
    }
    BK_ASSERT(inside > own->levels[start]);
    classes_read(own, start, end);
    for (uint32_t at = start; at < end; at += 1) {
        // Nothing in a part ends the paragraph of the others.
        if (class_now(own, at) == BK_BIDI_B) class_set(own, at, BK_BIDI_S);
    }
    part_resolve(own, start, end, inside);
    own->classes[start] |= (uint8_t)cut;
}

void bk_bidi_resolve(bk_bidi *own, uint32_t base) {
    BK_ASSERT(base <= 1U);
    BK_ASSERT(own->bytes <= own->bytes_max);
    own->base = base;
    if (own->bytes == 0) return;
    if (own->has_cuts) parts_mark(own);
    part_resolve(own, 0, own->bytes, base);
    uint32_t start = own->has_cuts ? 0 : own->bytes;
    while (start < own->bytes) {
        const uint32_t end = part_end(own, start);
        if ((own->classes[start] & MARK_APART) != 0) part_apart(own, start, end);
        start = end;
    }
    levels_finish(own, 0, own->bytes, base);
    separators_reset(own);
}

void bk_bidi_row_end(bk_bidi *own, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= own->bytes);
    uint32_t blanks = end; // Where the ones at the end start.
    for (uint32_t at = end; at > start; at -= 1) {
        if (bk_utf8_is_tail(own->text[at - 1U])) continue;
        const uint32_t kind = class_first(own, at - 1U);
        if (class_is(kind, CLASSES_BLANK)) {
            blanks = at - 1U;
        } else if (!class_is(kind, CLASSES_REMOVED)) {
            break;
        }
    }
    for (uint32_t at = blanks; at < end; at += 1) own->levels[at] = (uint8_t)own->base;
}

uint32_t bk_bidi_level(const bk_bidi *own, uint32_t at) {
    BK_ASSERT(at < own->bytes);
    BK_ASSERT(own->levels[at] <= BK_BIDI_DEPTH_MAX + 1U);
    return own->levels[at];
}
