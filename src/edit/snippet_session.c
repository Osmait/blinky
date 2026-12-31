#include "edit/snippet_session.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/sort.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/edits.h"
#include "edit/executor.h"
#include "edit/reveals.h"
#include "edit/snippet.h"
#include "edit/snippet_change.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_variables.h"
#include "edit/spots.h"
#include "edit/undo.h"
#include "rules/names.h"
#include "text/anchors.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/history.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A number that is so large does not grow more when a snippet goes inside another.
#define INDEX_MAX (UINT64_MAX / 32U)

bk_snippets bk_snippets_create(
    bk_arena *arena, const bk_snippet_limits *limits, uint32_t cursors_max) {
    bk_snippets self = {.is_open = false};
    BK_ASSERT(cursors_max > 0);
    BK_ASSERT(cursors_max < UINT32_MAX / 4U);
    if (limits->markers_max == 0) return self;
    const uint64_t cursors = cursors_max;
    self.room = bk_snippet_room_create(arena, limits);
    self.stops = bk_arena_take(
        arena, sizeof(bk_snippet_stop) * (uint64_t)limits->markers_max, alignof(bk_snippet_stop));
    self.ones = bk_arena_take(
        arena, sizeof(bk_snippet_one) * 2U * cursors, alignof(bk_snippet_one));
    self.ones_max = 2U * cursors_max;
    self.ranges = bk_arena_take(arena, sizeof(uint64_t) * cursors, alignof(uint64_t));
    self.set = bk_arena_take(arena, sizeof(bk_selection) * cursors, alignof(bk_selection));
    return self;
}

// Places -----------------------------------------------------------------------------------------

bk_snippet_range bk_snippet_stop_range(const bk_document *document, const bk_snippet_stop *stop) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(stop != NULL);
    const uint32_t start = bk_anchor_place(document, stop->first).at;
    const uint32_t end = bk_anchor_place(document, stop->last).at;
    return (bk_snippet_range){.start = start, .end = end < start ? start : end};
}

static uint64_t session_index(const bk_snippets *self, uint32_t stop) {
    BK_ASSERT(stop < self->stops_count);
    BK_ASSERT(self->stops[stop].marker < self->room.markers_count);
    return self->room.markers[self->stops[stop].marker].index;
}

static void session_stop_drop(bk_document *document, const bk_snippet_stop *stop) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(stop != NULL);
    bk_anchor_remove(document, stop->first);
    bk_anchor_remove(document, stop->last);
}

// Both anchors on other sides. What other people write at the ends of a range that grows is not in
// it: who comes back to it writes over all of it. If it is empty, the cursor stays before that.
//
// An empty range that never grows may have its end before its start: both go to the start. There is
// always room for an anchor that was just removed.
static void session_stop_grow(bk_document *document, bk_snippet_stop *stop, bool is_growing) {
    BK_ASSERT(stop->is_growing != is_growing);
    const bk_snippet_range range = bk_snippet_stop_range(document, stop);
    session_stop_drop(document, stop);
    const bool stays = is_growing && range.start == range.end;
    const bk_result first = bk_anchor_add_apart(document, range.start,
        is_growing ? BK_SIDE_BEFORE : BK_SIDE_AFTER, stays ? BK_SIDE_BEFORE : BK_SIDE_AFTER,
        &stop->first);
    const bk_result last = bk_anchor_add_apart(document, range.end,
        is_growing ? BK_SIDE_AFTER : BK_SIDE_BEFORE, BK_SIDE_BEFORE, &stop->last);
    BK_ASSERT(first == BK_OK);
    BK_ASSERT(last == BK_OK);
    stop->is_growing = is_growing;
}

// Where the bytes of a snippet went: the edits that wrote them, which are a part of its text each.
typedef struct session_places {
    const bk_executor *executor;
    const bk_reader *reader;
    const uint8_t *text;
    uint32_t operation;
    uint32_t operations_end;
    uint64_t start; // Of the edit, in the text after.
} session_places;

static void session_places_go(session_places *self) {
    BK_ASSERT(self->operation < self->operations_end);
    BK_ASSERT(self->operations_end <= self->executor->operations_count);
    self->start = bk_spot_byte(self->reader, self->executor->operations[self->operation].new_start);
}

// The places of a snippet only go up.
static uint64_t session_place(session_places *self, uint32_t offset) {
    const bk_operation *operation = &self->executor->operations[self->operation];
    BK_ASSERT(self->text + offset >= operation->text);
    while (self->text + offset > operation->text + operation->text_bytes) {
        self->operation += 1U;
        BK_ASSERT(self->operation < self->operations_end);
        operation = &self->executor->operations[self->operation];
        session_places_go(self);
    }
    return self->start + (uint64_t)(self->text + offset - operation->text);
}

static void session_stop_open(bk_editor *editor, uint32_t snippet, uint32_t marker, uint64_t byte) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->stops_count < self->room.markers_max);
    BK_ASSERT(self->room.markers[marker].kind == BK_MARKER_PLACEHOLDER);
    bk_snippet_stop *stop = &self->stops[self->stops_count];
    *stop = (bk_snippet_stop){
        .marker = marker, .snippet = snippet, .made_by = (uint8_t)self->inside_count};
    const bk_result result = bk_anchor_add(editor->document, byte, BK_SIDE_AFTER, &stop->first);
    BK_ASSERT(result == BK_OK);
    self->room.markers[marker].chain = self->stops_count;
    self->stops_count += 1U;
}

// The markers from `from` up to `to`, which is left out, end here.
static void session_stops_close(bk_editor *editor, uint32_t from, uint32_t to, uint64_t byte) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(from < self->room.markers_count);
    BK_ASSERT(to < self->room.markers_count);
    for (uint32_t at = from; at != to; at = self->room.markers[at].parent) {
        const bk_marker *marker = &self->room.markers[at];
        if (marker->kind != BK_MARKER_PLACEHOLDER) continue;
        const bk_result result = bk_anchor_add(
            editor->document, byte, BK_SIDE_BEFORE, &self->stops[marker->chain].last);
        BK_ASSERT(result == BK_OK);
    }
}

// `_initDecorations`: a stop for each placeholder of a tree, which was written by some operations
// of the executor. They belong to `snippet`.
static void session_follow(
    bk_editor *editor, uint32_t one, uint32_t snippet, uint32_t operation, uint32_t count) {
    bk_snippets *self = &editor->snippets;
    const bk_snippet_room *room = &self->room;
    const uint32_t root = self->ones[one].root;
    if (self->ones[one].places == 0) return;
    BK_ASSERT(count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    session_places places = {.executor = &editor->executor,
        .reader = &reader,
        .text = bk_slice_name(room, self->ones[one].text).text,
        .operation = operation,
        .operations_end = operation + count};
    session_places_go(&places);
    uint32_t bytes = 0;
    uint32_t last = root;
    uint32_t at = bk_marker_next(room, root, root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        session_stops_close(editor, last, room->markers[at].parent, session_place(&places, bytes));
        if (room->markers[at].kind == BK_MARKER_PLACEHOLDER) {
            session_stop_open(editor, snippet, at, session_place(&places, bytes));
        }
        bytes += bk_marker_own_text(room, at).bytes;
        last = at;
    }
    session_stops_close(editor, last, root, session_place(&places, bytes));
    BK_ASSERT(bytes == self->ones[one].text.bytes);
}

// The order of the stops -------------------------------------------------------------------------

static bool session_stop_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_snippets *self = context;
    const bk_snippet_stop *one = &self->stops[a];
    const bk_snippet_stop *other = &self->stops[b];
    BK_ASSERT(a != b);
    BK_ASSERT(one->marker != other->marker);
    if ((one->hidden_by == 0) != (other->hidden_by == 0)) return one->hidden_by != 0;
    if (one->snippet != other->snippet) return one->snippet > other->snippet;
    const int32_t order = bk_placeholder_compare(session_index(self, a), session_index(self, b));
    if (order != 0) return order > 0;
    // Among the hidden ones only their numbers matter.
    return one->hidden_by != 0 ? one->marker > other->marker : one->order > other->order;
}

static void session_stop_swap(void *context, uint32_t a, uint32_t b) {
    bk_snippets *self = context;
    BK_ASSERT(a < self->stops_count);
    BK_ASSERT(b < self->stops_count);
    const bk_snippet_stop kept = self->stops[a];
    self->stops[a] = self->stops[b];
    self->stops[b] = kept;
}

// The stops whose placeholder is in a tree, by snippet, number and place in the tree. The others
// were inside of what the last snippet took the place of: they are hidden too.
static void session_sort(bk_editor *editor) {
    bk_snippets *self = &editor->snippets;
    bk_snippet_room *room = &self->room;
    BK_ASSERT(self->ones_count > 0);
    BK_ASSERT(room->result == BK_OK);
    for (uint32_t at = 0; at < self->stops_count; at += 1U) self->stops[at].is_marked = false;
    uint32_t order = 0;
    for (uint32_t one = 0; one < self->ones_count; one += 1U) {
        const uint32_t root = self->ones[one].root;
        uint32_t at = bk_marker_next(room, root, root);
        for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
            if (room->markers[at].kind != BK_MARKER_PLACEHOLDER) continue;
            bk_snippet_stop *stop = &self->stops[room->markers[at].chain];
            BK_ASSERT(stop->marker == at);
            stop->order = order;
            stop->is_marked = true;
            order += 1U;
        }
    }
    uint32_t count = 0;
    for (uint32_t at = 0; at < self->stops_count; at += 1U) {
        bk_snippet_stop *stop = &self->stops[at];
        if (stop->is_marked) {
            BK_ASSERT(stop->hidden_by == 0);
            count += 1U;
        } else if (stop->hidden_by == 0) {
            BK_ASSERT(self->inside_count > 0);
            stop->hidden_by = (uint8_t)self->inside_count;
            stop->order = BK_MARKER_NONE;
        }
    }
    const bk_sort_by by = {
        .is_after = session_stop_is_after, .swap = session_stop_swap, .context = self};
    bk_sort(&by, self->stops_count);
    for (uint32_t at = count; at < self->stops_count; at += 1U) {
        room->markers[self->stops[at].marker].chain = at;
    }
    uint32_t from = 0;
    for (uint32_t one = 0; one < self->ones_count; one += 1U) {
        uint32_t to = from;
        for (; to < count && self->stops[to].snippet == one; to += 1U) {
            room->markers[self->stops[to].marker].chain = to;
        }
        self->ones[one].places = to - from;
        self->ones[one].stops_from = from;
        self->ones[one].stops_to = to;
        from = to;
    }
    BK_ASSERT(from == count);
}

// The end of the stops with the number of the one at `from`.
static uint32_t session_group_end(const bk_snippets *self, uint32_t from, uint32_t to) {
    BK_ASSERT(from < to);
    BK_ASSERT(to <= self->stops_count);
    const uint64_t index = session_index(self, from);
    uint32_t end = from + 1U;
    while (end < to && session_index(self, end) == index) end += 1U;
    return end;
}

// The first stop of a snippet with a number, or its end.
static uint32_t session_find(const bk_snippets *self, const bk_snippet_one *one, uint64_t index) {
    uint32_t from = one->stops_from;
    uint32_t to = one->stops_to;
    BK_ASSERT(from <= to);
    BK_ASSERT(index > 0);
    while (from < to) {
        const uint32_t middle = from + ((to - from) / 2U);
        if (bk_placeholder_compare(session_index(self, middle), index) < 0) {
            from = middle + 1U;
        } else {
            to = middle;
        }
    }
    const bool is_here = from < one->stops_to && session_index(self, from) == index;
    return is_here ? from : one->stops_to;
}

// Reading ----------------------------------------------------------------------------------------

bool bk_snippet_session_has_places(const bk_snippets *self) {
    BK_ASSERT(self->ones_count > 0);
    BK_ASSERT(self->stops_count <= self->room.markers_max);
    return self->ones[0].places > 0;
}

bool bk_snippet_session_is_first(const bk_snippets *self) {
    BK_ASSERT(self->ones_count > 0);
    const bk_snippet_one *one = &self->ones[0];
    BK_ASSERT(one->active_from >= one->stops_from);
    return one->active_from == one->stops_from;
}

bool bk_snippet_session_is_last(const bk_snippets *self) {
    BK_ASSERT(self->ones_count > 0);
    const bk_snippet_one *one = &self->ones[0];
    BK_ASSERT(one->active_to <= one->stops_to);
    return one->active_to == one->stops_to;
}

uint32_t bk_snippet_session_choice(const bk_snippets *self) {
    BK_ASSERT(self->ones_count > 0);
    const bk_snippet_one *one = &self->ones[0];
    if (one->active_from == one->active_to) return BK_MARKER_NONE;
    BK_ASSERT(one->active_from < self->stops_count);
    return bk_marker_choice(&self->room, self->stops[one->active_from].marker);
}

// `isTrivialSnippet`: no places, or only the final one, after everything.
static bool session_is_trivial(const bk_snippets *self, const bk_snippet_one *one) {
    const bk_snippet_room *room = &self->room;
    if (one->places == 0) return true;
    if (one->places > 1U) return false;
    uint32_t last = one->root;
    BK_ASSERT(room->markers[last].kind == BK_MARKER_ROOT);
    while (room->markers[last].last != BK_MARKER_NONE) {
        last = room->cells[room->markers[last].last].marker;
    }
    BK_ASSERT(last < room->markers_count);
    return room->markers[last].kind == BK_MARKER_PLACEHOLDER && room->markers[last].index == 0;
}

static bool session_has_text(const bk_snippet_room *room, uint32_t marker) {
    BK_ASSERT(marker < room->markers_count);
    uint32_t at = marker;
    while (at != BK_MARKER_NONE) {
        if (bk_marker_own_text(room, at).bytes > 0) return true;
        at = bk_marker_next(room, marker, at);
        BK_ASSERT(at != marker);
    }
    return false;
}

// `_hasPlaceholderBeenCollapsed`: it had a text and now it is empty, or one around it is.
static bool session_is_collapsed(const bk_editor *editor, const bk_snippet_stop *stop) {
    const bk_snippets *self = &editor->snippets;
    const bk_snippet_room *room = &self->room;
    BK_ASSERT(stop->marker < room->markers_count);
    for (uint32_t at = stop->marker; at != BK_MARKER_NONE; at = room->markers[at].parent) {
        if (room->markers[at].kind != BK_MARKER_PLACEHOLDER) continue;
        BK_ASSERT(room->markers[at].chain < self->stops_count);
        const bk_snippet_range range = bk_snippet_stop_range(
            editor->document, &self->stops[room->markers[at].chain]);
        if (range.start == range.end && session_has_text(room, at)) return true;
    }
    return false;
}

// Moving -----------------------------------------------------------------------------------------

typedef enum session_way {
    SESSION_FORWARD,
    SESSION_BACK,
    SESSION_STAY,
} session_way;

// The text of a placeholder as its transform leaves it.
static bk_slice session_value(
    const bk_editor *editor, bk_snippet_room *room, const bk_snippet_stop *stop) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_snippet_range range = bk_snippet_stop_range(editor->document, stop);
    BK_ASSERT(room->markers[stop->marker].transform != BK_MARKER_NONE);
    bk_slice value = {.start = 0};
    if (!bk_snippet_copy(room, &reader, range.start, range.end, &value)) return value;
    const bk_slice none = {.start = 0};
    const uint32_t transform = room->markers[stop->marker].transform;
    const bool is_pair = bk_snippet_is_pair(room, editor->document, transform);
    value = bk_snippet_indented(room, value, none, is_pair);
    value = bk_snippet_transform(room, transform, value);
    BK_ASSERT(room->result != BK_OK || value.start + value.bytes <= room->text_count);
    return value;
}

// The same, with the whitespace of the line of the snippet after each line break.
static bk_slice session_transformed(const bk_editor *editor, bk_snippet_room *room,
    const bk_snippet_one *one, const bk_snippet_stop *stop) {
    const bk_slice value = session_value(editor, room, stop);
    BK_ASSERT(one->stops_from <= one->stops_to);
    const bk_name text = bk_slice_name(room, value);
    const bk_name leading = bk_slice_name(room, one->leading);
    bk_slice made = {.start = room->text_count, .bytes = 0};
    for (uint32_t line = 0; room->result == BK_OK && line <= text.size;) {
        uint32_t end = line;
        while (end < text.size && text.text[end] != '\n' && text.text[end] != '\r') end += 1U;
        const bk_name part = {.text = text.text + line, .size = end - line};
        if (line == 0) {
            (void)bk_snippet_put(room, part);
        } else {
            bk_snippet_put_line(room, &editor->settings, leading, part);
            BK_SEEN(SNIPPET_LINES);
        }
        if (end == text.size) break;
        static const uint8_t newline = '\n';
        (void)bk_snippet_put(room, (bk_name){.text = &newline, .size = 1});
        const bool is_pair = text.text[end] == '\r' && end + 1U < text.size &&
                             text.text[end + 1U] == '\n';
        line = end + (is_pair ? 2U : 1U);
    }
    BK_ASSERT(room->text_count >= made.start);
    made.bytes = room->text_count - made.start;
    return made;
}

// The transforms of the places that are left, in one edit. What does not fit is left out.
static void session_transform(bk_editor *editor, const bk_snippet_one *one, bk_done *done) {
    bk_snippets *self = &editor->snippets;
    bk_snippet_room *room = &self->room;
    BK_ASSERT(one->active_from <= one->active_to);
    BK_ASSERT(room->result == BK_OK);
    if (editor->settings.is_read_only) return;
    const uint32_t text_before = room->text_count;
    const bk_reader reader = bk_document_reader(editor->document);
    uint32_t count = 0;
    for (uint32_t at = one->active_from; at < one->active_to; at += 1U) {
        const bk_snippet_stop *stop = &self->stops[at];
        if (room->markers[stop->marker].transform == BK_MARKER_NONE) continue;
        if (count == 0) {
            bk_executor_start(&editor->executor);
            bk_executor_command(
                &editor->executor, bk_cursor_selection(&editor->cursors.cursors[0]), BK_AFTER_END);
        }
        count += 1U;
        if (room->result != BK_OK) continue; // One is left out, and so are all of them.
        const bk_name text = bk_slice_name(room, session_transformed(editor, room, one, stop));
        if (room->result != BK_OK) continue;
        const bk_snippet_range range = bk_snippet_stop_range(editor->document, stop);
        const bk_selection place = {
            .anchor = bk_spot_at(&reader, range.start), .place = bk_spot_at(&reader, range.end)};
        bk_executor_add_kept(&editor->executor, &reader, place, text.text, text.size);
    }
    if (count == 0) return;
    bk_done applied = {.result = room->result};
    bk_edits_ran ran;
    if (room->result == BK_OK) applied = bk_edits_apply(editor, &ran);
    room->text_count = text_before;
    room->result = BK_OK;
    done->answer.forgotten_records += applied.answer.forgotten_records;
    done->answer.is_almost_full = done->answer.is_almost_full || applied.answer.is_almost_full;
    if (applied.result == BK_OK || applied.result == BK_NOTHING_TO_DO) return;
    // The snippet is in the text and its places move, so the command was done.
    done->transforms_left_out += count;
}

// The active stops grow, and the ones around them, but not the final ones. The others do not.
static void session_grow(bk_editor *editor, const bk_snippet_one *one) {
    bk_snippets *self = &editor->snippets;
    const bk_snippet_room *room = &self->room;
    BK_ASSERT(one->stops_to <= self->stops_count);
    BK_ASSERT(one->active_from < one->active_to);
    for (uint32_t at = one->stops_from; at < one->stops_to; at += 1U) {
        self->stops[at].is_marked = false;
    }
    for (uint32_t stop = one->active_from; stop < one->active_to; stop += 1U) {
        uint32_t at = self->stops[stop].marker;
        for (; at != BK_MARKER_NONE; at = room->markers[at].parent) {
            const bk_marker *marker = &room->markers[at];
            if (marker->kind != BK_MARKER_PLACEHOLDER || marker->index == 0) continue;
            self->stops[marker->chain].is_marked = true;
        }
    }
    for (uint32_t at = one->stops_from; at < one->stops_to; at += 1U) {
        bk_snippet_stop *stop = &self->stops[at];
        if (stop->is_growing != stop->is_marked) {
            session_stop_grow(editor->document, stop, stop->is_marked);
        }
    }
}

// The next number, or the one before. False if there is none.
static bool session_step(const bk_snippets *self, bk_snippet_one *one, session_way way) {
    BK_ASSERT(one->stops_from < one->stops_to);
    BK_ASSERT(one->active_from <= one->active_to);
    if (way == SESSION_FORWARD && one->active_to < one->stops_to) {
        one->active_from = one->active_to;
        one->active_to = session_group_end(self, one->active_from, one->stops_to);
        return true;
    }
    if (way != SESSION_BACK || one->active_from == one->stops_from) return false;
    one->active_to = one->active_from;
    const uint64_t index = session_index(self, one->active_to - 1U);
    while (
        one->active_from > one->stops_from && session_index(self, one->active_from - 1U) == index) {
        one->active_from -= 1U;
    }
    BK_ASSERT(one->active_from < one->active_to);
    return true;
}

// `OneSnippet.move`: its places go to the next cursors.
static void session_move_one(bk_editor *editor, uint32_t index, session_way way, bk_done *done) {
    bk_snippets *self = &editor->snippets;
    bk_snippet_one *one = &self->ones[index];
    BK_ASSERT(index < self->ones_count);
    if (one->stops_from == one->stops_to) return;
    // Each step that does not stay goes on to another number.
    for (uint32_t step = 0;; step += 1U) {
        BK_ASSERT(step <= one->stops_to - one->stops_from);
        session_transform(editor, one, done);
        bool is_skipped = session_step(self, one, way);
        BK_ASSERT(one->active_from < one->active_to);
        for (uint32_t at = one->active_from; is_skipped && at < one->active_to; at += 1U) {
            is_skipped = session_is_collapsed(editor, &self->stops[at]);
        }
        session_grow(editor, one);
        if (!is_skipped) break;
    }
    const bk_reader reader = bk_document_reader(editor->document);
    for (uint32_t at = one->active_from; at < one->active_to; at += 1U) {
        const bk_snippet_range range = bk_snippet_stop_range(editor->document, &self->stops[at]);
        const bk_selection selection = {
            .anchor = bk_spot_at(&reader, range.start), .place = bk_spot_at(&reader, range.end)};
        bk_cursors_next_add(&editor->cursors, bk_cursor_of(selection));
    }
}

static void session_move_all(bk_editor *editor, session_way way, bk_done *done) {
    bk_snippets *self = &editor->snippets;
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(self->ones_count > 0);
    bk_cursors_next_start(cursors);
    for (uint32_t one = 0; one < self->ones_count; one += 1U) {
        session_move_one(editor, one, way, done);
    }
    // The transform of a later snippet may have changed the lines of an earlier one, as in Monaco,
    // which puts its selections where they are valid.
    for (uint32_t index = 0; index < cursors->next_count; index += 1U) {
        const bk_selection selection = bk_cursor_selection(&cursors->next[index]);
        cursors->next[index] = bk_cursor_of(
            (bk_selection){.anchor = bk_editor_spot_valid(editor, selection.anchor),
                .place = bk_editor_spot_valid(editor, selection.place)});
    }
    BK_ASSERT(cursors->next_count <= cursors->count_max);
}

static bool session_has_transform(const bk_snippets *self, uint32_t from, uint32_t to) {
    BK_ASSERT(from <= to);
    BK_ASSERT(to <= self->stops_count);
    for (uint32_t at = from; at < to; at += 1U) {
        if (self->room.markers[self->stops[at].marker].transform != BK_MARKER_NONE) return true;
    }
    return false;
}

void bk_snippet_session_skip(bk_snippets *self) {
    const bk_snippet_one first = self->ones[0];
    BK_ASSERT(self->ones_count > 0);
    BK_ASSERT(first.active_to <= first.stops_to);
    if (session_has_transform(self, first.active_from, first.active_to)) return;
    // The next number with something to do, or the last one.
    uint32_t from = first.active_to;
    while (from < first.stops_to) {
        const uint32_t to = session_group_end(self, from, first.stops_to);
        if (to == first.stops_to || session_has_transform(self, from, to)) break;
        from = to;
    }
    if (from == first.active_to) return;
    for (uint32_t one = 1; one < self->ones_count; one += 1U) {
        // The ones of one snippet are the same. If they are not, they go step by step.
        const bk_snippet_one *own = &self->ones[one];
        const uint32_t to = own->stops_from + (from - first.stops_from);
        if (own->stops_to - own->stops_from != first.stops_to - first.stops_from) return;
        if (own->active_to - own->stops_from != first.active_to - first.stops_from) return;
        if (session_has_transform(self, own->active_from, to)) return;
    }
    for (uint32_t one = 0; one < self->ones_count; one += 1U) {
        bk_snippet_one *own = &self->ones[one];
        own->active_to = own->stops_from + (from - first.stops_from);
        own->active_from = own->active_to;
    }
}

bk_done bk_snippet_session_move(bk_editor *editor, bool is_forward) {
    bk_done done = {.result = BK_OK};
    BK_ASSERT(editor->snippets.ones_count > 0);
    BK_ASSERT(editor->cursors.count > 0);
    editor->snippets.room.patterns = &editor->room;
    editor->snippets.room.change_steps_left = BK_SNIPPET_CHANGE_STEPS_MAX;
    // What a place changes goes on with what this editor wrote, as in Monaco, and never with a step
    // of the app, which may have a tag to undo it alone. When the snippet goes in, it is always of
    // the step of the snippet: the cursors that undo gives back are the ones of before it.
    const bk_group_before group = bk_editor_group_before(editor);
    const bool is_apart = group.is_open && !bk_undo_is_last(&editor->undo, group.content);
    if (is_apart) bk_document_group_close(editor->document);
    session_move_all(editor, is_forward ? SESSION_FORWARD : SESSION_BACK, &done);
    if (is_apart && editor->document->content != group.content) BK_SEEN(TRANSFORM_APART);
    if (is_apart) bk_editor_group_back(editor, &group); // If nothing was written.
    if (editor->cursors.next_count == 0) return done;
    // The first place, before the ones that touch become one.
    const bk_spot first = editor->cursors.next[0].place;
    const bk_done taken = bk_editor_take(editor);
    done.cursors_left_out = taken.cursors_left_out;
    done.reveal = (bk_reveal){
        .what = BK_REVEAL_RANGE, .range = {.anchor = first, .place = first}, .is_centered = true};
    return done;
}

// Writing ----------------------------------------------------------------------------------------

static bool session_is_closing(uint8_t byte) {
    BK_ASSERT(')' == 0x29);
    BK_ASSERT('}' == 0x7D);
    return byte == ')' || byte == ']' || byte == '}' || byte == '>' || byte == '\'' ||
           byte == '"' || byte == '`';
}

// `_findAutoClosingPairs` for one text: from what opens the last pair to what closes it, and from
// there to the end. False if there is none.
static bool session_closes(
    const bk_editor *editor, bk_name text, uint32_t *open_bytes, uint32_t *after) {
    BK_ASSERT(open_bytes != NULL);
    BK_ASSERT(after != NULL);
    uint32_t close = text.size;
    for (uint32_t at = 0; at < text.size; at += 1U) {
        if (text.text[at] == '\n') return false;
        if (session_is_closing(text.text[at])) close = at;
    }
    // A closing one with nothing before is its own pair for Monaco, which no selection fits in.
    if (close == text.size || close == 0) return false;
    bk_name open = {.text = NULL, .size = 0};
    if (!bk_closing_open_of(editor, (bk_name){.text = &text.text[close], .size = 1}, &open)) {
        return false;
    }
    *after = text.size - close - 1U;
    for (uint32_t from = close; from > 0; from -= 1U) {
        bool is_here = open.size <= text.size - (from - 1U);
        for (uint32_t at = 0; is_here && at < open.size; at += 1U) {
            is_here = text.text[from - 1U + at] == open.text[at];
        }
        *open_bytes = close - (from - 1U);
        if (is_here) return true;
    }
    return false;
}

// The pairs that the edits of the executor close, before they run. Zero if one closes none.
static uint32_t session_closing_find(bk_editor *editor) {
    const bk_executor *executor = &editor->executor;
    const uint32_t count = executor->operations_count;
    BK_ASSERT(count > 0);
    if (count > editor->cursors.count_max) return 0;
    uint32_t *opens = editor->cursor_order;
    uint32_t *after = &editor->cursor_order[editor->cursors.count_max];
    for (uint32_t index = 0; index < count; index += 1U) {
        const bk_operation *operation = &executor->operations[index];
        const bk_name text = {.text = operation->text, .size = operation->text_bytes};
        if (!session_closes(editor, text, &opens[index], &after[index])) return 0;
    }
    BK_ASSERT(count <= editor->cursors.count_max);
    return count;
}

static void session_closing_add(bk_editor *editor, uint32_t count) {
    if (count == 0) return;
    const bk_executor *executor = &editor->executor;
    const bk_reader reader = bk_document_reader(editor->document);
    const uint32_t *after = &editor->cursor_order[editor->cursors.count_max];
    BK_ASSERT(count <= executor->operations_count);
    for (uint32_t index = 0; index < count; index += 1U) {
        bk_spot end = executor->operations[index].new_end;
        BK_ASSERT(end.column >= after[index]);
        end.column -= after[index];
        editor->closing_ends[index] = end;
    }
    const uint32_t group = editor->closed.group_next;
    bk_closed_add(editor, &reader, editor->closing_ends, count, editor->cursor_order, 1U);
    // Monaco keeps them after it moved the cursors to a place, which may be out of the pairs.
    const uint32_t kept = editor->closed.count;
    editor->closed.is_last_new = kept > 0 && editor->closed.ones[kept - 1U].group == group;
}

// The new snippets from `first` on have room for their stops, here and in the document.
static bool session_fits(bk_editor *editor, uint32_t first, uint32_t count) {
    const bk_snippets *self = &editor->snippets;
    BK_ASSERT(first + count <= self->ones_max);
    BK_ASSERT(self->stops_count <= self->room.markers_max);
    uint64_t places = 0;
    for (uint32_t one = first; one < first + count; one += 1U) places += self->ones[one].places;
    const bk_anchors *anchors = &editor->document->anchors;
    editor->limit = BK_LIMIT_ANCHORS;
    if (2U * places > anchors->count_max - anchors->count_used) return false;
    editor->limit = BK_LIMIT_SNIPPET_MARKERS;
    return places <= self->room.markers_max - self->stops_count;
}

// Writes what `snippet_insert.c` prepared, with the snippets from the end of the ones there are.
// `closing` is for `session_closing_add`, after the anchors of the places are in: without room for
// the ones of the pairs too, a closing bracket is only typed again.
static bk_done session_write(
    bk_editor *editor, uint32_t count, bool is_joined, bk_edits_ran *ran, uint32_t *closing) {
    bk_done done = {.result = BK_LIMIT_REACHED};
    BK_ASSERT(count > 0);
    BK_ASSERT(editor->executor.operations_count > 0);
    if (!session_fits(editor, editor->snippets.ones_count, count)) return done;
    *closing = session_closing_find(editor);
    if (!is_joined) bk_document_group_close(editor->document);
    done = bk_edits_apply(editor, ran);
    if (done.result == BK_NOTHING_TO_DO) done.result = BK_OK;
    return done;
}

// After the edits, a cursor at the end of each one.
static void session_go_to_ends(bk_editor *editor) {
    const bk_executor *executor = &editor->executor;
    BK_ASSERT(executor->commands_count > 0);
    BK_ASSERT(executor->commands[0].count > 0);
    bk_cursors_next_start(&editor->cursors);
    for (uint32_t index = 0; index < executor->commands[0].count; index += 1U) {
        const bk_spot end = executor->operations[index].new_end;
        bk_cursors_next_add(
            &editor->cursors, bk_cursor_of((bk_selection){.anchor = end, .place = end}));
    }
}

// The cursors that a move left, for the undo of the edits too.
static void session_take(bk_editor *editor, const bk_edits_ran *ran, bk_done *done) {
    BK_ASSERT(editor->snippets.ones_count > 0);
    BK_ASSERT(done->cursors_left_out == 0);
    if (editor->cursors.next_count == 0) return;
    bk_done taken = {.result = BK_OK};
    bk_edits_take(editor, ran, &taken);
    done->cursors_left_out = taken.cursors_left_out;
}

bk_done bk_snippet_session_start(bk_editor *editor, const bk_snippet_insert *insert, bool *is_in) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->ones_count == 0);
    BK_ASSERT(self->stops_count == 0);
    bk_snippet_room_clear(&self->room);
    self->room.patterns = &editor->room;
    const bool is_edits = insert->edits != NULL;
    bk_done done = {.result = is_edits ? bk_snippet_from_edits(editor, insert)
                                       : bk_snippet_from_cursors(editor, insert, false)};
    const uint32_t count = is_edits ? 1U : editor->cursors.count;
    bk_edits_ran ran = {.has_edited = false};
    uint32_t closing = 0;
    if (done.result == BK_OK) {
        done = session_write(editor, count, insert->is_joined_to_last, &ran, &closing);
    }
    *is_in = done.result == BK_OK;
    if (!*is_in) {
        bk_snippet_room_clear(&self->room);
        return done;
    }
    self->ones_count = count;
    for (uint32_t one = 0; one < count; one += 1U) {
        const uint32_t operations = is_edits ? editor->executor.commands[0].count : 1U;
        session_follow(editor, one, one, one, operations);
    }
    session_closing_add(editor, closing);
    session_go_to_ends(editor);
    session_sort(editor);
    for (uint32_t one = 0; one < count; one += 1U) {
        self->ones[one].active_from = self->ones[one].stops_from;
        self->ones[one].active_to = self->ones[one].stops_from;
    }
    if (bk_snippet_session_has_places(self)) session_move_all(editor, SESSION_FORWARD, &done);
    session_take(editor, &ran, &done);
    // `revealRange` of the first selection.
    const bk_selection main = bk_cursor_selection(&editor->cursors.cursors[0]);
    done.reveal = (bk_reveal){.what = BK_REVEAL_RANGE,
        .range = {.anchor = bk_selection_first(&main), .place = bk_selection_last(&main)}};
    return done;
}

// A snippet inside of another --------------------------------------------------------------------

static uint64_t session_scaled(uint64_t index) {
    const uint64_t small = index < INDEX_MAX ? index : INDEX_MAX;
    BK_ASSERT(small <= INDEX_MAX);
    BK_ASSERT(INDEX_MAX < UINT64_MAX / 20U);
    return small * 10U;
}

// The numbers of the snippet that goes inside come after the one that it takes the place of, and
// before the next: `outer + inner / 10` in tenths, with its final one after its last.
static void session_merge_one(bk_snippets *self, uint32_t outer, const bk_snippet_one *inner) {
    bk_snippet_room *room = &self->room;
    BK_ASSERT(room->markers[outer].kind == BK_MARKER_PLACEHOLDER);
    const uint64_t base = room->markers[outer].index;
    uint64_t last = 0;
    uint32_t at = bk_marker_next(room, inner->root, inner->root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, inner->root, at)) {
        const bk_marker *marker = &room->markers[at];
        if (marker->kind == BK_MARKER_PLACEHOLDER && marker->index > last) last = marker->index;
    }
    if (last > INDEX_MAX) last = INDEX_MAX;
    at = bk_marker_next(room, inner->root, inner->root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, inner->root, at)) {
        bk_marker *marker = &room->markers[at];
        if (marker->kind != BK_MARKER_PLACEHOLDER) continue;
        const uint64_t index = marker->index < INDEX_MAX ? marker->index : INDEX_MAX;
        marker->index = base + (index == 0 ? last + 1U : index);
    }
    bk_snippet_stop *stop = &self->stops[room->markers[outer].chain];
    BK_ASSERT(stop->marker == outer);
    stop->hidden_by = (uint8_t)self->inside_count;
    stop->order = bk_marker_replace_all(room, outer, inner->root);
    BK_ASSERT(room->result == BK_OK);
}

// The hidden stops of a snippet from `at` on whose number is not after `index` get the ones that
// come next. The answer is the first one that is left.
static uint32_t session_number_hidden(
    bk_snippets *self, uint32_t snippet, uint32_t at, uint64_t index, uint64_t *number) {
    BK_ASSERT(at <= self->stops_count);
    uint64_t last = 0;
    while (at < self->stops_count && self->stops[at].snippet == snippet) {
        const uint64_t own = session_index(self, at);
        if (own == 0 || bk_placeholder_compare(own, index) > 0) break;
        if (own != last) *number += 1U;
        last = own;
        // The shown ones that follow get the next number, also the hidden ones that are like them.
        self->room.markers[self->stops[at].marker].index = own == index ? *number + 1U : *number;
        at += 1U;
    }
    BK_ASSERT(at <= self->stops_count);
    return at;
}

// `_renormalizePlaceholderIndices`: 1, 2, 3... in the order that they have, and the active ones
// are the ones of the same position in it as before. The hidden ones have their numbers among
// them, so they are right when they are shown again.
static void session_number(bk_snippets *self, uint32_t snippet, uint32_t group) {
    bk_snippet_one *one = &self->ones[snippet];
    BK_ASSERT(one->stops_to <= self->stops_count);
    uint32_t hidden = self->ones[self->ones_count - 1U].stops_to;
    while (hidden < self->stops_count && self->stops[hidden].snippet < snippet) hidden += 1U;
    uint64_t number = 0;
    uint32_t groups = 0;
    uint32_t from = one->stops_from;
    one->active_from = one->stops_from;
    one->active_to = one->stops_from;
    while (from < one->stops_to) {
        const uint32_t to = session_group_end(self, from, one->stops_to);
        if (groups <= group) {
            one->active_from = from;
            one->active_to = to;
        }
        groups += 1U;
        const uint64_t index = session_index(self, from);
        hidden = session_number_hidden(self, snippet, hidden, index, &number);
        number += 1U;
        for (uint32_t at = from; index != 0 && at < to; at += 1U) {
            self->room.markers[self->stops[at].marker].index = number;
        }
        from = to;
    }
    (void)session_number_hidden(self, snippet, hidden, 0, &number);
    BK_ASSERT(one->active_from <= one->active_to);
}

// How many numbers are before the active one.
static uint32_t session_group(const bk_snippets *self, const bk_snippet_one *one) {
    uint32_t group = 0;
    BK_ASSERT(one->active_from >= one->stops_from);
    BK_ASSERT(one->active_from <= one->stops_to);
    for (uint32_t at = one->stops_from; at < one->active_from;) {
        at = session_group_end(self, at, one->stops_to);
        group += 1U;
    }
    return group;
}

// The first of the ones that went inside is no longer apart: what it hid never comes back, and its
// undo ends the session.
static void session_inside_forget(bk_editor *editor) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->inside_count > 0);
    if (self->inside[0].has_record) self->step = self->inside[0];
    self->inside_count -= 1U;
    for (uint32_t at = 0; at < self->inside_count; at += 1U)
        self->inside[at] = self->inside[at + 1U];
    uint32_t count = 0;
    for (uint32_t at = 0; at < self->stops_count; at += 1U) {
        bk_snippet_stop stop = self->stops[at];
        if (stop.hidden_by == 1U) {
            session_stop_drop(editor->document, &stop);
            continue;
        }
        if (stop.hidden_by > 0) stop.hidden_by = (uint8_t)(stop.hidden_by - 1U);
        if (stop.made_by > 0) stop.made_by = (uint8_t)(stop.made_by - 1U);
        self->stops[count] = stop;
        self->room.markers[stop.marker].chain = count;
        count += 1U;
    }
    self->stops_count = count;
    BK_ASSERT(self->inside_count < BK_SNIPPETS_INSIDE_MAX);
}

// The snippets after the ones of the session, one for each active place, go in their place.
static void session_merge_all(bk_editor *editor) {
    bk_snippets *self = &editor->snippets;
    bk_snippet_room *room = &self->room;
    const uint32_t outer = self->ones_count;
    uint32_t inner = outer;
    BK_ASSERT(outer > 0);
    if (self->inside_count == BK_SNIPPETS_INSIDE_MAX) session_inside_forget(editor);
    self->inside_count += 1U;
    // The hidden ones too.
    for (uint32_t at = 0; at < self->stops_count; at += 1U) {
        bk_marker *marker = &room->markers[self->stops[at].marker];
        marker->index = session_scaled(marker->index);
    }
    for (uint32_t one = 0; one < outer; one += 1U) {
        const bk_snippet_one *into = &self->ones[one];
        for (uint32_t at = into->active_from; at < into->active_to; at += 1U) {
            session_follow(editor, inner, one, inner - outer, 1U);
            session_merge_one(self, self->stops[at].marker, &self->ones[inner]);
            inner += 1U;
        }
    }
    BK_ASSERT(inner - outer == editor->executor.commands[0].count);
    // The numbers before the active one stay the same ones, so it keeps its position.
    for (uint32_t one = 0; one < outer; one += 1U) {
        self->ones[one].active_from = session_group(self, &self->ones[one]);
    }
    session_sort(editor);
    for (uint32_t one = 0; one < outer; one += 1U) {
        session_number(self, one, self->ones[one].active_from);
    }
}

// How many places are active, and whether replacing them fits: it may copy the list where one is.
static uint32_t session_active(const bk_snippets *self, bool *fits) {
    uint32_t active = 0;
    uint64_t cells = 0;
    BK_ASSERT(self->ones_count > 0);
    for (uint32_t one = 0; one < self->ones_count; one += 1U) {
        active += self->ones[one].active_to - self->ones[one].active_from;
        for (uint32_t at = self->ones[one].active_from; at < self->ones[one].active_to; at += 1U) {
            const uint32_t parent = self->room.markers[self->stops[at].marker].parent;
            cells += self->room.markers[parent].count;
        }
    }
    BK_ASSERT(active <= self->stops_count);
    *fits = cells <= self->room.cells_max - self->room.cells_count;
    return active;
}

bk_done bk_snippet_session_merge(bk_editor *editor, const bk_snippet_insert *insert, bool *is_in) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->ones_count > 0);
    BK_ASSERT(insert->edits == NULL);
    const uint32_t count = editor->cursors.count;
    const uint32_t first = self->ones_count;
    self->room.patterns = &editor->room;
    self->room.change_steps_left = BK_SNIPPET_CHANGE_STEPS_MAX;
    const uint64_t content = editor->document->content;
    const bk_snippet_mark mark = bk_snippet_room_mark(&self->room);
    bk_done done = {.result = bk_snippet_from_cursors(editor, insert, true)};
    bk_edits_ran ran = {.has_edited = false};
    // They are joined only if each active place has one, as Monaco asks.
    bool fits = true;
    bool is_merged = false;
    if (done.result == BK_OK) {
        is_merged = !session_is_trivial(self, &self->ones[first]) &&
                    session_active(self, &fits) == count;
        if (is_merged && !fits) {
            editor->limit = BK_LIMIT_SNIPPET_MARKERS;
            done.result = BK_LIMIT_REACHED;
        }
    }
    uint32_t closing = 0;
    if (done.result == BK_OK) {
        done = session_write(editor, count, insert->is_joined_to_last, &ran, &closing);
    }
    *is_in = done.result == BK_OK;
    if (!*is_in) {
        bk_snippet_room_back(&self->room, mark);
        return done;
    }
    session_go_to_ends(editor);
    if (is_merged) session_merge_all(editor);
    session_closing_add(editor, closing);
    if (is_merged) {
        if (bk_snippet_session_has_places(self)) session_move_all(editor, SESSION_STAY, &done);
    } else {
        bk_snippet_room_back(&self->room, mark);
    }
    session_take(editor, &ran, &done);
    if (is_merged) {
        self->inside[self->inside_count - 1U] = bk_document_step(
            editor->document, content, BK_RECORD_SNIPPET);
    }
    return done;
}

// The places that the snippets from the number `from` on took are in their trees again, and the
// ones that they made go.
static void session_put_back(bk_editor *editor, uint32_t from) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(from > 0);
    BK_ASSERT(from <= self->inside_count);
    for (uint32_t number = self->inside_count; number >= from; number -= 1U) {
        for (uint32_t at = 0; at < self->stops_count; at += 1U) {
            const bk_snippet_stop *stop = &self->stops[at];
            if (stop->hidden_by != number || stop->order == BK_MARKER_NONE) continue;
            bk_marker_put_back(&self->room, stop->marker, stop->order);
            // The active place is the one that the first of them took.
            if (stop->made_by < from) self->ones[stop->snippet].active_from = stop->marker;
        }
    }
    uint32_t count = 0;
    for (uint32_t at = 0; at < self->stops_count; at += 1U) {
        bk_snippet_stop stop = self->stops[at];
        if (stop.made_by >= from) {
            session_stop_drop(editor->document, &stop);
            continue;
        }
        if (stop.hidden_by >= from) stop.hidden_by = 0;
        self->stops[count] = stop;
        self->room.markers[stop.marker].chain = count;
        count += 1U;
    }
    self->stops_count = count;
    self->inside_count = from - 1U;
}

// The first of the ones that went inside that undo took back, from one on, or zero.
static uint32_t session_taken_back(const bk_editor *editor) {
    const bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->inside_count <= BK_SNIPPETS_INSIDE_MAX);
    for (uint32_t at = 0; at < self->inside_count; at += 1U) {
        // One that wrote nothing has nothing to undo.
        const bk_step *step = &self->inside[at];
        if (step->has_record && bk_document_is_taken_back(editor->document, step)) return at + 1U;
    }
    return 0;
}

bool bk_snippet_session_look_back(bk_editor *editor) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->ones_count > 0);
    const uint32_t from = session_taken_back(editor);
    if (from == 0) return false;
    for (uint32_t one = 0; one < self->ones_count; one += 1U) {
        self->ones[one].active_from = BK_MARKER_NONE;
    }
    session_put_back(editor, from);
    // The sort moves the stops, and their markers know where they are.
    session_sort(editor);
    for (uint32_t index = 0; index < self->ones_count; index += 1U) {
        bk_snippet_one *one = &self->ones[index];
        const uint32_t marker = one->active_from;
        one->active_from = one->stops_from;
        one->active_to = one->stops_from;
        if (marker == BK_MARKER_NONE) continue;
        const uint64_t number = self->room.markers[marker].index;
        one->active_from = session_find(self, one, number);
        one->active_to = session_group_end(self, one->active_from, one->stops_to);
        session_grow(editor, one);
    }
    return true;
}

void bk_snippet_session_end(bk_editor *editor) {
    bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->stops_count == 0 || self->ones_count > 0);
    if (self->ones_count == 0) return;
    for (uint32_t at = 0; at < self->stops_count; at += 1U) {
        session_stop_drop(editor->document, &self->stops[at]);
    }
    self->stops_count = 0;
    self->ones_count = 0;
    self->inside_count = 0;
    bk_snippet_room_clear(&self->room);
    BK_ASSERT(self->room.result == BK_OK);
}

// Where the selections are -----------------------------------------------------------------------

// A range as one number, so that they compare by their starts and then by their ends.
static uint64_t session_key(bk_snippet_range range) {
    BK_ASSERT(range.start <= range.end);
    const uint64_t key = ((uint64_t)range.start << 32U) | range.end;
    BK_ASSERT(key >> 32U == range.start);
    return key;
}

static bool session_key_is_after(const void *context, uint32_t a, uint32_t b) {
    const uint64_t *ranges = context;
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(a != b);
    return ranges[a] > ranges[b];
}

static void session_key_swap(void *context, uint32_t a, uint32_t b) {
    uint64_t *ranges = context;
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(a != b);
    const uint64_t kept = ranges[a];
    ranges[a] = ranges[b];
    ranges[b] = kept;
}

static bool session_key_contains(uint64_t key, bk_snippet_range range) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT((uint32_t)(key >> 32U) <= (uint32_t)key);
    return (uint32_t)(key >> 32U) <= range.start && range.end <= (uint32_t)key;
}

// A selection, by the order of its place in the text.
static bk_snippet_range session_selection(
    const bk_editor *editor, const bk_reader *reader, uint32_t position) {
    BK_ASSERT(position < editor->cursors.count);
    const bk_selection selection = bk_cursor_selection(
        &editor->cursors.cursors[editor->cursors.order[position]]);
    const uint64_t start = bk_spot_byte(reader, bk_selection_first(&selection));
    const uint64_t end = bk_spot_byte(reader, bk_selection_last(&selection));
    BK_ASSERT(end <= UINT32_MAX);
    return (bk_snippet_range){.start = (uint32_t)start, .end = (uint32_t)end};
}

// Whether the places of a number, in all the snippets, have one selection each.
static bool session_matches(bk_editor *editor, const bk_reader *reader, uint64_t index) {
    bk_snippets *self = &editor->snippets;
    uint32_t count = 0;
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    for (uint32_t number = 0; number < self->ones_count; number += 1U) {
        const bk_snippet_one *one = &self->ones[number];
        const uint32_t from = session_find(self, one, index);
        if (from == one->stops_to) return false;
        const uint32_t to = session_group_end(self, from, one->stops_to);
        if (to - from > editor->cursors.count - count) return false;
        for (uint32_t at = from; at < to; at += 1U) {
            self->ranges[count] = session_key(
                bk_snippet_stop_range(editor->document, &self->stops[at]));
            count += 1U;
        }
    }
    if (count != editor->cursors.count) return false;
    const bk_sort_by by = {
        .is_after = session_key_is_after, .swap = session_key_swap, .context = self->ranges};
    bk_sort(&by, count);
    for (uint32_t at = 0; at < count; at += 1U) {
        if (!session_key_contains(self->ranges[at], session_selection(editor, reader, at))) {
            return false;
        }
    }
    return true;
}

bool bk_snippet_session_is_within(bk_editor *editor) {
    const bk_snippets *self = &editor->snippets;
    BK_ASSERT(self->ones_count > 0);
    if (!bk_snippet_session_has_places(self)) return false;
    if (editor->cursors.count < self->ones_count) return false;
    const bk_reader reader = bk_document_reader(editor->document);
    bk_cursors_order(&editor->cursors);
    const bk_snippet_one *one = &self->ones[0];
    // The number whose first place, in the first snippet, has a selection.
    for (uint32_t from = one->stops_from; from < one->stops_to;) {
        const uint32_t to = session_group_end(self, from, one->stops_to);
        const uint64_t index = session_index(self, from);
        if (index == 0) break; // The final one does not count, and it is the last.
        uint64_t first = UINT64_MAX;
        for (uint32_t at = from; at < to; at += 1U) {
            const uint64_t key = session_key(
                bk_snippet_stop_range(editor->document, &self->stops[at]));
            if (key < first) first = key;
        }
        bool has_one = false;
        for (uint32_t at = 0; !has_one && at < editor->cursors.count; at += 1U) {
            has_one = session_key_contains(first, session_selection(editor, &reader, at));
        }
        if (has_one && session_matches(editor, &reader, index)) return true;
        from = to;
    }
    BK_ASSERT(editor->cursors.count > 0);
    return false;
}
