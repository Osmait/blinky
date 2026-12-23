#include "features/completion_text.h"

#include "base/assert.h"
#include "base/letter_case.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "edit/case_text.h"
#include "features/fuzzy_text.h"
#include "rules/names.h"
#include "rules/pattern_set.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_KEY_BYTES 8U
#define TEXT_WIDE 0xF0U // From here on, a first byte is of a letter of two units.
#define TEXT_LATE 0xEEU // And from here to that, of the letters that go after them.

// The bytes in the order of the units. Letters of two units start by a unit from 0xD800 to 0xDFFF,
// so they go before the ones from U+E000 to U+FFFF, which start by the bytes 0xEE and 0xEF.
static uint8_t text_order(uint8_t byte) {
    BK_ASSERT(byte <= 0xF4U); // No text has a larger one.
    if (byte < TEXT_LATE) return byte;
    return byte >= TEXT_WIDE ? (uint8_t)(byte - 2U) : (uint8_t)(byte + 5U);
}

int32_t bk_completion_text_compare(bk_name a, bk_name b) {
    const uint32_t both = a.size < b.size ? a.size : b.size;
    uint32_t at = 0;
    BK_ASSERT(a.text != NULL || a.size == 0);
    BK_ASSERT(b.text != NULL || b.size == 0);
    while (at < both && a.text[at] == b.text[at]) at += 1U;
    if (at < both) return text_order(a.text[at]) < text_order(b.text[at]) ? -1 : 1;
    if (a.size == b.size) return 0;
    return a.size < b.size ? -1 : 1;
}

uint64_t bk_completion_text_key(bk_name text) {
    uint64_t key = 0;
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < TEXT_KEY_BYTES; at += 1U) {
        key = (key << 8U) | (at < text.size ? text_order(text.text[at]) : 0U);
    }
    BK_ASSERT(text.size > 0 || key == 0);
    return key;
}

bool bk_completion_text_is_same(bk_name a, bk_name b) {
    BK_ASSERT(a.text != NULL || a.size == 0);
    BK_ASSERT(b.text != NULL || b.size == 0);
    return a.size == b.size && bk_memory_is_equal(a.text, b.text, a.size);
}

// The letters of a text in lower case, one by one. The text starts at `start`: the last sigma does
// not know what there was before.
typedef struct text_lower {
    bk_name text;
    uint32_t start;
    uint32_t at;
    uint32_t letters[BK_LETTER_CASE_MAX];
    uint32_t count;
    uint32_t next;
} text_lower;

static bool text_lower_next(text_lower *lower, uint32_t *letter) {
    BK_ASSERT(lower->start <= lower->at);
    BK_ASSERT(lower->at <= lower->text.size);
    if (lower->next == lower->count) {
        if (lower->at == lower->text.size) return false;
        uint32_t bytes = 0;
        const uint32_t point = bk_case_point(lower->text, lower->at, &bytes);
        const uint32_t after = lower->at + bytes;
        const bool is_final = point == BK_LETTER_SIGMA &&
                              bk_case_is_cased_before(
                                  lower->text, lower->at, lower->start, NULL, 0) &&
                              !bk_case_is_cased_after(lower->text, after, lower->text.size);
        lower->letters[0] = BK_LETTER_FINAL_SIGMA;
        lower->count = is_final ? 1U : bk_letter_lower(point, lower->letters);
        lower->next = 0;
        lower->at = after;
    }
    BK_ASSERT(lower->next < lower->count);
    BK_ASSERT(lower->count <= BK_LETTER_CASE_MAX);
    *letter = lower->letters[lower->next];
    lower->next += 1U;
    return true;
}

// Whether two texts are the same in lower case, from the start of a letter on.
static bool text_is_same_lower(bk_name a, bk_name b, uint32_t start) {
    text_lower left = {.text = a, .start = start, .at = start};
    text_lower right = {.text = b, .start = start, .at = start};
    BK_ASSERT(start < a.size);
    BK_ASSERT(start < b.size);
    while (true) {
        uint32_t left_letter = 0;
        uint32_t right_letter = 0;
        const bool has_left = text_lower_next(&left, &left_letter);
        const bool has_right = text_lower_next(&right, &right_letter);
        if (has_left != has_right || left_letter != right_letter) return false;
        if (!has_left) return true;
    }
}

uint32_t bk_completion_text_lower(bk_name text, uint8_t *to, uint32_t to_max) {
    uint32_t at = 0;
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(to != NULL || to_max == 0);
    // Most of them are of ASCII, and there are as many as proposals.
    if (text.size <= to_max) {
        while (at < text.size && text.text[at] < 0x80U) {
            to[at] = bk_fuzzy_byte_lower(text.text[at]);
            at += 1U;
        }
    }
    if (at == text.size) return text.size;
    bk_case_out out = {.to = NULL};
    bk_case_lower(&out, text, 0, text.size, NULL, 0);
    const uint32_t size = out.size;
    if (size > to_max) return size;
    out = (bk_case_out){.to = to};
    bk_case_lower(&out, text, 0, text.size, NULL, 0);
    BK_ASSERT(out.size == size);
    return size;
}

bool bk_completion_text_is_alike(bk_name a, bk_name b) {
    const uint32_t both = a.size < b.size ? a.size : b.size;
    BK_ASSERT(a.text != NULL || a.size == 0);
    BK_ASSERT(b.text != NULL || b.size == 0);
    for (uint32_t at = 0; at < both; at += 1U) {
        const uint8_t left = a.text[at];
        const uint8_t right = b.text[at];
        if (left == right) continue;
        if (left < 0x80U && right < 0x80U) {
            if (bk_fuzzy_byte_lower(left) != bk_fuzzy_byte_lower(right)) return false;
            continue;
        }
        // From here on Monaco lowers what is left of both, from the first unit that is not the
        // same. If that is the second half of a letter, it has no other case.
        while (bk_utf8_is_tail(a.text[at])) at -= 1U;
        const uint32_t point = bk_utf8_point(&a.text[at]);
        const uint32_t other = bk_utf8_point(&b.text[at]);
        const bool is_half = point > UINT16_MAX && other > UINT16_MAX &&
                             (point >> 10U) == (other >> 10U);
        return !is_half && text_is_same_lower(a, b, at);
    }
    return a.size == b.size;
}

static uint32_t text_digits(bk_name text, uint32_t at, uint32_t end, uint32_t base) {
    BK_ASSERT(base > 1U);
    BK_ASSERT(base <= 16U);
    BK_ASSERT(at <= end);
    BK_ASSERT(end <= text.size);
    while (at < end) {
        const uint8_t byte = text.text[at];
        uint32_t digit = 16U;
        if (byte >= '0' && byte <= '9') digit = byte - '0';
        if (byte >= 'a' && byte <= 'f') digit = 10U + byte - 'a';
        if (byte >= 'A' && byte <= 'F') digit = 10U + byte - 'A';
        if (digit >= base) break;
        at += 1U;
    }
    return at;
}

// Digits, maybe with a point and an exponent, up to the end.
static bool text_is_decimal(bk_name text, uint32_t at, uint32_t end) {
    BK_ASSERT(at <= end);
    BK_ASSERT(end <= text.size);
    const uint32_t whole = text_digits(text, at, end, 10);
    uint32_t digits = whole - at;
    at = whole;
    if (at < end && text.text[at] == '.') {
        const uint32_t part = text_digits(text, at + 1U, end, 10);
        digits += part - at - 1U;
        at = part;
    }
    if (digits == 0) return false;
    if (at < end && (text.text[at] == 'e' || text.text[at] == 'E')) {
        at += 1U;
        if (at < end && (text.text[at] == '+' || text.text[at] == '-')) at += 1U;
        const uint32_t exponent = text_digits(text, at, end, 10);
        if (exponent == at) return false;
        at = exponent;
    }
    return at == end;
}

bool bk_completion_text_is_number(bk_name text) {
    static const uint8_t infinity[] = {'I', 'n', 'f', 'i', 'n', 'i', 't', 'y'};
    uint32_t start = 0;
    uint32_t end = text.size;
    BK_ASSERT(text.text != NULL || text.size == 0);
    while (start < end && bk_letter_is_space(bk_utf8_point(&text.text[start]))) {
        start += bk_utf8_letter_bytes(&text.text[start], end - start);
    }
    while (end > start) {
        const uint32_t last = bk_case_before(text, end);
        if (!bk_letter_is_space(bk_utf8_point(&text.text[last]))) break;
        end = last;
    }
    // Nothing is zero.
    if (start == end) return true;
    if (end - start > 2U && text.text[start] == '0') {
        const uint8_t kind = text.text[start + 1U] | 0x20U;
        const uint32_t base = kind == 'x' ? 16U : kind == 'o' ? 8U : kind == 'b' ? 2U : 0U;
        if (base > 0) return text_digits(text, start + 2U, end, base) == end;
    }
    if (text.text[start] == '+' || text.text[start] == '-') start += 1U;
    BK_ASSERT(start <= end);
    const bool is_infinity = end - start == sizeof(infinity) &&
                             bk_memory_is_equal(&text.text[start], infinity, sizeof(infinity));
    return is_infinity || text_is_decimal(text, start, end);
}

uint32_t bk_completion_text_units(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    const uint32_t units = text.size > 0 ? bk_utf8_count(text.text, text.size).units : 0;
    BK_ASSERT(units <= text.size);
    return units;
}

uint32_t bk_completion_text_from_end(bk_name text, uint32_t units) {
    uint32_t at = text.size;
    BK_ASSERT(text.text != NULL || text.size == 0);
    while (at > 0 && units > 0) {
        at = bk_case_before(text, at);
        const uint32_t size = text.text[at] >= TEXT_WIDE ? 2U : 1U;
        units -= size < units ? size : units;
    }
    BK_ASSERT(at <= text.size);
    return at;
}

uint32_t bk_completion_text_hash(bk_name text) {
    // FNV-1a.
    uint32_t hash = 2166136261U;
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size; at += 1U) hash = (hash ^ text.text[at]) * 16777619U;
    BK_ASSERT(text.size > 0 || hash == 2166136261U);
    return hash;
}
