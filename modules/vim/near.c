#define BLK_UNSTABLE
#include "vim/near.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/lines.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BK_VIM_NEAR_BYTES >= 4U * BK_UTF8_LETTER_BYTES_MAX, "a letter fits at any place");

static const blk_text *near_text(const bk_vim_near *near) {
    BK_ASSERT(near->window != NULL);
    BK_ASSERT(near->window->buffer != NULL);
    return blk_document_text(near->window->buffer->document);
}

bk_vim_near bk_vim_near_open(const bk_vim_window *window, uint32_t row) {
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t size = bk_vim_line_size(window, row);
    BK_ASSERT(size < BK_VIM_NOWHERE - start);
    return (bk_vim_near){.window = window, .start = start, .size = size};
}

/// The bytes from a place on: a whole letter if one starts there. Half of what is read is before
/// it, so it serves to go forward and back.
static const uint8_t *near_load(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(at < near->size);
    const uint32_t rest = near->size - at;
    const uint32_t end = rest > BK_UTF8_LETTER_BYTES_MAX ? at + BK_UTF8_LETTER_BYTES_MAX
                                                         : near->size;
    if (at < near->first || end > near->first + near->count) {
        const uint32_t half = BK_VIM_NEAR_BYTES / 2U;
        near->first = at > half ? at - half : 0U;
        const uint32_t left = near->size - near->first;
        near->count = left < BK_VIM_NEAR_BYTES ? left : BK_VIM_NEAR_BYTES;
        uint64_t copied = 0;
        const blk_result read = blk_text_read(near_text(near), (uint64_t)near->start + near->first,
            near->bytes, near->count, &copied);
        BK_ASSERT(read == BLK_OK);
        BK_ASSERT(copied == near->count);
    }
    BK_ASSERT(end <= near->first + near->count);
    return near->bytes + (at - near->first);
}

uint8_t bk_vim_near_byte(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(at < near->size);
    return *near_load(near, at);
}

uint32_t bk_vim_near_start(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(at <= near->size);
    uint32_t start = at;
    while (start > 0 && start < near->size && bk_utf8_is_tail(*near_load(near, start))) start -= 1;
    BK_ASSERT(at - start < BK_UTF8_LETTER_BYTES_MAX);
    return start;
}

uint32_t bk_vim_near_letter(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(at < near->size);
    const uint32_t point = bk_utf8_point(near_load(near, bk_vim_near_start(near, at)));
    BK_ASSERT(point <= 0x10FFFFU);
    return point;
}

bool bk_vim_near_has(bk_vim_near *near, uint32_t at, const bk_vim_letter *letter) {
    BK_ASSERT(letter->size > 0);
    BK_ASSERT(letter->size <= BK_VIM_LETTER_BYTES);
    if (bk_vim_near_letter(near, at) != letter->point) return false;
    if (letter->size > near->size - at) return false;
    for (uint32_t index = bk_utf8_point_bytes(letter->point); index < letter->size; index += 1) {
        if (bk_vim_near_byte(near, at + index) != letter->bytes[index]) return false;
    }
    return true;
}

uint32_t bk_vim_near_after(bk_vim_near *near, uint32_t at) {
    if (at >= near->size) return near->size;
    uint32_t next = bk_vim_near_start(near, at);
    bk_grapheme state = {0};
    while (next < near->size) {
        const uint8_t *letter = near_load(near, next);
        const uint32_t point = letter[0] < 0x80U ? letter[0] : bk_utf8_point(letter);
        if (bk_grapheme_next(&state, point) && next > at) break;
        next += letter[0] < 0x80U ? 1U : bk_utf8_point_bytes(point);
        // Two letters of ASCII are never one, but for `\r\n`, and a line has no `\n`.
        if (letter[0] < 0x80U && next < near->size && letter[1] < 0x80U) break;
    }
    BK_ASSERT(next > at);
    BK_ASSERT(next <= near->size);
    return next;
}

/// Back from a letter to a place where two of them are apart for sure.
static uint32_t near_apart(bk_vim_near *near, uint32_t letter) {
    BK_ASSERT(letter < near->size);
    uint32_t start = letter;
    while (start > 0) {
        const uint32_t before = bk_vim_near_start(near, start - 1U);
        if (bk_grapheme_is_apart(
                bk_vim_near_letter(near, before), bk_vim_near_letter(near, start))) {
            break;
        }
        start = before;
    }
    BK_ASSERT(start <= letter);
    return start;
}

/// Half of a flag.
static bool near_is_regional(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(at < near->size);
    BK_ASSERT(near->window != NULL);
    return bk_grapheme_is_regional(bk_vim_near_letter(near, at));
}

/// Which halves make a flag depends on how many there are before, up to the start of the row. But
/// from the start of a flag, the one before has two halves, so who goes back flag by flag does not
/// count all of them each time. False if it has to.
static bool near_flag_before(bk_vim_near *near, uint32_t end, uint32_t *start) {
    BK_ASSERT(end > 0);
    if (end != near->edge || end >= near->size || !near_is_regional(near, end)) return false;
    uint32_t at = end;
    for (uint32_t half = 0; half < 3; half += 1) { // The third one is of another flag.
        if (at == 0) return false;
        at = bk_vim_near_start(near, at - 1U);
        if (!near_is_regional(near, at)) return false;
        if (half == 1) *start = at;
    }
    BK_ASSERT(*start < end);
    return true;
}

uint32_t bk_vim_near_before(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(at <= near->size);
    if (at == 0) return 0;
    const uint32_t end = bk_vim_near_start(near, at);
    if (end == 0) return 0;
    if (near_flag_before(near, end, &near->edge)) return near->edge;
    uint32_t start = near_apart(near, bk_vim_near_start(near, end - 1U));
    uint32_t next = bk_vim_near_after(near, start);
    while (next < end) {
        start = next;
        next = bk_vim_near_after(near, start);
    }
    BK_ASSERT(start < at);
    near->edge = start;
    return start;
}

uint32_t bk_vim_near_grapheme(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(at <= near->size);
    if (at == near->size) return at;
    const uint32_t letter = bk_vim_near_start(near, at);
    uint32_t start = near_apart(near, letter);
    uint32_t next = bk_vim_near_after(near, start);
    while (next <= letter) {
        start = next;
        next = bk_vim_near_after(near, start);
    }
    BK_ASSERT(start <= letter);
    return start;
}

bool bk_vim_near_is_blank(bk_vim_near *near, uint32_t at) {
    BK_ASSERT(near->window != NULL);
    if (at >= near->size) return false;
    const uint8_t byte = *near_load(near, at);
    return byte == ' ' || byte == '\t';
}

bool bk_vim_near_is_gap(bk_vim_near *near, uint32_t at) {
    if (!bk_vim_near_is_blank(near, at)) return false;
    BK_ASSERT(at < near->size);
    return bk_vim_near_after(near, at) == at + 1U;
}

uint32_t bk_vim_near_blanks(bk_vim_near *near) {
    uint32_t at = 0;
    while (bk_vim_near_is_blank(near, at)) at += 1;
    BK_ASSERT(at <= near->size);
    return at;
}

uint32_t bk_vim_near_width(bk_vim_near *near, uint32_t at, uint32_t column, uint32_t tab_size) {
    BK_ASSERT(at < near->size);
    BK_ASSERT(tab_size > 0);
    const uint8_t byte = *near_load(near, at);
    if (byte == '\t') return tab_size - (column % tab_size);
    if (byte < 0x20U || byte == 0x7FU) return 2; // As `^A`.
    if (byte < 0x7FU) return 1;
    const uint32_t columns = blk_letter_columns(bk_vim_near_letter(near, at));
    return columns == 0 ? 1U : columns;
}

uint32_t bk_vim_near_pass(bk_vim_near *near, uint32_t at, const uint8_t signs[3], bool is_forward) {
    BK_ASSERT(at < near->size);
    (void)near_load(near, at);
    const uint8_t *bytes = near->bytes;
    uint32_t here = at - near->first;
    const uint32_t last = near->count - 1U;
    BK_ASSERT(here <= last);
    // Two letters of ASCII are apart, and one beside another letter may be a part of it.
    for (;;) {
        const uint8_t letter = bytes[here];
        const bool is_sign = letter == signs[0] || letter == signs[1] || letter == signs[2];
        if (letter >= 0x80U || is_sign) break;
        if (is_forward) {
            if (here == last || bytes[here + 1U] >= 0x80U) break;
            here += 1;
        } else {
            const bool is_first = here == 1 && near->first == 0;
            if (here == 0 || bytes[here - 1U] >= 0x80U) break;
            if (!is_first && (here == 1 || bytes[here - 2U] >= 0x80U)) break;
            here -= 1;
        }
    }
    return near->first + here;
}

uint32_t bk_vim_near_plain(bk_vim_near *near, uint32_t at, uint32_t most) {
    if (at >= near->size || most == 0) return 0;
    const uint8_t *letters = near_load(near, at);
    uint32_t bytes = near->first + near->count - at;
    uint32_t plain = bk_utf8_plain_bytes(letters, bytes, ' ');
    if (plain == bytes && plain < most) { // There may be many more: the document has them together.
        uint64_t chunk_bytes = 0;
        const uint32_t left = near->size - at;
        const blk_result read = blk_text_chunk(
            near_text(near), (uint64_t)near->start + at, &letters, &chunk_bytes);
        BK_ASSERT(read == BLK_OK);
        bytes = chunk_bytes < left ? (uint32_t)chunk_bytes : left;
        plain = bk_utf8_plain_bytes(letters, bytes, ' ');
    }
    BK_ASSERT(plain <= near->size - at);
    // The last one may have a mark over it, which is of the same letter.
    if (plain > 0 && at + plain < near->size) plain -= 1U;
    return plain < most ? plain : most;
}

uint32_t bk_vim_near_columns(bk_vim_near *near, uint32_t at, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    uint32_t columns = 0;
    uint32_t next = 0;
    while (next < at && next < near->size) {
        const uint32_t plain = bk_vim_near_plain(near, next, at - next);
        columns += plain > 0 ? plain : bk_vim_near_width(near, next, columns, tab_size);
        next = plain > 0 ? next + plain : bk_vim_near_after(near, next);
    }
    BK_ASSERT(next <= near->size);
    return at > near->size ? columns + (at - near->size) : columns;
}

uint32_t bk_vim_near_at_column(
    bk_vim_near *near, uint32_t column, uint32_t tab_size, bool past_end) {
    BK_ASSERT(tab_size > 0);
    uint32_t columns = 0;
    uint32_t last = 0;
    uint32_t next = 0;
    while (next < near->size) {
        BK_ASSERT(columns <= column);
        const uint32_t plain = bk_vim_near_plain(near, next, column - columns);
        if (plain > 0) {
            columns += plain;
            next += plain;
            last = next - 1U;
            continue;
        }
        columns += bk_vim_near_width(near, next, columns, tab_size);
        if (columns > column) return next;
        last = next;
        next = bk_vim_near_after(near, next);
    }
    BK_ASSERT(last <= near->size);
    return past_end ? near->size : last;
}
