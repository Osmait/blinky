#include "edit/snippet_insert.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/moves.h"
#include "edit/snippet.h"
#include "edit/snippet_change.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_variables.h"
#include "edit/spots.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/source.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What an insertion reads.
typedef struct insertion {
    bk_editor *editor;
    bk_snippet_room *room;
    const bk_snippet_insert *insert;
    const bk_moves *moves;
    bk_slice before; // What the primary cursor writes over, before it and after it.
    bk_slice after;
    uint32_t first_text; // Of the line of the primary cursor.
} insertion;

// Text from outside, with the line breaks of the inside.
static bk_slice insert_clean(bk_snippet_room *room, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    bk_source source = bk_source_open(text.text, text.size);
    const uint64_t bytes = bk_source_count(&source);
    bk_slice made = {.start = room->text_count, .bytes = 0};
    if (bytes > UINT32_MAX) bk_snippet_fail(room, BK_LIMIT_REACHED);
    if (bytes == 0 || room->result != BK_OK) return made;
    uint8_t *to = bk_snippet_reserve(room, (uint32_t)bytes);
    if (to == NULL) return made;
    while (made.bytes < bytes) {
        const uint32_t wrote = bk_source_write(
            &source, &to[made.bytes], (uint32_t)bytes - made.bytes);
        BK_ASSERT(wrote > 0);
        made.bytes += wrote;
    }
    return made;
}

// Whitespace -------------------------------------------------------------------------------------

static uint32_t insert_blanks(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    uint32_t count = 0;
    while (count < text.size && (text.text[count] == ' ' || text.text[count] == '\t')) count += 1U;
    BK_ASSERT(count <= text.size);
    return count;
}

// The columns after some whitespace that starts at `width`. A tab goes to the next stop of
// `indentSize`, as Monaco counts here.
static uint32_t insert_width(
    const bk_editor_settings *settings, bk_name text, uint32_t count, uint32_t width) {
    BK_ASSERT(settings->indent_size > 0);
    BK_ASSERT(count <= text.size);
    for (uint32_t at = 0; at < count; at += 1U) {
        const uint32_t step = settings->indent_size - (width % settings->indent_size);
        width += text.text[at] == '\t' ? step : 1U;
    }
    return width;
}

void bk_snippet_put_line(
    bk_snippet_room *room, const bk_editor_settings *settings, bk_name leading, bk_name line) {
    BK_ASSERT(insert_blanks(leading) == leading.size);
    BK_ASSERT(line.text != NULL || line.size == 0);
    const uint32_t blanks = insert_blanks(line);
    const uint32_t width = insert_width(
        settings, line, blanks, insert_width(settings, leading, leading.size, 0));
    const uint32_t bytes = bk_indent_text(settings, width, NULL);
    if (bytes > 0) {
        uint8_t *to = bk_snippet_reserve(room, bytes);
        if (to == NULL) return;
        (void)bk_indent_text(settings, width, to);
    }
    if (line.size == blanks) return;
    (void)bk_snippet_put(room, (bk_name){.text = &line.text[blanks], .size = line.size - blanks});
}

// Where a text of a snippet starts.
typedef enum insert_start {
    INSERT_FIRST, // At the start of the snippet: its whitespace is written as the settings want.
    INSERT_AFTER_BREAK, // It also gets the whitespace of the line where the snippet goes.
    INSERT_INSIDE,      // It stays as it is, up to its first line break.
} insert_start;

// The lines of a text with their whitespace, or the same one if nothing changed.
static bk_slice insert_lines(
    const insertion *self, bk_slice leading, bk_slice text, insert_start start) {
    bk_snippet_room *room = self->room;
    const bk_editor_settings *settings = &self->editor->settings;
    const bk_name from = bk_slice_name(room, text);
    BK_ASSERT(start <= INSERT_INSIDE);
    const bk_name none = {.text = NULL, .size = 0};
    bk_slice made = {.start = room->text_count, .bytes = 0};
    uint32_t line = 0;
    while (line <= from.size && room->result == BK_OK) {
        uint32_t end = line;
        while (end < from.size && from.text[end] != '\n') end += 1U;
        const bk_name one = {.text = from.text + line, .size = end - line};
        if (line == 0 && start == INSERT_INSIDE) {
            (void)bk_snippet_put(room, one);
        } else {
            const bool is_first = line == 0 && start == INSERT_FIRST;
            bk_snippet_put_line(
                room, settings, is_first ? none : bk_slice_name(room, leading), one);
        }
        if (end == from.size) break;
        static const uint8_t newline = '\n';
        (void)bk_snippet_put(room, (bk_name){.text = &newline, .size = 1});
        line = end + 1U;
    }
    made.bytes = room->text_count - made.start;
    const bk_name after = bk_slice_name(room, made);
    const bool is_whole = room->result == BK_OK;
    bool is_same = !is_whole || after.size == from.size;
    for (uint32_t at = 0; is_whole && is_same && at < from.size; at += 1U) {
        is_same = after.text[at] == from.text[at];
    }
    if (is_same) {
        room->text_count = made.start;
        made = text;
    }
    return made;
}

// What was written before says where the next text starts.
static insert_start insert_start_after(const bk_snippet_room *room, bk_slice written) {
    BK_ASSERT(room->text != NULL);
    BK_ASSERT(written.start + written.bytes <= room->text_count);
    if (written.bytes == 0) return INSERT_FIRST;
    const uint8_t last = room->text[written.start + written.bytes - 1U];
    return last == '\n' ? INSERT_AFTER_BREAK : INSERT_INSIDE;
}

// `adjustWhitespace` of the texts after a front. With `is_top`, only of the ones that an edit just
// added: Monaco only looks at the ones that are not inside of anything.
static void insert_adjust(const insertion *self, uint32_t root, bk_slice leading, bool is_top,
    uint32_t from_child, const bk_snippet_front *front) {
    bk_snippet_room *room = self->room;
    BK_ASSERT(room->markers[root].kind == BK_MARKER_ROOT || room->result != BK_OK);
    BK_ASSERT(is_top || from_child == 0);
    BK_ASSERT(front->children <= from_child);
    uint32_t children = front->children;
    insert_start start = insert_start_after(room, front->written);
    uint32_t at = bk_snippet_front_next(front, room, root);
    for (; at != BK_MARKER_NONE && room->result == BK_OK; at = bk_marker_next(room, root, at)) {
        bk_marker *marker = &room->markers[at];
        const bool is_child = marker->parent == root;
        if (is_child) children += 1U;
        const bool is_new = !is_top || (is_child && children > from_child);
        if (marker->kind == BK_MARKER_TEXT && is_new) {
            marker->text = insert_lines(self, leading, marker->text, start);
        }
        const bk_slice own = bk_marker_own_text(room, at);
        if (own.bytes > 0) start = insert_start_after(room, own);
    }
}

// `getLeadingWhitespace` of a line, up to a place.
static bk_slice insert_leading(const insertion *self, bk_spot place) {
    const uint32_t text = bk_moves_first_text(self->moves, place.line);
    const uint32_t bytes = text < place.column ? text : place.column;
    const uint64_t start = bk_spot_byte(
        self->moves->reader, (bk_spot){.line = place.line, .column = 0});
    BK_ASSERT(bytes <= place.column);
    bk_slice leading = {.start = 0};
    (void)bk_snippet_copy(self->room, self->moves->reader, start, start + bytes, &leading);
    // What does not fit stops the whole snippet later.
    BK_ASSERT(leading.bytes == bytes || self->room->result != BK_OK);
    return leading;
}

// Variables --------------------------------------------------------------------------------------

// The variables after a front that were added since `from`, with the line breaks of the inside.
static void insert_variables(const insertion *self, uint32_t root, uint32_t from,
    const bk_snippet_place *place, const bk_snippet_front *front) {
    bk_snippet_room *room = self->room;
    BK_ASSERT(place->values != NULL);
    bk_slice before = front->text; // The last one.
    bool has_before = front->has_text;
    uint32_t at = bk_snippet_front_next(front, room, root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        if (room->result != BK_OK || self->editor->ask.has_need) return;
        if (room->markers[at].kind == BK_MARKER_TEXT) {
            before = room->markers[at].text;
            has_before = true;
        }
        if (at < from || room->markers[at].kind != BK_MARKER_VARIABLE) continue;
        bk_snippet_variable(room, place, at, has_before ? &before : NULL);
        if (room->result != BK_OK || room->markers[at].count != 1U) continue;
        bk_marker *value = &room->markers[room->cells[room->markers[at].first].marker];
        if (value->kind != BK_MARKER_TEXT) continue;
        const bk_name text = bk_slice_name(room, value->text);
        const bk_source source = bk_source_open(text.text, text.size);
        if (bk_source_count(&source) != text.size) value->text = insert_clean(room, text);
        BK_ASSERT(value->kind == BK_MARKER_TEXT);
    }
}

// Counts the placeholders, and answers BK_UNSUPPORTED now if one has a transform that the engine
// does not run, and not when the user leaves it.
static uint32_t insert_places(bk_snippet_room *room, uint32_t root) {
    uint32_t places = 0;
    BK_ASSERT(root < room->markers_count);
    uint32_t at = bk_marker_next(room, root, root);
    for (; at != BK_MARKER_NONE && room->result == BK_OK; at = bk_marker_next(room, root, at)) {
        if (room->markers[at].kind != BK_MARKER_PLACEHOLDER) continue;
        places += 1U;
        if (room->markers[at].transform == BK_MARKER_NONE) continue;
        const uint32_t text = room->text_count;
        (void)bk_snippet_transform(room, room->markers[at].transform, (bk_slice){.start = 0});
        BK_ASSERT(room->text_count >= text);
        room->text_count = text;
    }
    return places;
}

static bk_slice insert_write(bk_snippet_room *room, uint32_t root) {
    bk_slice text = {.start = room->text_count, .bytes = 0};
    if (room->result != BK_OK) return text;
    const uint32_t bytes = bk_snippet_write(room, root, NULL);
    if (bytes == 0) return text;
    uint8_t *to = bk_snippet_reserve(room, bytes);
    if (to == NULL) return text;
    text.bytes = bk_snippet_write(room, root, to);
    BK_ASSERT(text.bytes == bytes);
    BK_ASSERT(text.start + text.bytes == room->text_count);
    return text;
}

static bk_result insert_result(const insertion *self) {
    BK_ASSERT(self->room != NULL);
    BK_ASSERT(self->editor != NULL);
    if (self->editor->ask.has_need) return BK_NEEDS_TOKENS;
    if (self->room->result != BK_OK) return self->room->result;
    return self->editor->executor.is_over ? BK_LIMIT_REACHED : BK_OK;
}

// From cursors -----------------------------------------------------------------------------------

// So many units of UTF-16 before a place of its line, or after it. A letter of two goes whole.
static bk_spot insert_units(const bk_moves *moves, bk_spot place, uint32_t units, bool is_after) {
    const uint32_t far = units < BK_MOVES_FAR ? units : BK_MOVES_FAR;
    const uint32_t here = bk_moves_units(moves, place);
    BK_ASSERT(here < BK_MOVES_FAR);
    const uint32_t less = here > far ? here - far : 0;
    const uint32_t goal = is_after ? here + far : less;
    bk_spot to = {.line = place.line, .column = bk_moves_column_of_units(moves, place.line, goal)};
    const bool is_inside = is_after && to.column < bk_moves_line_bytes(moves, place.line) &&
                           bk_moves_units(moves, to) < goal;
    if (is_inside) to.column = bk_moves_column_of_units(moves, place.line, goal + 1U);
    BK_ASSERT(is_after ? to.column >= place.column : to.column <= place.column);
    return to;
}

static bk_slice insert_text_between(const insertion *self, bk_spot from, bk_spot to) {
    const bk_reader *reader = self->moves->reader;
    bk_slice text = {.start = 0};
    BK_ASSERT(bk_spot_compare(from, to) <= 0);
    (void)bk_snippet_copy(
        self->room, reader, bk_spot_byte(reader, from), bk_spot_byte(reader, to), &text);
    BK_ASSERT(self->room->result != BK_OK || text.start + text.bytes == self->room->text_count);
    return text;
}

// Whether the text between two places is the one that the primary cursor writes over.
static bool insert_is_same(const insertion *self, bk_spot from, bk_spot to, bk_slice primary) {
    bk_snippet_room *room = self->room;
    const uint32_t text_before = room->text_count;
    const bk_slice slice = insert_text_between(self, from, to);
    if (room->result != BK_OK) return false;
    const bk_name text = bk_slice_name(room, slice);
    const bk_name other = bk_slice_name(room, primary);
    bool is_same = text.size == other.size;
    for (uint32_t at = 0; is_same && at < text.size; at += 1U) {
        is_same = text.text[at] == other.text[at];
    }
    BK_ASSERT(room->text_count >= text_before);
    room->text_count = text_before;
    return is_same;
}

// What a cursor writes over: its selection, and what the app asked for around its place if it is
// the same text as around the primary one.
static bk_selection insert_range(const insertion *self, bk_selection selection) {
    const bk_snippet_insert *insert = self->insert;
    BK_ASSERT(insert->edits == NULL);
    bk_selection range = {
        .anchor = bk_selection_first(&selection), .place = bk_selection_last(&selection)};
    const bk_spot place = selection.place;
    if (insert->units_before > 0) {
        const bk_spot from = insert_units(self->moves, place, insert->units_before, false);
        if (insert_is_same(self, from, place, self->before)) range.anchor = from;
    }
    if (insert->units_after > 0) {
        const bk_spot to = insert_units(self->moves, place, insert->units_after, true);
        if (insert_is_same(self, place, to, self->after)) range.place = to;
    }
    BK_ASSERT(bk_spot_compare(range.anchor, range.place) <= 0);
    return range;
}

static void insert_cursor(
    const insertion *self, bk_name source, uint32_t index, bk_snippet_final final) {
    bk_snippet_room *room = self->room;
    bk_editor *editor = self->editor;
    BK_ASSERT(index < editor->cursors.count);
    const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
    const bk_selection range = insert_range(self, selection);
    const uint32_t root = bk_snippet_parse(room, source, final);
    if (room->result != BK_OK) return;
    const bk_slice leading = insert_leading(self, range.anchor);
    const uint32_t first_text = bk_moves_first_text(self->moves, selection.place.line);
    const bool is_adjusted = !self->insert->is_keeping_blanks ||
                             (index > 0 && first_text != self->first_text);
    const bk_snippet_front front = bk_snippet_front_open();
    if (is_adjusted) insert_adjust(self, root, leading, false, 0, &front);
    const bk_snippet_place place = {.editor = editor,
        .values = self->insert->values,
        .selection = selection,
        .index = index,
        .count = editor->cursors.count};
    insert_variables(self, root, 0, &place, &front);
    BK_ASSERT(editor->snippets.ones_count + index < editor->snippets.ones_max);
    editor->snippets.ones[editor->snippets.ones_count + index] = (bk_snippet_one){.root = root,
        .places = insert_places(room, root),
        .text = insert_write(room, root),
        .leading = leading};
}

// The edits, as one command of the first cursor. The other cursors only say where they were.
static void insert_commands(const insertion *self) {
    const bk_cursors *cursors = &self->editor->cursors;
    bk_executor *executor = &self->editor->executor;
    const bk_snippets *snippets = &self->editor->snippets;
    BK_ASSERT(executor->commands_count == 0);
    bk_executor_command(executor, bk_cursor_selection(&cursors->cursors[0]), BK_AFTER_END);
    for (uint32_t index = 0; index < cursors->count; index += 1U) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        const bk_name text = bk_slice_name(
            self->room, snippets->ones[snippets->ones_count + index].text);
        bk_executor_add_kept(
            executor, self->moves->reader, insert_range(self, selection), text.text, text.size);
    }
    BK_ASSERT(executor->commands_count == 1U);
    BK_ASSERT(executor->is_over || executor->operations_count == cursors->count);
}

bk_result bk_snippet_from_cursors(
    bk_editor *editor, const bk_snippet_insert *insert, bool is_final_enforced) {
    bk_snippets *snippets = &editor->snippets;
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(insert->edits == NULL);
    BK_ASSERT(snippets->room.result == BK_OK);
    bk_executor_start(&editor->executor);
    if (cursors->count > snippets->ones_max - snippets->ones_count) return BK_LIMIT_REACHED;
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bk_spot primary = bk_cursor_selection(&cursors->cursors[0]).place;
    insertion self = {.editor = editor,
        .room = &snippets->room,
        .insert = insert,
        .moves = &moves,
        .first_text = bk_moves_first_text(&moves, primary.line)};
    self.before = insert_text_between(
        &self, insert_units(&moves, primary, insert->units_before, false), primary);
    self.after = insert_text_between(
        &self, primary, insert_units(&moves, primary, insert->units_after, true));
    const bk_name source = bk_slice_name(self.room, insert_clean(self.room, insert->text));
    const bk_snippet_final final = {.is_inserted = true, .is_enforced = is_final_enforced};
    bk_cursors_order(cursors);
    insert->values->clip = (bk_snippet_clip){.is_counted = false};
    bk_result result = insert_result(&self);
    for (uint32_t at = 0; result == BK_OK && at < cursors->count; at += 1U) {
        insert_cursor(&self, source, cursors->order[at], final);
        result = insert_result(&self);
    }
    if (result != BK_OK) return result;
    insert_commands(&self);
    return insert_result(&self);
}

// The insertion of one snippet at the first cursor, up to its text in the room.
static uint32_t preview_tree(insertion *self, bk_selection *range) {
    const bk_snippet_insert *insert = self->insert;
    const bk_selection selection = bk_cursor_selection(&self->editor->cursors.cursors[0]);
    const bk_spot place = selection.place;
    BK_ASSERT(insert->edits == NULL);
    self->before = insert_text_between(
        self, insert_units(self->moves, place, insert->units_before, false), place);
    self->after = insert_text_between(
        self, place, insert_units(self->moves, place, insert->units_after, true));
    *range = insert_range(self, selection);
    const bk_name source = bk_slice_name(self->room, insert_clean(self->room, insert->text));
    if (self->room->result != BK_OK) return 0;
    const uint32_t root = bk_snippet_parse(
        self->room, source, (bk_snippet_final){.is_inserted = true});
    if (self->room->result != BK_OK || insert->is_keeping_blanks) return root;
    const bk_snippet_front front = bk_snippet_front_open();
    insert_adjust(self, root, insert_leading(self, range->anchor), false, 0, &front);
    BK_ASSERT(self->editor->cursors.count > 0);
    return root;
}

bk_result bk_snippet_preview(bk_editor *editor, const bk_snippet_insert *insert,
    bk_selection *range, uint8_t *text, uint32_t text_bytes_max, uint32_t *bytes) {
    bk_snippet_room *room = &editor->snippets.room;
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    BK_ASSERT(text != NULL || text_bytes_max == 0);
    BK_ASSERT(room->result == BK_OK);
    const bk_snippet_mark mark = bk_snippet_room_mark(room);
    insertion self = {.editor = editor, .room = room, .insert = insert, .moves = &moves};
    const uint32_t root = preview_tree(&self, range);
    bk_result result = room->result;
    *bytes = 0;
    if (result == BK_OK) {
        *bytes = bk_snippet_write(room, root, NULL);
        const bool fits = *bytes <= text_bytes_max;
        if (fits && *bytes > 0) (void)bk_snippet_write(room, root, text);
        result = fits ? BK_OK : BK_LIMIT_REACHED;
    }
    bk_snippet_room_back(room, mark);
    BK_ASSERT(room->result == BK_OK);
    return result;
}

// From edits -------------------------------------------------------------------------------------

// The room of the executor for its own order is free until it runs, so the order of the edits goes
// there, and where the text of each one ends in the tree: after so many children of the root, and
// inside of the last one if it is a text, because what comes later may be joined to it.
typedef struct insert_edits {
    const bk_snippet_edit *edits;
    bk_executor *executor; // `order`, `before`, `after` and `positions`: the bytes kept between.
} insert_edits;

static bool insert_edit_is_after(const void *context, uint32_t a, uint32_t b) {
    const insert_edits *self = context;
    const uint32_t one = self->executor->order[a];
    const uint32_t other = self->executor->order[b];
    BK_ASSERT(a != b);
    BK_ASSERT(one != other);
    const bk_selection *first = &self->edits[one].range;
    const bk_selection *second = &self->edits[other].range;
    const int32_t starts = bk_spot_compare(bk_selection_first(first), bk_selection_first(second));
    if (starts != 0) return starts > 0;
    const int32_t ends = bk_spot_compare(bk_selection_last(first), bk_selection_last(second));
    return ends != 0 ? ends > 0 : one > other;
}

static void insert_edit_swap(void *context, uint32_t a, uint32_t b) {
    insert_edits *self = context;
    BK_ASSERT(a < self->executor->operations_max);
    BK_ASSERT(b < self->executor->operations_max);
    const uint32_t kept = self->executor->order[a];
    self->executor->order[a] = self->executor->order[b];
    self->executor->order[b] = kept;
}

// The text between two edits, so that what comes after knows its line. Only from its last line
// break: the rest is not needed, and may be the whole file.
static uint32_t insert_gap(const insertion *self, uint32_t root, bk_spot from, bk_spot to) {
    const bk_reader *reader = self->moves->reader;
    BK_ASSERT(bk_spot_compare(from, to) <= 0);
    uint64_t start = bk_spot_byte(reader, from);
    const uint64_t end = bk_spot_byte(reader, to);
    if (from.line.at < to.line.at) {
        start = bk_spot_byte(reader, (bk_spot){.line = to.line, .column = 0}) - 1U;
    }
    bk_slice text = {.start = 0};
    if (!bk_snippet_copy(self->room, reader, start, end, &text)) return 0;
    BK_ASSERT(text.bytes == end - start);
    bk_marker_append_text(self->room, root, text);
    return text.bytes;
}

// `front` is of the edits before this one.
static void insert_edit(
    const insertion *self, uint32_t root, uint32_t at, bk_snippet_front *front) {
    bk_snippet_room *room = self->room;
    bk_executor *executor = &self->editor->executor;
    const uint32_t index = executor->order[at];
    BK_ASSERT(index < self->insert->edits_count);
    const bk_snippet_edit *edit = &self->insert->edits[index];
    const uint32_t from = room->markers_count;
    const bk_name source = bk_slice_name(room, insert_clean(room, edit->text));
    bk_snippet_front_advance(front, room, root);
    const uint32_t children = bk_snippet_parse_after(room, root, source, front);
    if (room->result != BK_OK) return;
    const bk_selection range = {
        .anchor = bk_selection_first(&edit->range), .place = bk_selection_last(&edit->range)};
    const bool is_kept = edit->blanks == BK_BLANKS_USUAL ? self->insert->is_keeping_blanks
                                                         : edit->blanks == BK_BLANKS_KEPT;
    if (!is_kept) {
        insert_adjust(self, root, insert_leading(self, range.anchor), true, children, front);
    }
    const bk_snippet_place place = {.editor = self->editor,
        .values = self->insert->values,
        .selection = range,
        .index = index,
        .count = self->insert->edits_count};
    insert_variables(self, root, from, &place, front);
    const bk_marker *tree = &room->markers[root];
    executor->before[at] = tree->count;
    executor->after[at] = UINT32_MAX;
    if (tree->count == 0) return;
    const bk_marker *last = &room->markers[room->cells[tree->last].marker];
    if (last->kind == BK_MARKER_TEXT) executor->after[at] = last->text.bytes;
    BK_ASSERT(executor->before[at] > 0);
}

// The text of each edit is a part of the one of the tree, now that all of it is there.
static void insert_edits_add(const insertion *self, const bk_snippet_one *one) {
    const bk_snippet_room *room = self->room;
    bk_executor *executor = &self->editor->executor;
    const bk_name text = bk_slice_name(room, one->text);
    BK_ASSERT(executor->commands_count == 1U);
    uint32_t children = 0;   // The ones that ended before the place.
    uint32_t bytes = 0;      // Until there.
    uint32_t last_bytes = 0; // Of the last one of them.
    uint32_t cell = room->markers[one->root].first;
    uint32_t start = 0;
    for (uint32_t at = 0; at < self->insert->edits_count; at += 1U) {
        while (children < executor->before[at]) {
            BK_ASSERT(cell != BK_MARKER_NONE);
            last_bytes = bk_snippet_write(room, room->cells[cell].marker, NULL);
            bytes += last_bytes;
            children += 1U;
            cell = room->cells[cell].next;
        }
        uint32_t end = bytes;
        if (executor->after[at] != UINT32_MAX) end = bytes - last_bytes + executor->after[at];
        BK_ASSERT(end >= start);
        const bk_selection range = self->insert->edits[executor->order[at]].range;
        bk_executor_add_kept(executor, self->moves->reader, range, text.text + start, end - start);
        start = at + 1U < self->insert->edits_count ? end + executor->positions[at + 1U] : end;
    }
    BK_ASSERT(start <= text.size);
}

bk_result bk_snippet_from_edits(bk_editor *editor, const bk_snippet_insert *insert) {
    bk_snippets *snippets = &editor->snippets;
    bk_executor *executor = &editor->executor;
    BK_ASSERT(insert->edits_count > 0);
    BK_ASSERT(snippets->ones_count == 0);
    if (insert->edits_count > executor->operations_max) return BK_LIMIT_REACHED;
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const insertion self = {
        .editor = editor, .room = &snippets->room, .insert = insert, .moves = &moves};
    for (uint32_t at = 0; at < insert->edits_count; at += 1U) executor->order[at] = at;
    insert_edits edits = {.edits = insert->edits, .executor = executor};
    const bk_sort_by by = {
        .is_after = insert_edit_is_after, .swap = insert_edit_swap, .context = &edits};
    bk_sort(&by, insert->edits_count);
    insert->values->clip = (bk_snippet_clip){.is_counted = false};
    bk_executor_start(executor);
    bk_executor_command(executor, bk_cursor_selection(&editor->cursors.cursors[0]), BK_AFTER_END);
    const uint32_t root = bk_marker_add(self.room, BK_MARKER_ROOT);
    bk_snippet_front front = bk_snippet_front_open();
    bk_spot last = {.line = {0}, .column = 0};
    for (uint32_t at = 0; at < insert->edits_count; at += 1U) {
        const bk_selection *range = &insert->edits[executor->order[at]].range;
        const bk_spot first = bk_selection_first(range);
        if (at > 0 && bk_spot_compare(last, first) > 0) return BK_INVALID;
        executor->positions[at] = at == 0 ? 0 : insert_gap(&self, root, last, first);
        last = bk_selection_last(range);
        insert_edit(&self, root, at, &front);
        if (insert_result(&self) != BK_OK) return insert_result(&self);
    }
    bk_snippet_finish(self.room, root, (bk_snippet_final){.is_inserted = true});
    snippets->ones[0] = (bk_snippet_one){.root = root,
        .places = insert_places(self.room, root),
        .text = insert_write(self.room, root)};
    if (self.room->result == BK_OK) insert_edits_add(&self, &snippets->ones[0]);
    return insert_result(&self);
}
