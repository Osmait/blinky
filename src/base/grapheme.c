#include "base/grapheme.h"

#include "base/assert.h"
#include "base/unicode_tables.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The values of `picture`.
#define PICTURE_NONE 0U
#define PICTURE_OPEN 1U   // A picture, and extends after it.
#define PICTURE_JOINER 2U // The same, and a joiner at the end.

typedef enum pair_answer {
    PAIR_APART,
    PAIR_TOGETHER,
    PAIR_DEPENDS, // On the letters before them.
} pair_answer;

bk_grapheme_class bk_grapheme_classify(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFF);
    const uint32_t high = unicode_grapheme_high[point >> 12U];
    const uint32_t middle = unicode_grapheme_middle[(high * 64U) + ((point >> 6U) % 64U)];
    const uint32_t kind = unicode_grapheme_low[(middle * 64U) + (point % 64U)];
    BK_ASSERT(kind < BK_GRAPHEME_CLASSES);
    return (bk_grapheme_class)kind;
}

static bool class_is_control(bk_grapheme_class kind) {
    BK_ASSERT(kind < BK_GRAPHEME_CLASSES);
    return kind == BK_GRAPHEME_CONTROL || kind == BK_GRAPHEME_CR || kind == BK_GRAPHEME_LF;
}

static bool class_is_extend(bk_grapheme_class kind) {
    BK_ASSERT(kind < BK_GRAPHEME_CLASSES);
    return kind == BK_GRAPHEME_EXTEND || kind == BK_GRAPHEME_LINKER ||
           kind == BK_GRAPHEME_EXTEND_INDIC || kind == BK_GRAPHEME_JOINER;
}

static bool pair_is_hangul(bk_grapheme_class first, bk_grapheme_class second) {
    BK_ASSERT(first < BK_GRAPHEME_CLASSES);
    BK_ASSERT(second < BK_GRAPHEME_CLASSES);
    if (first == BK_GRAPHEME_HANGUL_L) { // GB6
        return second == BK_GRAPHEME_HANGUL_L || second == BK_GRAPHEME_HANGUL_V ||
               second == BK_GRAPHEME_HANGUL_LV || second == BK_GRAPHEME_HANGUL_LVT;
    }
    if (first == BK_GRAPHEME_HANGUL_LV || first == BK_GRAPHEME_HANGUL_V) { // GB7
        return second == BK_GRAPHEME_HANGUL_V || second == BK_GRAPHEME_HANGUL_T;
    }
    const bool is_last = first == BK_GRAPHEME_HANGUL_LVT || first == BK_GRAPHEME_HANGUL_T;
    return is_last && second == BK_GRAPHEME_HANGUL_T; // GB8
}

// The rules in their order. The first one that says something decides.
static pair_answer pair_rule(bk_grapheme_class first, bk_grapheme_class second) {
    BK_ASSERT(first < BK_GRAPHEME_CLASSES);
    BK_ASSERT(second < BK_GRAPHEME_CLASSES);
    if (first == BK_GRAPHEME_OTHER && second == BK_GRAPHEME_OTHER) return PAIR_APART;
    if (first == BK_GRAPHEME_CR && second == BK_GRAPHEME_LF) return PAIR_TOGETHER; // GB3
    if (class_is_control(first) || class_is_control(second)) return PAIR_APART;    // GB4, GB5
    if (pair_is_hangul(first, second)) return PAIR_TOGETHER;                       // GB6 to GB8
    if (class_is_extend(second)) return PAIR_TOGETHER;                             // GB9
    if (second == BK_GRAPHEME_SPACING) return PAIR_TOGETHER;                       // GB9a
    if (first == BK_GRAPHEME_PREPEND) return PAIR_TOGETHER;                        // GB9b
    if (second == BK_GRAPHEME_CONSONANT) {                                         // GB9c
        const bool may_join = class_is_extend(first) || first == BK_GRAPHEME_LINKER_ALONE;
        return may_join ? PAIR_DEPENDS : PAIR_APART;
    }
    if (second == BK_GRAPHEME_PICTURE && first == BK_GRAPHEME_JOINER) return PAIR_DEPENDS; // GB11
    if (second == BK_GRAPHEME_REGIONAL && first == BK_GRAPHEME_REGIONAL) return PAIR_DEPENDS;
    return PAIR_APART; // GB12 and GB13 are the line before, and this is GB999.
}

static uint8_t picture_next(uint8_t picture, bk_grapheme_class kind) {
    BK_ASSERT(picture <= PICTURE_JOINER);
    BK_ASSERT(kind < BK_GRAPHEME_CLASSES);
    if (kind == BK_GRAPHEME_PICTURE) return PICTURE_OPEN;
    if (picture != PICTURE_OPEN || !class_is_extend(kind)) return PICTURE_NONE;
    return kind == BK_GRAPHEME_JOINER ? PICTURE_JOINER : PICTURE_OPEN;
}

static bool linker_next(bool has_linker, bk_grapheme_class kind) {
    BK_ASSERT(kind < BK_GRAPHEME_CLASSES);
    if (kind == BK_GRAPHEME_LINKER || kind == BK_GRAPHEME_LINKER_ALONE) return true;
    return has_linker && (kind == BK_GRAPHEME_EXTEND_INDIC || kind == BK_GRAPHEME_JOINER);
}

bool bk_grapheme_next(bk_grapheme *state, uint32_t point) {
    BK_ASSERT(state != NULL);
    BK_ASSERT(state->last < BK_GRAPHEME_CLASSES);
    BK_ASSERT(state->has_last || state->last == BK_GRAPHEME_OTHER);
    const bk_grapheme_class kind = bk_grapheme_classify(point);
    bool ends = false;
    if (state->has_last) {
        const pair_answer answer = pair_rule((bk_grapheme_class)state->last, kind);
        ends = answer == PAIR_APART;
        if (answer == PAIR_DEPENDS) {
            if (kind == BK_GRAPHEME_REGIONAL) ends = !state->is_odd_regional;
            if (kind == BK_GRAPHEME_PICTURE) ends = state->picture != PICTURE_JOINER;
            if (kind == BK_GRAPHEME_CONSONANT) ends = !state->has_linker;
        }
    }
    state->is_odd_regional = kind == BK_GRAPHEME_REGIONAL && !state->is_odd_regional;
    state->picture = picture_next(state->picture, kind);
    state->has_linker = linker_next(state->has_linker, kind);
    BK_ASSERT(state->picture != PICTURE_JOINER || kind == BK_GRAPHEME_JOINER);
    BK_ASSERT(!state->has_linker || kind != BK_GRAPHEME_CONSONANT);
    state->last = (uint8_t)kind;
    state->has_last = true;
    return ends;
}

bool bk_grapheme_is_mark(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    if (point < 0x300U) return false;
    const bool is_other = point == 0x200CU || (point >= 0x1F3FBU && point <= 0x1F3FFU);
    const bk_grapheme_class kind = bk_grapheme_classify(point);
    BK_ASSERT(kind < BK_GRAPHEME_CLASSES);
    return !is_other && kind != BK_GRAPHEME_JOINER && class_is_extend(kind);
}

bool bk_grapheme_is_regional(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_regional = point >= 0x1F1E6U && point <= 0x1F1FFU;
    BK_ASSERT(!is_regional || bk_grapheme_classify(point) == BK_GRAPHEME_REGIONAL);
    return is_regional;
}

bool bk_grapheme_is_apart(uint32_t first, uint32_t second) {
    BK_ASSERT(first <= 0x10FFFF);
    BK_ASSERT(second <= 0x10FFFF);
    // Almost every letter of a program.
    if (first >= ' ' && first < 0x7F && second >= ' ' && second < 0x7F) return true;
    return pair_rule(bk_grapheme_classify(first), bk_grapheme_classify(second)) == PAIR_APART;
}
