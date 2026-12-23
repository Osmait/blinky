#include "language/tints.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "language/tint_forms.h"
#include "rules/pattern_set.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

// A copy of what comes after the start of what may be a tint. It ends with its line.
typedef struct tint_reading {
    const uint8_t *text;
    uint32_t size;
    uint32_t at;
} tint_reading;

static bool is_digit(uint8_t byte) {
    return byte >= '0' && byte <= '9';
}

static uint8_t tint_byte_at(const tint_reading *reading) {
    BK_ASSERT(reading->at <= reading->size);
    BK_ASSERT(reading->size <= BK_TINT_BYTES_MAX);
    return reading->at < reading->size ? reading->text[reading->at] : 0;
}

// The letter there, or a line break at the end.
static uint32_t tint_letter_at(const tint_reading *reading, uint32_t *bytes) {
    BK_ASSERT(reading->at <= reading->size);
    const uint32_t rest = reading->size - reading->at;
    // The last letter of the copy may be cut.
    *bytes = rest == 0 ? 0 : bk_utf8_letter_bytes(reading->text + reading->at, rest);
    BK_ASSERT(*bytes <= rest);
    return *bytes == 0 ? '\n' : bk_utf8_point(reading->text + reading->at);
}

static bool blanks_skip(tint_reading *reading) {
    const uint32_t start = reading->at;
    uint32_t bytes = 0;
    while (bk_letter_is_space(tint_letter_at(reading, &bytes)) && bytes > 0) reading->at += bytes;
    BK_ASSERT(reading->at >= start);
    BK_ASSERT(reading->at <= reading->size);
    return reading->at > start;
}

// Blanks with up to one comma, but something. A slash may take the place of the comma.
static bool between_skip(tint_reading *reading, bool has_slash) {
    BK_ASSERT(reading->at > 0);
    const uint32_t start = reading->at;
    (void)blanks_skip(reading);
    const uint8_t byte = tint_byte_at(reading);
    if (byte == ',' || (has_slash && byte == '/')) {
        reading->at += 1;
        (void)blanks_skip(reading);
    }
    BK_ASSERT(reading->at >= start);
    return reading->at > start;
}

// A whole number without zeros before it, up to `max`.
static bool whole_read(tint_reading *reading, uint32_t max, uint32_t *number) {
    BK_ASSERT(max < 1000U);
    const uint32_t start = reading->at;
    *number = 0;
    while (is_digit(tint_byte_at(reading)) && reading->at - start < 4U) {
        *number = (*number * 10U) + (uint32_t)(tint_byte_at(reading) - '0');
        reading->at += 1;
    }
    const uint32_t digits = reading->at - start;
    BK_ASSERT(digits <= 4U);
    if (digits == 0 || *number > max) return false;
    return digits == 1 || reading->text[start] != '0';
}

// What is after a point, as part of one. The digits that no double can tell apart are only skipped.
static double fraction_read(tint_reading *reading, uint32_t *digits) {
    BK_ASSERT(reading->at > 0);
    double number = 0;
    double scale = 1.0;
    *digits = 0;
    while (is_digit(tint_byte_at(reading))) {
        if (*digits < 13U) {
            number = (number * 10.0) + (double)(tint_byte_at(reading) - '0');
            scale *= 10.0;
        }
        *digits += 1;
        reading->at += 1;
    }
    BK_ASSERT(number < scale);
    return number / scale;
}

// Degrees: up to 360, and what is after the point says nothing.
static bool hue_read(tint_reading *reading, uint32_t *hue) {
    if (!whole_read(reading, 360, hue)) return false;
    BK_ASSERT(*hue <= 360U);
    if (tint_byte_at(reading) != '.') return true;
    reading->at += 1;
    uint32_t digits = 0;
    (void)fraction_read(reading, &digits);
    BK_ASSERT(reading->at <= reading->size);
    return digits > 0;
}

// A percentage: `100`, `100.0`, or up to two digits with any fraction.
static bool percent_read(tint_reading *reading, uint32_t *thousandths) {
    const uint32_t start = reading->at;
    // With the digits of both sides together, as the number is rounded only once.
    double number = 0;
    double scale = 1.0;
    uint32_t whole_digits = 0;
    while (is_digit(tint_byte_at(reading)) && whole_digits < 4U) {
        number = (number * 10.0) + (double)(tint_byte_at(reading) - '0');
        whole_digits += 1;
        reading->at += 1;
    }
    if (whole_digits == 0 || whole_digits > 3U) return false;
    const bool is_hundred = whole_digits == 3U;
    if (is_hundred && number != 100.0) return false;
    uint32_t digits = 0;
    if (tint_byte_at(reading) == '.') {
        reading->at += 1;
        for (; is_digit(tint_byte_at(reading)); reading->at += 1) {
            if (is_hundred && tint_byte_at(reading) != '0') return false;
            digits += 1;
            if (digits > 13U) continue;
            number = (number * 10.0) + (double)(tint_byte_at(reading) - '0');
            scale *= 10.0;
        }
        if (is_hundred && digits == 0) return false;
    }
    if (tint_byte_at(reading) != '%') return false;
    reading->at += 1;
    BK_ASSERT(reading->at > start);
    *thousandths = bk_tint_thousandths(number / scale / 100.0);
    BK_ASSERT(*thousandths <= 1000U);
    return true;
}

// `0.5`, `.5`, `0.`, `1.`, `0` or `1`. In `hsla`, also `1.0`.
static bool alpha_read(tint_reading *reading, bool is_hsl, uint32_t *alpha) {
    const uint8_t first = tint_byte_at(reading);
    if (first != '0' && first != '1' && first != '.') return false;
    if (first != '.') reading->at += 1;
    *alpha = first == '1' ? BK_TINT_ALPHA_MAX : 0;
    if (tint_byte_at(reading) != '.') return true;
    reading->at += 1;
    uint32_t digits = 0;
    const double part = fraction_read(reading, &digits);
    BK_ASSERT(part < 1.0);
    if (first == '.' && digits == 0) return false;
    if (first == '1') return digits == 0 || (is_hsl && part <= 0);
    *alpha = bk_tint_thousandths(part);
    BK_ASSERT(*alpha <= BK_TINT_ALPHA_MAX);
    return true;
}

// What is inside of the parentheses, after the first one.
static bool numbers_read(tint_reading *reading, bool is_hsl, bool has_alpha, bk_tint *tint) {
    BK_ASSERT(reading->at > 0);
    uint32_t numbers[3] = {0};
    (void)blanks_skip(reading);
    for (uint32_t index = 0; index < 3U; index += 1) {
        if (index > 0 && !between_skip(reading, false)) return false;
        bool is_read = false;
        if (!is_hsl) is_read = whole_read(reading, 255, &numbers[index]);
        if (is_hsl && index == 0) is_read = hue_read(reading, &numbers[index]);
        if (is_hsl && index > 0) is_read = percent_read(reading, &numbers[index]);
        if (!is_read) return false;
    }
    uint32_t alpha = BK_TINT_ALPHA_MAX;
    if (has_alpha) {
        if (!between_skip(reading, true)) return false;
        if (!alpha_read(reading, is_hsl, &alpha)) return false;
    }
    (void)blanks_skip(reading);
    if (tint_byte_at(reading) != ')') return false;
    reading->at += 1;
    BK_ASSERT(alpha <= BK_TINT_ALPHA_MAX);
    BK_ASSERT(reading->at <= reading->size);
    if (is_hsl) {
        const bk_tint_hsl hsl = {
            .hue = numbers[0], .saturation = numbers[1], .lightness = numbers[2]};
        *tint = bk_tint_of_hsl(&hsl, alpha);
    } else {
        *tint = (bk_tint){.red = (uint8_t)numbers[0],
            .green = (uint8_t)numbers[1],
            .blue = (uint8_t)numbers[2],
            .alpha = (uint16_t)alpha};
    }
    return true;
}

// `rgb(`, `rgba(`, `hsl(` or `hsla(`, and what is inside.
static bool call_read(tint_reading *reading, bk_tint *tint) {
    BK_ASSERT(reading->at == 0);
    BK_ASSERT(reading->size > 0);
    if (reading->size < 5U) return false;
    const uint8_t *text = reading->text;
    const bool is_rgb = text[0] == 'r' && text[1] == 'g' && text[2] == 'b';
    const bool is_hsl = text[0] == 'h' && text[1] == 's' && text[2] == 'l';
    if (!is_rgb && !is_hsl) return false;
    const bool has_alpha = text[3] == 'a';
    reading->at = has_alpha ? 4U : 3U;
    if (tint_byte_at(reading) != '(') return false;
    reading->at += 1;
    return numbers_read(reading, is_hsl, has_alpha, tint);
}

static bool hex_digit(uint8_t byte, uint8_t *digit) {
    const uint8_t small = byte | 32U;
    const bool is_letter = small >= 'a' && small <= 'f';
    if (!is_letter && !is_digit(byte)) return false;
    *digit = is_letter ? (uint8_t)(small - 'a' + 10) : (uint8_t)(byte - '0');
    BK_ASSERT(*digit < 16U);
    BK_ASSERT(byte < 0x80U);
    return true;
}

// `#` and three, four, six or eight digits, with nothing else after them.
static bool hex_read(tint_reading *reading, bk_tint *tint) {
    BK_ASSERT(reading->at == 0);
    BK_ASSERT(tint_byte_at(reading) == '#');
    uint8_t digits[8] = {0};
    uint32_t count = 0;
    reading->at = 1;
    while (count < 8U && hex_digit(tint_byte_at(reading), &digits[count])) {
        count += 1;
        reading->at += 1;
    }
    if (count != 3U && count != 4U && count != 6U && count != 8U) return false;
    uint32_t bytes = 0;
    const uint32_t after = tint_letter_at(reading, &bytes);
    const bool is_mark = after == '\'' || after == '"' || after == ';' || after == ',' ||
                         after == ')';
    if (!is_mark && !bk_letter_is_space(after)) return false;
    const bool is_short = count < 5U;
    uint8_t parts[4] = {0, 0, 0, 255};
    for (uint32_t index = 0; index < (is_short ? count : count / 2U); index += 1) {
        const uint8_t high = digits[is_short ? index : index * 2U];
        const uint8_t low = digits[is_short ? index : (index * 2U) + 1U];
        parts[index] = (uint8_t)((high * 16U) + low);
    }
    const uint32_t alpha = bk_tint_thousandths((double)parts[3] / 255.0);
    *tint = (bk_tint){
        .red = parts[0], .green = parts[1], .blue = parts[2], .alpha = (uint16_t)alpha};
    return true;
}

static bool is_word_letter(uint32_t point) {
    const uint32_t small = point | 32U;
    if (point >= 0x80U) return false; // As `\b` of a pattern without `u`.
    return (small >= 'a' && small <= 'z') || (point >= '0' && point <= '9') || point == '_';
}

// Whether a tint may start with a letter, by the one before it.
static bool may_start(uint32_t before, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(before <= 0x10FFFFU);
    if (point == 'r' || point == 'h') return !is_word_letter(before);
    if (point != '#') return false;
    return before == '\'' || before == '"' || bk_letter_is_space(before);
}

static bool tint_read(const bk_reader *reader, uint32_t at, uint32_t to, bk_tint_found *found) {
    uint8_t copy[BK_TINT_BYTES_MAX];
    BK_ASSERT(at < to);
    const uint32_t most = to - at < BK_TINT_BYTES_MAX ? to - at : BK_TINT_BYTES_MAX;
    const uint64_t copied = bk_reader_copy(reader, (bk_byte){at}, copy, most);
    BK_ASSERT(copied == most);
    tint_reading reading = {.text = copy, .size = (uint32_t)bk_utf8_find_byte(copy, copied, '\n')};
    BK_ASSERT(reading.size > 0);
    const bool is_read = copy[0] == '#' ? hex_read(&reading, &found->tint)
                                        : call_read(&reading, &found->tint);
    if (!is_read) return false;
    found->start = at;
    found->end = at + reading.at;
    BK_ASSERT(found->end <= to);
    return true;
}

bk_tints bk_tints_open(const bk_reader *reader, bk_line line) {
    const uint32_t at = bk_reader_line(reader, line).start;
    BK_ASSERT(at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    BK_ASSERT(bk_reader_is_place(reader, at));
    return (bk_tints){.at = at, .before = '\n'};
}

bk_tints_state bk_tints_next(
    const bk_reader *reader, bk_tints *tints, uint32_t to, uint32_t *bytes, bk_tint_found *found) {
    BK_ASSERT(tints->at <= to);
    BK_ASSERT(to <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    while (tints->at < to && *bytes > 0) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){tints->at});
        const uint32_t rest = to - tints->at;
        const uint32_t size = chunk.size_bytes < rest ? chunk.size_bytes : rest;
        BK_ASSERT(size > 0);
        const uint32_t start = tints->at;
        while (tints->at - start < size && tints->at - start < *bytes) {
            const uint32_t offset = tints->at - start;
            const uint32_t point = bk_utf8_point(chunk.text + offset);
            if (may_start(tints->before, point) && tint_read(reader, tints->at, to, found)) {
                // It ends with `)` or with a digit, and both say the same of what comes next.
                tints->at = found->end;
                tints->before = point == '#' ? '0' : ')';
                const uint32_t read = found->end - start;
                *bytes -= read < *bytes ? read : *bytes;
                return BK_TINTS_FOUND;
            }
            tints->before = point;
            tints->at += bk_utf8_letter_bytes(chunk.text + offset, size - offset);
        }
        const uint32_t read = tints->at - start;
        *bytes -= read < *bytes ? read : *bytes;
    }
    return tints->at < to ? BK_TINTS_MORE : BK_TINTS_DONE;
}
