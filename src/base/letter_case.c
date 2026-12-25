#include "base/letter_case.h"

#include "base/assert.h"
#include "base/unicode_cases.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_POINTS 0x110000U

uint32_t bk_letter_class(uint32_t point) {
    BK_ASSERT(point < LETTER_POINTS);
    const uint32_t high = unicode_case_high[point >> 12U];
    const uint32_t middle = unicode_case_middle[(high * 64U) + ((point >> 6U) % 64U)];
    const uint32_t found = unicode_case_low[(middle * 64U) + (point % 64U)];
    BK_ASSERT(found < 64U);
    return found;
}

// The letter among the special ones, or the count of them.
static uint32_t letter_special(uint32_t point) {
    const uint32_t count = sizeof(unicode_case_specials) / sizeof(unicode_case_specials[0]);
    uint32_t low = 0;
    uint32_t high = count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (unicode_case_specials[middle].point < point) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= count);
    if (low < count && unicode_case_specials[low].point == point) return low;
    return count;
}

// The run of the simple mappings that has the letter, or the count of them.
static uint32_t letter_run(uint32_t point) {
    const uint32_t count = sizeof(unicode_case_runs) / sizeof(unicode_case_runs[0]);
    uint32_t low = 0;
    uint32_t high = count;
    // The last run that starts at the letter or before it.
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (unicode_case_runs[middle][0] <= point) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= count);
    if (low == 0) return count;
    const uint32_t *run = unicode_case_runs[low - 1U];
    BK_ASSERT(run[2] > 0);
    const bool is_in = point <= run[1] && (point - run[0]) % run[2] == 0;
    return is_in ? low - 1U : count;
}

// The letter of the simple mapping, which `UnicodeData.txt` has for the special ones too.
static uint32_t letter_simple(uint32_t point, bool is_upper) {
    BK_ASSERT(point < LETTER_POINTS);
    if (point < 0x80U) { // ASCII, at once.
        const uint32_t small = point | 0x20U;
        if (small < 'a' || small > 'z') return point;
        return is_upper ? small ^ 0x20U : small;
    }
    const uint32_t run = letter_run(point);
    if (run == sizeof(unicode_case_runs) / sizeof(unicode_case_runs[0])) return point;
    // Around zero, so a letter before comes back.
    const uint32_t letter = point + unicode_case_runs[run][is_upper ? 3U : 4U];
    BK_ASSERT(letter < LETTER_POINTS);
    return letter;
}

static uint32_t letter_case(uint32_t point, bool is_upper, uint32_t letters[BK_LETTER_CASE_MAX]) {
    BK_ASSERT(point < LETTER_POINTS);
    BK_ASSERT(letters != NULL);
    letters[0] = point;
    const uint32_t specials = sizeof(unicode_case_specials) / sizeof(unicode_case_specials[0]);
    const uint32_t special = point < 0x80U ? specials : letter_special(point);
    if (special < specials) {
        const uint32_t *found = is_upper ? unicode_case_specials[special].upper
                                         : unicode_case_specials[special].lower;
        uint32_t count = 0;
        while (count < BK_LETTER_CASE_MAX && found[count] != 0) {
            letters[count] = found[count];
            count += 1;
        }
        BK_ASSERT(count > 0);
        return count;
    }
    letters[0] = letter_simple(point, is_upper);
    return 1;
}

uint32_t bk_letter_upper(uint32_t point, uint32_t letters[BK_LETTER_CASE_MAX]) {
    const uint32_t count = letter_case(point, true, letters);
    BK_ASSERT(count >= 1U);
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    return count;
}

uint32_t bk_letter_lower(uint32_t point, uint32_t letters[BK_LETTER_CASE_MAX]) {
    const uint32_t count = letter_case(point, false, letters);
    BK_ASSERT(count >= 1U);
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    return count;
}

uint32_t bk_letter_upper_simple(uint32_t point) {
    BK_ASSERT(point < LETTER_POINTS);
    const uint32_t letter = letter_simple(point, true);
    BK_ASSERT(letter < LETTER_POINTS);
    return letter;
}

uint32_t bk_letter_lower_simple(uint32_t point) {
    BK_ASSERT(point < LETTER_POINTS);
    const uint32_t letter = letter_simple(point, false);
    BK_ASSERT(letter < LETTER_POINTS);
    return letter;
}
