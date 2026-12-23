#include "language/addresses.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

// The first ones are how many letters there are of `http`, and the same of `file`.
enum {
    STATE_START = 0,
    STATE_H,
    STATE_HT,
    STATE_HTT,
    STATE_HTTP,
    STATE_F,
    STATE_FI,
    STATE_FIL,
    STATE_BEFORE_COLON,
    STATE_AFTER_COLON,
    STATE_ONE_SLASH,
    STATE_TWO_SLASHES,
    STATE_LINK,
};

// What a letter does to a link.
typedef enum link_letter {
    LETTER_INSIDE,
    LETTER_NOT_LAST, // It is in the link if something else comes after it.
    LETTER_ENDS,
} link_letter;

static uint32_t state_after(uint32_t state, uint32_t point) {
    BK_ASSERT(state < STATE_TWO_SLASHES);
    // Only the letters of ASCII have a small one that is this.
    const uint32_t small = point >= 'A' && point <= 'Z' ? point + 32U : point;
    BK_ASSERT(small < 'A' || small > 'Z');
    switch (state) {
    case STATE_START:
        if (small == 'h') return STATE_H;
        return small == 'f' ? STATE_F : STATE_START;
    case STATE_H:
        return small == 't' ? STATE_HT : STATE_START;
    case STATE_HT:
        return small == 't' ? STATE_HTT : STATE_START;
    case STATE_HTT:
        return small == 'p' ? STATE_HTTP : STATE_START;
    case STATE_HTTP:
        if (small == 's') return STATE_BEFORE_COLON;
        return point == ':' ? STATE_AFTER_COLON : STATE_START;
    case STATE_F:
        return small == 'i' ? STATE_FI : STATE_START;
    case STATE_FI:
        return small == 'l' ? STATE_FIL : STATE_START;
    case STATE_FIL:
        return small == 'e' ? STATE_BEFORE_COLON : STATE_START;
    case STATE_BEFORE_COLON:
        return point == ':' ? STATE_AFTER_COLON : STATE_START;
    case STATE_AFTER_COLON:
        return point == '/' ? STATE_ONE_SLASH : STATE_START;
    default:
        return point == '/' ? STATE_TWO_SLASHES : STATE_START;
    }
}

// Punctuation of Chinese and Japanese, and its wide forms, that ends a link. In order.
static const uint16_t wide_ends[] = {0x2018, 0x2019, 0x2026, 0x3001, 0x3002, 0x3008, 0x3009, 0x300C,
    0x300D, 0x300E, 0x300F, 0x3014, 0x3015, 0xFF08, 0xFF09, 0xFF0C, 0xFF0E, 0xFF1A, 0xFF1B, 0xFF3B,
    0xFF3D, 0xFF40, 0xFF5B, 0xFF5D, 0xFF5E, 0xFF61, 0xFF62, 0xFF63, 0xFF64};

static bool is_wide_end(uint32_t point) {
    const uint32_t count = (uint32_t)(sizeof(wide_ends) / sizeof(wide_ends[0]));
    BK_ASSERT(point >= 0x80U);
    if (point < wide_ends[0] || point > wide_ends[count - 1U]) return false;
    for (uint32_t index = 0; index < count; index += 1) {
        BK_ASSERT(index == 0 || wide_ends[index - 1U] < wide_ends[index]);
        if (wide_ends[index] == point) return true;
    }
    return false;
}

static link_letter letter_of(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point != '\n');
    if (point >= 0x80U) return is_wide_end(point) ? LETTER_ENDS : LETTER_INSIDE;
    switch (point) {
    case ' ':
    case '\t':
    case '<':
    case '>':
    case '\'':
    case '"':
    case '|':
        return LETTER_ENDS;
    case '.':
    case ',':
    case ';':
    case ':':
        return LETTER_NOT_LAST;
    default:
        return LETTER_INSIDE;
    }
}

static bool is_quote(uint32_t point) {
    return point == '\'' || point == '"' || point == '`';
}

// Inside of a link, some letters depend on the ones before them.
static link_letter letter_in_link(bk_addresses *links, uint32_t point) {
    BK_ASSERT(links->state == STATE_LINK);
    BK_ASSERT(links->start < links->at);
    switch (point) {
    case '(':
        links->has_round = true;
        return LETTER_INSIDE;
    case ')':
        return links->has_round ? LETTER_INSIDE : LETTER_ENDS;
    case '[':
        links->is_in_square = true;
        links->has_square = true;
        return LETTER_INSIDE;
    case ']':
        links->is_in_square = false;
        return links->has_square ? LETTER_INSIDE : LETTER_ENDS;
    case '{':
        links->has_curly = true;
        return LETTER_INSIDE;
    case '}':
        return links->has_curly ? LETTER_INSIDE : LETTER_ENDS;
    case '\'':
    case '"':
    case '`':
        // A quote is part of a link that is inside of another kind of quotes.
        if (links->before == point) return LETTER_ENDS;
        return is_quote(links->before) ? LETTER_INSIDE : LETTER_ENDS;
    case '*':
        return links->before == '*' ? LETTER_ENDS : LETTER_INSIDE;
    case ' ':
        return links->is_in_square ? LETTER_INSIDE : LETTER_ENDS;
    default:
        return letter_of(point);
    }
}

// `before` is the letter that was just read, or zero after a line break.
static void link_start(bk_addresses *links, uint32_t before) {
    BK_ASSERT(links->at >= links->start);
    BK_ASSERT(before != '\n');
    // Monaco does not forget either that it was inside of a square one, until the line ends.
    const bool is_in_square = before != 0 && links->is_in_square;
    *links = (bk_addresses){
        .at = links->at, .start = links->at, .before = before, .is_in_square = is_in_square};
}

static bk_address link_of(const bk_addresses *links) {
    BK_ASSERT(links->state == STATE_LINK);
    BK_ASSERT(links->end > links->start);
    const uint32_t before = links->before;
    const uint8_t last = links->last;
    const bool is_around = (before == '(' && last == ')') || (before == '[' && last == ']') ||
                           (before == '{' && last == '}');
    return (bk_address){.start = links->start, .end = links->end - (is_around ? 1U : 0U)};
}

// Reads one letter, which ends at `links->at`. True if a link was before it.
static bool address_letter_read(
    bk_addresses *links, uint32_t point, uint8_t last_byte, bk_address *link) {
    BK_ASSERT(links->state <= STATE_LINK);
    BK_ASSERT(links->at > links->start);
    const bool is_link = links->state == STATE_LINK;
    if (point == '\n') {
        if (is_link) *link = link_of(links);
        link_start(links, 0);
        return is_link;
    }
    if (links->state < STATE_TWO_SLASHES) {
        links->state = state_after(links->state, point);
        links->end = links->at;
        if (links->state == STATE_START) link_start(links, point);
        return false;
    }
    link_letter kind = LETTER_INSIDE;
    if (is_link) {
        kind = letter_in_link(links, point);
    } else if (point == '[') {
        links->has_square = true; // An address of IPv6.
    } else {
        kind = letter_of(point);
    }
    if (kind == LETTER_ENDS) {
        if (is_link) *link = link_of(links);
        link_start(links, point);
        return is_link;
    }
    links->state = STATE_LINK;
    if (kind == LETTER_INSIDE) {
        links->end = links->at;
        links->last = last_byte;
    }
    return false;
}

bk_addresses bk_addresses_open(const bk_reader *reader, bk_line line) {
    const uint32_t at = bk_reader_line(reader, line).start;
    BK_ASSERT(at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    BK_ASSERT(bk_reader_is_place(reader, at));
    return (bk_addresses){.at = at, .start = at};
}

bk_addresses_state bk_addresses_next(
    const bk_reader *reader, bk_addresses *links, uint32_t to, uint32_t *bytes, bk_address *link) {
    BK_ASSERT(links->at <= to);
    BK_ASSERT(to <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    while (links->at < to && *bytes > 0) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){links->at});
        uint32_t size = chunk.size_bytes < to - links->at ? chunk.size_bytes : to - links->at;
        BK_ASSERT(size > 0);
        uint32_t offset = 0;
        while (offset < size && offset < *bytes) {
            const uint32_t letter = bk_utf8_letter_bytes(chunk.text + offset, size - offset);
            BK_ASSERT(letter > 0);
            const uint32_t point = bk_utf8_point(chunk.text + offset);
            offset += letter;
            links->at += letter;
            if (address_letter_read(links, point, chunk.text[offset - 1U], link)) {
                *bytes -= offset < *bytes ? offset : *bytes;
                return BK_ADDRESSES_FOUND;
            }
        }
        *bytes -= offset < *bytes ? offset : *bytes;
    }
    if (links->at < to) return BK_ADDRESSES_MORE;
    const bool is_link = links->state == STATE_LINK;
    if (is_link) *link = link_of(links);
    link_start(links, 0);
    return is_link ? BK_ADDRESSES_FOUND : BK_ADDRESSES_DONE;
}
