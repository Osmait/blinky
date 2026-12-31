// CTRL-A and CTRL-X: `do_addsub` of Vim.
#define BLK_UNSTABLE
#include "vim/operators.h"

#include "base/assert.h"
#include "base/seen.h"

#include "vim/edits.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ALPHA_PREFIX 'a'

typedef struct numbers_number {
    uint32_t start;
    uint32_t end;
    uint64_t value;
    uint8_t prefix; // 0, `x`, `b` in any case, `0` for octal, or a letter of the alphabet.
    bool is_negative;
    bool is_upper;
    bool is_cut; // It does not fit, so the value is the largest one, and nothing is added to it.
} numbers_number;

static uint32_t numbers_letter(bk_vim_text line, uint32_t at) {
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    return at < line.size ? line.bytes[at] : 0U;
}

static bool numbers_is_bin(uint32_t letter) {
    return letter == '0' || letter == '1';
}

/// Whether there is a `0x` or a `0b` whose letter is at a place, with a digit after it.
static uint8_t numbers_prefix_at(bk_vim_text line, uint32_t at, uint32_t formats) {
    BK_ASSERT(at <= line.size);
    if (at == 0 || numbers_letter(line, at - 1U) != '0') return 0;
    const uint32_t letter = numbers_letter(line, at);
    const uint32_t after = numbers_letter(line, at + 1U);
    const uint32_t small = letter | 0x20U;
    const bool is_hex = (formats & BK_VIM_NUMBER_HEX) != 0 && small == 'x' && bk_vim_is_hex(after);
    const bool is_bin = (formats & BK_VIM_NUMBER_BIN) != 0 && small == 'b' && numbers_is_bin(after);
    BK_ASSERT(!is_hex || !is_bin);
    return is_hex || is_bin ? (uint8_t)letter : 0;
}

/// Back from the cursor to where a number with a prefix may start.
static uint32_t numbers_back(bk_vim_text line, uint32_t from, uint32_t formats) {
    const bool has_bin = (formats & BK_VIM_NUMBER_BIN) != 0;
    const bool has_hex = (formats & BK_VIM_NUMBER_HEX) != 0;
    uint32_t at = from;
    while (has_bin && at > 0 && numbers_is_bin(numbers_letter(line, at))) at -= 1;
    while (has_hex && at > 0 && bk_vim_is_hex(numbers_letter(line, at))) at -= 1;
    const uint8_t prefix = numbers_prefix_at(line, at, formats);
    if (has_bin && has_hex && (prefix | 0x20U) != 'x') {
        at = from;
        while (at > 0 && bk_vim_is_digit(numbers_letter(line, at))) at -= 1;
    }
    BK_ASSERT(at <= from);
    BK_ASSERT(from <= line.size);
    return at;
}

/// Where a number starts, at the cursor or after it.
static uint32_t numbers_start(bk_vim_text line, uint32_t from, uint32_t formats, bool is_visual) {
    BK_ASSERT(from <= line.size);
    const bool has_alpha = (formats & BK_VIM_NUMBER_ALPHA) != 0;
    const uint32_t back = is_visual ? from : numbers_back(line, from, formats);
    if (!is_visual && numbers_prefix_at(line, back, formats) != 0) return back - 1U;
    uint32_t at = from;
    while (at < line.size && !bk_vim_is_digit(line.bytes[at]) &&
           !(has_alpha && bk_vim_is_alpha(line.bytes[at]))) {
        at += 1;
    }
    if (is_visual) return at;
    while (at > 0 && bk_vim_is_digit(line.bytes[at - 1U]) &&
           !(has_alpha && bk_vim_is_alpha(numbers_letter(line, at)))) {
        at -= 1;
    }
    BK_ASSERT(at <= line.size);
    return at;
}

static bool numbers_is_octal(bk_vim_text line, uint32_t at, uint32_t formats) {
    BK_SEEN(VIM_OCTAL);
    BK_ASSERT(numbers_letter(line, at) == '0');
    const uint32_t first = numbers_letter(line, at + 1U);
    if ((formats & BK_VIM_NUMBER_OCTAL) == 0 || first < '0' || first > '7') return false;
    for (uint32_t next = at + 1U; bk_vim_is_digit(numbers_letter(line, next)); next += 1) {
        BK_ASSERT(next < line.size);
        if (line.bytes[next] > '7') return false;
    }
    return true;
}

static uint32_t numbers_base(uint8_t prefix) {
    BK_ASSERT(prefix != ALPHA_PREFIX);
    BK_ASSERT(prefix < 0x80U);
    if (prefix == '0') return 8;
    if (prefix == 0) return 10;
    return (prefix | 0x20U) == 'x' ? 16 : 2;
}

static void numbers_parse(numbers_number *number, bk_vim_text line, uint32_t formats) {
    uint32_t at = number->start;
    BK_ASSERT(bk_vim_is_digit(numbers_letter(line, at)));
    if (line.bytes[at] == '0') {
        number->prefix = numbers_prefix_at(line, at + 1U < line.size ? at + 1U : at, formats);
        if (number->prefix != 0) {
            at += 2;
        } else if (numbers_is_octal(line, at, formats)) {
            number->prefix = '0';
            at += 1;
        }
    }
    const uint32_t base = numbers_base(number->prefix);
    while (bk_vim_is_hex(numbers_letter(line, at))) {
        const uint8_t letter = line.bytes[at];
        const uint32_t digit = bk_vim_digit(letter);
        if (digit >= base) break;
        if (number->value > (UINT64_MAX - digit) / base) number->is_cut = true;
        number->value = number->is_cut ? UINT64_MAX : (number->value * base) + digit;
        if (digit > 9) number->is_upper = letter < 'a';
        at += 1;
    }
    number->end = at;
    BK_ASSERT(number->end > number->start);
}

static bool numbers_find(const bk_vim_window *window, bk_vim_text line, uint32_t from,
    bool is_visual, numbers_number *number) {
    const uint32_t formats = window->vim->options.numbers;
    *number = (numbers_number){0};
    if (from > line.size) return false;
    const uint32_t at = numbers_start(line, from, formats, is_visual);
    if (at >= line.size) return false;
    number->start = at;
    if (!bk_vim_is_digit(line.bytes[at])) {
        BK_ASSERT(bk_vim_is_alpha(line.bytes[at]));
        number->end = at + 1U;
        number->prefix = ALPHA_PREFIX;
        return true;
    }
    numbers_parse(number, line, formats);
    const bool has_minus = at > 0 && line.bytes[at - 1U] == '-' && number->prefix == 0;
    if (has_minus && (!is_visual || at > from)) {
        number->is_negative = true;
        number->start -= 1U;
    }
    BK_ASSERT(number->end <= line.size);
    return true;
}

static void numbers_add(numbers_number *number, int64_t amount) {
    BK_ASSERT(number->prefix != ALPHA_PREFIX);
    BK_ASSERT(amount > INT64_MIN);
    if (number->is_cut) return;
    const uint64_t size = amount < 0 ? (uint64_t)-amount : (uint64_t)amount;
    const bool subtracts = (amount < 0) != number->is_negative;
    const uint64_t old = number->value;
    number->value = subtracts ? old - size : old + size;
    if (number->prefix != 0) return;
    if (subtracts && number->value > old) {
        number->value = 1U + ~number->value;
        number->is_negative = !number->is_negative;
    } else if (!subtracts && number->value < old) {
        number->value = ~number->value;
        number->is_negative = !number->is_negative;
    }
    if (number->value == 0) number->is_negative = false;
}

/// The number as it is written, with as many digits as it had if it started with a zero.
static bk_vim_text numbers_write(
    const bk_vim_window *window, const numbers_number *number, bk_vim_text old, bool was_negative) {
    bk_vim_scratch *scratch = &window->vim->scratch;
    bk_vim_build digits = bk_vim_build_open(scratch);
    bk_vim_build_number(&digits, number->value, numbers_base(number->prefix));
    for (uint32_t at = 0; at < digits.size && number->is_upper; at += 1) {
        if (digits.bytes[at] >= 'a') digits.bytes[at] -= (uint8_t)0x20U;
    }
    bk_vim_build build = bk_vim_build_open(scratch);
    if (number->is_negative) bk_vim_build_fill(&build, '-', 1);
    const uint32_t digits_start = was_negative ? 1U : 0U;
    uint32_t prefix_bytes = 0;
    if (number->prefix != 0) {
        bk_vim_build_fill(&build, '0', 1);
        prefix_bytes = 1;
    }
    if (number->prefix != 0 && number->prefix != '0') {
        bk_vim_build_fill(&build, number->prefix, 1);
        prefix_bytes = 2;
    }
    BK_ASSERT(old.size > digits_start + prefix_bytes);
    const uint32_t old_digits = old.size - digits_start - prefix_bytes;
    const bool has_octal = (window->vim->options.numbers & BK_VIM_NUMBER_OCTAL) != 0;
    const bool keeps_zeros = old.bytes[digits_start] == '0' && !(has_octal && number->prefix == 0);
    if (keeps_zeros && digits.size < old_digits) {
        bk_vim_build_fill(&build, '0', old_digits - digits.size);
    }
    bk_vim_build_add(&build, bk_vim_build_text(&digits));
    BK_ASSERT(build.size <= build.room);
    return bk_vim_build_text(&build);
}

static bk_vim_text numbers_change(
    const bk_vim_window *window, bk_vim_text line, const numbers_number *found, int64_t amount) {
    const bk_vim_text old = bk_vim_text_part(line, found->start, found->end);
    BK_ASSERT(old.size > 0);
    if (found->prefix == ALPHA_PREFIX) {
        const int64_t first = old.bytes[0] < 'a' ? 'A' : 'a';
        int64_t letter = (int64_t)old.bytes[0] + amount;
        if (letter < first) letter = first;
        if (letter > first + 25) letter = first + 25;
        BK_ASSERT(letter >= 'A');
        BK_ASSERT(letter <= 'z');
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_fill(&build, (uint8_t)letter, 1);
        return bk_vim_build_text(&build);
    }
    numbers_number number = *found;
    numbers_add(&number, amount);
    return numbers_write(window, &number, old, found->is_negative);
}

bool bk_vim_add(bk_vim_window *window, int64_t amount) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const bk_vim_text line = bk_vim_line(window, at.row);
    numbers_number number = {0};
    if (line.is_cut) return false;
    BK_ASSERT(at.column <= line.size);
    // In an empty line it does nothing, and the keys after it go on. Without a number it fails.
    if (!numbers_find(window, line, at.column, false, &number)) return line.size == 0;
    const bk_vim_text text = numbers_change(window, line, &number, amount);
    const uint32_t start = bk_vim_line_start(window, at.row) + number.start;
    bk_vim_change_begin(window);
    const bool is_done = bk_vim_change(window, start, start + (number.end - number.start), text);
    if (is_done) {
        BK_ASSERT(text.size > 0);
        window->cursor = start + text.size - 1U;
        window->wants_again = true;
        bk_vim_change_marks(window, start, window->cursor);
        window->change_mark = bk_vim_line_start(window, at.row);
    }
    bk_vim_change_end(window);
    return is_done;
}

/// The letters of a row that are in a region.
static void numbers_part(const bk_vim_window *window, const bk_vim_region *region, uint32_t row,
    uint32_t *from, uint32_t *to) {
    const uint32_t size = bk_vim_line_size(window, row);
    BK_ASSERT(row >= region->start.row);
    BK_ASSERT(row <= region->end.row);
    *from = 0;
    *to = size;
    if (region->kind == BK_VIM_CHARS) {
        if (row == region->start.row) *from = region->start.column;
        if (row == region->end.row) {
            *to = region->is_inclusive ? bk_vim_letter_after(window, region->end)
                                       : region->end.column;
        }
    } else if (region->kind == BK_VIM_BLOCK) {
        *from = bk_vim_column_byte(window, row, region->left, true);
        if (region->right != BK_VIM_COLUMN_MAX) {
            *to = bk_vim_column_byte(window, row, region->right, true);
            *to = bk_vim_letter_after(window, (bk_vim_place){.row = row, .column = *to});
        }
    }
    BK_ASSERT(*to <= size);
}

bool bk_vim_add_region(
    bk_vim_window *window, const bk_vim_region *region, int64_t amount, bool grows) {
    bk_vim_edits edits = bk_vim_edits_open_rows(window, region->start.row, region->end.row);
    uint32_t first = BK_VIM_NOWHERE; // `[` is the first digit, after the minus.
    int64_t step = 1;
    BK_ASSERT(region->start.row <= region->end.row);
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        uint32_t from = 0;
        uint32_t to = 0;
        numbers_part(window, region, row, &from, &to);
        const bk_vim_text whole = bk_vim_line(window, row);
        if (whole.is_cut) return false;
        const bk_vim_text line = bk_vim_text_part(whole, 0, to);
        numbers_number number = {0};
        if (from >= to || !numbers_find(window, line, from, true, &number)) continue;
        const bk_vim_text text = numbers_change(window, line, &number, amount * step);
        if (grows) step += 1;
        const uint32_t start = bk_vim_line_start(window, row);
        bk_vim_edits_add(&edits, start + number.start, start + number.end, text);
        if (first == BK_VIM_NOWHERE) first = start + number.start + (number.is_negative ? 1U : 0U);
    }
    bk_vim_place cursor = region->start;
    if (region->kind == BK_VIM_BLOCK) {
        cursor.column = bk_vim_column_byte(window, cursor.row, region->left, false);
    }
    if (region->kind == BK_VIM_LINES) cursor.column = 0;
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    uint32_t last = 0;
    if (edits.count > 0) {
        const blk_edit *edit = &edits.all[edits.count - 1U];
        last = bk_vim_edits_move(&edits, (uint32_t)edit->start, false);
        last += (uint32_t)edit->text_bytes - 1U;
    }
    bk_vim_change_at(window, bk_vim_line_start(window, region->start.row));
    if (!bk_vim_edits_apply(window, &edits)) return false;
    if (first != BK_VIM_NOWHERE) bk_vim_change_marks(window, first < last ? first : last, last);
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}
