#include "edit/next_value.h"

#include "base/assert.h"
#include "base/utf8.h"
#include "rules/names.h"
#include "rules/pattern_set.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VALUE_TEXT_MAX 64U    // Bytes of a number. A longer one is no value.
#define VALUE_WHOLE_MAX 21U   // Digits before its point, where Monaco starts to write exponents.
#define VALUE_DIGITS_MAX 90U  // Those, one more, and as many decimals as the text has letters.
#define VALUE_EXPONENT_MAX 99 // More are too much for a number that Monaco can write.
#define VALUE_SETS 4U
#define VALUE_SET_WORDS 7U
#define VALUE_WORD_BYTES 10U

// `_defaultValueSet`. A set with fewer words ends with an empty one.
static const char value_sets[VALUE_SETS][VALUE_SET_WORDS][VALUE_WORD_BYTES] = {
    {"true", "false"},
    {"True", "False"},
    {"Private", "Public", "Friend", "ReadOnly", "Partial", "Protected", "WriteOnly"},
    {"public", "protected", "private"},
};

// The bytes of a word of the sets.
static uint32_t value_word_bytes(const char *word) {
    uint32_t bytes = 0;
    BK_ASSERT(word != NULL);
    // The bound also keeps gcc from making a call to `strlen` of it.
    while (bytes < VALUE_WORD_BYTES && word[bytes] != '\0') bytes += 1;
    BK_ASSERT(bytes < VALUE_WORD_BYTES);
    return bytes;
}

static bool value_word_is(const char *word, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    const uint32_t bytes = value_word_bytes(word);
    if (bytes == 0 || bytes != text.size) return false;
    for (uint32_t at = 0; at < bytes; at += 1) {
        if ((uint8_t)word[at] != text.text[at]) return false;
    }
    BK_ASSERT(bytes > 0);
    return true;
}

// `valueSetsReplace`.
static uint32_t value_next_word(bk_name text, bool is_next, uint8_t *value) {
    BK_ASSERT(value != NULL);
    for (uint32_t set = 0; set < VALUE_SETS; set += 1) {
        uint32_t count = 0;
        uint32_t found = VALUE_SET_WORDS;
        for (uint32_t index = 0; index < VALUE_SET_WORDS; index += 1) {
            if (value_sets[set][index][0] == '\0') break;
            if (value_word_is(value_sets[set][index], text)) found = index;
            count += 1;
        }
        if (found == VALUE_SET_WORDS) continue;
        BK_ASSERT(count > 1);
        const char *word = value_sets[set][(found + (is_next ? 1U : count - 1U)) % count];
        const uint32_t bytes = value_word_bytes(word);
        for (uint32_t at = 0; at < bytes; at += 1) value[at] = (uint8_t)word[at];
        return bytes;
    }
    return 0;
}

// Numbers ----------------------------------------------------------------------------------------

// A number as JavaScript reads it: digits, a point somewhere among them, and an exponent.
typedef struct value_number {
    uint8_t digits[VALUE_TEXT_MAX]; // From the first one that is not zero.
    uint32_t count;
    int32_t point; // How many digits are before the point. Below zero, zeros go between them.
    bool is_negative;
} value_number;

static bool value_is_digit(bk_name text, uint32_t at) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(at <= text.size);
    return at < text.size && text.text[at] >= '0' && text.text[at] <= '9';
}

// Without the spaces of JavaScript at its ends.
static bk_name value_trim(bk_name text) {
    uint32_t start = 0;
    uint32_t end = text.size;
    while (start < end && bk_letter_is_space(bk_utf8_point(&text.text[start]))) {
        start += bk_utf8_letter_bytes(&text.text[start], end - start);
    }
    while (end > start) {
        uint32_t before = end - 1U;
        while (before > start && bk_utf8_is_tail(text.text[before])) before -= 1;
        if (!bk_letter_is_space(bk_utf8_point(&text.text[before]))) break;
        end = before;
    }
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text.size);
    return (bk_name){.text = end == start ? NULL : &text.text[start], .size = end - start};
}

// `0x0`, `0b0` and `0o0`: the only ones with a prefix where `Number` and `parseFloat` agree.
static bool value_is_prefixed_zero(bk_name text) {
    BK_ASSERT(text.size <= VALUE_TEXT_MAX);
    if (text.size < 3 || text.text[0] != '0') return false;
    const uint8_t prefix = text.text[1] | 0x20U;
    if (prefix != 'x' && prefix != 'b' && prefix != 'o') return false;
    for (uint32_t at = 2; at < text.size; at += 1) {
        if (text.text[at] != '0') return false;
    }
    BK_ASSERT(text.text[text.size - 1U] == '0');
    return true;
}

// The exponent of a number, from its `e` to the end of the text. False if it is not one.
static bool value_exponent(bk_name text, uint32_t at, int32_t *exponent) {
    BK_ASSERT(at <= text.size);
    *exponent = 0;
    if (at == text.size) return true;
    if ((text.text[at] | 0x20U) != 'e') return false;
    at += 1;
    const bool is_negative = at < text.size && text.text[at] == '-';
    if (at < text.size && (text.text[at] == '-' || text.text[at] == '+')) at += 1;
    if (!value_is_digit(text, at)) return false;
    for (; value_is_digit(text, at); at += 1) {
        *exponent = (*exponent * 10) + (text.text[at] - '0');
        if (*exponent > VALUE_EXPONENT_MAX) return false;
    }
    if (is_negative) *exponent = -*exponent;
    BK_ASSERT(*exponent >= -VALUE_EXPONENT_MAX);
    return at == text.size;
}

// `Number(text)`, where it is the same as `parseFloat(text)`. False if it is not a number, or if it
// is out of what this can write.
static bool value_read(bk_name text, value_number *number) {
    *number = (value_number){.count = 0};
    BK_ASSERT(text.size <= VALUE_TEXT_MAX);
    if (value_is_prefixed_zero(text)) return true;
    uint32_t at = 0;
    if (at < text.size && (text.text[at] == '-' || text.text[at] == '+')) {
        number->is_negative = text.text[at] == '-';
        at += 1;
    }
    bool has_digits = false;
    bool has_point = false;
    for (; value_is_digit(text, at) || (at < text.size && text.text[at] == '.' && !has_point);
        at += 1) {
        if (text.text[at] == '.') {
            has_point = true;
            continue;
        }
        has_digits = true;
        const bool is_zero = text.text[at] == '0' && number->count == 0;
        if (!is_zero) {
            number->digits[number->count] = text.text[at] - '0';
            number->count += 1;
        }
        if (is_zero && has_point) number->point -= 1;
        if (!is_zero && !has_point) number->point += 1;
    }
    int32_t exponent;
    if (!has_digits || !value_exponent(text, at, &exponent)) return false;
    number->point += exponent;
    BK_ASSERT(number->count <= VALUE_TEXT_MAX);
    return number->count == 0 || number->point <= (int32_t)VALUE_WHOLE_MAX;
}

// Digits from the last one to the first, of a number times ten to the power of its decimals.
typedef struct value_scaled {
    uint8_t digits[VALUE_DIGITS_MAX];
    bool is_negative;
} value_scaled;

// Adds or takes one at the digit `at`, without looking at the sign.
static void value_step(value_scaled *scaled, uint32_t at, bool is_adding) {
    BK_ASSERT(at < VALUE_DIGITS_MAX);
    const uint8_t edge = is_adding ? 9 : 0;
    while (scaled->digits[at] == edge) {
        scaled->digits[at] = is_adding ? 0 : 9;
        at += 1;
        BK_ASSERT(at < VALUE_DIGITS_MAX);
    }
    scaled->digits[at] = (uint8_t)(is_adding ? scaled->digits[at] + 1U : scaled->digits[at] - 1U);
}

// `Math.floor(n1 * precision)`: the digits after the last decimal go, down.
static value_scaled value_scale(const value_number *number, uint32_t decimals) {
    value_scaled scaled = {.is_negative = number->is_negative && number->count > 0};
    BK_ASSERT(decimals <= VALUE_TEXT_MAX);
    BK_ASSERT(number->count == 0 || number->point <= (int32_t)VALUE_WHOLE_MAX);
    bool has_rest = false;
    for (uint32_t index = 0; index < number->count; index += 1) {
        const int32_t place = number->point + (int32_t)decimals - 1 - (int32_t)index;
        if (place < 0) {
            has_rest = has_rest || number->digits[index] != 0;
        } else {
            BK_ASSERT(place < (int32_t)VALUE_DIGITS_MAX);
            scaled.digits[place] = number->digits[index];
        }
    }
    if (has_rest && scaled.is_negative) value_step(&scaled, 0, true);
    return scaled;
}

static bool value_has_whole(const value_scaled *scaled, uint32_t decimals) {
    BK_ASSERT(scaled != NULL);
    BK_ASSERT(decimals < VALUE_DIGITS_MAX);
    for (uint32_t at = decimals; at < VALUE_DIGITS_MAX; at += 1) {
        if (scaled->digits[at] != 0) return true;
    }
    return false;
}

// Adds one, or takes one.
static void value_move(value_scaled *scaled, uint32_t decimals, bool is_next) {
    BK_ASSERT(decimals < VALUE_DIGITS_MAX);
    if (is_next != scaled->is_negative) {
        value_step(scaled, decimals, true);
        return;
    }
    if (value_has_whole(scaled, decimals)) {
        value_step(scaled, decimals, false);
        return;
    }
    // Below one: what is left from it, on the other side of zero.
    bool has_borrowed = false;
    for (uint32_t at = 0; at < decimals; at += 1) {
        const uint32_t digit = scaled->digits[at];
        if (!has_borrowed && digit == 0) continue;
        scaled->digits[at] = (uint8_t)((has_borrowed ? 9U : 10U) - digit);
        has_borrowed = true;
    }
    if (!has_borrowed) scaled->digits[decimals] = 1;
    scaled->is_negative = !scaled->is_negative;
    BK_ASSERT(has_borrowed != value_has_whole(scaled, decimals));
}

// Without zeros at its ends, and `0` for zero.
static uint32_t value_write(const value_scaled *scaled, uint32_t decimals, uint8_t *value) {
    uint32_t first = VALUE_DIGITS_MAX - 1U;
    while (first > decimals && scaled->digits[first] == 0) first -= 1;
    uint32_t last = 0;
    while (last < decimals && scaled->digits[last] == 0) last += 1;
    BK_ASSERT(last <= decimals);
    BK_ASSERT(first >= decimals);
    const bool is_zero = first == decimals && last == decimals && scaled->digits[first] == 0;
    uint32_t bytes = 0;
    if (scaled->is_negative && !is_zero) {
        value[bytes] = '-';
        bytes += 1;
    }
    for (uint32_t at = first + 1U; at > last; at -= 1) {
        if (at == decimals) {
            value[bytes] = '.';
            bytes += 1;
        }
        value[bytes] = (uint8_t)('0' + scaled->digits[at - 1U]);
        bytes += 1;
        BK_ASSERT(bytes < BK_NEXT_VALUE_MAX);
    }
    return bytes;
}

// `value.length - (value.lastIndexOf('.') + 1)`, in units of UTF-16: all of them without a point.
static uint32_t value_decimals(bk_name text) {
    uint32_t units = 0;
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size; at += 1) {
        if (text.text[at] == '.') {
            units = 0;
        } else if (!bk_utf8_is_tail(text.text[at])) {
            units += text.text[at] >= 0xF0U ? 2U : 1U;
        }
    }
    BK_ASSERT(units <= text.size);
    return units;
}

// `numberReplace`.
static uint32_t value_next_number(bk_name text, bool is_next, uint8_t *value) {
    BK_ASSERT(value != NULL);
    if (text.size > VALUE_TEXT_MAX) return 0;
    const bk_name trimmed = value_trim(text);
    value_number number;
    if (trimmed.size == 0 || !value_read(trimmed, &number)) return 0;
    // From zero it does not go below.
    if (number.count == 0 && !is_next) return 0;
    const uint32_t decimals = value_decimals(text);
    value_scaled scaled = value_scale(&number, decimals);
    value_move(&scaled, decimals, is_next);
    const uint32_t bytes = value_write(&scaled, decimals, value);
    BK_ASSERT(bytes > 0);
    return bytes;
}

uint32_t bk_next_value(bk_name text, bool is_next, uint8_t value[BK_NEXT_VALUE_MAX]) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (text.size == 0) return 0;
    const uint32_t bytes = value_next_number(text, is_next, value);
    BK_ASSERT(bytes < BK_NEXT_VALUE_MAX);
    return bytes > 0 ? bytes : value_next_word(text, is_next, value);
}
