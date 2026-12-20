#include "edit/moves.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/units.h"
#include "edit/columns.h"
#include "edit/cursor.h"
#include "text/blocks.h"
#include "text/graphemes.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint32_t moves_line_start(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves != NULL);
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    return bk_line_start(moves->reader, line).of[BK_SUM_BYTES];
}

static bk_line moves_last_line(const bk_moves *moves) {
    BK_ASSERT(moves->reader != NULL);
    const uint32_t count = bk_line_count(moves->reader);
    BK_ASSERT(count > 0);
    return (bk_line){count - 1U};
}

uint32_t bk_moves_line_bytes(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    const uint32_t start = moves_line_start(moves, line);
    const uint32_t end = bk_line_end(moves->reader, line).of[BK_SUM_BYTES];
    BK_ASSERT(start <= end);
    return end - start;
}

static bool moves_is_blank(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point != 0x0AU);
    return point == ' ' || point == '\t';
}

uint32_t bk_moves_first_text(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    const uint32_t start = moves_line_start(moves, line);
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){start});
    // Spaces and tabs are one byte each, so the first other letter is where they stop.
    for (uint32_t column = 0; column < bytes; column += 1) {
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        if (!moves_is_blank(point)) return column;
    }
    return UINT32_MAX;
}

uint32_t bk_moves_last_text(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    const uint32_t start = moves_line_start(moves, line);
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){start + bytes});
    for (uint32_t column = bytes; column > 0; column -= 1) {
        uint32_t point = 0;
        const bool has_point = bk_letters_back(&letters, &point);
        BK_ASSERT(has_point);
        if (!moves_is_blank(point)) return column;
    }
    return UINT32_MAX;
}

uint32_t bk_moves_units(const bk_moves *moves, bk_spot spot) {
    const bk_tree_sums start = bk_line_start(moves->reader, spot.line);
    BK_ASSERT(spot.column <= bk_moves_line_bytes(moves, spot.line));
    const bk_tree_sums place = bk_reader_place(
        moves->reader, (bk_byte){start.of[BK_SUM_BYTES] + spot.column});
    BK_ASSERT(place.of[BK_SUM_UNITS] >= start.of[BK_SUM_UNITS]);
    return place.of[BK_SUM_UNITS] - start.of[BK_SUM_UNITS];
}

uint32_t bk_moves_column_of_units(const bk_moves *moves, bk_line line, uint32_t units) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    const bk_tree_sums start = bk_line_start(moves->reader, line);
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    if (units >= bk_moves_units(moves, (bk_spot){.line = line, .column = bytes})) return bytes;
    const bk_tree_sums place = bk_unit_find(
        moves->reader, (bk_unit){start.of[BK_SUM_UNITS] + units});
    BK_ASSERT(place.of[BK_SUM_BYTES] >= start.of[BK_SUM_BYTES]);
    return place.of[BK_SUM_BYTES] - start.of[BK_SUM_BYTES];
}

// From a place inside of a grapheme, Monaco counts the next one from there, as if it started.
static uint32_t moves_right_inside(const bk_moves *moves, uint32_t place, uint32_t end) {
    BK_ASSERT(place < end);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){place});
    bk_grapheme state = {.has_last = false};
    uint32_t point = 0;
    bool has_point = bk_letters_next(&letters, &point);
    BK_ASSERT(has_point);
    (void)bk_grapheme_next(&state, point);
    const uint32_t limit = place + BK_GRAPHEME_LOOK_BYTES_MAX;
    while (letters.place.at < end && letters.place.at < limit) {
        bk_letters after = letters;
        has_point = bk_letters_next(&after, &point);
        BK_ASSERT(has_point);
        if (bk_grapheme_next(&state, point)) break;
        letters = after;
    }
    return letters.place.at;
}

bk_spot bk_moves_right_spot(const bk_moves *moves, bk_spot spot) {
    const uint32_t bytes = bk_moves_line_bytes(moves, spot.line);
    BK_ASSERT(spot.column <= bytes);
    if (spot.column == bytes) {
        if (spot.line.at == moves_last_line(moves).at) return spot;
        return (bk_spot){.line = {spot.line.at + 1U}, .column = 0};
    }
    const uint32_t start = moves_line_start(moves, spot.line);
    const uint32_t place = start + spot.column;
    uint32_t after = 0;
    if (bk_grapheme_start(moves->reader, (bk_byte){place}).at == place) {
        after = bk_grapheme_after(moves->reader, (bk_byte){place}).at;
    } else {
        after = moves_right_inside(moves, place, start + bytes);
    }
    BK_ASSERT(after > place);
    return (bk_spot){
        .line = spot.line, .column = (after < start + bytes ? after : start + bytes) - start};
}

bk_spot bk_moves_left_spot(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(spot.column <= bk_moves_line_bytes(moves, spot.line));
    if (spot.column == 0) {
        if (spot.line.at == 0) return spot;
        const bk_line before = {spot.line.at - 1U};
        return (bk_spot){.line = before, .column = bk_moves_line_bytes(moves, before)};
    }
    const uint32_t start = moves_line_start(moves, spot.line);
    const uint32_t place = start + spot.column;
    uint32_t before = bk_grapheme_start(moves->reader, (bk_byte){place}).at;
    if (before == place) before = bk_grapheme_before(moves->reader, (bk_byte){place}).at;
    BK_ASSERT(before < place);
    return (bk_spot){.line = spot.line, .column = (before > start ? before : start) - start};
}

// Monaco: `AtomicTabMoveOperations.whitespaceVisibleColumn`. Where the last stop of a tab is before
// a byte of the indentation, and the visible column of that byte.
typedef struct moves_stop {
    uint32_t stop;         // The byte of the last stop, or `UINT32_MAX`.
    uint32_t stop_visible; // Its visible column.
    uint32_t visible; // Of the byte asked for, or `UINT32_MAX` if it is not in the indentation.
} moves_stop;

static moves_stop moves_stop_before(const bk_moves *moves, bk_line line, uint32_t column) {
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    BK_ASSERT(moves->tab_size > 0);
    moves_stop found = {.stop = UINT32_MAX, .stop_visible = UINT32_MAX, .visible = 0};
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){moves_line_start(moves, line)});
    bool is_found = column == bytes;
    for (uint32_t at = 0; at < bytes; at += 1) {
        if (at == column) {
            is_found = true;
            break;
        }
        if (found.visible % moves->tab_size == 0) {
            found.stop = at;
            found.stop_visible = found.visible;
        }
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        if (!moves_is_blank(point)) {
            is_found = false;
            break;
        }
        found.visible = point == '\t' ? bk_columns_tab_after(found.visible, moves->tab_size)
                                      : found.visible + 1U;
    }
    if (!is_found) found = (moves_stop){UINT32_MAX, UINT32_MAX, UINT32_MAX};
    return found;
}

// Goes over the spaces and tabs from a byte until the visible column `goal`. The byte where it
// reaches it, or `UINT32_MAX` if a letter or the end come first, or it goes past it.
static uint32_t moves_blanks_until(
    const bk_moves *moves, bk_line line, uint32_t column, uint32_t visible, uint32_t goal) {
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    BK_ASSERT(column <= bytes);
    bk_letters letters = bk_letters_open(
        moves->reader, (bk_byte){moves_line_start(moves, line) + column});
    for (uint32_t at = column; at < bytes; at += 1) {
        if (visible == goal) return at;
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        if (!moves_is_blank(point)) return UINT32_MAX;
        visible = point == '\t' ? bk_columns_tab_after(visible, moves->tab_size) : visible + 1U;
    }
    return visible == goal ? bytes : UINT32_MAX;
}

// Monaco: `AtomicTabMoveOperations.atomicPosition`, to the left or to the right.
static uint32_t moves_atomic(const bk_moves *moves, bk_spot spot, bool is_left) {
    BK_ASSERT(spot.column <= bk_moves_line_bytes(moves, spot.line));
    const moves_stop found = moves_stop_before(moves, spot.line, spot.column);
    BK_ASSERT(moves->tab_size > 0);
    if (found.visible == UINT32_MAX) return UINT32_MAX;
    if (is_left) {
        if (found.stop == UINT32_MAX) return UINT32_MAX;
        const uint32_t goal = found.stop_visible + moves->tab_size;
        const uint32_t end = moves_blanks_until(
            moves, spot.line, found.stop, found.stop_visible, goal);
        return end == UINT32_MAX ? UINT32_MAX : found.stop;
    }
    const uint32_t goal = bk_columns_tab_after(found.visible, moves->tab_size);
    return moves_blanks_until(moves, spot.line, spot.column, found.visible, goal);
}

static uint32_t moves_indent_bytes(const bk_moves *moves, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    const uint32_t first = bk_moves_first_text(moves, line);
    BK_ASSERT(first == UINT32_MAX || first <= bk_moves_line_bytes(moves, line));
    return first == UINT32_MAX ? bk_moves_line_bytes(moves, line) : first;
}

static bk_spot moves_left_one(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(spot.column <= bk_moves_line_bytes(moves, spot.line));
    BK_ASSERT(moves != NULL);
    if (moves->is_sticky_tab_stops && spot.column <= moves_indent_bytes(moves, spot.line)) {
        const uint32_t column = moves_atomic(moves, spot, true);
        if (column != UINT32_MAX) return (bk_spot){.line = spot.line, .column = column};
    }
    return bk_moves_left_spot(moves, spot);
}

static bk_spot moves_right_one(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(spot.column <= bk_moves_line_bytes(moves, spot.line));
    BK_ASSERT(moves != NULL);
    if (moves->is_sticky_tab_stops && spot.column < moves_indent_bytes(moves, spot.line)) {
        const uint32_t column = moves_atomic(moves, spot, false);
        if (column != UINT32_MAX) return (bk_spot){.line = spot.line, .column = column};
    }
    return bk_moves_right_spot(moves, spot);
}

// `units - 1` units of UTF-16 to one side, inside of the line, as `position.delta` of Monaco. Zero
// units go one to the other side.
static bk_spot moves_jump(const bk_moves *moves, bk_spot spot, uint32_t units, bool is_left) {
    BK_ASSERT(spot.line.at < bk_line_count(moves->reader));
    if (units == 1) return spot;
    const int64_t delta = is_left ? 1 - (int64_t)units : (int64_t)units - 1;
    int64_t goal = (int64_t)bk_moves_units(moves, spot) + delta;
    if (goal < 0) goal = 0;
    if (goal > (int64_t)UINT32_MAX) goal = UINT32_MAX;
    BK_ASSERT(goal >= 0);
    return (bk_spot){
        .line = spot.line, .column = bk_moves_column_of_units(moves, spot.line, (uint32_t)goal)};
}

bk_cursor bk_moves_left(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t units) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moves != NULL);
    if (bk_cursor_has_selection(cursor) && !is_selecting) {
        const bk_selection selection = bk_cursor_selection(cursor);
        return bk_cursor_moved(cursor, false, bk_selection_first(&selection), 0);
    }
    const bk_spot jumped = moves_jump(moves, cursor->place, units, true);
    return bk_cursor_moved(cursor, is_selecting, moves_left_one(moves, jumped), 0);
}

bk_cursor bk_moves_right(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t units) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moves != NULL);
    if (bk_cursor_has_selection(cursor) && !is_selecting) {
        const bk_selection selection = bk_cursor_selection(cursor);
        return bk_cursor_moved(cursor, false, bk_selection_last(&selection), 0);
    }
    const bk_spot jumped = moves_jump(moves, cursor->place, units, false);
    return bk_cursor_moved(cursor, is_selecting, moves_right_one(moves, jumped), 0);
}

static uint32_t moves_visible(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves->tab_size > 0);
    BK_ASSERT(spot.line.at < bk_line_count(moves->reader));
    return bk_columns_visible(moves->reader, spot.line, spot.column, moves->tab_size);
}

static uint32_t moves_visible_sum(uint32_t visible, int32_t leftover) {
    const int64_t sum = (int64_t)visible + leftover;
    BK_ASSERT(sum >= INT32_MIN);
    BK_ASSERT(sum <= (int64_t)UINT32_MAX);
    return sum < 0 ? 0 : (uint32_t)sum;
}

bk_moves_vertical bk_moves_to_line(
    const bk_moves *moves, bk_spot spot, int32_t leftover, int64_t line, bool is_edge_allowed) {
    const uint32_t visible = moves_visible_sum(moves_visible(moves, spot), leftover);
    const bk_line last = moves_last_line(moves);
    const bool is_first = spot.line.at == 0 && spot.column == 0;
    const bool is_last = spot.line.at == last.at && spot.column == bk_moves_line_bytes(moves, last);
    const bool is_at_edge = line < (int64_t)spot.line.at ? is_first : is_last;
    bk_spot to = spot;
    if (line < 0) {
        to.line = (bk_line){0};
        const uint32_t bytes = bk_moves_line_bytes(moves, to.line);
        to.column = is_edge_allowed ? 0 : (spot.column < bytes ? spot.column : bytes);
    } else if (line > (int64_t)last.at) {
        to.line = last;
        const uint32_t bytes = bk_moves_line_bytes(moves, last);
        to.column = is_edge_allowed ? bytes : (spot.column < bytes ? spot.column : bytes);
    } else {
        to.line = (bk_line){(uint32_t)line};
        to.column = bk_columns_find(moves->reader, to.line, visible, moves->tab_size);
    }
    const int64_t left = (int64_t)visible - (int64_t)moves_visible(moves, to);
    BK_ASSERT(left >= INT32_MIN);
    BK_ASSERT(left <= INT32_MAX);
    return (bk_moves_vertical){.spot = to, .leftover = is_at_edge ? 0 : (int32_t)left};
}

bk_cursor bk_moves_down(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t lines) {
    BK_ASSERT(cursor != NULL);
    bk_spot from = cursor->place;
    if (bk_cursor_has_selection(cursor) && !is_selecting) {
        const bk_selection selection = bk_cursor_selection(cursor);
        from = bk_selection_last(&selection);
    }
    const uint32_t count = bk_line_count(moves->reader);
    // Monaco tries the lines below when one does not go down: with folds, it may stay.
    bk_moves_vertical to = {.spot = from, .leftover = 0};
    for (uint32_t tried = 0; tried <= 10; tried += 1) {
        const bk_spot start = {.line = {from.line.at + tried}, .column = from.column};
        to = bk_moves_to_line(moves, start, cursor->leftover, (int64_t)start.line.at + lines, true);
        if (to.spot.line.at > from.line.at) break;
        if (from.line.at + tried + 2U >= count) break;
    }
    BK_ASSERT(to.spot.line.at < count);
    return bk_cursor_moved(cursor, is_selecting, to.spot, to.leftover);
}

bk_cursor bk_moves_up(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t lines) {
    BK_ASSERT(cursor != NULL);
    bk_spot from = cursor->place;
    if (bk_cursor_has_selection(cursor) && !is_selecting) {
        const bk_selection selection = bk_cursor_selection(cursor);
        from = bk_selection_first(&selection);
    }
    const bk_moves_vertical to = bk_moves_to_line(
        moves, from, cursor->leftover, (int64_t)from.line.at - lines, true);
    BK_ASSERT(to.spot.line.at <= from.line.at);
    return bk_cursor_moved(cursor, is_selecting, to.spot, to.leftover);
}

static bk_cursor moves_translate(const bk_moves *moves, const bk_cursor *cursor, int64_t lines) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(lines == 1 || lines == -1);
    const bk_selection selection = bk_cursor_selection(cursor);
    const bk_moves_vertical anchor = bk_moves_to_line(moves, selection.anchor,
        cursor->start_leftover, (int64_t)selection.anchor.line.at + lines, false);
    const bk_moves_vertical place = bk_moves_to_line(
        moves, selection.place, cursor->leftover, (int64_t)selection.place.line.at + lines, false);
    return (bk_cursor){
        .start_first = anchor.spot,
        .start_last = anchor.spot,
        .place = place.spot,
        .start_leftover = anchor.leftover,
        .leftover = place.leftover,
        .start_kind = BK_START_LETTER,
    };
}

bk_cursor bk_moves_translate_up(const bk_moves *moves, const bk_cursor *cursor) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moves != NULL);
    return moves_translate(moves, cursor, -1);
}

bk_cursor bk_moves_translate_down(const bk_moves *moves, const bk_cursor *cursor) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moves != NULL);
    return moves_translate(moves, cursor, 1);
}

bk_cursor bk_moves_blank_before(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(cursor != NULL);
    uint32_t line = cursor->place.line.at;
    while (line > 0 && bk_moves_first_text(moves, (bk_line){line}) == UINT32_MAX) line -= 1;
    while (line > 0 && bk_moves_first_text(moves, (bk_line){line}) != UINT32_MAX) line -= 1;
    BK_ASSERT(line <= cursor->place.line.at);
    return bk_cursor_moved(cursor, is_selecting, (bk_spot){.line = {line}, .column = 0}, 0);
}

bk_cursor bk_moves_blank_after(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(cursor != NULL);
    const uint32_t last = moves_last_line(moves).at;
    uint32_t line = cursor->place.line.at;
    while (line < last && bk_moves_first_text(moves, (bk_line){line}) == UINT32_MAX) line += 1;
    while (line < last && bk_moves_first_text(moves, (bk_line){line}) != UINT32_MAX) line += 1;
    BK_ASSERT(line >= cursor->place.line.at);
    return bk_cursor_moved(cursor, is_selecting, (bk_spot){.line = {line}, .column = 0}, 0);
}

bk_cursor bk_moves_home(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(cursor != NULL);
    const bk_line line = cursor->place.line;
    uint32_t first = bk_moves_first_text(moves, line);
    if (first == UINT32_MAX) first = 0;
    const uint32_t column = cursor->place.column == first ? 0 : first;
    BK_ASSERT(column <= bk_moves_line_bytes(moves, line));
    return bk_cursor_moved(cursor, is_selecting, (bk_spot){.line = line, .column = column}, 0);
}

bk_cursor bk_moves_end(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, bool is_sticky) {
    BK_ASSERT(cursor != NULL);
    const bk_line line = cursor->place.line;
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    // Monaco keeps so many columns that any line below is shorter.
    int32_t leftover = 0;
    if (is_sticky && bytes < (uint32_t)BK_MOVES_FAR) leftover = BK_MOVES_FAR - 1 - (int32_t)bytes;
    BK_ASSERT(leftover >= 0);
    return bk_cursor_moved(
        cursor, is_selecting, (bk_spot){.line = line, .column = bytes}, leftover);
}

bk_cursor bk_moves_top(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(moves != NULL);
    BK_ASSERT(cursor != NULL);
    return bk_cursor_moved(cursor, is_selecting, (bk_spot){.line = {0}, .column = 0}, 0);
}

bk_cursor bk_moves_bottom(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(moves != NULL);
    BK_ASSERT(cursor != NULL);
    const bk_line last = moves_last_line(moves);
    const bk_spot end = {.line = last, .column = bk_moves_line_bytes(moves, last)};
    return bk_cursor_moved(cursor, is_selecting, end, 0);
}
