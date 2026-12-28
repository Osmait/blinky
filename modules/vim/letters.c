#define BLK_UNSTABLE
#include "vim/letters.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/letter_case.h"
#include "base/utf8.h"

#include "vim/emoji_ranges.h"
#include "vim/letter_ranges.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COUNT(array) ((uint32_t)(sizeof(array) / sizeof((array)[0])))
#define LETTERS_END 0x110000U
#define NUMBER_MAX (UINT32_MAX / 2U)

static uint32_t letters_find(const bk_vim_class_range *ranges, uint32_t count, uint32_t letter) {
    BK_ASSERT(count > 0);
    uint32_t low = 0;
    uint32_t high = count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (letter < ranges[middle].first) {
            high = middle;
        } else if (letter > ranges[middle].last) {
            low = middle + 1U;
        } else {
            return ranges[middle].kind;
        }
    }
    BK_ASSERT(low <= count);
    return BK_VIM_NOWHERE;
}

static uint32_t letters_kind_far(uint32_t letter) {
    BK_ASSERT(letter >= 0x100U);
    const uint32_t emoji = letters_find(bk_vim_emoji_ranges, COUNT(bk_vim_emoji_ranges), letter);
    if (emoji != BK_VIM_NOWHERE) return emoji;
    const uint32_t kind = letters_find(bk_vim_class_ranges, COUNT(bk_vim_class_ranges), letter);
    BK_ASSERT(kind == BK_VIM_NOWHERE || kind <= 0x10FFFFU);
    return kind == BK_VIM_NOWHERE ? 2U : kind;
}

static bool letters_bit(const bk_vim_keywords *keywords, uint32_t letter) {
    BK_ASSERT(letter < 256U);
    return ((keywords->bits[letter / 64U] >> (letter % 64U)) & 1U) != 0;
}

static void letters_bit_set(bk_vim_keywords *keywords, uint32_t letter, bool is_on) {
    BK_ASSERT(letter < 256U);
    const uint64_t bit = 1ULL << (letter % 64U);
    if (is_on) {
        keywords->bits[letter / 64U] |= bit;
    } else {
        keywords->bits[letter / 64U] &= ~bit;
    }
    BK_ASSERT(letters_bit(keywords, letter) == is_on);
}

uint32_t bk_vim_letter_kind(const bk_vim_keywords *keywords, uint32_t letter, bool is_big) {
    BK_ASSERT(keywords != NULL);
    BK_ASSERT(letter <= 0x10FFFFU);
    if (letter >= 0x100U) {
        const uint32_t far = letters_kind_far(letter);
        return is_big && far > 0 ? 1U : far;
    }
    if (letter == ' ' || letter == '\t' || letter == 0 || letter == 0xA0U) return 0;
    if (is_big) return 1;
    return letters_bit(keywords, letter) ? 2U : 1U;
}

static void letters_alphabet(bk_vim_keywords *keywords, bool is_on) {
    BK_ASSERT(keywords != NULL);
    for (uint32_t at = 0; at < 26; at += 1) {
        letters_bit_set(keywords, 'a' + at, is_on);
        letters_bit_set(keywords, 'A' + at, is_on);
    }
    letters_bit_set(keywords, 0xB5U, is_on);
    for (uint32_t letter = 0xC0U; letter < 0x100U; letter += 1) {
        if (letter != 0xD7U && letter != 0xF7U) letters_bit_set(keywords, letter, is_on);
    }
    BK_ASSERT(letters_bit(keywords, 'a') == is_on);
}

bk_vim_keywords bk_vim_keywords_usual(void) {
    bk_vim_keywords keywords = {0};
    const bool is_read = bk_vim_keywords_read(&keywords, BK_VIM_TEXT("@,48-57,_,192-255"));
    BK_ASSERT(is_read);
    BK_ASSERT(letters_bit(&keywords, '_'));
    return keywords;
}

/// One end of a range: a number, or a letter as it is.
static uint32_t letters_item(bk_vim_text item) {
    if (item.size == 0) return BK_VIM_NOWHERE;
    uint32_t at = 0;
    if (bk_vim_is_digit(item.bytes[0])) {
        const uint32_t number = bk_vim_number_read(item, &at);
        BK_ASSERT(number != BK_VIM_NOWHERE);
        return at == item.size ? number : BK_VIM_NOWHERE;
    }
    const uint32_t point = bk_utf8_point(item.bytes);
    BK_ASSERT(point <= 0x10FFFFU);
    return bk_utf8_point_bytes(point) == item.size ? point : BK_VIM_NOWHERE;
}

static bool letters_range(bk_vim_keywords *keywords, bk_vim_text item, bool is_on) {
    BK_ASSERT(item.size > 0);
    const uint32_t dash = bk_vim_text_find(item, 1, '-');
    const uint32_t first = letters_item(bk_vim_text_part(item, 0, dash));
    const uint32_t last = dash < item.size
                              ? letters_item(bk_vim_text_part(item, dash + 1U, item.size))
                              : first;
    if (first == BK_VIM_NOWHERE || last == BK_VIM_NOWHERE || last < first) return false;
    for (uint32_t letter = first; letter <= last && letter < 256U; letter += 1) {
        letters_bit_set(keywords, letter, is_on);
    }
    BK_ASSERT(first >= 256U || letters_bit(keywords, first) == is_on);
    return true;
}

bool bk_vim_keywords_read(bk_vim_keywords *keywords, bk_vim_text value) {
    BK_ASSERT(value.bytes != NULL || value.size == 0);
    bk_vim_keywords read = {0};
    bool was_empty = false;
    uint32_t start = 0;
    while (start < value.size) {
        const uint32_t end = bk_vim_text_find(value, start, ',');
        bk_vim_text item = bk_vim_text_part(value, start, end);
        start = end + 1U;
        if (item.size == 0) { // `,,` is the comma itself.
            if (was_empty) letters_bit_set(&read, ',', true);
            was_empty = !was_empty;
            continue;
        }
        was_empty = false;
        const bool is_on = !(item.bytes[0] == '^' && item.size > 1);
        if (!is_on) item = bk_vim_text_part(item, 1, item.size);
        if (bk_vim_text_is(item, BK_VIM_TEXT("@"))) {
            letters_alphabet(&read, is_on);
        } else if (!letters_range(&read, item, is_on)) {
            return false;
        }
    }
    *keywords = read;
    BK_ASSERT(keywords->bits[0] == read.bits[0]);
    return true;
}

/// The first letter after one that may be of another kind.
static uint32_t letters_border(const bk_vim_class_range *ranges, uint32_t count, uint32_t after) {
    uint32_t low = 0;
    uint32_t high = count;
    BK_ASSERT(count > 0);
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (ranges[middle].last < after) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    if (low == count) return LETTERS_END;
    BK_ASSERT(ranges[low].last >= after);
    return ranges[low].first > after ? ranges[low].first : ranges[low].last + 1U;
}

/// The same with the ones below 256, which are of `'iskeyword'`.
static uint32_t letters_change(uint32_t after) {
    if (after < 0xFFU) return after + 1U;
    if (after == 0xFFU) return 0x100U;
    const uint32_t kind = letters_border(bk_vim_class_ranges, COUNT(bk_vim_class_ranges), after);
    const uint32_t emoji = letters_border(bk_vim_emoji_ranges, COUNT(bk_vim_emoji_ranges), after);
    BK_ASSERT(kind > after);
    BK_ASSERT(emoji > after);
    return kind < emoji ? kind : emoji;
}

bool bk_vim_keywords_run(
    const bk_vim_keywords *keywords, uint32_t from, uint32_t *first, uint32_t *last) {
    uint32_t at = from;
    BK_ASSERT(keywords != NULL);
    while (at < LETTERS_END && !bk_vim_keywords_have(keywords, at)) at = letters_change(at);
    if (at >= LETTERS_END) return false;
    *first = at;
    while (at < LETTERS_END && bk_vim_keywords_have(keywords, at)) at = letters_change(at);
    *last = at - 1U;
    BK_ASSERT(*first <= *last);
    return true;
}

uint32_t bk_vim_word_kind(void *context, uint32_t letter) {
    const bk_vim_keywords *keywords = context;
    const uint32_t kind = bk_vim_letter_kind(keywords, letter, false);
    BK_ASSERT(kind != BK_VIM_NOWHERE);
    return kind < 2U ? 0U : kind;
}

bool bk_vim_keywords_have(const bk_vim_keywords *keywords, uint32_t letter) {
    BK_ASSERT(keywords != NULL);
    BK_ASSERT(letter <= 0x10FFFFU);
    if (letter < 256U) return letters_bit(keywords, letter);
    return letters_kind_far(letter) >= 2U;
}

uint32_t bk_vim_upper(uint32_t letter) {
    BK_ASSERT(letter <= 0x10FFFFU);
    if (letter == 0xDFU) return 0x1E9EU; // Unicode says two letters, and Vim has one.
    return bk_letter_upper_simple(letter);
}

uint32_t bk_vim_lower(uint32_t letter) {
    BK_ASSERT(letter <= 0x10FFFFU);
    return bk_letter_lower_simple(letter);
}

uint32_t bk_vim_other_case(uint32_t letter) {
    const uint32_t upper = bk_vim_upper(letter);
    BK_ASSERT(letter <= 0x10FFFFU);
    BK_ASSERT(upper <= 0x10FFFFU);
    return upper != letter ? upper : bk_vim_lower(letter);
}

bool bk_vim_letter_add(bk_vim_letter *letter, uint32_t point) {
    BK_ASSERT(point < LETTERS_END);
    BK_ASSERT(letter->size <= BK_VIM_LETTER_BYTES);
    const uint32_t bytes = bk_utf8_point_bytes(point);
    if (bytes > BK_VIM_LETTER_BYTES - letter->size) return false;
    if (letter->size == 0) letter->point = point;
    bk_grapheme state = {0};
    uint32_t at = 0;
    while (at < letter->size) {
        const uint32_t before = bk_utf8_point(letter->bytes + at);
        (void)bk_grapheme_next(&state, before);
        at += bk_utf8_point_bytes(before);
    }
    if (letter->size > 0 && bk_grapheme_next(&state, point)) return false;
    letter->size += bk_utf8_write(point, letter->bytes + letter->size);
    return true;
}

bk_vim_letter bk_vim_letter_of(uint32_t point) {
    bk_vim_letter letter = {0};
    const bool is_added = bk_vim_letter_add(&letter, point);
    BK_ASSERT(is_added);
    BK_ASSERT(letter.point == point);
    return letter;
}

bool bk_vim_is_digit(uint32_t letter) {
    return letter >= '0' && letter <= '9';
}

bool bk_vim_is_hex(uint32_t letter) {
    const uint32_t small = letter | 0x20U;
    return bk_vim_is_digit(letter) || (small >= 'a' && small <= 'f');
}

bool bk_vim_is_alpha(uint32_t letter) {
    const uint32_t small = letter | 0x20U;
    return small >= 'a' && small <= 'z';
}

uint32_t bk_vim_digit(uint32_t letter) {
    BK_ASSERT(bk_vim_is_hex(letter));
    const uint32_t digit = bk_vim_is_digit(letter) ? letter - '0' : (letter | 0x20U) - 'a' + 10U;
    BK_ASSERT(digit < 16U);
    return digit;
}

uint32_t bk_vim_number_read(bk_vim_text text, uint32_t *at) {
    BK_ASSERT(at != NULL);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (*at >= text.size || !bk_vim_is_digit(text.bytes[*at])) return BK_VIM_NOWHERE;
    uint64_t number = 0;
    while (*at < text.size && bk_vim_is_digit(text.bytes[*at])) {
        number = (number * 10U) + (text.bytes[*at] - (uint32_t)'0');
        if (number > NUMBER_MAX) number = NUMBER_MAX;
        *at += 1;
    }
    return (uint32_t)number;
}
