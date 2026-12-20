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

blk_grapheme_class blk_grapheme_classify(uint32_t point) {
    BLK_ASSERT(point <= 0x10FFFF);
    const uint32_t high = unicode_grapheme_high[point >> 12U];
    const uint32_t middle = unicode_grapheme_middle[(high * 64U) + ((point >> 6U) % 64U)];
    const uint32_t kind = unicode_grapheme_low[(middle * 64U) + (point % 64U)];
    BLK_ASSERT(kind < BLK_GRAPHEME_CLASSES);
    return (blk_grapheme_class)kind;
}

static bool class_is_control(blk_grapheme_class kind) {
    BLK_ASSERT(kind < BLK_GRAPHEME_CLASSES);
    return kind == BLK_GRAPHEME_CONTROL || kind == BLK_GRAPHEME_CR || kind == BLK_GRAPHEME_LF;
}

static bool class_is_extend(blk_grapheme_class kind) {
    BLK_ASSERT(kind < BLK_GRAPHEME_CLASSES);
    return kind == BLK_GRAPHEME_EXTEND || kind == BLK_GRAPHEME_LINKER ||
           kind == BLK_GRAPHEME_EXTEND_INDIC || kind == BLK_GRAPHEME_JOINER;
}

static bool pair_is_hangul(blk_grapheme_class first, blk_grapheme_class second) {
    BLK_ASSERT(first < BLK_GRAPHEME_CLASSES);
    BLK_ASSERT(second < BLK_GRAPHEME_CLASSES);
    if (first == BLK_GRAPHEME_HANGUL_L) { // GB6
        return second == BLK_GRAPHEME_HANGUL_L || second == BLK_GRAPHEME_HANGUL_V ||
               second == BLK_GRAPHEME_HANGUL_LV || second == BLK_GRAPHEME_HANGUL_LVT;
    }
    if (first == BLK_GRAPHEME_HANGUL_LV || first == BLK_GRAPHEME_HANGUL_V) { // GB7
        return second == BLK_GRAPHEME_HANGUL_V || second == BLK_GRAPHEME_HANGUL_T;
    }
    const bool is_last = first == BLK_GRAPHEME_HANGUL_LVT || first == BLK_GRAPHEME_HANGUL_T;
    return is_last && second == BLK_GRAPHEME_HANGUL_T; // GB8
}

// The rules in their order. The first one that says something decides.
static pair_answer pair_rule(blk_grapheme_class first, blk_grapheme_class second) {
    BLK_ASSERT(first < BLK_GRAPHEME_CLASSES);
    BLK_ASSERT(second < BLK_GRAPHEME_CLASSES);
    if (first == BLK_GRAPHEME_OTHER && second == BLK_GRAPHEME_OTHER) return PAIR_APART;
    if (first == BLK_GRAPHEME_CR && second == BLK_GRAPHEME_LF) return PAIR_TOGETHER; // GB3
    if (class_is_control(first) || class_is_control(second)) return PAIR_APART;      // GB4, GB5
    if (pair_is_hangul(first, second)) return PAIR_TOGETHER;                         // GB6 to GB8
    if (class_is_extend(second)) return PAIR_TOGETHER;                               // GB9
    if (second == BLK_GRAPHEME_SPACING) return PAIR_TOGETHER;                        // GB9a
    if (first == BLK_GRAPHEME_PREPEND) return PAIR_TOGETHER;                         // GB9b
    if (second == BLK_GRAPHEME_CONSONANT) {                                          // GB9c
        const bool may_join = class_is_extend(first) || first == BLK_GRAPHEME_LINKER_ALONE;
        return may_join ? PAIR_DEPENDS : PAIR_APART;
    }
    if (second == BLK_GRAPHEME_PICTURE && first == BLK_GRAPHEME_JOINER) return PAIR_DEPENDS; // GB11
    if (second == BLK_GRAPHEME_REGIONAL && first == BLK_GRAPHEME_REGIONAL) return PAIR_DEPENDS;
    return PAIR_APART; // GB12 and GB13 are the line before, and this is GB999.
}

static uint8_t picture_next(uint8_t picture, blk_grapheme_class kind) {
    BLK_ASSERT(picture <= PICTURE_JOINER);
    BLK_ASSERT(kind < BLK_GRAPHEME_CLASSES);
    if (kind == BLK_GRAPHEME_PICTURE) return PICTURE_OPEN;
    if (picture != PICTURE_OPEN || !class_is_extend(kind)) return PICTURE_NONE;
    return kind == BLK_GRAPHEME_JOINER ? PICTURE_JOINER : PICTURE_OPEN;
}

static bool linker_next(bool has_linker, blk_grapheme_class kind) {
    BLK_ASSERT(kind < BLK_GRAPHEME_CLASSES);
    if (kind == BLK_GRAPHEME_LINKER || kind == BLK_GRAPHEME_LINKER_ALONE) return true;
    return has_linker && (kind == BLK_GRAPHEME_EXTEND_INDIC || kind == BLK_GRAPHEME_JOINER);
}

bool blk_grapheme_next(blk_grapheme *state, uint32_t point) {
    BLK_ASSERT(state != NULL);
    BLK_ASSERT(state->last < BLK_GRAPHEME_CLASSES);
    BLK_ASSERT(state->has_last || state->last == BLK_GRAPHEME_OTHER);
    const blk_grapheme_class kind = blk_grapheme_classify(point);
    bool ends = false;
    if (state->has_last) {
        const pair_answer answer = pair_rule((blk_grapheme_class)state->last, kind);
        ends = answer == PAIR_APART;
        if (answer == PAIR_DEPENDS) {
            if (kind == BLK_GRAPHEME_REGIONAL) ends = !state->is_odd_regional;
            if (kind == BLK_GRAPHEME_PICTURE) ends = state->picture != PICTURE_JOINER;
            if (kind == BLK_GRAPHEME_CONSONANT) ends = !state->has_linker;
        }
    }
    state->is_odd_regional = kind == BLK_GRAPHEME_REGIONAL && !state->is_odd_regional;
    state->picture = picture_next(state->picture, kind);
    state->has_linker = linker_next(state->has_linker, kind);
    BLK_ASSERT(state->picture != PICTURE_JOINER || kind == BLK_GRAPHEME_JOINER);
    BLK_ASSERT(!state->has_linker || kind != BLK_GRAPHEME_CONSONANT);
    state->last = (uint8_t)kind;
    state->has_last = true;
    return ends;
}

bool blk_grapheme_is_apart(uint32_t first, uint32_t second) {
    BLK_ASSERT(first <= 0x10FFFF);
    BLK_ASSERT(second <= 0x10FFFF);
    // Almost every letter of a program.
    if (first >= ' ' && first < 0x7F && second >= ' ' && second < 0x7F) return true;
    return pair_rule(blk_grapheme_classify(first), blk_grapheme_classify(second)) == PAIR_APART;
}
