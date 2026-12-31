// The lines that a command of `:` works on: `:help cmdline-ranges`.
#define BLK_UNSTABLE
#include "vim/ex_parts.h"

#include "base/assert.h"
#include "base/seen.h"

#include "vim/events.h"
#include "vim/folds.h"
#include "vim/jumps.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/matches.h"
#include "vim/patterns.h"
#include "vim/scratch.h"
#include "vim/search.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint8_t bk_vim_ex_letter(const bk_vim_ex_reader *reader) {
    BK_ASSERT(reader->window != NULL);
    BK_ASSERT(reader->at <= reader->text.size);
    return reader->at < reader->text.size ? reader->text.bytes[reader->at] : 0;
}

void bk_vim_ex_blanks(bk_vim_ex_reader *reader) {
    BK_ASSERT(reader->at <= reader->text.size);
    while (bk_vim_is_blank_at(reader->text, reader->at)) reader->at += 1;
    BK_ASSERT(reader->at <= reader->text.size);
}

/// The row of the next match, or of the one before. From -1, the first row is looked at too.
static bool ex_range_find(bk_vim_window *window, const bk_vim_kept *pattern, bool is_forward,
    int64_t from, int64_t *row) {
    const bk_vim_text kept = bk_vim_kept_text(pattern);
    BK_ASSERT(from >= -1);
    BK_ASSERT(from <= (int64_t)bk_vim_row_last(window));
    if (!bk_vim_match_set(window, kept, BK_VIM_CASE_USUAL)) return false;
    bk_vim_seek seek = {.from = {.row = from < 0 ? 0U : (uint32_t)from},
        .is_forward = is_forward,
        .wraps = window->vim->options.wraps_scan,
        .takes_start = is_forward};
    if (is_forward) {
        seek.from.row = from < (int64_t)bk_vim_row_last(window) ? (uint32_t)(from + 1) : 0U;
    }
    bk_vim_match match = {0};
    bool has_wrapped = false;
    const bk_vim_found found = bk_vim_seek_find(window, &seek, &match, &has_wrapped);
    if (found != BK_VIM_FOUND_ONE) return bk_vim_search_missed(window, found, kept, is_forward);
    *row = bk_vim_place_of(window, match.start).row;
    BK_ASSERT(*row <= bk_vim_row_last(window));
    return true;
}

static bool ex_range_mark(bk_vim_ex_reader *reader, int64_t *row) {
    const bk_vim_window *window = reader->window;
    const uint8_t letter = bk_vim_ex_letter(reader);
    BK_ASSERT(row != NULL);
    const uint32_t place = letter == 0 ? BK_VIM_NOWHERE : bk_vim_letter_mark(window, letter);
    if (place == BK_VIM_NOWHERE) {
        bk_vim_fail(reader->window, BK_VIM_TEXT("E20: Mark not set"), (bk_vim_text){0});
        return false;
    }
    reader->at += 1;
    *row = bk_vim_place_of(window, place).row;
    BK_ASSERT(*row <= bk_vim_row_last(window));
    return true;
}

bk_vim_text bk_vim_ex_between(bk_vim_text text, uint32_t *at) {
    const uint32_t first = *at + 1U;
    uint32_t end = first;
    BK_ASSERT(*at < text.size);
    const uint8_t sign = text.bytes[*at];
    while (end < text.size && text.bytes[end] != sign) {
        end += text.bytes[end] == '\\' && end + 1U < text.size ? 2U : 1U;
    }
    BK_ASSERT(end <= text.size);
    *at = end < text.size ? end + 1U : end;
    return bk_vim_text_part(text, first, end);
}

bk_vim_text bk_vim_ex_pattern(const bk_vim_window *window, bk_vim_text text, uint32_t *at) {
    const uint32_t first = *at + 1U;
    BK_ASSERT(*at < text.size);
    const uint32_t end = bk_vim_pattern_end(
        text, first, text.bytes[*at], window->vim->options.magic);
    BK_ASSERT(end >= first);
    *at = end < text.size ? end + 1U : end;
    return bk_vim_text_part(text, first, end);
}

bool bk_vim_ex_pattern_last(bk_vim_window *window, uint8_t sign, bk_vim_text *pattern) {
    const bk_vim_search *search = &window->vim->search;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(pattern != NULL);
    if (sign != '/' && sign != '?' && sign != '&') {
        bk_vim_fail(
            window, BK_VIM_TEXT("E10: \\ should be followed by /, ? or &"), (bk_vim_text){0});
        return false;
    }
    *pattern = bk_vim_kept_text(sign == '&' ? &search->sub_pattern : &search->slash);
    if (pattern->size > 0) return true;
    bk_vim_fail(window,
        sign == '&' ? BK_VIM_TEXT("E33: No previous substitute regular expression")
                    : BK_VIM_TEXT("E35: No previous regular expression"),
        (bk_vim_text){0});
    return false;
}

/// `/x/`, `?x?`, and the ones with a backslash, which look for what was looked for before.
static bool ex_range_pattern(bk_vim_ex_reader *reader, int64_t from, int64_t *row, bool *is_there) {
    BK_SEEN(VIM_RANGE_FINDS);
    const uint8_t sign = bk_vim_ex_letter(reader);
    BK_ASSERT(sign == '/' || sign == '?' || sign == '\\');
    BK_ASSERT(from >= -1);
    bk_vim_window *window = reader->window;
    bk_vim_search *search = &window->vim->search;
    if (sign != '\\') {
        *is_there = true;
        const bk_vim_text written = bk_vim_pattern_between(&window->vim->scratch,
            bk_vim_ex_pattern(window, reader->text, &reader->at), sign, window->vim->options.magic);
        const bk_vim_text given = written.size > 0 ? written : bk_vim_kept_text(&search->pattern);
        if (given.size == 0) {
            bk_vim_fail(
                window, BK_VIM_TEXT("E35: No previous regular expression"), (bk_vim_text){0});
            return false;
        }
        if (!bk_vim_search_keep(window, given, sign == '/')) return false;
        search->offset = (bk_vim_search_offset){0};
        return ex_range_find(window, &search->pattern, sign == '/', from, row);
    }
    const uint8_t next = reader->at + 1U < reader->text.size ? reader->text.bytes[reader->at + 1U]
                                                             : 0;
    if (next != '/' && next != '?' && next != '&') return true;
    *is_there = true;
    reader->at += 2;
    bk_vim_text last = {0};
    if (!bk_vim_ex_pattern_last(window, next, &last)) return false;
    // `n` still looks for its own after a `\\/`. After a `\\&` it looks for that one, as it did.
    if (next == '&' && !bk_vim_search_keep(window, last, search->is_forward)) return false;
    return ex_range_find(window, &search->slash, next != '?', from, row);
}

/// Where an address starts, without what is added to it.
static bool ex_range_base(bk_vim_ex_reader *reader, int64_t from, int64_t *row, bool *is_there) {
    const uint8_t letter = bk_vim_ex_letter(reader);
    BK_ASSERT(from >= -1);
    BK_ASSERT(!*is_there);
    if (letter == '/' || letter == '?' || letter == '\\') {
        reader->has_place = true;
        return ex_range_pattern(reader, from, row, is_there);
    }
    if (bk_vim_is_digit(letter)) {
        *row = (int64_t)bk_vim_number_read(reader->text, &reader->at) - 1;
        *is_there = true;
        return true;
    }
    if (letter != '.' && letter != '$' && letter != '\'') return true;
    *is_there = true;
    reader->at += 1;
    *row = letter == '.' ? from : bk_vim_row_last(reader->window);
    if (letter != '\'') return true;
    reader->has_place = true;
    return ex_range_mark(reader, row);
}

bool bk_vim_ex_address(bk_vim_ex_reader *reader, int64_t from, int64_t *row, bool *is_there) {
    const int64_t last = bk_vim_row_last(reader->window);
    BK_ASSERT(row != NULL);
    BK_ASSERT(is_there != NULL);
    *is_there = false;
    *row = from;
    bk_vim_ex_blanks(reader);
    // What is added after `/x/` or `?x?` stops at the ends of the text, but not after `\/`.
    bool stops = bk_vim_ex_letter(reader) == '/' || bk_vim_ex_letter(reader) == '?';
    if (!ex_range_base(reader, from, row, is_there)) return false;
    while (true) {
        bk_vim_ex_blanks(reader);
        const uint8_t sign = bk_vim_ex_letter(reader);
        if (*is_there && (sign == '/' || sign == '?')) { // It is looked for from there.
            const int64_t there = *row < -1 ? -1 : *row > last ? last : *row;
            if (!ex_range_pattern(reader, there, row, is_there)) return false;
            stops = true;
            continue;
        }
        const bool is_sign = sign == '+' || sign == '-';
        if (!is_sign && !(*is_there && bk_vim_is_digit(sign))) break;
        if (is_sign) reader->at += 1;
        const uint32_t number = bk_vim_number_read(reader->text, &reader->at);
        const int64_t moved = number == BK_VIM_NOWHERE ? 1 : (int64_t)number;
        if (reader->has_first && *row >= 0 && *row <= last) {
            *row = bk_vim_fold_of(reader->window, (uint32_t)*row).last;
        }
        *row += sign == '-' ? -moved : moved;
        // Numbers without end do not make it go round.
        if (*row > (int64_t)UINT32_MAX) *row = UINT32_MAX;
        if (*row < -(int64_t)UINT32_MAX) *row = -(int64_t)UINT32_MAX;
        if (stops) *row = *row < 0 ? 0 : *row > last ? last : *row;
        *is_there = true;
    }
    return true;
}

static bool ex_range_wrong(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->vim != NULL);
    bk_vim_fail(window, BK_VIM_TEXT("E16: Invalid range"), (bk_vim_text){0});
    return false;
}

/// `%` is all the lines, and `*` the ones of the last visual area.
static bool ex_range_many(bk_vim_ex_reader *reader, int64_t rows[2]) {
    bk_vim_window *window = reader->window;
    const uint8_t sign = bk_vim_ex_letter(reader);
    BK_ASSERT(sign == '%' || sign == '*');
    reader->at += 1;
    rows[0] = 0;
    rows[1] = bk_vim_row_last_written(window);
    if (sign == '*') {
        reader->has_place = true;
        const uint32_t start = bk_vim_letter_mark(window, '<');
        const uint32_t end = bk_vim_letter_mark(window, '>');
        if (start == BK_VIM_NOWHERE || end == BK_VIM_NOWHERE) return ex_range_wrong(window);
        rows[0] = bk_vim_place_of(window, start).row;
        rows[1] = bk_vim_place_of(window, end).row;
    }
    bk_vim_ex_blanks(reader);
    BK_ASSERT(rows[0] <= rows[1]);
    return true;
}

/// After a `;` the cursor goes to the line of the address. The one after 0 counts from before the
/// first line.
static int64_t ex_range_move(bk_vim_window *window, int64_t row) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t there = row<0 ? 0U : row>(int64_t) last ? last : (uint32_t)row;
    const uint32_t column = bk_vim_place_of(window, window->cursor).column;
    BK_ASSERT(there <= last);
    window->cursor = bk_vim_byte_on_letter(window, (bk_vim_place){.row = there, .column = column});
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return row < 0 ? -1 : (int64_t)there;
}

/// Reads all the addresses. The last two count.
static bool ex_range_all(bk_vim_ex_reader *reader, int64_t rows[2], uint32_t *given) {
    bk_vim_window *window = reader->window;
    int64_t from = bk_vim_place_of(window, window->cursor).row;
    bool goes_on = true;
    BK_ASSERT(*given == 0);
    while (goes_on) {
        int64_t row = 0;
        bool is_there = false;
        if (!bk_vim_ex_address(reader, from, &row, &is_there)) return false;
        bk_vim_ex_blanks(reader);
        const uint8_t sign = bk_vim_ex_letter(reader);
        uint8_t after = sign;
        goes_on = sign == ',' || sign == ';';
        // What is before or after a comma may be nothing, and then it is the row of now.
        const bool is_many = !is_there && (sign == '%' || sign == '*');
        if (!is_there && !goes_on && !is_many && *given == 0) return true;
        rows[0] = rows[1];
        rows[1] = row;
        *given = *given == 0 ? 1U : 2U;
        if (is_many) { // It is two at once, and what was before says nothing.
            if (!ex_range_many(reader, rows)) return false;
            *given = 2;
            after = bk_vim_ex_letter(reader);
            goes_on = after == ',' || after == ';';
        }
        if (!goes_on) break;
        reader->at += 1;
        reader->has_first = true;
        if (after == ';') from = ex_range_move(window, rows[1]);
    }
    BK_ASSERT(*given <= 2);
    return true;
}

bool bk_vim_ex_range_read(bk_vim_ex_reader *reader, bk_vim_ex_range *range) {
    bk_vim_window *window = reader->window;
    const uint32_t now = bk_vim_place_of(window, window->cursor).row;
    *range = (bk_vim_ex_range){.first = now, .last = now};
    bk_vim_ex_blanks(reader);
    int64_t rows[2] = {0, 0};
    uint32_t given = 0;
    if (!ex_range_all(reader, rows, &given)) return false;
    if (given == 0) return true;
    if (given == 1) rows[0] = rows[1];
    if (rows[0] < -1 || rows[1] < -1) return ex_range_wrong(window);
    const bool is_turned = rows[0] > rows[1]; // Vim asks, and here it is just turned.
    const int64_t first = is_turned ? rows[1] : rows[0];
    const int64_t last = is_turned ? rows[0] : rows[1];
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= (int64_t)UINT32_MAX);
    range->first = first < 0 ? 0U : (uint32_t)first;
    range->last = last < 0 ? 0U : (uint32_t)last;
    range->given = given;
    range->is_turned = is_turned;
    range->is_zero = last < 0;
    range->has_place = reader->has_place;
    return true;
}

uint32_t bk_vim_ex_row_last(const bk_vim_window *window, uint32_t row) {
    const uint32_t written = bk_vim_row_last_written(window);
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(written <= bk_vim_row_last(window));
    return row <= written ? written : row;
}

bool bk_vim_ex_leaves_end(const bk_vim_window *window, const bk_vim_ex_range *range) {
    BK_ASSERT(range->first <= range->last);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    return bk_vim_ex_row_last(window, range->last) < bk_vim_row_last(window);
}

void bk_vim_ex_range_folds(const bk_vim_window *window, bk_vim_ex_range *range, bool is_whole) {
    BK_ASSERT(range->first <= range->last);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    if (!is_whole && range->given < 2) return;
    if (bk_vim_ex_in_global(window)) return; // It goes line by line.
    range->first = bk_vim_fold_of(window, range->first).first;
    range->last = bk_vim_fold_of(window, range->last).last;
}

bool bk_vim_ex_nothing(bk_vim_window *window, bk_vim_text written) {
    const bk_vim_text text = bk_vim_text_trim(written);
    BK_ASSERT(text.size <= written.size);
    if (text.size == 0) return true;
    bk_vim_fail(window, BK_VIM_TEXT("E488: Trailing characters: "), text);
    BK_ASSERT(window->message_level == BK_VIM_FAILS);
    return false;
}

bool bk_vim_ex_count(bk_vim_window *window, bk_vim_ex_range *range, bk_vim_text written) {
    const bk_vim_text text = bk_vim_text_trim(written);
    const uint32_t last = bk_vim_ex_row_last(window, range->last);
    uint32_t at = 0;
    BK_ASSERT(range->last <= last);
    if (text.size == 0) return true;
    const uint32_t count = bk_vim_number_read(text, &at);
    if (count == BK_VIM_NOWHERE || at < text.size) {
        bk_vim_fail(window, BK_VIM_TEXT("E488: Trailing characters: "), text);
        return false;
    }
    if (count == 0) {
        bk_vim_fail(window, BK_VIM_TEXT("E939: Positive count required"), (bk_vim_text){0});
        return false;
    }
    range->first = range->last;
    range->last = count - 1U < last - range->last ? range->last + count - 1U : last;
    range->given = 2;
    BK_ASSERT(range->first <= range->last);
    return true;
}
