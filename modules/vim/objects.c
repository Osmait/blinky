#define BLK_UNSTABLE
#include "vim/objects.h"

#include "base/assert.h"

#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_vim_object objects_open(const bk_vim_window *window, bool is_around, uint32_t count) {
    BK_ASSERT(count > 0);
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(cursor.row <= bk_vim_row_last(window));
    return (bk_vim_object){.window = window,
        .cursor = cursor,
        .other = cursor,
        .start = cursor,
        .count = count,
        .is_around = is_around,
        .mode = window->mode};
}

static bool objects_run(bk_vim_object *object, uint32_t letter) {
    BK_ASSERT(object->window != NULL);
    BK_ASSERT(object->count > 0);
    switch (letter) {
    case 'w':
    case 'W':
        return bk_vim_object_word(object, letter == 'W');
    case '(':
    case ')':
    case 'b':
        return bk_vim_object_bracket(object, '(', ')');
    case '{':
    case '}':
    case 'B':
        return bk_vim_object_bracket(object, '{', '}');
    case '[':
    case ']':
        return bk_vim_object_bracket(object, '[', ']');
    case '<':
    case '>':
        return bk_vim_object_bracket(object, '<', '>');
    case '"':
    case '\'':
    case '`':
        return bk_vim_object_quote(object, (uint8_t)letter);
    case 'p':
        return bk_vim_object_paragraph(object);
    case 's':
        return bk_vim_object_sentence(object);
    case 't':
        return bk_vim_object_tag(object);
    default:
        return false;
    }
}

bool bk_vim_object_find(
    bk_vim_window *window, uint32_t letter, bool is_around, uint32_t count, bk_vim_region *region) {
    bk_vim_object object = objects_open(window, is_around, count);
    BK_ASSERT(!object.is_visual);
    if (!objects_run(&object, letter)) {
        window->cursor = bk_vim_byte_on_letter(window, object.cursor);
        window->wants_again = true; // Also if it did not move, as after a `:>`.
        return false;
    }
    const bool is_back = bk_vim_place_is_before(object.cursor, object.start);
    *region = (bk_vim_region){.start = is_back ? object.cursor : object.start,
        .end = is_back ? object.start : object.cursor,
        .kind = object.is_lines ? BK_VIM_LINES : BK_VIM_CHARS,
        .is_inclusive = object.is_inclusive && !object.is_lines};
    BK_ASSERT(region->start.row <= region->end.row);
    return true;
}

bool bk_vim_object_extend(bk_vim_window *window, uint32_t letter, bool is_around, uint32_t count) {
    bk_vim_object object = objects_open(window, is_around, count);
    object.is_visual = true;
    object.other = bk_vim_place_of(window, window->anchor);
    BK_ASSERT(window->mode >= BK_VIM_VISUAL);
    BK_ASSERT(window->mode <= BK_VIM_VISUAL_BLOCK);
    const bool is_new = window->area_is_new && window->cursor == window->anchor;
    const bool is_found = objects_run(&object, letter);
    // With fewer words than the count, the area has the ones that there are.
    window->cursor = bk_vim_byte_of(window, object.cursor);
    window->anchor = bk_vim_byte_of(window, object.other);
    window->wants_again = true;
    window->area_is_new = false;
    if (!is_found) {
        if (!is_new || window->cursor != window->anchor) return false;
        // Nothing moved since Normal mode, where a tab counts with its last column.
        window->want = bk_vim_cursor_column(window, object.cursor);
        window->wants_again = false;
        window->area_is_new = true;
        return false;
    }
    window->mode = object.mode;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static uint32_t objects_kind(const bk_vim_object *object, bool is_big) {
    BK_ASSERT(object->window != NULL);
    bk_vim_walk walk = bk_vim_walk_open(object->window, object->cursor, is_big);
    BK_ASSERT(walk.at.row == object->cursor.row);
    return bk_vim_walk_kind(&walk);
}

/// `back_in_line`: to the first letter of the same kind.
static void objects_back_in_line(bk_vim_object *object, bool is_big) {
    bk_vim_walk walk = bk_vim_walk_open(object->window, object->cursor, is_big);
    const uint32_t kind = bk_vim_walk_kind(&walk);
    BK_ASSERT(walk.at.column <= walk.line.size);
    while (walk.at.column > 0) {
        const bk_vim_place at = walk.at;
        (void)bk_vim_walk_back(&walk);
        if (bk_vim_walk_kind(&walk) != kind) {
            walk.at = at;
            break;
        }
    }
    object->cursor = walk.at;
    BK_ASSERT(object->cursor.column <= walk.line.size);
}

static bool objects_one_left(bk_vim_object *object) {
    BK_ASSERT(object->window != NULL);
    if (object->cursor.column == 0) return false;
    object->cursor.column = bk_vim_letter_before(object->window, object->cursor);
    BK_ASSERT(object->cursor.column < bk_vim_line_size(object->window, object->cursor.row));
    return true;
}

/// The first word. False if the text ended, and then the cursor is where it did, as in Vim: also in
/// the ones below. `*wants_blanks` says that the blanks before it may be taken in the place of the
/// ones after it.
static bool objects_word_first(bk_vim_object *object, bool is_big, bool *wants_blanks) {
    objects_back_in_line(object, is_big);
    const bk_vim_place start = object->cursor;
    bk_vim_walk walk = bk_vim_walk_open(object->window, start, is_big);
    BK_ASSERT(walk.at.column == start.column);
    if ((bk_vim_walk_kind(&walk) == 0) == object->is_around) {
        const bool is_there = bk_vim_word_end(&walk, 1, true, true);
        object->cursor = walk.at;
        if (!is_there) return false;
    } else {
        (void)bk_vim_word_next(&walk, 1, true);
        const bool is_next_line = walk.at.column == 0;
        if (is_next_line) (void)bk_vim_walk_back_letter(&walk);
        object->cursor = walk.at;
        if (!is_next_line) (void)objects_one_left(object);
        *wants_blanks = object->is_around;
    }
    if (object->is_visual) {
        object->other = start;
    } else {
        object->start = start;
    }
    // At the start of a line the word may be the end of the one before: Vim goes there too.
    BK_ASSERT(object->cursor.row + 1U >= start.row);
    return true;
}

static bool objects_word_back(bk_vim_object *object, bool is_big) {
    bk_vim_walk walk = bk_vim_walk_open(object->window, object->cursor, is_big);
    BK_ASSERT(object->is_visual);
    if (bk_vim_walk_back_letter(&walk) == BK_VIM_STEP_NONE) return false;
    const bool to_start = object->is_around != (bk_vim_walk_kind(&walk) != 0);
    const bool is_there = to_start ? bk_vim_word_before(&walk, 1, true)
                                   : bk_vim_word_end_before(&walk, 1, true);
    if (is_there && !to_start) (void)bk_vim_walk_on_letter(&walk);
    object->cursor = walk.at;
    if (!is_there) return false;
    BK_ASSERT(walk.at.column <= walk.line.size);
    return true;
}

static bool objects_word_on(bk_vim_object *object, bool is_big, bool is_last) {
    bk_vim_walk walk = bk_vim_walk_open(object->window, object->cursor, is_big);
    BK_ASSERT(walk.at.row == object->cursor.row);
    const bk_vim_step step = bk_vim_walk_on_letter(&walk);
    object->cursor = walk.at;
    if (step == BK_VIM_STEP_NONE) return false;
    if (object->is_around != (bk_vim_walk_kind(&walk) == 0)) {
        const bool is_there = bk_vim_word_next(&walk, 1, true);
        object->cursor = walk.at;
        if (!is_there && !is_last) return false;
        if (!objects_one_left(object)) object->is_inclusive = false;
    } else {
        const bool is_there = bk_vim_word_end(&walk, 1, true, true);
        object->cursor = walk.at;
        if (!is_there) return false;
    }
    BK_ASSERT(walk.at.column <= walk.line.size);
    return true;
}

/// The blanks before the word, when there are none after it.
static void objects_word_blanks(bk_vim_object *object, bool is_big) {
    const bk_vim_place cursor = object->cursor;
    BK_ASSERT(object->is_around);
    object->cursor = object->is_visual ? object->other : object->start;
    if (objects_one_left(object)) {
        objects_back_in_line(object, is_big);
        if (objects_kind(object, is_big) == 0 && object->cursor.column > 0) {
            if (object->is_visual) {
                object->other = object->cursor;
            } else {
                object->start = object->cursor;
            }
        }
    }
    object->cursor = cursor;
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
}

bool bk_vim_object_word(bk_vim_object *object, bool is_big) {
    BK_ASSERT(object->count > 0);
    uint32_t left = object->count;
    bool wants_blanks = false;
    object->is_inclusive = true;
    if (!object->is_visual || bk_vim_place_is(object->cursor, object->other)) {
        if (!objects_word_first(object, is_big, &wants_blanks)) return false;
        left -= 1;
    }
    while (left > 0) {
        object->is_inclusive = true;
        if (object->is_visual && bk_vim_place_is_before(object->cursor, object->other)) {
            if (!objects_word_back(object, is_big)) return false;
        } else if (!objects_word_on(object, is_big, left == 1)) {
            return false;
        }
        left -= 1;
    }
    if (wants_blanks && (objects_kind(object, is_big) != 0 ||
                            (object->cursor.column == 0 && !object->is_inclusive))) {
        objects_word_blanks(object, is_big);
    }
    if (object->mode == BK_VIM_VISUAL_LINE) object->mode = BK_VIM_VISUAL;
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
    return true;
}

/// The bracket that opens around the cursor, `count` times. If there is none around, the next one.
/// The cursor may be in a string that is inside of the brackets, so the quotes do not count. They
/// do for the one that closes, as in Vim.
static bool objects_bracket_open(bk_vim_object *object, uint32_t opens, uint32_t closes) {
    bk_vim_place at = object->cursor;
    BK_ASSERT(object->count > 0);
    const bool is_inside = bk_vim_find_bracket_plain(object->window, &at, closes, opens, false);
    at = object->cursor;
    for (uint32_t left = object->count; left > 0; left -= 1) {
        if (!bk_vim_find_bracket_plain(object->window, &at, closes, opens, !is_inside)) {
            return false;
        }
    }
    object->cursor = at;
    BK_ASSERT(at.row <= bk_vim_row_last(object->window));
    return true;
}

/// Without the brackets. `*starts_line` says that the last one is the first letter of its line.
static void objects_bracket_inside(bk_vim_object *object, bk_vim_place *start, bool *starts_line) {
    bk_vim_walk walk = bk_vim_walk_open(object->window, *start, false);
    (void)bk_vim_walk_on_letter(&walk);
    *start = walk.at;
    *starts_line = object->cursor.column == 0;
    bk_vim_walk_to(&walk, object->cursor);
    (void)bk_vim_walk_back_letter(&walk);
    // The line is one, and so are its blanks.
    const uint32_t blanks = bk_vim_first_letter(object->window, walk.at.row);
    while (blanks > walk.at.column) {
        *starts_line = true;
        if (bk_vim_walk_back_letter(&walk) != BK_VIM_STEP_LETTER) break;
    }
    object->cursor = walk.at;
    BK_ASSERT(start->row <= bk_vim_row_last(object->window));
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
}

static void objects_bracket_end(bk_vim_object *object, bk_vim_place start, bool starts_line) {
    bk_vim_walk walk = bk_vim_walk_open(object->window, object->cursor, false);
    BK_ASSERT(walk.at.row == object->cursor.row);
    if (object->is_visual) {
        if (starts_line && bk_vim_walk_letter(&walk) != BK_VIM_NOWHERE) (void)bk_vim_walk_on(&walk);
        object->cursor = walk.at;
        object->other = start;
        object->mode = BK_VIM_VISUAL;
        return;
    }
    object->start = start;
    object->is_inclusive = false;
    if (starts_line) {
        (void)bk_vim_walk_on_letter(&walk);
        object->cursor = walk.at;
    } else if (!bk_vim_place_is_before(object->cursor, start)) {
        object->is_inclusive = true;
    } else {
        object->cursor = start;
    }
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
}

bool bk_vim_object_bracket(bk_vim_object *object, uint32_t opens, uint32_t closes) {
    const bk_vim_place from = object->cursor;
    bk_vim_place old_start = from;
    bk_vim_place old_end = from;
    BK_ASSERT(opens != closes);
    if (!object->is_visual || bk_vim_place_is(object->other, object->cursor)) {
        bk_vim_walk walk = bk_vim_walk_open(object->window, object->cursor, false);
        const uint32_t blanks = bk_vim_first_letter(object->window, walk.at.row);
        while (opens == '{' && blanks > walk.at.column) {
            if (bk_vim_walk_on(&walk) != BK_VIM_STEP_LETTER) break;
        }
        if (bk_vim_walk_letter(&walk) == opens) (void)bk_vim_walk_on(&walk);
        object->cursor = walk.at;
    } else if (bk_vim_place_is_before(object->other, object->cursor)) {
        old_start = object->other;
        object->cursor = object->other;
    } else {
        old_end = object->other;
    }
    bk_vim_place start = {0};
    bool is_found = objects_bracket_open(object, opens, closes);
    bool starts_line = false;
    while (is_found) {
        start = object->cursor;
        is_found = bk_vim_find_bracket(object->window, &object->cursor, opens, closes, true);
        if (!is_found || object->is_around) break;
        const bk_vim_place end = object->cursor;
        objects_bracket_inside(object, &start, &starts_line);
        // An operator may take nothing, but an area always has a letter.
        is_found = !object->is_visual || !bk_vim_place_is(start, end);
        const bool is_same = !bk_vim_place_is_before(start, old_start) &&
                             !bk_vim_place_is_before(old_end, object->cursor) &&
                             !bk_vim_place_is(start, object->cursor);
        if (!is_found || !is_same || !object->is_visual) break;
        // The area was already all of it, so the one around.
        bk_vim_walk walk = bk_vim_walk_open(object->window, old_start, false);
        (void)bk_vim_walk_back_letter(&walk);
        object->cursor = walk.at;
        is_found = bk_vim_find_bracket(object->window, &object->cursor, closes, opens, false);
    }
    if (!is_found) {
        object->cursor = from;
        return false;
    }
    objects_bracket_end(object, start, starts_line);
    BK_ASSERT(object->cursor.row <= bk_vim_row_last(object->window));
    return true;
}
