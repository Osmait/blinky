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

ed_grapheme_class ed_grapheme_classify(uint32_t point) {
    ED_ASSERT(point <= 0x10FFFF);
    const uint32_t high = unicode_grapheme_high[point >> 12U];
    const uint32_t middle = unicode_grapheme_middle[(high * 64U) + ((point >> 6U) % 64U)];
    const uint32_t kind = unicode_grapheme_low[(middle * 64U) + (point % 64U)];
    ED_ASSERT(kind < ED_GRAPHEME_CLASSES);
    return (ed_grapheme_class)kind;
}

static bool class_is_control(ed_grapheme_class kind) {
    ED_ASSERT(kind < ED_GRAPHEME_CLASSES);
    return kind == ED_GRAPHEME_CONTROL || kind == ED_GRAPHEME_CR || kind == ED_GRAPHEME_LF;
}

static bool class_is_extend(ed_grapheme_class kind) {
    ED_ASSERT(kind < ED_GRAPHEME_CLASSES);
    return kind == ED_GRAPHEME_EXTEND || kind == ED_GRAPHEME_LINKER ||
           kind == ED_GRAPHEME_EXTEND_INDIC || kind == ED_GRAPHEME_JOINER;
}

static bool pair_is_hangul(ed_grapheme_class first, ed_grapheme_class second) {
    ED_ASSERT(first < ED_GRAPHEME_CLASSES);
    ED_ASSERT(second < ED_GRAPHEME_CLASSES);
    if (first == ED_GRAPHEME_HANGUL_L) { // GB6
        return second == ED_GRAPHEME_HANGUL_L || second == ED_GRAPHEME_HANGUL_V ||
               second == ED_GRAPHEME_HANGUL_LV || second == ED_GRAPHEME_HANGUL_LVT;
    }
    if (first == ED_GRAPHEME_HANGUL_LV || first == ED_GRAPHEME_HANGUL_V) { // GB7
        return second == ED_GRAPHEME_HANGUL_V || second == ED_GRAPHEME_HANGUL_T;
    }
    const bool is_last = first == ED_GRAPHEME_HANGUL_LVT || first == ED_GRAPHEME_HANGUL_T;
    return is_last && second == ED_GRAPHEME_HANGUL_T; // GB8
}

// The rules in their order. The first one that says something decides.
static pair_answer pair_rule(ed_grapheme_class first, ed_grapheme_class second) {
    ED_ASSERT(first < ED_GRAPHEME_CLASSES);
    ED_ASSERT(second < ED_GRAPHEME_CLASSES);
    if (first == ED_GRAPHEME_OTHER && second == ED_GRAPHEME_OTHER) return PAIR_APART;
    if (first == ED_GRAPHEME_CR && second == ED_GRAPHEME_LF) return PAIR_TOGETHER; // GB3
    if (class_is_control(first) || class_is_control(second)) return PAIR_APART;    // GB4, GB5
    if (pair_is_hangul(first, second)) return PAIR_TOGETHER;                       // GB6 to GB8
    if (class_is_extend(second)) return PAIR_TOGETHER;                             // GB9
    if (second == ED_GRAPHEME_SPACING) return PAIR_TOGETHER;                       // GB9a
    if (first == ED_GRAPHEME_PREPEND) return PAIR_TOGETHER;                        // GB9b
    if (second == ED_GRAPHEME_CONSONANT) {                                         // GB9c
        const bool may_join = class_is_extend(first) || first == ED_GRAPHEME_LINKER_ALONE;
        return may_join ? PAIR_DEPENDS : PAIR_APART;
    }
    if (second == ED_GRAPHEME_PICTURE && first == ED_GRAPHEME_JOINER) return PAIR_DEPENDS; // GB11
    if (second == ED_GRAPHEME_REGIONAL && first == ED_GRAPHEME_REGIONAL) return PAIR_DEPENDS;
    return PAIR_APART; // GB12 and GB13 are the line before, and this is GB999.
}

static uint8_t picture_next(uint8_t picture, ed_grapheme_class kind) {
    ED_ASSERT(picture <= PICTURE_JOINER);
    ED_ASSERT(kind < ED_GRAPHEME_CLASSES);
    if (kind == ED_GRAPHEME_PICTURE) return PICTURE_OPEN;
    if (picture != PICTURE_OPEN || !class_is_extend(kind)) return PICTURE_NONE;
    return kind == ED_GRAPHEME_JOINER ? PICTURE_JOINER : PICTURE_OPEN;
}

static bool linker_next(bool has_linker, ed_grapheme_class kind) {
    ED_ASSERT(kind < ED_GRAPHEME_CLASSES);
    if (kind == ED_GRAPHEME_LINKER || kind == ED_GRAPHEME_LINKER_ALONE) return true;
    return has_linker && (kind == ED_GRAPHEME_EXTEND_INDIC || kind == ED_GRAPHEME_JOINER);
}

bool ed_grapheme_next(ed_grapheme *state, uint32_t point) {
    ED_ASSERT(state != NULL);
    ED_ASSERT(state->last < ED_GRAPHEME_CLASSES);
    ED_ASSERT(state->has_last || state->last == ED_GRAPHEME_OTHER);
    const ed_grapheme_class kind = ed_grapheme_classify(point);
    bool ends = false;
    if (state->has_last) {
        const pair_answer answer = pair_rule((ed_grapheme_class)state->last, kind);
        ends = answer == PAIR_APART;
        if (answer == PAIR_DEPENDS) {
            if (kind == ED_GRAPHEME_REGIONAL) ends = !state->is_odd_regional;
            if (kind == ED_GRAPHEME_PICTURE) ends = state->picture != PICTURE_JOINER;
            if (kind == ED_GRAPHEME_CONSONANT) ends = !state->has_linker;
        }
    }
    state->is_odd_regional = kind == ED_GRAPHEME_REGIONAL && !state->is_odd_regional;
    state->picture = picture_next(state->picture, kind);
    state->has_linker = linker_next(state->has_linker, kind);
    ED_ASSERT(state->picture != PICTURE_JOINER || kind == ED_GRAPHEME_JOINER);
    ED_ASSERT(!state->has_linker || kind != ED_GRAPHEME_CONSONANT);
    state->last = (uint8_t)kind;
    state->has_last = true;
    return ends;
}

bool ed_grapheme_is_apart(uint32_t first, uint32_t second) {
    ED_ASSERT(first <= 0x10FFFF);
    ED_ASSERT(second <= 0x10FFFF);
    // Almost every letter of a program.
    if (first >= ' ' && first < 0x7F && second >= ' ' && second < 0x7F) return true;
    return pair_rule(ed_grapheme_classify(first), ed_grapheme_classify(second)) == PAIR_APART;
}
