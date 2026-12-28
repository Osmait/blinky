// `ip` and `is`: `current_par` and `current_sent` of Vim.
#define BLK_UNSTABLE
#include "vim/objects.h"

#include "base/assert.h"
#include "base/seen.h"

#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool texts_is_blank(const bk_vim_object *object, uint32_t row) {
    // The first bytes say it for nearly all of them.
    uint8_t top[32];
    const uint32_t count = bk_vim_line_top(object->window, row, top, sizeof(top));
    BK_ASSERT(count <= sizeof(top));
    for (uint32_t at = 0; at < count; at += 1) {
        if (top[at] != ' ' && top[at] != '\t') return false;
    }
    if (count < sizeof(top)) return true;
    return bk_vim_first_letter(object->window, row) == bk_vim_line_size(object->window, row);
}

static bool texts_starts(const bk_vim_object *object, uint32_t row) {
    BK_ASSERT(object->window != NULL);
    return bk_vim_starts_paragraph(object->window, row, 0, false);
}

/// One stretch more, of blank lines or of others, from an end of the area. False at the end of the
/// text.
static bool texts_extend_once(bk_vim_object *object, uint32_t *row, bool is_back) {
    const uint32_t limit = is_back ? 0U : bk_vim_row_last(object->window);
    if (*row == limit) return false;
    bool was_blank = false;
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        const uint32_t from = *row;
        *row = is_back ? *row - 1U : *row + 1U;
        const bool is_blank = texts_is_blank(object, *row);
        if (turn == 1 && was_blank == is_blank) {
            *row = from;
            break;
        }
        while (*row != limit) {
            const uint32_t next = is_back ? *row - 1U : *row + 1U;
            if (is_blank != texts_is_blank(object, next)) break;
            if (!is_blank && texts_starts(object, is_back ? *row : next)) break;
            *row = next;
        }
        if (!object->is_around || *row == limit) break;
        was_blank = is_blank;
    }
    BK_ASSERT(*row <= bk_vim_row_last(object->window));
    return true;
}

static bool texts_extend(bk_vim_object *object, uint32_t from) {
    BK_ASSERT(object->is_visual);
    const bool is_back = from < object->other.row;
    uint32_t row = from;
    bool is_found = true;
    for (uint32_t left = object->count; left > 0 && is_found; left -= 1) {
        is_found = texts_extend_once(object, &row, is_back);
    }
    object->cursor = (bk_vim_place){.row = row};
    BK_ASSERT(row <= bk_vim_row_last(object->window));
    return is_found;
}

/// Down over the lines of a paragraph, or over blank ones. `next` is the first one to look at.
static uint32_t texts_down(const bk_vim_object *object, uint32_t next, bool over_blank) {
    const uint32_t rows = bk_vim_rows(object->window);
    BK_ASSERT(next <= rows);
    uint32_t row = next;
    while (row < rows && texts_is_blank(object, row) == over_blank) {
        if (!over_blank && row != next && texts_starts(object, row)) break;
        row += 1;
    }
    BK_ASSERT(row <= rows);
    return row;
}

bool bk_vim_object_paragraph(bk_vim_object *object) {
    uint32_t start = object->cursor.row;
    if (object->is_visual && start != object->other.row) return texts_extend(object, start);
    const uint32_t rows = bk_vim_rows(object->window);
    const bool starts_blank = texts_is_blank(object, start);
    BK_ASSERT(start < rows);
    while (start > 0) {
        const bool is_blank = texts_is_blank(object, start - 1U);
        if (is_blank != starts_blank || (!starts_blank && texts_starts(object, start))) break;
        start -= 1;
    }
    uint32_t next = texts_down(object, start, true); // The line after the last one of the object.
    uint32_t left = object->count;
    if (!object->is_around && starts_blank) left -= 1;
    while (left > 0) {
        left -= 1;
        if (next == rows) return false;
        const bool is_blank = !object->is_around && texts_is_blank(object, next);
        if (!is_blank) next = texts_down(object, next, false);
        if (left == 0 && starts_blank && object->is_around) break;
        if (object->is_around || is_blank) next = texts_down(object, next, true);
    }
    const uint32_t end = next == 0 ? 0 : next - 1U;
    if (!starts_blank && object->is_around && !texts_is_blank(object, end)) {
        while (start > 0 && texts_is_blank(object, start - 1U)) start -= 1;
    }
    if (object->is_visual) {
        // From the first line of a paragraph, an area of that line grows.
        if (object->other.row == start && object->mode == BK_VIM_VISUAL_LINE) {
            return texts_extend(object, start);
        }
        // In its line it keeps the column, for `o` and for `v` after it.
        if (object->other.row != start) object->other = (bk_vim_place){.row = start};
        object->mode = BK_VIM_VISUAL_LINE;
    }
    object->start = (bk_vim_place){.row = start};
    object->is_lines = true;
    object->cursor = (bk_vim_place){.row = end};
    BK_ASSERT(end < rows);
    return true;
}

/// `findsent`, which leaves the place as it is when there is none.
static bk_vim_place texts_sentence(
    const bk_vim_object *object, bk_vim_place from, bool is_forward) {
    bk_vim_place at = from;
    BK_ASSERT(from.row <= bk_vim_row_last(object->window));
    const bool is_found = bk_vim_find_sentence(object->window, &at, is_forward, 1);
    BK_ASSERT(at.row <= bk_vim_row_last(object->window));
    return is_found ? at : from;
}

static bool texts_is_blank_at(const bk_vim_object *object, bk_vim_place place) {
    BK_ASSERT(object->window != NULL);
    const uint32_t letter = bk_vim_letter_at(object->window, place);
    return letter == ' ' || letter == '\t';
}

/// One letter, without the ends of the lines. False if there was nowhere to go.
static bool texts_step(const bk_vim_object *object, bk_vim_place *place, bool is_forward) {
    bk_vim_walk walk = bk_vim_walk_open(object->window, *place, false);
    BK_ASSERT(walk.at.row == place->row);
    const bk_vim_step step = is_forward ? bk_vim_walk_on_letter(&walk)
                                        : bk_vim_walk_back_letter(&walk);
    *place = walk.at;
    BK_ASSERT(place->row <= bk_vim_row_last(object->window));
    return step != BK_VIM_STEP_NONE;
}

/// `find_first_blank`: back to the first of the blanks that are before a place.
static void texts_first_blank(const bk_vim_object *object, bk_vim_place *place) {
    BK_ASSERT(object->window != NULL);
    while (texts_step(object, place, false)) {
        if (!texts_is_blank_at(object, *place)) {
            (void)texts_step(object, place, true);
            break;
        }
    }
    BK_ASSERT(place->row <= bk_vim_row_last(object->window));
}

/// How many turns there are still to do. There are two kinds of turn, one after the other, so if
/// the cursor is where it was two turns before, all the others are the same: only the last ones
/// count.
static uint32_t texts_turns(const bk_vim_object *object, bk_vim_place before, uint32_t left) {
    BK_ASSERT(object->window != NULL);
    BK_ASSERT(left > 0);
    if (!bk_vim_place_is(before, object->cursor)) return left;
    return left % 2U == 0 ? 2U : 1U;
}

/// `findsent_forward`. The blanks between two sentences count as one.
static void texts_sentences_on(bk_vim_object *object, uint32_t count, bool is_at_start) {
    BK_SEEN(VIM_SENTENCES);
    BK_ASSERT(object->window != NULL);
    bool at_start = is_at_start;
    bk_vim_place before = {.row = BK_VIM_NOWHERE};
    for (uint32_t left = count; left > 0; left -= 1) {
        if (at_start) {
            left = texts_turns(object, before, left);
            before = object->cursor;
        }
        object->cursor = texts_sentence(object, object->cursor, true);
        if (at_start) texts_first_blank(object, &object->cursor);
        if (left == 1 || at_start) (void)texts_step(object, &object->cursor, false);
        at_start = !at_start;
    }
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
}

/// Whether there is something but blanks from a place up to the cursor.
static bool texts_has_letters(const bk_vim_object *object, bk_vim_place from) {
    BK_ASSERT(object->window != NULL);
    bk_vim_place at = from;
    while (bk_vim_place_is_before(at, object->cursor)) {
        if (!texts_is_blank_at(object, at)) return true;
        if (!texts_step(object, &at, true)) break;
    }
    BK_ASSERT(at.row <= bk_vim_row_last(object->window));
    return false;
}

static void texts_sentence_extend_back(
    bk_vim_object *object, bk_vim_place start, bk_vim_place place) {
    BK_ASSERT(object->is_visual);
    bool at_start = !texts_has_letters(object, place);
    if (!at_start) {
        object->cursor = texts_sentence(object, object->cursor, false);
        if (bk_vim_place_is(object->cursor, start)) {
            at_start = true;
        } else {
            object->cursor = texts_sentence(object, object->cursor, true);
        }
    }
    bk_vim_place before = {.row = BK_VIM_NOWHERE};
    for (uint32_t left = object->count * (object->is_around ? 2U : 1U); left > 0; left -= 1) {
        if (at_start) {
            left = texts_turns(object, before, left);
            before = object->cursor;
        }
        if (at_start) texts_first_blank(object, &object->cursor);
        const bool is_blank = texts_is_blank_at(object, object->cursor);
        if (!at_start || (!object->is_around && !is_blank)) {
            object->cursor = texts_sentence(object, object->cursor, false);
        }
        at_start = !at_start;
    }
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
}

/// The area grows from the end where the cursor is. `from` is where the cursor was, which is not
/// `start` if a sentence was one place and nothing more.
static bool texts_sentence_extend(bk_vim_object *object, bk_vim_place start, bk_vim_place from) {
    BK_ASSERT(object->is_visual);
    bk_vim_place place = from;
    if (bk_vim_place_is_before(start, object->other)) {
        (void)texts_step(object, &place, false);
        texts_sentence_extend_back(object, start, place);
        return true;
    }
    (void)texts_step(object, &place, true);
    bool at_start = true;
    if (!bk_vim_place_is(place, object->cursor)) {
        at_start = texts_has_letters(object, place);
        object->cursor = at_start ? texts_sentence(object, object->cursor, false) : start;
    }
    texts_sentences_on(object, object->count * (object->is_around ? 2U : 1U), at_start);
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
    return true;
}

bool bk_vim_object_sentence(bk_vim_object *object) {
    BK_ASSERT(object->count > 0);
    bk_vim_place start = object->cursor;
    bk_vim_place place = start;
    object->cursor = texts_sentence(object, object->cursor, true);
    if (object->is_visual && !bk_vim_place_is(start, object->other)) {
        return texts_sentence_extend(object, start, start);
    }
    while (texts_is_blank_at(object, place) && texts_step(object, &place, true)) {
    }
    const bool starts_blank = bk_vim_place_is(place, object->cursor);
    if (starts_blank) {
        texts_first_blank(object, &start);
    } else {
        object->cursor = texts_sentence(object, object->cursor, false);
        start = object->cursor;
    }
    const uint32_t count = object->is_around ? object->count * 2U
                                             : object->count - (starts_blank ? 1U : 0U);
    if (count > 0) {
        texts_sentences_on(object, count, true);
    } else {
        (void)texts_step(object, &object->cursor, false);
    }
    if (object->is_around && starts_blank) {
        texts_first_blank(object, &object->cursor);
        if (texts_is_blank_at(object, object->cursor)) {
            (void)texts_step(object, &object->cursor, false);
        }
    } else if (object->is_around && !texts_is_blank_at(object, object->cursor)) {
        texts_first_blank(object, &start);
    }
    if (object->is_visual) {
        // `is` on a single blank would stay there for ever.
        if (bk_vim_place_is(start, object->cursor)) {
            return texts_sentence_extend(object, start, place);
        }
        object->other = start;
        object->mode = BK_VIM_VISUAL;
        return true;
    }
    object->start = start;
    bk_vim_place after = object->cursor;
    object->is_inclusive = !texts_step(object, &after, true);
    if (!object->is_inclusive) object->cursor = after;
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
    return true;
}
