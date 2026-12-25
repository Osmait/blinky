#include "features/diff_side.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The letters of two texts, with one more for each text that does not end in a line break.
#define PART_WHOLE_MAX (UINT64_C(1) << 33U)
#define PART_LOW_BITS 17U
#define PART_LOW_MASK ((UINT64_C(1) << PART_LOW_BITS) - 1U)

// Work -------------------------------------------------------------------------------------------

bool bk_diff_steps_take(bk_diff_steps *steps, uint64_t count) {
    BK_ASSERT(steps != NULL);
    BK_ASSERT(count <= UINT64_MAX / 4U);
    BK_ASSERT(steps->waiting <= UINT64_MAX / 4U);
    const uint64_t all = count + steps->waiting;
    steps->waiting = 0;
    if (steps->is_over) return false;
    if (all > steps->left) {
        steps->is_over = true;
        return false;
    }
    steps->left -= all;
    return true;
}

bool bk_diff_work_take(uint32_t *work, uint32_t count) {
    BK_ASSERT(work != NULL);
    BK_ASSERT(count > 0);
    const uint32_t before = *work;
    *work = before > count ? before - count : 0;
    BK_ASSERT(*work < before || before == 0);
    return *work > 0;
}

bool bk_diff_part_is_less(uint64_t part, uint64_t whole, uint64_t other, uint64_t other_whole) {
    BK_ASSERT(part <= whole);
    BK_ASSERT(whole <= PART_WHOLE_MAX);
    BK_ASSERT(other <= other_whole);
    BK_ASSERT(other_whole <= PART_WHOLE_MAX);
    // Each product in two pieces, because it may have 66 bits.
    const uint64_t low = part * (other_whole & PART_LOW_MASK);
    const uint64_t other_low = other * (whole & PART_LOW_MASK);
    const uint64_t high = (part * (other_whole >> PART_LOW_BITS)) + (low >> PART_LOW_BITS);
    const uint64_t other_high = (other * (whole >> PART_LOW_BITS)) + (other_low >> PART_LOW_BITS);
    if (high != other_high) return high < other_high;
    return (low & PART_LOW_MASK) < (other_low & PART_LOW_MASK);
}

// Ranges -----------------------------------------------------------------------------------------

uint32_t bk_diff_range_count(bk_diff_range range) {
    BK_ASSERT(range.start <= range.end);
    return range.end - range.start;
}

bool bk_diff_range_is_empty(bk_diff_range range) {
    BK_ASSERT(range.start <= range.end);
    return range.start == range.end;
}

bk_diff_range bk_diff_range_join(bk_diff_range first, bk_diff_range second) {
    BK_ASSERT(first.start <= first.end);
    BK_ASSERT(second.start <= second.end);
    return (bk_diff_range){.start = first.start < second.start ? first.start : second.start,
        .end = first.end > second.end ? first.end : second.end};
}

bk_diff_range bk_diff_range_move(bk_diff_range range, int32_t distance) {
    const int64_t start = (int64_t)range.start + distance;
    const int64_t end = (int64_t)range.end + distance;
    BK_ASSERT(start >= 0);
    BK_ASSERT(end <= UINT32_MAX);
    return (bk_diff_range){.start = (uint32_t)start, .end = (uint32_t)end};
}

bk_diff_pair bk_diff_pair_join(const bk_diff_pair *first, const bk_diff_pair *second) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(second != NULL);
    return (bk_diff_pair){{bk_diff_range_join(first->of[0], second->of[0]),
        bk_diff_range_join(first->of[1], second->of[1])}};
}

bk_diff_pair bk_diff_pair_move(const bk_diff_pair *pair, int32_t distance) {
    BK_ASSERT(pair != NULL);
    BK_ASSERT(pair->of[0].start <= pair->of[0].end);
    return (bk_diff_pair){
        {bk_diff_range_move(pair->of[0], distance), bk_diff_range_move(pair->of[1], distance)}};
}

bk_diff_pair bk_diff_pair_whole(const bk_diff_side *sides) {
    BK_ASSERT(sides != NULL);
    BK_ASSERT((sides[0].lines == NULL) == (sides[1].lines == NULL));
    return (bk_diff_pair){
        {{.start = 0, .end = sides[0].count}, {.start = 0, .end = sides[1].count}}};
}

bool bk_diff_list_add(bk_diff_list *list, const bk_diff_pair *pair) {
    BK_ASSERT(list->count <= list->max);
    BK_ASSERT(pair->of[0].start <= pair->of[0].end);
    BK_ASSERT(pair->of[1].start <= pair->of[1].end);
    if (list->count == list->max) return false;
    list->items[list->count] = *pair;
    list->count += 1;
    return true;
}

void bk_diff_list_reverse(bk_diff_list *list) {
    BK_ASSERT(list != NULL);
    BK_ASSERT(list->count <= list->max);
    for (uint32_t at = 0; at < list->count / 2U; at += 1) {
        const uint32_t other = list->count - 1U - at;
        const bk_diff_pair kept = list->items[at];
        list->items[at] = list->items[other];
        list->items[other] = kept;
    }
}

// Items ------------------------------------------------------------------------------------------

bool bk_diff_is_same(
    const bk_diff_side *first, uint32_t at_first, const bk_diff_side *second, uint32_t at_second) {
    BK_ASSERT(at_first < first->count);
    BK_ASSERT(at_second < second->count);
    if (first->letters != NULL) return first->letters[at_first] == second->letters[at_second];
    return first->lines[at_first].text == second->lines[at_second].text;
}

bool bk_diff_side_is_equal(const bk_diff_side *side, uint32_t first, uint32_t second) {
    BK_ASSERT(first < side->count);
    BK_ASSERT(second < side->count);
    if (side->letters != NULL) return side->letters[first] == side->letters[second];
    return side->lines[first].whole == side->lines[second].whole;
}

bool bk_diff_letter_is_blank(uint32_t letter) {
    BK_ASSERT(letter <= 0x10FFFFU);
    if (letter <= ' ') return letter == ' ' || (letter >= 0x09U && letter <= 0x0DU);
    if (letter < 0xA0U) return false;
    BK_ASSERT(letter >= 0xA0U);
    if (letter == 0xA0U || letter == 0x1680U || letter == 0xFEFFU) return true;
    if (letter >= 0x2000U && letter <= 0x200AU) return true;
    return letter == 0x2028U || letter == 0x2029U || letter == 0x202FU || letter == 0x205FU ||
           letter == 0x3000U;
}

bool bk_diff_letter_is_capital(uint32_t letter) {
    BK_ASSERT(letter <= UINT16_MAX);
    BK_ASSERT(letter != '\r');
    return letter >= 'A' && letter <= 'Z';
}

bool bk_diff_letter_is_of_word(uint32_t letter) {
    BK_ASSERT(letter <= UINT16_MAX);
    BK_ASSERT(letter != '\r'); // No text has it inside.
    if (letter >= 'a' && letter <= 'z') return true;
    return bk_diff_letter_is_capital(letter) || (letter >= '0' && letter <= '9');
}

// Where to cut -----------------------------------------------------------------------------------

typedef enum side_class {
    SIDE_SMALL = 0,
    SIDE_CAPITAL,
    SIDE_DIGIT,
    SIDE_END,
    SIDE_OTHER,
    SIDE_SEPARATOR,
    SIDE_SPACE,
    SIDE_BREAK,
    SIDE_CLASSES,
} side_class;

static side_class side_classify(uint32_t letter) {
    BK_ASSERT(letter <= UINT16_MAX);
    BK_ASSERT(letter != '\r'); // No text has it inside.
    if (letter == '\n') return SIDE_BREAK;
    if (letter == ' ' || letter == '\t') return SIDE_SPACE;
    if (letter >= 'a' && letter <= 'z') return SIDE_SMALL;
    if (letter >= 'A' && letter <= 'Z') return SIDE_CAPITAL;
    if (letter >= '0' && letter <= '9') return SIDE_DIGIT;
    return letter == ',' || letter == ';' ? SIDE_SEPARATOR : SIDE_OTHER;
}

static int64_t side_score_letters(const bk_diff_side *side, uint32_t place) {
    static const int64_t scores[SIDE_CLASSES] = {[SIDE_END] = 10,
        [SIDE_OTHER] = 2,
        [SIDE_SEPARATOR] = 30,
        [SIDE_SPACE] = 3,
        [SIDE_BREAK] = 10};
    BK_ASSERT(side->letters != NULL);
    BK_ASSERT(place <= side->count);
    const side_class before = place > 0 ? side_classify(side->letters[place - 1U]) : SIDE_END;
    const side_class after = place < side->count ? side_classify(side->letters[place]) : SIDE_END;
    // The line break goes before the change.
    if (before == SIDE_BREAK) return 150;
    int64_t score = scores[before] + scores[after];
    BK_ASSERT(score >= 0);
    if (before != after) score += 10;
    if (before == SIDE_SMALL && after == SIDE_CAPITAL) score += 1;
    return score;
}

int64_t bk_diff_side_score(const bk_diff_side *side, uint32_t place) {
    BK_ASSERT(place <= side->count);
    BK_ASSERT((side->lines == NULL) != (side->letters == NULL));
    if (side->letters != NULL) return side_score_letters(side, place);
    const int64_t before = place == 0 ? 0 : side->lines[place - 1U].indentation;
    const int64_t after = place == side->count ? 0 : side->lines[place].indentation;
    return 1000 - (before + after);
}
