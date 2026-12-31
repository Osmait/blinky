#define BLK_UNSTABLE
#include "vim/values.h"

#include "base/assert.h"

#include "vim/events.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/put.h"
#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NUMBER_DIGITS_MAX 18U // The ones that fit in the numbers of Vim, whatever they are.
#define POINT_LAST 0x10FFFFU

/// A value while it is read.
typedef struct values_reader {
    bk_vim_window *window;
    const bk_vim_match *match;
    bk_vim_text text;
    uint32_t at;
    bk_vim_build out;
    bool is_lost; // It asks for the last insert, and that was too long.
} values_reader;

bk_vim_register_text bk_vim_value_register(const struct blk_vim *vim, uint32_t name) {
    bk_vim_register_text text = {0};
    BK_ASSERT(name != 0);
    if (name == ':') text.text = bk_vim_kept_text(&vim->command_last);
    if (name == '.') text.text = bk_vim_kept_text(&vim->insert_last);
    if (name == '/') text.text = bk_vim_kept_text(&vim->search.pattern);
    if (name == ':' || name == '.' || name == '/') return text;
    (void)bk_vim_register_read(&vim->registers, name, &text);
    BK_ASSERT(text.text.bytes != NULL || text.text.size == 0);
    return text;
}

static uint8_t values_byte(bk_vim_text text, uint32_t at) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    return at < text.size ? text.bytes[at] : 0;
}

/// The place of the quote that ends a string, or the size of the text if none does. Two single ones
/// are one of the string, and in double ones a backslash takes the next letter.
static uint32_t values_quote_end(bk_vim_text text, uint32_t start) {
    const uint8_t quote = values_byte(text, start);
    uint32_t at = start + 1U;
    BK_ASSERT(quote == '"' || quote == '\'');
    while (at < text.size) {
        const uint8_t byte = text.bytes[at];
        const uint8_t next = values_byte(text, at + 1U);
        const bool is_pair = quote == '"' ? byte == '\\' : byte == quote && next == quote;
        if (!is_pair && byte == quote) return at;
        at += is_pair ? 2U : 1U;
    }
    BK_ASSERT(at >= text.size);
    return text.size;
}

uint32_t bk_vim_value_end(bk_vim_text text, uint32_t at) {
    bool waits = false; // For a value, so a `"` opens a string and not a comment.
    BK_ASSERT(at <= text.size);
    while (at < text.size) {
        const uint8_t byte = text.bytes[at];
        if (byte == '|' || (byte == '"' && !waits)) return at;
        if (byte == '"' || byte == '\'') at = values_quote_end(text, at);
        if (byte == '@') at += 1; // The name of the register, which may be a `"`.
        if (!bk_vim_is_blank_at(text, at)) waits = byte == '=' || byte == '.';
        at += 1;
    }
    BK_ASSERT(at >= text.size);
    return text.size;
}

/// The value of a digit, or 16 if it is none.
static uint32_t values_digit(uint8_t byte) {
    const uint32_t letter = byte | 0x20U;
    BK_ASSERT(letter >= 0x20U);
    if (bk_vim_is_digit(byte)) return (uint32_t)byte - '0';
    return letter >= 'a' && letter <= 'f' ? letter - 'a' + 10U : 16U;
}

/// A letter that a string has by its number, in base 16 or 8. `*at` is at the first digit.
/// False for what is no letter of UTF-8: Vim writes a byte that is not one.
static bool values_code(values_reader *reader, uint32_t base, uint32_t digits_max, uint32_t *at) {
    uint32_t code = 0;
    uint32_t digits = 0;
    BK_ASSERT(base == 8 || base == 16);
    while (digits < digits_max) {
        const uint32_t digit = values_digit(values_byte(reader->text, *at));
        if (digit >= base || code > POINT_LAST) break;
        code = code * base + digit;
        digits += 1;
        *at += 1;
    }
    BK_ASSERT(digits > 0);
    const bool is_byte = digits_max < 4U && code >= 0x80U;
    const bool is_half = code >= 0xD800U && code <= 0xDFFFU;
    if (code == 0 || code > POINT_LAST || is_byte || is_half) return false;
    bk_vim_build_letter(&reader->out, code);
    return true;
}

/// What a backslash makes between double quotes. `*at` is at the letter after it.
static bool values_escape(values_reader *reader, uint32_t end, uint32_t *at) {
    const bk_vim_text text = reader->text;
    const uint8_t byte = values_byte(text, *at);
    BK_ASSERT(*at < end);
    const uint32_t hex_max = byte == 'x' || byte == 'X' ? 2U
                             : byte == 'u'              ? 4U
                             : byte == 'U'              ? 8U
                                                        : 0U;
    if (hex_max > 0 && values_digit(values_byte(text, *at + 1U)) < 16U) {
        *at += 1;
        return values_code(reader, 16, hex_max, at);
    }
    if (byte >= '0' && byte <= '7') return values_code(reader, 8, 3, at);
    if (byte == '<') {
        const uint32_t close = bk_vim_text_find(text, *at, '>');
        const uint32_t key = close < end && close > *at + 1U
                                 ? bk_vim_notation_key(bk_vim_text_part(text, *at + 1U, close))
                                 : 0U;
        if (key != 0) {
            bk_vim_raw_write(&reader->out, key);
            *at = close + 1U;
            return true;
        }
    }
    const bk_vim_text names = BK_VIM_TEXT("ntrebf");
    const uint8_t signs[] = {'\n', '\t', '\r', 0x1B, '\b', '\f'};
    const uint32_t place = bk_vim_text_find(names, 0, byte);
    BK_ASSERT(sizeof(signs) == names.size);
    bk_vim_build_fill(&reader->out, place < names.size ? signs[place] : byte, 1);
    *at += 1;
    return true;
}

static bool values_string(values_reader *reader) {
    const bk_vim_text text = reader->text;
    const uint32_t end = values_quote_end(text, reader->at);
    const uint8_t quote = text.bytes[reader->at];
    uint32_t at = reader->at + 1U;
    if (end == text.size) return false;
    while (at < end) {
        const uint32_t first = at;
        const uint8_t byte = text.bytes[at];
        at += 1;
        if (byte == '\\' && quote == '"') {
            if (!values_escape(reader, end, &at)) return false;
            continue;
        }
        bk_vim_build_add(&reader->out, bk_vim_text_part(text, first, at));
        if (byte == quote) at += 1; // Two are one.
    }
    BK_ASSERT(at == end);
    reader->at = end + 1U;
    return true;
}

/// A number of base ten. The ones of other bases, and the ones with decimals, are not here.
static bool values_number(values_reader *reader) {
    const bk_vim_text text = reader->text;
    const bool is_negative = values_byte(text, reader->at) == '-';
    uint32_t at = reader->at + (is_negative ? 1U : 0U);
    while (bk_vim_is_blank_at(text, at)) at += 1;
    const uint32_t first = at;
    uint64_t number = 0;
    while (bk_vim_is_digit(values_byte(text, at)) && at - first < NUMBER_DIGITS_MAX) {
        number = number * 10U + (uint64_t)(text.bytes[at] - '0');
        at += 1;
    }
    const uint8_t next = values_byte(text, at);
    const bool is_octal = at - first > 1U && text.bytes[first] == '0';
    const bool is_decimal = next == '.' && bk_vim_is_digit(values_byte(text, at + 1U));
    if (at == first || is_octal || is_decimal) return false;
    if (bk_vim_is_digit(next) || bk_vim_is_alpha(next) || next == '_') return false;
    if (is_negative && number > 0) bk_vim_build_fill(&reader->out, '-', 1);
    bk_vim_build_number(&reader->out, number, 10);
    BK_ASSERT(at > reader->at);
    reader->at = at;
    return true;
}

static bool values_register(values_reader *reader) {
    const uint8_t written = values_byte(reader->text, reader->at + 1U);
    const uint8_t name = written == '@' ? '"' : written;
    BK_ASSERT(values_byte(reader->text, reader->at) == '@');
    if (name == 0 || !bk_vim_register_is_name(name)) return false;
    const struct blk_vim *vim = reader->window->vim;
    // Nothing would be a wrong value. Without any insert it is what Vim has there.
    reader->is_lost = name == '.' && vim->lost_insert_last;
    if (reader->is_lost) return false;
    bk_vim_build_add(&reader->out, bk_vim_value_register(vim, name).text);
    reader->at += 2U;
    BK_ASSERT(reader->at <= reader->text.size);
    return true;
}

/// `submatch(1)`.
static bool values_group(values_reader *reader) {
    const bk_vim_match *match = reader->match;
    const bk_vim_text name = BK_VIM_TEXT("submatch(");
    const bk_vim_text rest = bk_vim_text_part(reader->text, reader->at, reader->text.size);
    if (match == NULL || !bk_vim_text_starts(rest, name)) return false;
    uint32_t at = name.size;
    while (bk_vim_is_blank_at(rest, at)) at += 1;
    const uint8_t digit = values_byte(rest, at);
    if (!bk_vim_is_digit(digit)) return false;
    at += 1;
    while (bk_vim_is_blank_at(rest, at)) at += 1;
    if (values_byte(rest, at) != ')') return false;
    reader->at += at + 1U;
    const uint32_t group = (uint32_t)digit - '0';
    const uint32_t start = group == 0 ? match->start : match->starts[group];
    const uint32_t end = group == 0 ? match->end : match->ends[group];
    if (start == BK_VIM_NOWHERE) return true; // It has nothing.
    BK_ASSERT(start <= end);
    bk_vim_build_add(&reader->out, bk_vim_copy(reader->window, start, end));
    BK_ASSERT(reader->at <= reader->text.size);
    return true;
}

static bool values_one(values_reader *reader) {
    while (bk_vim_is_blank_at(reader->text, reader->at)) reader->at += 1;
    const uint8_t sign = values_byte(reader->text, reader->at);
    BK_ASSERT(reader->at <= reader->text.size);
    if (sign == '"' || sign == '\'') return values_string(reader);
    if (sign == '@') return values_register(reader);
    if (sign == '-' || bk_vim_is_digit(sign)) return values_number(reader);
    return values_group(reader);
}

bool bk_vim_value_read(
    bk_vim_window *window, bk_vim_text written, const bk_vim_match *match, bk_vim_text *value) {
    values_reader reader = {.window = window,
        .match = match,
        .text = written,
        .out = bk_vim_build_open(&window->vim->scratch)};
    BK_ASSERT(value != NULL);
    // A `\=` with nothing after it is an empty text.
    if (match != NULL && bk_vim_text_trim(written).size == 0) {
        *value = bk_vim_build_text(&reader.out);
        return true;
    }
    bool is_good = values_one(&reader);
    while (is_good) {
        while (bk_vim_is_blank_at(written, reader.at)) reader.at += 1;
        const uint8_t sign = values_byte(written, reader.at);
        if (reader.at == written.size || sign == '|' || sign == '"') break;
        is_good = sign == '.';
        reader.at += values_byte(written, reader.at + 1U) == '.' ? 2U : 1U;
        is_good = is_good && values_one(&reader);
    }
    if (reader.is_lost) return bk_vim_put_untyped(window);
    if (!is_good) {
        bk_vim_fail(window, BK_VIM_TEXT("E15: Invalid expression: "), bk_vim_text_trim(written));
        BK_ASSERT(window->message_level == BK_VIM_FAILS);
        return false;
    }
    // In `:s` a carriage return is where a line ends.
    for (uint32_t at = 0; match != NULL && at < reader.out.size; at += 1) {
        if (reader.out.bytes[at] == '\r') reader.out.bytes[at] = '\n';
    }
    *value = bk_vim_build_text(&reader.out);
    return true;
}
