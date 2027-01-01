#include "edit/moves.h"

#include "base/assert.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/columns.h"
#include "edit/counted.h"
#include "edit/cursor.h"
#include "edit/rows.h"
#include "text/blocks.h"
#include "text/graphemes.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What it reads ----------------------------------------------------------------------------------

static bk_row moves_row(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->rows != NULL);
    const bk_row row = moves->rows->row(moves->rows->context, line.at);
    BK_ASSERT(row.line < bk_line_count(moves->reader));
    BK_ASSERT(!row.is_first || row.blanks == 0);
    return row;
}

uint32_t bk_moves_line_count(const bk_moves *moves) {
    BK_ASSERT(moves->reader != NULL);
    const uint32_t count = moves->rows == NULL ? bk_line_count(moves->reader)
                                               : moves->rows->count(moves->rows->context);
    BK_ASSERT(count > 0);
    return count;
}

bool bk_moves_is_line(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(line.at < UINT32_MAX);
    return moves->rows != NULL || line.at < bk_line_count(moves->reader);
}

static bk_line_bytes moves_line(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->rows == NULL);
    BK_ASSERT(moves->reader != NULL);
    if (moves->seen == NULL) return bk_reader_line(moves->reader, line);
    return bk_reader_line_seen(moves->reader, line, moves->seen);
}

uint32_t bk_moves_base(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    if (moves->rows != NULL) return 0;
    if (moves->seen != NULL) return moves_line(moves, line).start;
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    return bk_line_start(moves->reader, line).of[BK_SUM_BYTES];
}

static bk_line moves_last_line(const bk_moves *moves) {
    const uint32_t count = bk_moves_line_count(moves);
    BK_ASSERT(count > 0);
    BK_ASSERT(count < UINT32_MAX);
    return (bk_line){count - 1U};
}

uint32_t bk_moves_line_bytes(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    if (moves->rows != NULL) return moves_row(moves, line).bytes;
    const bk_line_bytes bytes = moves_line(moves, line);
    BK_ASSERT(bytes.start <= bytes.end);
    return bytes.end - bytes.start;
}

uint32_t bk_moves_blanks(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(line.at < UINT32_MAX);
    return moves->rows == NULL ? 0 : moves_row(moves, line).blanks;
}

bk_letters bk_moves_letters(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves->reader != NULL);
    // The number of a row may change while a command runs, which then runs again.
    if (moves->rows != NULL) {
        const uint32_t bytes = bk_moves_line_bytes(moves, spot.line);
        const uint32_t column = spot.column < bytes ? spot.column : bytes;
        return bk_letters_open_text(&moves->rows->text, spot.line.at, (bk_byte){column});
    }
    BK_ASSERT(spot.column <= bk_moves_line_bytes(moves, spot.line));
    const bk_byte place = {bk_moves_base(moves, spot.line) + spot.column};
    if (moves->seen == NULL) return bk_letters_open(moves->reader, place);
    return bk_letters_open_near(moves->reader, place, &moves->seen->near);
}

// The bytes and the blanks of a line, and its letters from one of its bytes.
typedef struct moves_bounds {
    uint32_t start;
    uint32_t bytes;
    uint32_t blanks;
} moves_bounds;

static moves_bounds moves_bounds_of(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    if (moves->rows != NULL) {
        const bk_row row = moves_row(moves, line);
        return (moves_bounds){.start = 0, .bytes = row.bytes, .blanks = row.blanks};
    }
    // One search in the tree, and not one for each end.
    const bk_line_bytes bytes = moves_line(moves, line);
    BK_ASSERT(bytes.start <= bytes.end);
    return (moves_bounds){.start = bytes.start, .bytes = bytes.end - bytes.start, .blanks = 0};
}

static bk_letters moves_letters_in(
    const bk_moves *moves, bk_line line, const moves_bounds *bounds, uint32_t column) {
    BK_ASSERT(column <= bounds->bytes);
    BK_ASSERT(bounds->bytes <= UINT32_MAX - bounds->start);
    const bk_byte place = {bounds->start + column};
    if (moves->rows != NULL) return bk_letters_open_text(&moves->rows->text, line.at, place);
    bk_reader_near near = {.start = 0};
    return bk_letters_open_near(
        moves->reader, place, moves->seen == NULL ? &near : &moves->seen->near);
}

uint32_t bk_moves_visible(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves->tab_size > 0);
    const moves_bounds bounds = moves_bounds_of(moves, spot.line);
    const uint32_t column = spot.column < bounds.bytes ? spot.column : bounds.bytes;
    // Below the last line there is only its end, which is asked for between two cursors of it.
    const bk_counted_kind kind = column == bounds.bytes ? BK_COUNTED_VISIBLE_END
                                                        : BK_COUNTED_VISIBLE;
    bk_columns_walk walk = bk_counted_get(
        moves->counted, kind, spot.line, column, UINT32_MAX, bk_columns_walk_start(bounds.blanks));
    const bk_letters letters = moves_letters_in(moves, spot.line, &bounds, walk.bytes);
    const uint32_t visible = bk_columns_walk_to(&walk, &letters, column, moves->tab_size);
    BK_ASSERT(visible >= bounds.blanks);
    bk_counted_put(moves->counted, kind, spot.line, walk);
    return visible;
}

uint32_t bk_moves_find(const bk_moves *moves, bk_line line, uint32_t visible) {
    BK_ASSERT(moves->tab_size > 0);
    const moves_bounds bounds = moves_bounds_of(moves, line);
    bk_columns_walk walk = bk_counted_get(moves->counted, BK_COUNTED_FIND, line, bounds.bytes,
        visible, bk_columns_walk_start(bounds.blanks));
    const bk_letters letters = moves_letters_in(moves, line, &bounds, walk.bytes);
    const uint32_t column = bk_columns_walk_find(
        &walk, &letters, bounds.bytes, visible, moves->tab_size);
    BK_ASSERT(column <= bounds.bytes);
    bk_counted_put(moves->counted, BK_COUNTED_FIND, line, walk);
    return column;
}

static bk_spot moves_stop(const bk_moves *moves, bk_spot spot, bk_affinity affinity) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    if (moves->rows == NULL) return spot;
    return moves->rows->stop(moves->rows->context, spot, affinity);
}

// Whether a spot is in its line. The one of a row may not be, for the same reason as above.
static bool moves_is_spot(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(spot.line.at < UINT32_MAX);
    if (moves->rows != NULL) return true;
    return spot.column <= bk_moves_line_bytes(moves, spot.line);
}

static bool moves_is_blank(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point != 0x0AU);
    return point == ' ' || point == '\t';
}

// The same for a line of the document: spaces and tabs are bytes, and no other letter has them.
static uint32_t moves_first_byte(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->rows == NULL);
    const bk_line_bytes bytes = moves_line(moves, line);
    BK_ASSERT(bytes.start <= bytes.end);
    bk_reader_near own = {.start = 0};
    bk_reader_near *near = moves->seen == NULL ? &own : &moves->seen->near;
    uint32_t place = bytes.start;
    while (place < bytes.end) {
        const bk_chunk chunk = bk_reader_chunk_near(moves->reader, (bk_byte){place}, near);
        const uint32_t left = bytes.end - place;
        const uint32_t size = chunk.size_bytes < left ? chunk.size_bytes : left;
        BK_ASSERT(size > 0);
        for (uint32_t at = 0; at < size; at += 1) {
            const bool is_blank = chunk.text[at] == ' ' || chunk.text[at] == '\t';
            if (!is_blank) return place + at - bytes.start;
        }
        place += size;
    }
    return UINT32_MAX;
}

static uint32_t moves_first_letter(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->rows != NULL);
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    bk_letters letters = bk_moves_letters(moves, (bk_spot){.line = line, .column = 0});
    // Spaces and tabs are one byte each, so the first other letter is where they stop.
    for (uint32_t column = 0; column < bytes; column += 1) {
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        if (!moves_is_blank(point)) return column;
    }
    return UINT32_MAX;
}

uint32_t bk_moves_first_text(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    uint32_t first = 0;
    if (bk_counted_text_get(moves->counted, BK_COUNTED_FIRST_TEXT, line, &first)) return first;
    first = moves->rows == NULL ? moves_first_byte(moves, line) : moves_first_letter(moves, line);
    const uint32_t bytes = first == UINT32_MAX ? bk_moves_line_bytes(moves, line) : first;
    BK_ASSERT(bytes <= bk_moves_line_bytes(moves, line) || moves->rows != NULL);
    bk_counted_text_put(moves->counted, BK_COUNTED_FIRST_TEXT, line, first, bytes);
    return first;
}

uint32_t bk_moves_last_text(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    uint32_t last = 0;
    if (bk_counted_text_get(moves->counted, BK_COUNTED_LAST_TEXT, line, &last)) return last;
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    bk_letters letters = bk_moves_letters(moves, (bk_spot){.line = line, .column = bytes});
    last = bytes;
    while (last > 0) {
        uint32_t point = 0;
        const bool has_point = bk_letters_back(&letters, &point);
        BK_ASSERT(has_point);
        if (!moves_is_blank(point)) break;
        last -= 1U;
    }
    const uint32_t blanks = bytes - last;
    if (last == 0) last = UINT32_MAX;
    bk_counted_text_put(moves->counted, BK_COUNTED_LAST_TEXT, line, last, blanks);
    return last;
}

// The units of UTF-16 of a letter.
static uint32_t moves_point_units(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const uint32_t units = point >= 0x10000U ? 2U : 1U;
    BK_ASSERT(units > 0);
    return units;
}

// How far a row goes from its start until a byte or so many units, whatever comes first. The sums
// of the document do not know its hints.
static bk_spot moves_row_walk(const bk_moves *moves, bk_counted_kind kind, bk_line line,
    uint32_t column, uint32_t units, uint32_t *walked) {
    BK_ASSERT(moves->rows != NULL);
    bk_columns_walk walk = bk_counted_get(
        moves->counted, kind, line, column, units, bk_columns_walk_start(0));
    bk_letters letters = bk_moves_letters(moves, (bk_spot){.line = line, .column = walk.bytes});
    BK_ASSERT(letters.place.at == walk.bytes);
    while (letters.place.at < column) {
        uint32_t point = 0;
        if (!bk_letters_next(&letters, &point)) break;
        if (moves_point_units(point) > units - walk.visible) break;
        walk.visible += moves_point_units(point);
        walk.bytes = letters.place.at;
    }
    bk_counted_put(moves->counted, kind, line, walk);
    *walked = walk.visible;
    return (bk_spot){.line = line, .column = walk.bytes};
}

uint32_t bk_moves_units(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves_is_spot(moves, spot));
    if (moves->rows != NULL) {
        uint32_t walked = 0;
        // The end is asked for between two cursors, and the second one is before it.
        const bool is_end = spot.column >= bk_moves_line_bytes(moves, spot.line);
        const bk_counted_kind kind = is_end ? BK_COUNTED_UNITS_END : BK_COUNTED_UNITS;
        (void)moves_row_walk(moves, kind, spot.line, spot.column, UINT32_MAX, &walked);
        return walked;
    }
    const bk_tree_sums start = bk_line_start(moves->reader, spot.line);
    const bk_tree_sums place = bk_reader_place(
        moves->reader, (bk_byte){start.of[BK_SUM_BYTES] + spot.column});
    BK_ASSERT(place.of[BK_SUM_UNITS] >= start.of[BK_SUM_UNITS]);
    return place.of[BK_SUM_UNITS] - start.of[BK_SUM_UNITS];
}

uint32_t bk_moves_column_of_units(const bk_moves *moves, bk_line line, uint32_t units) {
    BK_ASSERT(bk_moves_is_line(moves, line));
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    if (moves->rows != NULL) {
        uint32_t walked = 0;
        return moves_row_walk(moves, BK_COUNTED_UNITS_FIND, line, bytes, units, &walked).column;
    }
    const bk_tree_sums start = bk_line_start(moves->reader, line);
    if (units >= bk_moves_units(moves, (bk_spot){.line = line, .column = bytes})) return bytes;
    const bk_tree_sums place = bk_unit_find(
        moves->reader, (bk_unit){start.of[BK_SUM_UNITS] + units});
    BK_ASSERT(place.of[BK_SUM_BYTES] >= start.of[BK_SUM_BYTES]);
    return place.of[BK_SUM_BYTES] - start.of[BK_SUM_BYTES];
}

bk_spot bk_moves_right_spot(const bk_moves *moves, bk_spot spot) {
    const uint32_t bytes = bk_moves_line_bytes(moves, spot.line);
    BK_ASSERT(moves_is_spot(moves, spot));
    if (spot.column >= bytes) {
        bk_spot next = {.line = {spot.line.at + 1U}, .column = 0};
        if (spot.line.at >= moves_last_line(moves).at) next = spot;
        return moves_stop(moves, next, BK_AFFINITY_RIGHT);
    }
    // From a place inside of a grapheme, Monaco counts the next one from there, as if it started.
    const bk_letters letters = bk_moves_letters(moves, spot);
    const uint32_t after = bk_grapheme_after_at(&letters).at - bk_moves_base(moves, spot.line);
    BK_ASSERT(after > spot.column || moves->rows != NULL);
    const bk_spot next = {.line = spot.line, .column = after < bytes ? after : bytes};
    return moves_stop(moves, next, BK_AFFINITY_RIGHT);
}

bk_spot bk_moves_left_spot(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves_is_spot(moves, spot));
    if (spot.column == 0) {
        bk_spot before = spot;
        if (spot.line.at > 0) {
            before.line.at -= 1;
            before.column = bk_moves_line_bytes(moves, before.line);
        }
        return before;
    }
    const bk_letters letters = bk_moves_letters(moves, spot);
    const uint32_t before = bk_grapheme_before_at(&letters).at;
    const uint32_t base = bk_moves_base(moves, spot.line);
    BK_ASSERT(before < letters.place.at || moves->rows != NULL);
    return (bk_spot){.line = spot.line, .column = before > base ? before - base : 0};
}

bk_spot bk_moves_whole_spot(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves_is_spot(moves, spot));
    const bk_letters letters = bk_moves_letters(moves, spot);
    const uint32_t start = bk_grapheme_start_at(&letters).at;
    const uint32_t base = bk_moves_base(moves, spot.line);
    BK_ASSERT(start <= base + spot.column);
    return (bk_spot){.line = spot.line, .column = start > base ? start - base : 0};
}

// Where the spaces that end at a byte of the indentation start: after a tab, or at the start of the
// line. A stop of a tab is there, so the ones after it are told by the spaces alone.
static uint32_t moves_spaces_before(const bk_moves *moves, bk_line line, uint32_t end) {
    BK_ASSERT(bk_moves_is_line(moves, line));
    bk_counted_spaces known = {.from = 0, .to = 0};
    if (moves->counted != NULL && moves->counted->spaces.line == line.at) {
        known = moves->counted->spaces;
    }
    const bool has_known = known.from < known.to;
    if (has_known && known.from <= end && end <= known.to) return known.from;
    bk_letters letters = bk_moves_letters(moves, (bk_spot){.line = line, .column = end});
    uint32_t from = end;
    while (from > 0) {
        if (has_known && from == known.to) {
            from = known.from;
            break;
        }
        uint32_t point = 0;
        const bool has_point = bk_letters_back(&letters, &point);
        BK_ASSERT(has_point);
        if (point != ' ') break;
        from -= 1U;
    }
    BK_ASSERT(from <= end);
    if (moves->counted != NULL && end - from >= BK_COUNTED_BYTES_MIN) {
        moves->counted->spaces = (bk_counted_spaces){.line = line.at, .from = from, .to = end};
    }
    return from;
}

// Goes over the spaces and tabs from a byte until the visible column `goal`. The byte where it
// reaches it, or `UINT32_MAX` if a letter or the end come first, or it goes past it.
static uint32_t moves_blanks_until(
    const bk_moves *moves, bk_line line, uint32_t column, uint32_t visible, uint32_t goal) {
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    BK_ASSERT(column <= bytes);
    bk_letters letters = bk_moves_letters(moves, (bk_spot){.line = line, .column = column});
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

// Monaco: `AtomicTabMoveOperations.atomicPosition`, to the left or to the right. The visible
// columns count from a stop of a tab.
static uint32_t moves_atomic(const bk_moves *moves, bk_spot spot, bool is_left) {
    BK_ASSERT(moves_is_spot(moves, spot));
    const uint32_t tab = moves->tab_size;
    BK_ASSERT(tab > 0);
    // Of a row with its hints, which the indentation of the line does not have.
    const uint32_t first = bk_moves_first_text(moves, spot.line);
    const uint32_t blanks = first == UINT32_MAX ? bk_moves_line_bytes(moves, spot.line) : first;
    if (spot.column > blanks) return UINT32_MAX;
    if (is_left) {
        if (spot.column == 0) return UINT32_MAX;
        const uint32_t before = spot.column - 1U;
        const uint32_t start = moves_spaces_before(moves, spot.line, before);
        const uint32_t stop = before - ((before - start) % tab);
        const uint32_t end = moves_blanks_until(moves, spot.line, stop, 0, tab);
        return end == UINT32_MAX ? UINT32_MAX : stop;
    }
    const uint32_t start = moves_spaces_before(moves, spot.line, spot.column);
    return moves_blanks_until(moves, spot.line, spot.column, (spot.column - start) % tab, tab);
}

// The bytes of the blanks that a line of the text starts with, from one of its rows.
static uint32_t moves_indentation(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->rows != NULL);
    uint32_t bytes = 0;
    if (bk_counted_text_get(moves->counted, BK_COUNTED_INDENTATION, line, &bytes)) return bytes;
    bk_moves text = *moves;
    text.rows = NULL;
    text.counted = NULL; // That one has the numbers of the rows.
    const uint32_t first = bk_moves_first_text(&text, line);
    bytes = first == UINT32_MAX ? bk_moves_line_bytes(&text, line) : first;
    BK_ASSERT(bytes <= bk_moves_line_bytes(&text, line));
    bk_counted_text_put(moves->counted, BK_COUNTED_INDENTATION, line, bytes, bytes);
    return bytes;
}

// Whether a spot is in the indentation of its line, or at its end if `with_end`. Only the first row
// of a line has indentation, which is the one of the line, as Monaco counts it.
static bool moves_is_indent(const bk_moves *moves, bk_spot spot, bool with_end) {
    BK_ASSERT(moves_is_spot(moves, spot));
    uint32_t indent = 0;
    if (moves->rows != NULL) {
        const bk_row row = moves_row(moves, spot.line);
        if (!row.is_first) return false;
        indent = moves_indentation(moves, (bk_line){row.line});
    } else {
        const uint32_t first = bk_moves_first_text(moves, spot.line);
        indent = first == UINT32_MAX ? bk_moves_line_bytes(moves, spot.line) : first;
    }
    BK_ASSERT(moves->rows != NULL || indent <= bk_moves_line_bytes(moves, spot.line));
    return spot.column < indent || (with_end && spot.column == indent);
}

static bk_spot moves_left_one(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves_is_spot(moves, spot));
    BK_ASSERT(moves != NULL);
    if (moves->is_sticky_tab_stops && moves_is_indent(moves, spot, true)) {
        const uint32_t column = moves_atomic(moves, spot, true);
        if (column != UINT32_MAX) return (bk_spot){.line = spot.line, .column = column};
    }
    return bk_moves_left_spot(moves, spot);
}

static bk_spot moves_right_one(const bk_moves *moves, bk_spot spot) {
    BK_ASSERT(moves_is_spot(moves, spot));
    BK_ASSERT(moves != NULL);
    if (moves->is_sticky_tab_stops && moves_is_indent(moves, spot, false)) {
        const uint32_t column = moves_atomic(moves, spot, false);
        if (column != UINT32_MAX) return (bk_spot){.line = spot.line, .column = column};
    }
    return bk_moves_right_spot(moves, spot);
}

// `units - 1` units of UTF-16 to one side, inside of the line, as `position.delta` of Monaco. Zero
// units go one to the other side.
static bk_spot moves_jump(const bk_moves *moves, bk_spot spot, uint32_t units, bool is_left) {
    BK_ASSERT(bk_moves_is_line(moves, spot.line));
    const bk_affinity affinity = is_left ? BK_AFFINITY_LEFT : BK_AFFINITY_RIGHT;
    if (units == 1) return moves_stop(moves, spot, affinity);
    const int64_t delta = is_left ? 1 - (int64_t)units : (int64_t)units - 1;
    int64_t goal = (int64_t)bk_moves_units(moves, spot) + delta;
    if (goal < 0) goal = 0;
    if (goal > (int64_t)UINT32_MAX) goal = UINT32_MAX;
    BK_ASSERT(goal >= 0);
    spot.column = bk_moves_column_of_units(moves, spot.line, (uint32_t)goal);
    // Going left ends at the start of a letter from any place inside of it.
    if (!is_left) spot = bk_moves_whole_spot(moves, spot);
    return moves_stop(moves, spot, affinity);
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

// A place where the cursor stops, with what changed in its column, in units of UTF-16.
static bk_moves_vertical moves_settle(
    const bk_moves *moves, bk_moves_vertical from, bk_affinity affinity) {
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    const bk_spot spot = moves_stop(moves, from.spot, affinity);
    if (bk_spot_is_same(spot, from.spot)) return from;
    BK_ASSERT(moves->rows != NULL);
    const int64_t before = (int64_t)bk_moves_units(moves, from.spot) +
                           bk_moves_blanks(moves, from.spot.line);
    const int64_t after = (int64_t)bk_moves_units(moves, spot) + bk_moves_blanks(moves, spot.line);
    return (bk_moves_vertical){
        .spot = spot, .leftover = (int32_t)((int64_t)from.leftover + before - after)};
}

bk_moves_vertical bk_moves_to_line(
    const bk_moves *moves, bk_spot spot, int32_t leftover, int64_t line, bool is_edge_allowed) {
    // Before a row with blanks, or after a hint, it may be less than zero.
    const int64_t visible = (int64_t)bk_moves_visible(moves, spot) + leftover;
    BK_ASSERT(visible <= (int64_t)UINT32_MAX);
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
        to.column = bk_moves_find(moves, to.line, visible < 0 ? 0 : (uint32_t)visible);
    }
    const int64_t left = visible - (int64_t)bk_moves_visible(moves, to);
    BK_ASSERT(left >= INT32_MIN);
    BK_ASSERT(left <= INT32_MAX);
    return (bk_moves_vertical){.spot = to, .leftover = is_at_edge ? 0 : (int32_t)left};
}

// Monaco: `vertical` with `normalizationAffinity`, as up and down use it.
static bk_moves_vertical moves_vertical(
    const bk_moves *moves, bk_spot spot, int32_t leftover, int64_t line, bool is_edge_allowed) {
    BK_ASSERT(spot.line.at < UINT32_MAX);
    BK_ASSERT(moves != NULL);
    bk_moves_vertical to = bk_moves_to_line(moves, spot, leftover, line, is_edge_allowed);
    const bool is_down = line > (int64_t)spot.line.at;
    return moves_settle(moves, to, is_down ? BK_AFFINITY_RIGHT_OF_HINT : BK_AFFINITY_LEFT_OF_HINT);
}

// The same column of Monaco, in units of UTF-16 with the blanks, some rows below.
static bk_moves_vertical moves_same_column(
    const bk_moves *moves, bk_spot from, int32_t leftover, uint32_t lines) {
    const bk_line line = {from.line.at + lines};
    BK_ASSERT(bk_moves_is_line(moves, line));
    if (lines == 0 && moves->rows == NULL) {
        // The same place. Counting its units and finding it again takes most of the time of a line
        // down.
        BK_ASSERT(moves_is_spot(moves, from));
        return (bk_moves_vertical){.spot = from, .leftover = leftover};
    }
    const uint32_t units = bk_moves_blanks(moves, from.line) + bk_moves_units(moves, from);
    const uint32_t blanks = bk_moves_blanks(moves, line);
    if (units < blanks) {
        const int64_t left = (int64_t)leftover + units - blanks;
        BK_ASSERT(left >= INT32_MIN);
        return (bk_moves_vertical){.spot = {.line = line}, .leftover = (int32_t)left};
    }
    const uint32_t column = bk_moves_column_of_units(moves, line, units - blanks);
    const bk_spot spot = {.line = line, .column = column};
    // Half a letter counts as one column more, and no place is there.
    const bool is_half = column < bk_moves_line_bytes(moves, line) &&
                         bk_moves_units(moves, spot) < units - blanks;
    return (bk_moves_vertical){.spot = spot, .leftover = leftover + (is_half ? 1 : 0)};
}

bk_cursor bk_moves_down(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t lines) {
    BK_ASSERT(cursor != NULL);
    bk_spot from = cursor->place;
    if (bk_cursor_has_selection(cursor) && !is_selecting) {
        const bk_selection selection = bk_cursor_selection(cursor);
        from = bk_selection_last(&selection);
    }
    const uint32_t count = bk_moves_line_count(moves);
    // Monaco tries the lines below when one does not go down: at a hint, it may stay.
    bk_moves_vertical to = {.spot = from, .leftover = 0};
    for (uint32_t tried = 0; tried <= 10; tried += 1) {
        const bk_moves_vertical start = moves_same_column(moves, from, cursor->leftover, tried);
        const int64_t line = (int64_t)start.spot.line.at + lines;
        to = moves_vertical(moves, start.spot, start.leftover, line, true);
        if (moves_stop(moves, to.spot, BK_AFFINITY_NONE).line.at > from.line.at) break;
        if (from.line.at + tried + 2U >= count) break;
    }
    BK_ASSERT(bk_moves_is_line(moves, to.spot.line));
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
    const bk_moves_vertical to = moves_vertical(
        moves, from, cursor->leftover, (int64_t)from.line.at - lines, true);
    BK_ASSERT(to.spot.line.at <= from.line.at || moves->rows != NULL);
    return bk_cursor_moved(cursor, is_selecting, to.spot, to.leftover);
}

static bk_cursor moves_translate(const bk_moves *moves, const bk_cursor *cursor, int64_t lines) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(lines == 1 || lines == -1);
    const bk_selection selection = bk_cursor_selection(cursor);
    const bk_moves_vertical anchor = moves_vertical(moves, selection.anchor, cursor->start_leftover,
        (int64_t)selection.anchor.line.at + lines, false);
    const bk_moves_vertical place = moves_vertical(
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

static bool moves_block_has(const bk_moves_block *block, uint32_t line) {
    BK_ASSERT(block->first <= block->end);
    BK_ASSERT(line < UINT32_MAX);
    return block->first <= line && line < block->end;
}

// The first line from `line` on, up or down, that is not blank, or that is: `is_blank` is of the
// ones to go over. The last line on that side if there is none, and nobody looks at that one.
static uint32_t moves_past(const bk_moves *moves, uint32_t line, bool is_down, bool is_blank) {
    uint32_t last = is_down ? moves_last_line(moves).at : 0;
    const uint32_t from = line;
    const uint32_t kind = is_blank ? 1U : 0U;
    bk_moves_blocks blocks = {.of = {{.first = 0}}};
    if (moves->blocks != NULL) blocks = *moves->blocks;
    const bk_moves_block known = blocks.of[kind];
    // A cursor may be after the last row too, if the one before it measured some. Then the command
    // runs again.
    while (is_down ? line < last : line > last) {
        if (moves_block_has(&known, line)) {
            line = known.first == 0 ? 0 : known.first - 1U;
            if (is_down) line = known.end < last ? known.end : last;
            continue;
        }
        // It stops there too, and does not read it again.
        if (moves_block_has(&blocks.of[1U - kind], line)) break;
        if (moves_block_has(&blocks.stops[1U - kind], line)) break;
        const bool is_other = bk_moves_first_text(moves, (bk_line){line}) == UINT32_MAX;
        if (is_other != is_blank) {
            blocks.stops[1U - kind] = (bk_moves_block){.first = line, .end = line + 1U};
            break;
        }
        line = is_down ? line + 1U : line - 1U;
        // Looking at a row may measure it, and then there may be fewer of them than before.
        if (is_down && moves->rows != NULL) last = moves_last_line(moves).at;
    }
    BK_ASSERT(is_down ? line >= from : line <= from);
    if (is_down && line > last) BK_SEEN(ROWS_FEWER);
    if (moves->blocks == NULL) return line;
    moves->blocks->stops[1U - kind] = blocks.stops[1U - kind];
    if (line == from) return line;
    bk_moves_block seen = {.first = from, .end = line};
    if (!is_down) seen = (bk_moves_block){.first = line + 1U, .end = from + 1U};
    if (known.first < known.end && seen.first <= known.end && known.first <= seen.end) {
        if (known.first < seen.first) seen.first = known.first;
        if (known.end > seen.end) seen.end = known.end;
    }
    moves->blocks->of[kind] = seen;
    return line;
}

bk_cursor bk_moves_blank_before(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(cursor != NULL);
    uint32_t line = moves_past(moves, cursor->place.line.at, false, true);
    line = moves_past(moves, line, false, false);
    BK_ASSERT(line <= cursor->place.line.at);
    return bk_cursor_moved(cursor, is_selecting, (bk_spot){.line = {line}, .column = 0}, 0);
}

bk_cursor bk_moves_blank_after(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting) {
    BK_ASSERT(cursor != NULL);
    uint32_t line = moves_past(moves, cursor->place.line.at, true, true);
    line = moves_past(moves, line, true, false);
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

// Between the text and the rows ------------------------------------------------------------------

bk_cursor bk_moves_to_rows(const bk_moves *moves, const bk_cursor *cursor) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moves->reader != NULL);
    const bk_rows *rows = moves->rows;
    if (rows == NULL) return *cursor;
    bk_cursor seen = *cursor;
    seen.start_first = rows->of_text(rows->context, cursor->start_first, cursor->first_aside);
    seen.start_last = rows->of_text(rows->context, cursor->start_last, cursor->last_aside);
    seen.place = rows->of_text(rows->context, cursor->place, cursor->aside);
    return seen;
}

int32_t bk_moves_first_leftover(const bk_moves *moves, bk_line line, uint32_t before) {
    BK_ASSERT(bk_moves_is_line(moves, line));
    const bk_spot first = {.line = line, .column = 0};
    if (bk_spot_is_same(moves_stop(moves, first, BK_AFFINITY_NONE), first)) return 0;
    BK_ASSERT(moves->rows != NULL);
    BK_ASSERT(before <= 1);
    return -(int32_t)(bk_moves_blanks(moves, line) + before);
}

// Monaco: `Cursor._validateViewState`, and then `_setState` with only the state of the view.
bk_cursor bk_moves_to_text(const bk_moves *moves, const bk_cursor *cursor) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(moves->reader != NULL);
    const bk_rows *rows = moves->rows;
    if (rows == NULL) return *cursor;
    const bk_moves_vertical first = moves_settle(moves,
        (bk_moves_vertical){.spot = cursor->start_first, .leftover = cursor->start_leftover},
        BK_AFFINITY_NONE);
    const bk_spot last = moves_stop(moves, cursor->start_last, BK_AFFINITY_NONE);
    const bk_moves_vertical place = moves_settle(moves,
        (bk_moves_vertical){.spot = cursor->place, .leftover = cursor->leftover}, BK_AFFINITY_NONE);
    bk_cursor text = {
        .start_leftover = first.leftover,
        .leftover = place.leftover,
        .start_kind = cursor->start_kind,
    };
    text.start_first = rows->to_text(rows->context, first.spot, &text.first_aside);
    text.start_last = rows->to_text(rows->context, last, &text.last_aside);
    text.place = rows->to_text(rows->context, place.spot, &text.aside);
    return text;
}
