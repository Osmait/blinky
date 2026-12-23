#include "features/fuzzy.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "features/fuzzy_text.h"
#include "rules/names.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A column more than the letters: the first one is before the word.
#define FUZZY_COLUMNS (BK_FUZZY_LETTERS_MAX + 1U)
#define FUZZY_CELLS ((uint64_t)FUZZY_COLUMNS * FUZZY_COLUMNS)
#define FUZZY_GAP 5 // What a gap costs.
#define FUZZY_SWAP 3
#define FUZZY_ANY_MAX 13U        // Letters that `anyScore` may leave out.
#define FUZZY_SWAP_LETTERS_MAX 7 // Only the first ones are swapped.

// What a letter of a word is.
#define FUZZY_CAPITAL (1U << 0U)   // It is another one in lower case.
#define FUZZY_SEPARATOR (1U << 1U) // As `isSeparatorAtPos`.
#define FUZZY_BLANK (1U << 2U)

// Where the best way to a cell comes from: the cell before in both, or one or two to the left.
enum {
    FUZZY_BOTH = 0,
    FUZZY_LEFT = 1,
    FUZZY_LEFT_TWICE = 2,
};

bk_fuzzy_room bk_fuzzy_room_create(bk_arena *arena) {
    const uint64_t letters = BK_FUZZY_LETTERS_MAX;
    bk_fuzzy_room room = {
        .scores = bk_arena_take(arena, FUZZY_CELLS * sizeof(int16_t), alignof(int16_t)),
        .first = bk_arena_take(arena, letters * sizeof(uint16_t), alignof(uint16_t)),
        .last = bk_arena_take(arena, letters * sizeof(uint16_t), alignof(uint16_t)),
        .lengths = bk_arena_take(arena, FUZZY_CELLS, 1),
        .steps = bk_arena_take(arena, FUZZY_CELLS, 1),
        .marks = bk_arena_take(arena, letters, 1),
    };
    BK_ASSERT(bk_arena_is_measuring(arena) == (room.scores == NULL));
    BK_ASSERT(bk_arena_is_measuring(arena) == (room.lengths == NULL));
    if (room.scores != NULL) {
        // The row before the first one is of nobody, and never changes.
        bk_memory_zero(room.scores, FUZZY_COLUMNS * sizeof(int16_t));
        bk_memory_zero(room.lengths, FUZZY_COLUMNS);
    }
    return room;
}

void bk_fuzzy_pattern_read(bk_fuzzy_pattern *pattern, bk_name from, bool has_swaps) {
    bk_fuzzy_read(&pattern->text, from);
    pattern->has_swaps = has_swaps;
    pattern->swaps_count = 0;
    const uint32_t count = pattern->text.count;
    if (!has_swaps || count < 3U) return;
    const uint32_t end = count - 1U < FUZZY_SWAP_LETTERS_MAX ? count - 1U : FUZZY_SWAP_LETTERS_MAX;
    for (uint32_t at = 1; at < end; at += 1U) {
        if (pattern->text.units[at] == pattern->text.units[at + 1U]) continue;
        BK_ASSERT(pattern->swaps_count < BK_FUZZY_SWAPS_MAX);
        bk_fuzzy_swap(&pattern->text, at, &pattern->swaps[pattern->swaps_count]);
        pattern->swaps_at[pattern->swaps_count] = at;
        pattern->swaps_count += 1U;
    }
    BK_ASSERT(pattern->swaps_count <= end);
}

// One comparison: what never changes while it goes on.
typedef struct fuzzy_match {
    const bk_fuzzy_room *room;
    const bk_fuzzy_text *pattern;
    const bk_fuzzy_text *word;
    uint32_t pattern_start;
    uint32_t pattern_end;
    uint32_t word_start;
    uint32_t word_end;
    bool is_strong; // The first letter may start a word somewhere.
} fuzzy_match;

// The first and the last letter of the word that each one of the pattern may match. False if they
// are not all there.
static bool fuzzy_ranges(const fuzzy_match *match) {
    const uint16_t *pattern = match->pattern->lower;
    const uint16_t *word = match->word->lower;
    uint32_t at = match->pattern_start;
    BK_ASSERT(match->pattern_start < match->pattern_end);
    BK_ASSERT(match->word_start < match->word_end);
    for (uint32_t to = match->word_start; to < match->word_end; to += 1U) {
        if (pattern[at] != word[to]) continue;
        match->room->first[at] = (uint16_t)to;
        at += 1U;
        if (at == match->pattern_end) break;
    }
    if (at < match->pattern_end) return false;
    for (uint32_t to = match->word_end; at > match->pattern_start; to -= 1U) {
        BK_ASSERT(to > match->word_start);
        if (pattern[at - 1U] != word[to - 1U]) continue;
        at -= 1U;
        match->room->last[at] = (uint16_t)(to - 1U);
    }
    return true;
}

static bool fuzzy_is_emoji(uint32_t point) {
    static const uint32_t ranges[][2] = {{8986, 8987}, {9200, 9200}, {9203, 9203}, {9728, 10175},
        {11088, 11088}, {11093, 11093}, {0x1F1E6, 0x1F1FF}, {127744, 128591}, {128640, 128764},
        {128992, 129008}, {129280, 129535}, {129648, 129782}};
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point >= 0x80U);
    for (uint32_t at = 0; at < sizeof(ranges) / sizeof(ranges[0]); at += 1U) {
        if (point >= ranges[at][0] && point <= ranges[at][1]) return true;
    }
    return false;
}

static uint8_t fuzzy_ascii_mark(uint32_t unit) {
    BK_ASSERT(unit < 0x80U);
    switch (unit) {
    case ' ':
        return FUZZY_SEPARATOR | FUZZY_BLANK;
    case '\t':
        return FUZZY_BLANK;
    case '_':
    case '-':
    case '.':
    case '/':
    case '\\':
    case '\'':
    case '"':
    case ':':
    case '$':
    case '<':
    case '>':
    case '(':
    case ')':
    case '[':
    case ']':
    case '{':
    case '}':
        return FUZZY_SEPARATOR;
    default:
        return 0;
    }
}

// What the letters of the word are, from the one before the first one that may match.
static void fuzzy_marks(const fuzzy_match *match) {
    const bk_fuzzy_text *word = match->word;
    const uint32_t first = match->room->first[match->pattern_start];
    BK_ASSERT(first < match->word_end);
    BK_ASSERT(match->word_end <= word->lower_count);
    for (uint32_t at = first > 0 ? first - 1U : 0U; at < match->word_end; at += 1U) {
        const uint32_t low = word->lower[at];
        const bool is_capital = word->units[at] != low;
        uint32_t mark = 0;
        if (low < 0x80U) {
            mark = fuzzy_ascii_mark(low);
        } else {
            const uint32_t next = at + 1U < word->lower_count ? word->lower[at + 1U] : 0U;
            const bool is_pair = low >= 0xD800U && low < 0xDC00U && next >= 0xDC00U &&
                                 next < 0xE000U;
            const uint32_t point = is_pair ? 0x10000U + ((low - 0xD800U) << 10U) + (next - 0xDC00U)
                                           : low;
            mark = fuzzy_is_emoji(point) ? FUZZY_SEPARATOR : 0U;
        }
        match->room->marks[at] = (uint8_t)(mark | (is_capital ? FUZZY_CAPITAL : 0U));
    }
}

// `_doScore`: what it is worth that a letter of the pattern matches one of the word, if the one
// before did not (`is_new`) or did.
static int32_t fuzzy_letter(fuzzy_match *match, uint32_t at, uint32_t to, bool is_new) {
    const uint32_t mark = match->room->marks[to];
    const uint32_t before = to > 0 ? match->room->marks[to - 1U] : 0U;
    BK_ASSERT(match->pattern->lower[at] == match->word->lower[to]);
    BK_ASSERT(to < match->word_end);
    const bool is_same = match->pattern->units[at] == match->word->units[to];
    const bool is_after = (before & (FUZZY_SEPARATOR | FUZZY_BLANK)) != 0;
    const bool is_capital = (mark & FUZZY_CAPITAL) != 0;
    const bool is_first = at == match->pattern_start;
    int32_t score = 1;
    // A place where a word may start.
    const bool is_gap = is_capital || is_after;
    const bool is_start = to == at - match->pattern_start;
    if (is_start || (is_capital && (before & FUZZY_CAPITAL) == 0)) {
        score = is_same ? 7 : 5;
    } else if (is_after || ((mark & FUZZY_SEPARATOR) != 0 && (before & FUZZY_SEPARATOR) == 0)) {
        score = 5;
    }
    if (is_first && score > 1) match->is_strong = true;
    if (is_first) {
        if (to > match->word_start) score -= is_gap ? 3 : FUZZY_GAP;
    } else if (is_new) {
        score += is_gap ? 2 : 0;
    } else {
        score += is_gap ? 0 : 1;
    }
    // As if there were a gap after the word, or the last letter would be better than others.
    if (to + 1U == match->word_end) score -= is_gap ? 3 : FUZZY_GAP;
    return score;
}

// The best way to a column of a row that comes from one or two to the left. What is the same goes
// to the left, so that it matches as early as it can.
static uint8_t fuzzy_from_left(
    const int16_t *scores, const uint8_t *lengths, bool has_two, int32_t *best) {
    BK_ASSERT(scores != NULL);
    BK_ASSERT(lengths != NULL);
    uint8_t step = FUZZY_BOTH;
    const int32_t left = scores[1] - (lengths[1] > 0 ? FUZZY_GAP : 0);
    if (left >= *best) {
        *best = left;
        step = FUZZY_LEFT;
    }
    if (has_two && lengths[1] > 0) {
        const int32_t twice = scores[0] - (lengths[0] > 0 ? FUZZY_GAP : 0);
        if (twice >= *best) {
            *best = twice;
            step = FUZZY_LEFT_TWICE;
        }
    }
    return step;
}

// One letter of the pattern against the ones of the word that it may match, and then up to where
// the next row starts from.
static void fuzzy_row(fuzzy_match *match, uint32_t at) {
    const bk_fuzzy_room *room = match->room;
    const uint32_t first = room->first[at];
    const uint32_t end = at + 1U < match->pattern_end ? room->last[at + 1U] : match->word_end;
    const uint64_t row = at - match->pattern_start + 1U;
    int16_t *scores = &room->scores[row * FUZZY_COLUMNS];
    uint8_t *lengths = &room->lengths[row * FUZZY_COLUMNS];
    uint8_t *steps = &room->steps[row * FUZZY_COLUMNS];
    const int16_t *scores_up = scores - FUZZY_COLUMNS;
    const uint8_t *lengths_up = lengths - FUZZY_COLUMNS;
    BK_ASSERT(first <= room->last[at]);
    BK_ASSERT(room->last[at] < end);
    for (uint32_t to = first; to < end; to += 1U) {
        const uint32_t column = to - match->word_start + 1U;
        int32_t best = INT32_MIN;
        uint8_t step = FUZZY_BOTH;
        if (to <= room->last[at] && match->pattern->lower[at] == match->word->lower[to]) {
            best = fuzzy_letter(match, at, to, lengths_up[column - 1U] == 0) +
                   scores_up[column - 1U];
        }
        if (to > first) {
            step = fuzzy_from_left(
                &scores[column - 2U], &lengths[column - 2U], to > first + 1U, &best);
        }
        scores[column] = (int16_t)best;
        steps[column] = step;
        lengths[column] = step == FUZZY_BOTH ? (uint8_t)(lengths_up[column - 1U] + 1U) : 0U;
    }
}

// The column where the letter of a row matched, going to the left from one.
static uint32_t fuzzy_step_back(const fuzzy_match *match, uint32_t row, uint32_t column) {
    const uint8_t *steps = &match->room->steps[(uint64_t)row * FUZZY_COLUMNS];
    const uint32_t least = match->room->first[match->pattern_start + row - 1U] - match->word_start +
                           1U;
    BK_ASSERT(row > 0);
    BK_ASSERT(column >= least);
    for (uint32_t tries = 0; tries <= BK_FUZZY_LETTERS_MAX; tries += 1U) {
        if (steps[column] == FUZZY_BOTH) break;
        column -= steps[column] == FUZZY_LEFT_TWICE ? 2U : 1U;
        BK_ASSERT(column >= least);
    }
    return column;
}

// Where each letter matched, from the last one to the first.
static void fuzzy_back(const fuzzy_match *match, uint32_t column, bk_fuzzy_places *places) {
    const bk_fuzzy_room *room = match->room;
    uint32_t together = 0; // Letters in a row that matched, from the end.
    places->count = 0;
    for (uint32_t row = match->pattern_end - match->pattern_start; row > 0; row -= 1U) {
        uint32_t found = fuzzy_step_back(match, row, column);
        const uint32_t to = match->word_start + column - 1U;
        const uint32_t mark = room->marks[match->word_start + found - 1U];
        // A few letters together are better than the way forwards, which could not know them.
        if (together > 1U &&
            match->pattern->lower[match->pattern_start + row - 1U] == match->word->lower[to] &&
            (mark & FUZZY_CAPITAL) == 0 &&
            together + 1U > room->lengths[((uint64_t)row * FUZZY_COLUMNS) + found]) {
            found = column;
        }
        together = found == column ? together + 1U : 1U;
        column = found - 1U;
        BK_ASSERT(places->count < BK_FUZZY_LETTERS_MAX);
        places->at[places->count] = (uint8_t)column;
        places->count += 1U;
    }
    BK_ASSERT(places->count == match->pattern_end - match->pattern_start);
}

static uint32_t fuzzy_end(const bk_fuzzy_text *text) {
    BK_ASSERT(text->count <= BK_FUZZY_UNITS_MAX);
    BK_ASSERT(text->lower_count >= text->count);
    return text->count < BK_FUZZY_LETTERS_MAX ? text->count : BK_FUZZY_LETTERS_MAX;
}

bool bk_fuzzy_score(bk_fuzzy_room *room, const bk_fuzzy_text *pattern, const bk_fuzzy_ask *ask,
    int32_t *score, bk_fuzzy_places *places) {
    fuzzy_match match = {.room = room,
        .pattern = pattern,
        .word = ask->word,
        .pattern_start = ask->pattern_start,
        .pattern_end = fuzzy_end(pattern),
        .word_start = ask->word_start,
        .word_end = fuzzy_end(ask->word)};
    if (places != NULL) places->count = 0;
    if (match.pattern_start >= match.pattern_end || match.word_start >= match.word_end) {
        return false;
    }
    const uint32_t letters = match.pattern_end - match.pattern_start;
    const uint32_t columns = match.word_end - match.word_start;
    if (letters > columns || !fuzzy_ranges(&match)) return false;
    fuzzy_marks(&match);
    for (uint32_t at = match.pattern_start; at < match.pattern_end; at += 1U) {
        fuzzy_row(&match, at);
    }
    if (!match.is_strong && !ask->options.is_weak_allowed) return false;
    const uint32_t last = fuzzy_step_back(&match, letters, columns);
    int32_t total = room->scores[((uint64_t)letters * FUZZY_COLUMNS) + columns];
    if (columns == match.pattern_end && ask->options.is_whole_better) total += 2;
    // One less for each letter of the word that was skipped, as Monaco counts them: with the ones
    // that the pattern skips at its start.
    *score = total - ((int32_t)last - (int32_t)match.pattern_end);
    if (places != NULL) fuzzy_back(&match, columns, places);
    BK_ASSERT(last > 0);
    BK_ASSERT(last <= columns);
    return true;
}

bool bk_fuzzy_graceful(bk_fuzzy_room *room, const bk_fuzzy_pattern *pattern,
    const bk_fuzzy_ask *ask, bool is_aggressive, int32_t *score, bk_fuzzy_places *places) {
    BK_ASSERT(pattern->has_swaps);
    BK_ASSERT(pattern->swaps_count <= BK_FUZZY_SWAPS_MAX);
    const bk_fuzzy_text *best = NULL;
    if (bk_fuzzy_score(room, &pattern->text, ask, score, places)) best = &pattern->text;
    if (best != NULL && !is_aggressive) return true;
    for (uint32_t at = 0; at < pattern->swaps_count; at += 1U) {
        int32_t other = 0;
        if (pattern->swaps_at[at] <= ask->pattern_start) continue;
        if (!bk_fuzzy_score(room, &pattern->swaps[at], ask, &other, NULL)) continue;
        other -= FUZZY_SWAP;
        if (best != NULL && other <= *score) continue;
        *score = other;
        best = &pattern->swaps[at];
    }
    if (best == NULL) return false;
    if (places != NULL && best != &pattern->text) {
        // Only the best one says where.
        int32_t again = 0;
        const bool is_match = bk_fuzzy_score(room, best, ask, &again, places);
        BK_ASSERT(is_match);
        BK_ASSERT(again == *score + FUZZY_SWAP);
    }
    return true;
}

int32_t bk_fuzzy_any(bk_fuzzy_room *room, const bk_fuzzy_text *pattern, const bk_fuzzy_ask *ask,
    bk_fuzzy_places *places) {
    BK_ASSERT(places != NULL);
    BK_ASSERT(ask->word != NULL);
    bk_fuzzy_ask any = *ask;
    any.options = (bk_fuzzy_options){.is_weak_allowed = true, .is_whole_better = true};
    const uint32_t end = pattern->count < FUZZY_ANY_MAX ? pattern->count : FUZZY_ANY_MAX;
    for (; any.pattern_start < end; any.pattern_start += 1U) {
        int32_t score = 0;
        if (bk_fuzzy_score(room, pattern, &any, &score, places)) return score;
    }
    places->count = 0;
    return 0;
}
