#include "text/search_repeat.h"

#include "base/assert.h"
#include "base/fold.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/letters.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A letter of the pattern, by its number and by its byte.
typedef struct repeat_place {
    uint32_t letter;
    uint32_t byte;
} repeat_place;

typedef struct repeat_pattern {
    const uint8_t *text;
    uint32_t bytes;
    bool ignores_case;
} repeat_pattern;

static uint32_t repeat_same(uint32_t point, bool ignores_case) {
    BK_ASSERT(point <= 0x10FFFF);
    const uint32_t same = ignores_case ? bk_fold(point) : point;
    BK_ASSERT(same <= 0x10FFFF);
    return same;
}

// The letter of a place, which goes to the next one.
static uint32_t pattern_next(const repeat_pattern *pattern, repeat_place *place) {
    BK_ASSERT(place->byte < pattern->bytes);
    const uint8_t *letter = &pattern->text[place->byte];
    place->letter += 1;
    place->byte += bk_utf8_letter_bytes(letter, pattern->bytes - place->byte);
    BK_ASSERT(place->byte <= pattern->bytes);
    return repeat_same(bk_utf8_point(letter), pattern->ignores_case);
}

typedef struct repeat_suffix {
    repeat_place start;
    uint32_t period;
} repeat_suffix;

// The last suffix in the order of its letters, or in the opposite one, and its period. As the ones
// of `memmem` of any libc, but over letters.
static repeat_suffix pattern_suffix(const repeat_pattern *pattern, bool is_opposite) {
    BK_ASSERT(pattern->bytes > 0);
    repeat_place best = {.letter = 0};
    repeat_place other = {.letter = 0};
    (void)pattern_next(pattern, &other);
    repeat_place in_best = best;
    repeat_place in_other = other;
    uint32_t period = 1;
    while (in_other.byte < pattern->bytes) {
        const repeat_place before = in_other;
        const uint32_t one = pattern_next(pattern, &in_best);
        const uint32_t two = pattern_next(pattern, &in_other);
        if (one == two) {
            // A whole period more.
            if (in_other.letter - other.letter == period) {
                other = in_other;
                in_best = best;
            }
            continue;
        }
        const bool is_after = is_opposite ? two > one : two < one;
        if (is_after) {
            other = in_other;
            period = other.letter - best.letter;
        } else {
            BK_ASSERT(before.letter >= other.letter);
            best = other;
            (void)pattern_next(pattern, &other);
            period = 1;
        }
        in_best = best;
        in_other = other;
    }
    BK_ASSERT(period > 0);
    return (repeat_suffix){.start = best, .period = period};
}

bk_search_repeat bk_search_repeat_of(
    const uint8_t *pattern, uint32_t pattern_bytes, bool ignores_case) {
    BK_ASSERT(pattern != NULL);
    BK_ASSERT(pattern_bytes > 0);
    const repeat_pattern all = {
        .text = pattern, .bytes = pattern_bytes, .ignores_case = ignores_case};
    const repeat_suffix first = pattern_suffix(&all, false);
    const repeat_suffix second = pattern_suffix(&all, true);
    const repeat_suffix cut = second.start.letter > first.start.letter ? second : first;
    // Whether what is before the cut also repeats with the period of what is after it.
    repeat_place start = {.letter = 0};
    repeat_place later = {.letter = 0};
    while (later.letter < cut.period && later.byte < pattern_bytes) {
        (void)pattern_next(&all, &later);
    }
    bool is_same = later.letter == cut.period;
    while (is_same && start.letter < cut.start.letter) {
        is_same = later.byte < pattern_bytes &&
                  pattern_next(&all, &start) == pattern_next(&all, &later);
    }
    bk_search_repeat repeat = {
        .cut = cut.start.letter, .cut_byte = cut.start.byte, .period = cut.period};
    repeat_place end = cut.start;
    while (end.byte < pattern_bytes) (void)pattern_next(&all, &end);
    repeat.letters = end.letter;
    if (!is_same) {
        const uint32_t after = repeat.letters - repeat.cut;
        repeat.period = (repeat.cut > after ? repeat.cut : after) + 1U;
        return repeat;
    }
    BK_ASSERT(repeat.period <= repeat.letters);
    repeat_place kept = {.letter = 0};
    while (kept.letter < repeat.letters - repeat.period) (void)pattern_next(&all, &kept);
    repeat.kept = kept.letter;
    repeat.kept_byte = kept.byte;
    return repeat;
}

// Goes over some letters. False if there are not as many before the end.
static bool try_skip(const bk_search_try *self, bk_letters *letters, uint32_t count) {
    BK_ASSERT(letters->reader == self->reader);
    BK_ASSERT(count <= self->repeat->letters + 1U);
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t point = 0;
        if (letters->place.at >= self->end || !bk_letters_next(letters, &point)) return false;
    }
    *self->letters_read += count;
    return letters->place.at <= self->end;
}

typedef enum try_result {
    TRY_SAME,
    TRY_OTHER, // The last letter that was read is another one.
    TRY_END,
} try_result;

// Compares letters from a place of the pattern on, up to the letter `to`.
static try_result try_compare(
    const bk_search_try *self, bk_letters *letters, repeat_place *place, uint32_t to) {
    const repeat_pattern pattern = {
        .text = self->pattern, .bytes = UINT32_MAX, .ignores_case = self->ignores_case};
    BK_ASSERT(place->letter <= to);
    BK_ASSERT(to <= self->repeat->letters);
    const uint32_t from = place->letter;
    try_result result = TRY_SAME;
    while (result == TRY_SAME && place->letter < to) {
        uint32_t point = 0;
        if (letters->place.at >= self->end || !bk_letters_next(letters, &point)) return TRY_END;
        if (letters->place.at > self->end) return TRY_END;
        const uint32_t wanted = pattern_next(&pattern, place);
        if (repeat_same(point, self->ignores_case) != wanted) result = TRY_OTHER;
    }
    *self->letters_read += place->letter - from;
    return result;
}

// Where it is, with both places of the text open: finding them again for each letter would take
// most of the time.
typedef struct repeat_walk {
    bk_letters start;
    bk_letters front;
    uint32_t front_letter;
    uint32_t known;
} repeat_walk;

// Compares the place where it is. If it is another text, it goes to the next place that may be the
// same.
static try_result try_place(const bk_search_try *self, repeat_walk *walk) {
    const bk_search_repeat *repeat = self->repeat;
    const bool is_known = walk->known > repeat->cut;
    repeat_place place = {.letter = is_known ? repeat->kept : repeat->cut,
        .byte = is_known ? repeat->kept_byte : repeat->cut_byte};
    BK_ASSERT(walk->front_letter <= place.letter);
    if (!try_skip(self, &walk->front, place.letter - walk->front_letter)) return TRY_END;
    try_result result = try_compare(self, &walk->front, &place, repeat->letters);
    if (result == TRY_END) return TRY_END;
    uint32_t gone = place.letter - repeat->cut;
    if (result == TRY_OTHER) {
        // The letters after the cut cannot be there before the one that is another.
        walk->front_letter = repeat->cut;
        walk->known = 0;
    } else {
        if (walk->known < repeat->cut) {
            bk_letters back = walk->start;
            const bool is_there = try_skip(self, &back, walk->known);
            BK_ASSERT(is_there);
            place = (repeat_place){
                .letter = walk->known, .byte = walk->known == 0 ? 0 : repeat->kept_byte};
            result = try_compare(self, &back, &place, repeat->cut);
            BK_ASSERT(result != TRY_END);
        }
        if (result == TRY_SAME) return TRY_SAME;
        gone = repeat->period;
        walk->front_letter = repeat->kept;
        walk->known = repeat->kept;
    }
    BK_ASSERT(gone > 0);
    if (!try_skip(self, &walk->start, gone)) return TRY_END;
    if (walk->front_letter == 0) walk->front = walk->start;
    return TRY_OTHER;
}

uint32_t bk_search_repeat_next(
    const bk_search_try *self, bk_search_walk *saved, uint32_t *at, uint32_t letters_max) {
    BK_ASSERT(self->repeat->letters > 0);
    BK_ASSERT(*at < self->end);
    if (saved->at != *at) *saved = (bk_search_walk){.at = *at, .front = *at};
    repeat_walk walk = {.start = bk_letters_open(self->reader, (bk_byte){*at}),
        .front = bk_letters_open(self->reader, (bk_byte){saved->front}),
        .front_letter = saved->front_letter,
        .known = saved->known};
    const uint64_t most = *self->letters_read + letters_max;
    try_result result = TRY_OTHER;
    while (result == TRY_OTHER && *self->letters_read < most) result = try_place(self, &walk);
    saved->at = BK_SEARCH_NOWHERE;
    if (result == TRY_SAME) {
        const uint32_t start = walk.start.place.at;
        *at = walk.front.place.at;
        return start;
    }
    *at = result == TRY_END ? self->end : walk.start.place.at;
    if (result == TRY_END) return BK_SEARCH_NOWHERE;
    *saved = (bk_search_walk){.at = *at,
        .front = walk.front.place.at,
        .front_letter = walk.front_letter,
        .known = walk.known};
    BK_ASSERT(saved->front >= saved->at);
    return BK_SEARCH_NOWHERE;
}
