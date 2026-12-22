#include "view/wrapping.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/utf8.h"
#include "edit/columns.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LOW_LETTERS 256U
#define CLASS_BITS 2U
#define CLASS_MASK 3U

// The first of the others that is not before `point`.
static uint32_t wrapping_find(const bk_wrapping_letters *letters, uint32_t point) {
    BK_ASSERT(letters->others_count <= BK_WRAPPING_LETTERS_MAX);
    BK_ASSERT(point >= LOW_LETTERS);
    uint32_t low = 0;
    uint32_t high = letters->others_count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if ((letters->others[middle] >> CLASS_BITS) < point) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

static bool wrapping_is_found(const bk_wrapping_letters *letters, uint32_t at, uint32_t point) {
    BK_ASSERT(at <= letters->others_count);
    BK_ASSERT(letters->others_count <= BK_WRAPPING_LETTERS_MAX);
    return at < letters->others_count && (letters->others[at] >> CLASS_BITS) == point;
}

static bk_result wrapping_letter_set(
    bk_wrapping_letters *letters, uint32_t point, bk_wrapping_class kind) {
    BK_ASSERT(kind == BK_WRAPPING_BEFORE || kind == BK_WRAPPING_AFTER);
    BK_ASSERT(letters->others_count <= BK_WRAPPING_LETTERS_MAX);
    if (point < LOW_LETTERS) {
        letters->low[point] = (uint8_t)kind;
        return BK_OK;
    }
    const uint32_t at = wrapping_find(letters, point);
    if (!wrapping_is_found(letters, at, point)) {
        if (letters->others_count == BK_WRAPPING_LETTERS_MAX) return BK_LIMIT_REACHED;
        for (uint32_t to = letters->others_count; to > at; to -= 1) {
            letters->others[to] = letters->others[to - 1U];
        }
        letters->others_count += 1;
    }
    letters->others[at] = (point << CLASS_BITS) | (uint32_t)kind;
    return BK_OK;
}

static bk_result wrapping_letters_add(bk_wrapping_letters *letters, const uint8_t *text,
    uint32_t text_bytes, bk_wrapping_class kind) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    uint32_t at = 0;
    while (at < text_bytes) {
        const uint32_t bytes = bk_utf8_letter_bytes(&text[at], text_bytes - at);
        BK_ASSERT(bytes > 0);
        const bk_result result = wrapping_letter_set(letters, bk_utf8_point(&text[at]), kind);
        if (result != BK_OK) return result;
        at += bytes;
    }
    BK_ASSERT(at == text_bytes);
    return BK_OK;
}

bk_result bk_wrapping_letters_set(bk_wrapping_letters *letters, const uint8_t *before,
    uint32_t before_bytes, const uint8_t *after, uint32_t after_bytes) {
    BK_ASSERT(letters != NULL);
    for (uint32_t at = 0; at < LOW_LETTERS; at += 1) letters->low[at] = BK_WRAPPING_NONE;
    letters->others_count = 0;
    const bk_result result = wrapping_letters_add(
        letters, before, before_bytes, BK_WRAPPING_BEFORE);
    if (result != BK_OK) return result;
    return wrapping_letters_add(letters, after, after_bytes, BK_WRAPPING_AFTER);
}

bk_wrapping_class bk_wrapping_class_of(const bk_wrapping_letters *letters, uint32_t point) {
    BK_ASSERT(letters != NULL);
    BK_ASSERT(point <= 0x10FFFFU);
    if (point < LOW_LETTERS) return (bk_wrapping_class)letters->low[point];
    const bool is_ideographic = (point >= 0x3040U && point <= 0x30FFU) ||
                                (point >= 0x3400U && point <= 0x4DBFU) ||
                                (point >= 0x4E00U && point <= 0x9FFFU);
    // Before the letters of the options, so what they say of these does not count.
    if (is_ideographic) return BK_WRAPPING_IDEOGRAPHIC;
    if (point > 0xFFFFU) return BK_WRAPPING_NONE;
    const uint32_t at = wrapping_find(letters, point);
    if (!wrapping_is_found(letters, at, point)) return BK_WRAPPING_NONE;
    return (bk_wrapping_class)(letters->others[at] & CLASS_MASK);
}

// `width % tab`. A computer of 32 bits has no instruction for it, and the function that compilers
// put instead comes from outside the library. Only a line of millions of letters gets to the loop.
static uint32_t wrapping_tab_rest(uint64_t width, uint32_t tab) {
    BK_ASSERT(tab > 0);
    BK_ASSERT(tab <= BK_WRAPPING_WIDTH_MAX);
    if (width <= UINT32_MAX) return (uint32_t)width % tab;
    uint32_t rest = 0;
    for (uint32_t bit = 64; bit > 0; bit -= 1) {
        rest = (rest * 2U) + (uint32_t)((width >> (bit - 1U)) & 1U);
        if (rest >= tab) rest -= tab;
    }
    BK_ASSERT(rest < tab);
    return rest;
}

uint32_t bk_wrapping_letter_width(
    const bk_wrapping_widths *widths, uint32_t point, uint64_t visible) {
    BK_ASSERT(widths->narrow > 0);
    BK_ASSERT(widths->tab_size > 0);
    if (point == '\t') {
        BK_ASSERT(widths->tab_size <= BK_WRAPPING_WIDTH_MAX / widths->narrow);
        const uint32_t tab = widths->narrow * widths->tab_size;
        return tab - wrapping_tab_rest(visible, tab);
    }
    if (point < ' ') return widths->control;
    if (point > 0xFFFFU) return widths->narrow * 2U;
    return bk_columns_is_full_width(point) ? widths->wide : widths->narrow;
}

uint64_t bk_wrapping_start_width(const bk_wrapping_widths *widths, bk_wrapping_indent indent,
    uint64_t blanks_width, uint64_t row_width) {
    BK_ASSERT(indent <= BK_WRAPPING_INDENT_DEEP);
    BK_ASSERT(widths->wide > 0);
    if (indent == BK_WRAPPING_INDENT_NONE) return 0;
    uint64_t width = blanks_width;
    if (indent >= BK_WRAPPING_INDENT_ONE) width += bk_wrapping_letter_width(widths, '\t', width);
    if (indent == BK_WRAPPING_INDENT_DEEP) width += bk_wrapping_letter_width(widths, '\t', width);
    return width + widths->wide > row_width ? 0 : width;
}

bk_wrapping bk_wrapping_begin(const bk_wrapping_options *options) {
    BK_ASSERT(options->letters != NULL);
    BK_ASSERT(options->start_width <= options->row_width);
    return (bk_wrapping){.row_end = options->row_width, .last_class = BK_WRAPPING_NONE};
}

// Kinsoku Shori: no row starts with what closes, as a period, nor ends with what opens.
static bool wrapping_is_good(const bk_wrapping *wrapping, const bk_wrapping_options *options,
    uint32_t point, bk_wrapping_class kind) {
    BK_ASSERT(wrapping->last_class <= BK_WRAPPING_IDEOGRAPHIC);
    BK_ASSERT(kind <= BK_WRAPPING_IDEOGRAPHIC);
    if (point == ' ') return false;
    const bk_wrapping_class last = wrapping->last_class;
    if (last == BK_WRAPPING_AFTER && kind != BK_WRAPPING_AFTER) return true;
    if (last != BK_WRAPPING_BEFORE && kind == BK_WRAPPING_BEFORE) return true;
    if (options->is_keeping_words) return false;
    if (last == BK_WRAPPING_IDEOGRAPHIC && kind != BK_WRAPPING_AFTER) return true;
    return kind == BK_WRAPPING_IDEOGRAPHIC && last != BK_WRAPPING_BEFORE;
}

// Whether what there is before is a `\n` that somebody wrote, and not a `\\n`.
static bool wrapping_is_escaped(const bk_wrapping *wrapping) {
    const bool is_odd = wrapping->escapes % 2U == 1U;
    if (is_odd) BK_ASSERT(wrapping->escapes > 0);
    if (wrapping->is_escape_inside) BK_ASSERT(wrapping->escapes > 0);
    return wrapping->last == 'n' && is_odd && wrapping->is_escape_inside;
}

// The `\` before the last letter count while it is an `n`, and are forgotten after it.
static void wrapping_escape_add(bk_wrapping *wrapping, uint32_t at, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    if (point == '\\') {
        const bool is_first = wrapping->last != '\\';
        if (is_first) {
            wrapping->escapes = 0;
            wrapping->is_escape_inside = at > 0;
        }
        wrapping->escapes += 1;
    } else if (point != 'n' || wrapping->last != '\\') {
        wrapping->escapes = 0;
        wrapping->is_escape_inside = false;
    }
    if (wrapping->is_escape_inside) BK_ASSERT(wrapping->escapes > 0);
}

static void wrapping_good_set(bk_wrapping *wrapping, uint32_t at) {
    BK_ASSERT(at >= wrapping->row_start);
    BK_ASSERT(at >= wrapping->good);
    wrapping->good = at;
    wrapping->good_visible = wrapping->visible;
    wrapping->good_width = wrapping->width;
}

bool bk_wrapping_add(bk_wrapping *wrapping, const bk_wrapping_options *options,
    const bk_wrapping_piece *piece, bk_wrapping_cut *cut) {
    BK_ASSERT(piece->at >= wrapping->row_start);
    BK_ASSERT(options->start_width <= options->row_width);
    const uint64_t rest_width = options->row_width - options->start_width;
    const bk_wrapping_class kind = piece->point == 0
                                       ? BK_WRAPPING_NONE
                                       : bk_wrapping_class_of(options->letters, piece->point);
    const bool is_escaped = options->is_cutting_escaped && wrapping_is_escaped(wrapping);
    if (is_escaped || wrapping_is_good(wrapping, options, piece->point, kind)) {
        wrapping_good_set(wrapping, piece->at);
    }
    const uint64_t width = wrapping->width + piece->width;
    bool is_cut = false;
    if (width > wrapping->row_end || is_escaped) {
        const bool is_good = wrapping->good != 0 && width - wrapping->good_width <= rest_width;
        if (!is_good) wrapping_good_set(wrapping, piece->at);
        // A hint wider than the row, with nothing before it, stays with what follows.
        is_cut = wrapping->good > wrapping->row_start;
    }
    if (is_cut) {
        *cut = (bk_wrapping_cut){.at = wrapping->good, .width = wrapping->good_visible};
        wrapping->row_start = wrapping->good;
        wrapping->row_end = wrapping->good_width + rest_width;
        wrapping->good = 0;
    }
    // A hint without letters is not in the text that Monaco looks at.
    if (piece->point != 0 || piece->visible != 0) {
        wrapping_escape_add(wrapping, piece->at, piece->point);
        wrapping->last = piece->point;
    }
    wrapping->visible += piece->visible;
    wrapping->width = width;
    wrapping->last_class = kind;
    return is_cut;
}
