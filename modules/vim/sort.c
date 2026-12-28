// `:sort`.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/matches.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NUMBER_MAX (INT64_MAX / 64)
#define FLOAT_DIGITS 6

typedef struct sort_how {
    bool is_reverse;
    bool ignores_case;
    bool is_unique;
    bool by_match;  // By what the pattern takes, and not by what comes after it.
    uint8_t number; // `n`, `f`, `x`, `o` or `b`. Zero is by the letters.
    bool has_pattern;
    bk_vim_text pattern;
} sort_how;

typedef struct sort_line {
    uint32_t start; // In the copy of all of them.
    uint32_t size;
    uint32_t key;
    uint32_t key_size;
    int64_t number;
    bool has_number;
} sort_line;

typedef struct sort_work {
    sort_how how;
    bk_vim_text text;
    sort_line *lines;
    uint32_t count;
    uint32_t *order; // The lines, as they go.
    uint32_t *other;
} sort_work;

bool bk_vim_sort_is_sign(uint8_t byte) {
    BK_ASSERT(byte != 0 || !bk_vim_is_alpha(byte));
    const bool is_other = byte == ' ' || byte == '\t' || byte == '"' || byte == '|';
    return !is_other && !bk_vim_is_alpha(byte);
}

static bool sort_read(bk_vim_window *window, const bk_vim_ex_command *command, sort_how *how) {
    const bk_vim_text text = command->argument;
    uint32_t at = 0;
    uint32_t numbers = 0;
    BK_ASSERT(command->id == BK_VIM_EX_SORT);
    *how = (sort_how){.is_reverse = command->has_bang};
    while (at < text.size) {
        const uint8_t flag = text.bytes[at];
        if (bk_vim_sort_is_sign(flag) && !how->has_pattern) {
            const uint32_t first = at + 1U;
            how->pattern = bk_vim_ex_pattern(window, text, &at);
            how->has_pattern = true;
            if (first + how->pattern.size < text.size) continue;
            bk_vim_fail(
                window, BK_VIM_TEXT("E682: Invalid search pattern or delimiter"), (bk_vim_text){0});
            return false;
        }
        at += 1;
        if (flag == 'i') how->ignores_case = true;
        if (flag == 'u') how->is_unique = true;
        if (flag == 'r') how->by_match = true;
        if (flag == 'n' || flag == 'x' || flag == 'o' || flag == 'b' || flag == 'f') {
            how->number = flag;
            numbers += 1;
        }
        const bk_vim_text known = BK_VIM_TEXT(" \tiurnxobf");
        // A line has only one number, so two ways to read it are a mistake.
        if (bk_vim_text_find(known, 0, flag) == known.size || numbers > 1U) {
            bk_vim_fail(window, BK_VIM_TEXT("E474: Invalid argument"), (bk_vim_text){0});
            return false;
        }
    }
    BK_ASSERT(at >= text.size);
    if (how->has_pattern && how->pattern.size == 0) {
        how->pattern = bk_vim_kept_text(&window->vim->search.pattern);
    }
    return !how->has_pattern || bk_vim_match_set(window, how->pattern, BK_VIM_CASE_USUAL);
}

static bool sort_is_digit(uint8_t byte, uint32_t base) {
    BK_ASSERT(base >= 2);
    BK_ASSERT(base <= 16);
    if (base == 16) return bk_vim_is_hex(byte);
    return byte >= '0' && byte < '0' + base;
}

/// Reads the digits from a place on. The number stays at the largest one.
static int64_t sort_digits(bk_vim_text key, uint32_t *at, uint32_t base) {
    int64_t number = 0;
    BK_ASSERT(*at <= key.size);
    while (*at < key.size && sort_is_digit(key.bytes[*at], base)) {
        const int64_t digit = bk_vim_digit(key.bytes[*at]);
        number = number > (NUMBER_MAX - digit) / (int64_t)base ? NUMBER_MAX
                                                               : (number * (int64_t)base) + digit;
        *at += 1;
    }
    BK_ASSERT(number >= 0);
    return number;
}

/// `inf`, `infinity` and `nan`, which `strtod` reads too.
static bool sort_is_endless(bk_vim_text key, uint32_t at) {
    static const char names[2][4] = {"inf", "nan"};
    BK_ASSERT(at <= key.size);
    BK_ASSERT(sizeof(names[0]) == 4);
    if (key.size - at < 3U) return false;
    for (uint32_t name = 0; name < 2; name += 1) {
        uint32_t same = 0;
        while (same < 3U && (key.bytes[at + same] | 0x20U) == (uint8_t)names[name][same]) same += 1;
        if (same == 3U) return true;
    }
    return false;
}

/// `1.5e3`, with six digits after the point. It is at the start of the line, after its blanks and
/// one `+`. A line with something else counts as zero, and false is that it has nothing.
static bool sort_float(bk_vim_text key, int64_t *number) {
    uint32_t at = 0;
    BK_ASSERT(number != NULL);
    while (bk_vim_is_blank_at(key, at)) at += 1;
    if (at < key.size && key.bytes[at] == '+') {
        at += 1;
        while (bk_vim_is_blank_at(key, at)) at += 1;
    }
    *number = 0;
    if (at == key.size) return false;
    const bool is_negative = key.bytes[at] == '-';
    if (is_negative) at += 1;
    if (sort_is_endless(key, at)) {
        *number = is_negative ? -NUMBER_MAX : NUMBER_MAX;
        return true;
    }
    const bool is_hex = at + 2U < key.size && key.bytes[at] == '0' &&
                        (key.bytes[at + 1U] | 0x20U) == 'x' && bk_vim_is_hex(key.bytes[at + 2U]);
    if (is_hex) at += 2U;
    const uint32_t first = at;
    int64_t value = sort_digits(key, &at, is_hex ? 16U : 10U);
    uint32_t digits = at - first;
    int64_t scale = FLOAT_DIGITS;
    if (!is_hex && at < key.size && key.bytes[at] == '.') {
        at += 1;
        while (at < key.size && bk_vim_is_digit(key.bytes[at])) {
            if (scale > 0 && value < NUMBER_MAX / 10) {
                value = (value * 10) + bk_vim_digit(key.bytes[at]);
                scale -= 1;
            }
            digits += 1;
            at += 1;
        }
    }
    if (digits == 0) return true;
    if (!is_hex && at + 1U < key.size && (key.bytes[at] == 'e' || key.bytes[at] == 'E')) {
        const uint8_t sign = key.bytes[at + 1U];
        at += sign == '-' || sign == '+' ? 2U : 1U;
        const int64_t power = sort_digits(key, &at, 10);
        const int64_t most = power < 64 ? power : 64;
        scale += sign == '-' ? -most : most;
    }
    for (; scale > 0; scale -= 1) value = value > NUMBER_MAX / 10 ? NUMBER_MAX : value * 10;
    for (; scale < 0; scale += 1) value /= 10;
    BK_ASSERT(value >= 0);
    *number = is_negative ? -value : value;
    return true;
}

/// The number of a line. False if it has none.
static bool sort_number(bk_vim_text key, uint8_t kind, int64_t *number) {
    const uint32_t base = kind == 'x' ? 16U : kind == 'o' ? 8U : kind == 'b' ? 2U : 10U;
    uint32_t at = 0;
    BK_ASSERT(kind != 0);
    if (kind == 'f') return sort_float(key, number);
    while (at < key.size && !sort_is_digit(key.bytes[at], base)) at += 1;
    if (at == key.size) return false;
    const bool is_negative = at > 0 && key.bytes[at - 1U] == '-';
    const uint8_t prefix = at + 1U < key.size ? key.bytes[at + 1U] | 0x20U : 0;
    // `0x` and `0b`, if a digit comes after.
    const bool has_prefix = key.bytes[at] == '0' && (kind == 'x' || kind == 'b') &&
                            prefix == kind && at + 2U < key.size &&
                            sort_is_digit(key.bytes[at + 2U], base);
    if (has_prefix) at += 2;
    const int64_t value = sort_digits(key, &at, base);
    BK_ASSERT(value >= 0);
    *number = is_negative ? -value : value;
    return true;
}

static bk_vim_text sort_key(const sort_work *work, const sort_line *line) {
    BK_ASSERT(line->key + line->key_size <= work->text.size);
    BK_ASSERT(line->key >= line->start);
    return bk_vim_text_part(work->text, line->key, line->key + line->key_size);
}

/// What each line is compared by. False, with a message, if the pattern takes too long.
static bool sort_measure(bk_vim_window *window, sort_work *work, uint32_t row_first) {
    const uint32_t first = bk_vim_line_start(window, row_first);
    uint32_t start = 0;
    uint32_t ahead =
        0; // Where the first match after the last line starts. The next ones wait for it.
    BK_ASSERT(work->count > 1);
    for (uint32_t index = 0; index < work->count; index += 1) {
        const uint32_t end = bk_vim_text_find(work->text, start, '\n');
        sort_line *line = &work->lines[index];
        *line = (sort_line){
            .start = start, .size = end - start, .key = start, .key_size = end - start};
        if (work->how.has_pattern) line->key_size = 0;
        if (work->how.has_pattern && ahead <= first + end) {
            bk_vim_match match = {0};
            const bk_vim_found found = bk_vim_match_next(window, first + start, &match);
            if (found == BK_VIM_FOUND_SLOW) return bk_vim_match_slow(window);
            ahead = found == BK_VIM_FOUND_ONE ? match.start : BK_VIM_NOWHERE;
            if (ahead <= first + end) {
                const uint32_t to = match.end - first < end ? match.end - first : end;
                line->key = work->how.by_match ? match.start - first : to;
                line->key_size = work->how.by_match ? to - line->key : end - to;
            }
        }
        if (work->how.number != 0) {
            line->has_number = sort_number(sort_key(work, line), work->how.number, &line->number);
        }
        work->order[index] = index;
        start = end + 1U;
    }
    BK_ASSERT(start == work->text.size + 1U);
    return true;
}

/// Less than zero if the first one goes before.
static int32_t sort_compare_text(bk_vim_text a, bk_vim_text b, bool ignores_case) {
    const uint32_t size = a.size < b.size ? a.size : b.size;
    BK_ASSERT(a.bytes != NULL || a.size == 0);
    BK_ASSERT(b.bytes != NULL || b.size == 0);
    for (uint32_t at = 0; at < size; at += 1) {
        uint32_t left = a.bytes[at];
        uint32_t right = b.bytes[at];
        if (ignores_case && left < 0x80U) left = bk_vim_lower(left);
        if (ignores_case && right < 0x80U) right = bk_vim_lower(right);
        if (left != right) return left < right ? -1 : 1;
    }
    return a.size == b.size ? 0 : a.size < b.size ? -1 : 1;
}

static int32_t sort_compare(const sort_work *work, uint32_t a, uint32_t b) {
    const sort_line *left = &work->lines[a];
    const sort_line *right = &work->lines[b];
    BK_ASSERT(a < work->count);
    BK_ASSERT(b < work->count);
    if (work->how.number != 0) {
        // The ones without a number go first.
        if (left->has_number != right->has_number) return left->has_number ? 1 : -1;
        if (left->number == right->number) return 0;
        return left->number < right->number ? -1 : 1;
    }
    return sort_compare_text(sort_key(work, left), sort_key(work, right), work->how.ignores_case);
}

/// Merges runs of two lines, then of four, and so on. The ones that are the same stay as they were.
static void sort_merge(sort_work *work) {
    BK_ASSERT(work->count > 1);
    BK_ASSERT(work->order != work->other);
    for (uint32_t run = 1; run < work->count; run *= 2U) {
        for (uint32_t first = 0; first < work->count; first += 2U * run) {
            const uint32_t middle = first + run < work->count ? first + run : work->count;
            const uint32_t last = middle + run < work->count ? middle + run : work->count;
            uint32_t left = first;
            uint32_t right = middle;
            for (uint32_t to = first; to < last; to += 1) {
                const bool is_left = right == last ||
                                     (left < middle && sort_compare(work, work->order[left],
                                                           work->order[right]) <= 0);
                work->other[to] = work->order[is_left ? left : right];
                left += is_left ? 1U : 0U;
                right += is_left ? 0U : 1U;
            }
        }
        uint32_t *const order = work->order;
        work->order = work->other;
        work->other = order;
    }
}

/// Whether `u` takes a line out, after the one before it.
static bool sort_is_same(const sort_work *work, uint32_t a, uint32_t b) {
    const sort_line *left = &work->lines[a];
    const sort_line *right = &work->lines[b];
    BK_ASSERT(a < work->count);
    BK_ASSERT(b < work->count);
    // The lines whole, and not what they are sorted by.
    const bk_vim_text first = bk_vim_text_part(work->text, left->start, left->start + left->size);
    const bk_vim_text next = bk_vim_text_part(work->text, right->start, right->start + right->size);
    return sort_compare_text(first, next, work->how.ignores_case) == 0;
}

static bk_vim_text sort_result(bk_vim_window *window, const sort_work *work) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    uint32_t before = BK_VIM_NOWHERE;
    BK_ASSERT(work->count > 1);
    for (uint32_t index = 0; index < work->count; index += 1) {
        const uint32_t place = work->how.is_reverse ? work->count - 1U - index : index;
        const uint32_t own = work->order[place];
        const sort_line *line = &work->lines[own];
        const bool has_before = before != BK_VIM_NOWHERE;
        if (work->how.is_unique && has_before && sort_is_same(work, before, own)) continue;
        if (has_before) bk_vim_build_fill(&build, '\n', 1);
        bk_vim_build_add(
            &build, bk_vim_text_part(work->text, line->start, line->start + line->size));
        before = own;
    }
    BK_ASSERT(build.size <= work->text.size);
    return bk_vim_build_text(&build);
}

/// The marks of letters stay in their row, and the ones of the rows that `u` took out go away.
static bool sort_change(bk_vim_window *window, const bk_vim_ex_range *range, bk_vim_text sorted) {
    bk_vim_buffer *buffer = window->buffer;
    const uint32_t start = bk_vim_line_start(window, range->first);
    const uint32_t end = bk_vim_line_end(window, range->last);
    const uint32_t last = range->first + bk_vim_text_count(sorted, '\n');
    bk_vim_place places[BK_VIM_MARKS] = {0};
    BK_ASSERT(last <= range->last);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        const uint32_t place = bk_vim_mark_place(window, &buffer->marks[index]);
        places[index].row = BK_VIM_NOWHERE;
        if (place >= start && place <= end) places[index] = bk_vim_place_of(window, place);
    }
    bk_vim_change_at(window, start);
    if (!bk_vim_change(window, start, end, sorted)) return false;
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        bk_vim_mark *mark = &buffer->marks[index];
        if (places[index].row == BK_VIM_NOWHERE) continue;
        // One of `A` to `Z` stays, in the last line.
        if (places[index].row > last && index >= BK_VIM_MARKS_SMALL) places[index].row = last;
        if (places[index].row > last) {
            bk_vim_mark_clear(window, mark);
        } else {
            const bk_vim_place place = bk_vim_in_line(window, places[index]);
            bk_vim_mark_set(window, mark, bk_vim_byte_of(window, place));
        }
    }
    BK_ASSERT(last <= bk_vim_row_last(window));
    return true;
}

bool bk_vim_ex_sort(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_ex_range *range = &command->range;
    bk_vim_scratch *scratch = &window->vim->scratch;
    sort_work work = {.count = range->last - range->first + 1U};
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    if (work.count < 2) return true;
    if (!sort_read(window, command, &work.how)) return false;
    const uint32_t start = bk_vim_line_start(window, range->first);
    const uint32_t end = bk_vim_line_end(window, range->last);
    work.text = bk_vim_copy(window, start, end);
    work.lines = bk_vim_scratch_take(scratch, (uint64_t)work.count * sizeof(sort_line));
    work.order = bk_vim_scratch_take(scratch, (uint64_t)work.count * sizeof(uint32_t));
    work.other = bk_vim_scratch_take(scratch, (uint64_t)work.count * sizeof(uint32_t));
    if (scratch->is_full) return false;
    if (!sort_measure(window, &work, range->first)) return false;
    sort_merge(&work);
    const bk_vim_text sorted = sort_result(window, &work);
    if (scratch->is_full) return false;
    if (!bk_vim_text_is(sorted, work.text) && !sort_change(window, range, sorted)) return false;
    bk_vim_ex_go(window, range->first);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}
