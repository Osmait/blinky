#include "features/fuzzy_text.h"

#include "base/assert.h"
#include "base/letter_case.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "edit/case_text.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_POINT_WIDE 0x10000U // From here on, a letter is two units.
#define TEXT_HIGH 0xD800U
#define TEXT_LOW 0xDC00U
#define TEXT_LOW_END 0xE000U

static uint32_t text_put(uint16_t *units, uint32_t count, uint32_t point) {
    BK_ASSERT(count <= BK_FUZZY_UNITS_MAX);
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_pair = point >= TEXT_POINT_WIDE;
    const uint32_t high = is_pair ? TEXT_HIGH + ((point - TEXT_POINT_WIDE) >> 10U) : point;
    if (count < BK_FUZZY_UNITS_MAX) units[count++] = (uint16_t)high;
    if (is_pair && count < BK_FUZZY_UNITS_MAX) {
        units[count++] = (uint16_t)(TEXT_LOW + ((point - TEXT_POINT_WIDE) & 0x3FFU));
    }
    return count;
}

static uint8_t text_ascii_lower(uint8_t byte) {
    BK_ASSERT(byte < 0x80U);
    const bool is_capital = byte >= 'A' && byte <= 'Z';
    return is_capital ? (uint8_t)(byte + ('a' - 'A')) : byte;
}

static bool text_is_ascii(const uint8_t *bytes, uint32_t count) {
    uint8_t all = 0;
    BK_ASSERT(bytes != NULL || count == 0);
    for (uint32_t at = 0; at < count; at += 1U) all |= bytes[at];
    BK_ASSERT(count > 0 || all == 0);
    return all < 0x80U;
}

static void text_put_lower(bk_fuzzy_text *text, uint32_t point, bool is_final) {
    uint32_t letters[BK_LETTER_CASE_MAX] = {BK_LETTER_FINAL_SIGMA};
    BK_ASSERT(!is_final || point == BK_LETTER_SIGMA);
    const uint32_t count = is_final ? 1U : bk_letter_lower(point, letters);
    BK_ASSERT(count > 0);
    for (uint32_t at = 0; at < count; at += 1U) {
        text->lower_count = text_put(text->lower, text->lower_count, letters[at]);
    }
}

void bk_fuzzy_read(bk_fuzzy_text *text, bk_name from) {
    const uint32_t most = from.size < BK_FUZZY_UNITS_MAX ? from.size : BK_FUZZY_UNITS_MAX;
    BK_ASSERT(from.text != NULL || from.size == 0);
    text->is_ascii = text_is_ascii(from.text, most);
    text->is_cased_after = false;
    if (text->is_ascii) {
        for (uint32_t at = 0; at < most; at += 1U) {
            text->units[at] = from.text[at];
            text->lower[at] = text_ascii_lower(from.text[at]);
        }
        text->count = most;
        text->lower_count = most;
        return;
    }
    text->count = 0;
    text->lower_count = 0;
    uint32_t at = 0;
    while (at < from.size) {
        uint32_t bytes = 0;
        const uint32_t point = bk_case_point(from, at, &bytes);
        const uint32_t units = point >= TEXT_POINT_WIDE ? 2U : 1U;
        if (text->count + units > BK_FUZZY_UNITS_MAX) break; // No letter is kept in part.
        const bool is_final = point == BK_LETTER_SIGMA &&
                              bk_case_is_cased_before(from, at, 0, NULL, 0) &&
                              !bk_case_is_cased_after(from, at + bytes, from.size);
        text->count = text_put(text->units, text->count, point);
        text_put_lower(text, point, is_final);
        at += bytes;
    }
    text->is_cased_after = bk_case_is_cased_after(from, at, from.size);
    BK_ASSERT(text->count > 0);
    BK_ASSERT(text->lower_count >= text->count);
}

// The letter at a unit, which may be half of one, and how many units it has.
static uint32_t text_point(const bk_fuzzy_text *text, uint32_t at, uint32_t *units) {
    BK_ASSERT(at < text->count);
    BK_ASSERT(units != NULL);
    const uint32_t high = text->units[at];
    const uint32_t low = at + 1U < text->count ? text->units[at + 1U] : 0U;
    const bool is_pair = high >= TEXT_HIGH && high < TEXT_LOW && low >= TEXT_LOW &&
                         low < TEXT_LOW_END;
    *units = is_pair ? 2U : 1U;
    return is_pair ? TEXT_POINT_WIDE + ((high - TEXT_HIGH) << 10U) + (low - TEXT_LOW) : high;
}

// Whether the closest letter that counts at one side of a sigma has a case.
static bool text_is_cased_before(const bk_fuzzy_text *text, uint32_t at) {
    BK_ASSERT(at < text->count);
    BK_ASSERT(text->count <= BK_FUZZY_UNITS_MAX);
    bool is_cased = false;
    // From the start, as a letter is read from its first unit.
    for (uint32_t from = 0; from < at;) {
        uint32_t units = 0;
        const uint32_t point = text_point(text, from, &units);
        if (!bk_case_is(point, BK_LETTER_CASE_IGNORABLE)) {
            is_cased = bk_case_is(point, BK_LETTER_CASED);
        }
        from += units;
    }
    return is_cased;
}

static bool text_is_cased_after(const bk_fuzzy_text *text, uint32_t at) {
    BK_ASSERT(at <= text->count);
    BK_ASSERT(text->count <= BK_FUZZY_UNITS_MAX);
    while (at < text->count) {
        uint32_t units = 0;
        const uint32_t point = text_point(text, at, &units);
        if (!bk_case_is(point, BK_LETTER_CASE_IGNORABLE)) return bk_case_is(point, BK_LETTER_CASED);
        at += units;
    }
    return text->is_cased_after;
}

void bk_fuzzy_swap(const bk_fuzzy_text *text, uint32_t at, bk_fuzzy_text *swapped) {
    BK_ASSERT(at + 1U < text->count);
    BK_ASSERT(text->count <= BK_FUZZY_UNITS_MAX);
    BK_ASSERT(text != swapped);
    *swapped = *text;
    swapped->units[at] = text->units[at + 1U];
    swapped->units[at + 1U] = text->units[at];
    if (text->is_ascii) {
        swapped->lower[at] = text->lower[at + 1U];
        swapped->lower[at + 1U] = text->lower[at];
        return;
    }
    BK_ASSERT(swapped->count == text->count);
    swapped->lower_count = 0;
    for (uint32_t from = 0; from < swapped->count;) {
        uint32_t units = 0;
        const uint32_t point = text_point(swapped, from, &units);
        const bool is_final = point == BK_LETTER_SIGMA && text_is_cased_before(swapped, from) &&
                              !text_is_cased_after(swapped, from + units);
        text_put_lower(swapped, point, is_final);
        from += units;
    }
}

// The bit of a unit in lower case. The two sigmas have one, and so do all the halves of letters:
// swapping two neighbours may change one for another.
static uint64_t text_bit(uint32_t unit) {
    BK_ASSERT(unit <= UINT16_MAX);
    BK_ASSERT(unit < 'A' || unit > 'Z');
    uint32_t bit = 0;
    if (unit >= 'a' && unit <= 'z') {
        bit = unit - 'a';
    } else if (unit >= '0' && unit <= '9') {
        bit = 26U + unit - '0';
    } else if (unit < 0x80U) {
        bit = 36U + (unit % 11U);
    } else if (unit >= TEXT_HIGH && unit < TEXT_LOW_END) {
        bit = 47U;
    } else {
        bit = 48U + ((unit == BK_LETTER_FINAL_SIGMA ? unit + 1U : unit) % 16U);
    }
    return UINT64_C(1) << bit;
}

uint64_t bk_fuzzy_letters(bk_name from) {
    uint64_t bits = 0;
    BK_ASSERT(from.text != NULL || from.size == 0);
    for (uint32_t at = 0; at < from.size;) {
        if (from.text[at] < 0x80U) {
            bits |= text_bit(text_ascii_lower(from.text[at]));
            at += 1U;
            continue;
        }
        uint32_t bytes = 0;
        uint32_t letters[BK_LETTER_CASE_MAX];
        const uint32_t count = bk_letter_lower(bk_case_point(from, at, &bytes), letters);
        for (uint32_t index = 0; index < count; index += 1U) {
            bits |= text_bit(letters[index] < TEXT_POINT_WIDE ? letters[index] : TEXT_HIGH);
        }
        at += bytes;
    }
    BK_ASSERT(bits != 0 || from.size == 0);
    return bits;
}

uint64_t bk_fuzzy_letters_from(const bk_fuzzy_text *text, uint32_t start) {
    BK_ASSERT(start <= text->count);
    BK_ASSERT(text->lower_count >= text->count);
    // Swapping would compare other letters, so nothing can be said.
    if (text->lower_count != text->count) return 0;
    uint64_t bits = 0;
    const uint32_t end = text->count < BK_FUZZY_LETTERS_MAX ? text->count : BK_FUZZY_LETTERS_MAX;
    for (uint32_t at = start; at < end; at += 1U) bits |= text_bit(text->lower[at]);
    return bits;
}
