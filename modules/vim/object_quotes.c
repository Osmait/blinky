// `i"` and the others: `current_quote` of Vim. It is all inside of one line.
#define BLK_UNSTABLE
#include "vim/objects.h"

#include "base/assert.h"

#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct quotes_area {
    uint32_t start;
    uint32_t end;
    bool is_empty;      // There is no area, or it is one letter.
    bool ends_at_start; // The cursor is at its start.
    bool is_inside;     // It has all that is between two quotes.
    bool has_quote;
} quotes_area;

static bool quotes_is(bk_vim_text line, uint32_t at, uint8_t quote) {
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    return at < line.size && line.bytes[at] == quote;
}

static uint32_t quotes_next(bk_vim_text line, uint32_t from, uint8_t quote, bool has_escapes) {
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    uint32_t at = from;
    while (at < line.size && line.bytes[at] != quote) {
        if (has_escapes && line.bytes[at] == '\\') at += 1;
        if (at < line.size) at = bk_vim_step_after(line, at);
    }
    BK_ASSERT(at >= line.size || line.bytes[at] == quote);
    return at < line.size ? at : BK_VIM_NOWHERE;
}

/// The quote before a place, or the start of the line.
static uint32_t quotes_before(bk_vim_text line, uint32_t from, uint8_t quote, bool has_escapes) {
    BK_ASSERT(from <= line.size);
    uint32_t at = from;
    while (at > 0) {
        at = bk_vim_step_before(line, at);
        uint32_t escapes = 0;
        while (has_escapes && at > escapes && line.bytes[at - escapes - 1U] == '\\') escapes += 1;
        if (escapes % 2U == 1U) {
            at -= escapes;
        } else if (quotes_is(line, at, quote)) {
            break;
        }
    }
    BK_ASSERT(at <= from);
    return at;
}

static quotes_area quotes_area_of(const bk_vim_object *object, bk_vim_text line, uint8_t quote) {
    quotes_area area = {.is_empty = true};
    if (!object->is_visual) return area;
    BK_ASSERT(object->other.row == object->cursor.row);
    area.ends_at_start = !bk_vim_place_is_before(object->other, object->cursor);
    area.is_empty = bk_vim_place_is(object->other, object->cursor);
    if (area.is_empty) return area;
    area.start = area.ends_at_start ? object->cursor.column : object->other.column;
    area.end = area.ends_at_start ? object->other.column : object->cursor.column;
    // Vim looks at the next byte and not at the next letter, here and in `quotes_extend`: after a
    // letter of two bytes, a second `i"` does not take the quotes.
    area.is_inside = area.start > 0 && quotes_is(line, area.start - 1U, quote) &&
                     quotes_is(line, area.end + 1U, quote);
    for (uint32_t at = area.start; at <= area.end; at += 1) {
        if (quotes_is(line, at, quote)) area.has_quote = true;
    }
    BK_ASSERT(area.start < area.end);
    return area;
}

/// The next string, when the area ends at a quote.
static bool quotes_find_beside(
    const quotes_area *area, bk_vim_text line, uint8_t quote, uint32_t *start, uint32_t *end) {
    const uint32_t from = *start;
    BK_ASSERT(quotes_is(line, from, quote));
    if (!area->ends_at_start) {
        *start = quotes_next(line, from + 1U, quote, false);
        if (*start == BK_VIM_NOWHERE) return false;
        *end = quotes_next(line, *start + 1U, quote, true);
        if (*end == BK_VIM_NOWHERE) {
            *end = *start;
            *start = from;
        }
        return true;
    }
    *end = quotes_before(line, from, quote, false);
    if (!quotes_is(line, *end, quote)) return false;
    *start = quotes_before(line, *end, quote, true);
    if (!quotes_is(line, *start, quote)) {
        *start = *end;
        *end = from;
    }
    BK_ASSERT(*start <= line.size);
    return true;
}

/// The string that has a place, counting the quotes from the start of the line.
static bool quotes_find_from_start(
    bk_vim_text line, uint32_t place, uint8_t quote, uint32_t *start, uint32_t *end) {
    BK_ASSERT(place != BK_VIM_NOWHERE);
    uint32_t from = 0;
    for (;;) {
        *start = quotes_next(line, from, quote, false);
        if (*start == BK_VIM_NOWHERE || *start > place) return false;
        *end = quotes_next(line, *start + 1U, quote, true);
        if (*end == BK_VIM_NOWHERE) return false;
        BK_ASSERT(*start < *end);
        if (place <= *end) return true;
        from = *end + 1U;
    }
}

static bool quotes_find(
    const quotes_area *area, bk_vim_text line, uint8_t quote, uint32_t *start, uint32_t *end) {
    const uint32_t from = *start;
    const bool is_on_quote = quotes_is(line, from, quote);
    BK_ASSERT(from <= line.size);
    if (!area->is_empty && is_on_quote) return quotes_find_beside(area, line, quote, start, end);
    if (is_on_quote || !area->is_empty) {
        uint32_t place = from;
        if (!area->is_empty) {
            place = area->ends_at_start ? quotes_before(line, from, quote, false)
                                        : quotes_next(line, from, quote, false);
        }
        if (place == BK_VIM_NOWHERE) return false;
        return quotes_find_from_start(line, place, quote, start, end);
    }
    *start = quotes_before(line, from, quote, true);
    if (!quotes_is(line, *start, quote)) *start = quotes_next(line, *start, quote, false);
    if (*start == BK_VIM_NOWHERE) return false;
    *end = quotes_next(line, *start + 1U, quote, true);
    BK_ASSERT(*end > *start);
    return *end != BK_VIM_NOWHERE;
}

static void quotes_step(bk_vim_object *object, bk_vim_place *place, bool is_forward) {
    bk_vim_walk walk = bk_vim_walk_open(object->window, *place, false);
    BK_ASSERT(walk.at.row == place->row);
    const bk_vim_step step = is_forward ? bk_vim_walk_on(&walk) : bk_vim_walk_back(&walk);
    if (is_forward && step == BK_VIM_STEP_END) object->is_inclusive = true;
    *place = walk.at;
    BK_ASSERT(place->row <= bk_vim_row_last(object->window));
}

/// In Visual mode: the end where the cursor is not.
static void quotes_extend(
    bk_vim_object *object, const quotes_area *area, bk_vim_text line, uint8_t quote) {
    const uint32_t other = object->other.column;
    BK_ASSERT(object->is_visual);
    if (area->is_empty || !area->ends_at_start) {
        const bool is_apart = !quotes_is(line, other, quote) &&
                              (other == 0 || !quotes_is(line, other - 1U, quote));
        if (area->is_empty || (!area->has_quote && (area->is_inside || is_apart))) {
            object->other = object->start;
        }
        quotes_step(object, &object->cursor, false);
    } else {
        const bool is_apart = !quotes_is(line, other, quote) && !quotes_is(line, other + 1U, quote);
        if (area->is_inside || (!area->has_quote && other < line.size && is_apart)) {
            quotes_step(object, &object->cursor, false);
            object->other = object->cursor;
        }
        object->cursor = object->start;
    }
    if (object->mode == BK_VIM_VISUAL_LINE) object->mode = BK_VIM_VISUAL;
    BK_ASSERT(object->cursor.row == object->start.row);
}

bool bk_vim_object_quote(bk_vim_object *object, uint8_t quote) {
    if (object->is_visual && object->other.row != object->cursor.row) return false;
    const bk_vim_text line = bk_vim_line(object->window, object->cursor.row);
    if (line.is_cut) return false;
    const quotes_area area = quotes_area_of(object, line, quote);
    uint32_t start = object->cursor.column;
    uint32_t end = 0;
    BK_ASSERT(object->count > 0);
    if (!quotes_find(&area, line, quote, &start, &end)) return false;
    if (object->is_around) {
        if (bk_vim_is_blank_at(line, end + 1U)) {
            while (bk_vim_is_blank_at(line, end + 1U)) end += 1;
        } else {
            while (start > 0 && bk_vim_is_blank_at(line, start - 1U)) start -= 1;
        }
    } else if (object->count < 2 && (area.is_empty || !area.is_inside)) {
        start += 1;
    }
    object->start = (bk_vim_place){.row = object->cursor.row, .column = start};
    object->cursor.column = end;
    if (object->is_around || object->count > 1 || (!area.is_empty && area.is_inside)) {
        quotes_step(object, &object->cursor, true);
    }
    if (object->is_visual) quotes_extend(object, &area, line, quote);
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
    return true;
}
