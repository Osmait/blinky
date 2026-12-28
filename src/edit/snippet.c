#include "edit/snippet.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "rules/names.h"
#include "rules/pattern_parse.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Where a marker that did not fit goes. Nobody reads it, because the room already has a reason.
#define MARKER_LOST 0U

// A set with `\p{L}` takes about 690 ranges, so eleven of them fit.
static const bk_pattern_limits regex_limits = {
    .nodes_max = 1024, .ops_max = 2048, .sets_max = 128, .ranges_max = 8192, .drafts_max = 2048};

bk_snippet_room bk_snippet_room_create(bk_arena *arena, const bk_snippet_limits *limits) {
    BK_ASSERT(limits->markers_max > 1);
    BK_ASSERT(limits->markers_max < BK_MARKER_NONE / 2U);
    BK_ASSERT(limits->text_bytes_max > 0);
    const uint64_t markers = limits->markers_max;
    bk_snippet_room room = {.markers_max = limits->markers_max,
        .cells_max = 2U * limits->markers_max,
        .text_max = limits->text_bytes_max};
    room.markers = bk_arena_take(arena, sizeof(bk_marker) * markers, alignof(bk_marker));
    room.cells = bk_arena_take(arena, sizeof(bk_cell) * 2U * markers, alignof(bk_cell));
    room.text = bk_arena_take(arena, limits->text_bytes_max, 1);
    room.defaults = bk_arena_take(
        arena, sizeof(bk_snippet_default) * BK_SNIPPET_DEFAULTS_MAX, alignof(bk_snippet_default));
    room.shop = bk_pattern_workshop_create(arena, &regex_limits);
    if (!bk_arena_is_measuring(arena)) bk_snippet_room_clear(&room);
    return room;
}

void bk_snippet_room_clear(bk_snippet_room *room) {
    BK_ASSERT(room->markers != NULL);
    BK_ASSERT(room->markers_max > MARKER_LOST);
    room->markers[MARKER_LOST] = (bk_marker){.parent = BK_MARKER_NONE,
        .cell = BK_MARKER_NONE,
        .first = BK_MARKER_NONE,
        .last = BK_MARKER_NONE,
        .transform = BK_MARKER_NONE,
        .chain = BK_MARKER_NONE};
    room->markers_count = MARKER_LOST + 1U;
    room->cells_count = 0;
    room->text_count = 0;
    room->defaults_count = 0;
    room->steps_left = 0;
    room->change_steps_left = BK_SNIPPET_CHANGE_STEPS_MAX;
    room->result = BK_OK;
}

bk_snippet_mark bk_snippet_room_mark(const bk_snippet_room *room) {
    BK_ASSERT(room->markers_count > MARKER_LOST);
    BK_ASSERT(room->result == BK_OK);
    return (bk_snippet_mark){
        .markers = room->markers_count, .cells = room->cells_count, .text = room->text_count};
}

void bk_snippet_room_back(bk_snippet_room *room, bk_snippet_mark mark) {
    BK_ASSERT(mark.markers <= room->markers_count);
    BK_ASSERT(mark.cells <= room->cells_count);
    BK_ASSERT(mark.text <= room->text_count);
    room->markers_count = mark.markers;
    room->cells_count = mark.cells;
    room->text_count = mark.text;
    room->result = BK_OK;
}

void bk_snippet_fail(bk_snippet_room *room, bk_result reason) {
    BK_ASSERT(reason != BK_OK);
    BK_ASSERT(room->markers != NULL);
    if (room->result != BK_OK) return;
    room->result = reason;
    room->limit = BK_LIMIT_FIXED;
}

void bk_snippet_full(bk_snippet_room *room, bk_limit limit) {
    BK_ASSERT(limit > BK_LIMIT_FIXED);
    BK_ASSERT(room->markers != NULL);
    if (room->result != BK_OK) return;
    room->result = BK_LIMIT_REACHED;
    room->limit = limit;
}

// Text -------------------------------------------------------------------------------------------

uint8_t *bk_snippet_reserve(bk_snippet_room *room, uint32_t bytes) {
    BK_ASSERT(room->text_count <= room->text_max);
    BK_ASSERT(room->text != NULL);
    if (bytes > room->text_max - room->text_count) bk_snippet_full(room, BK_LIMIT_SNIPPET_TEXT);
    if (room->result != BK_OK) return NULL;
    uint8_t *to = room->text + room->text_count;
    room->text_count += bytes;
    return to;
}

bk_slice bk_snippet_put(bk_snippet_room *room, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    const uint32_t start = room->text_count;
    uint8_t *to = bk_snippet_reserve(room, text.size);
    if (to == NULL) return (bk_slice){.start = 0, .bytes = 0};
    bk_memory_copy(to, text.text, text.size);
    BK_ASSERT(room->text_count - start == text.size);
    return (bk_slice){.start = start, .bytes = text.size};
}

bk_name bk_slice_name(const bk_snippet_room *room, bk_slice slice) {
    BK_ASSERT(slice.start <= room->text_count);
    BK_ASSERT(slice.bytes <= room->text_count - slice.start);
    return (bk_name){.text = room->text + slice.start, .size = slice.bytes};
}

void bk_slice_join(bk_snippet_room *room, bk_slice *slice, bk_slice more) {
    BK_ASSERT(slice->start + slice->bytes <= room->text_count);
    BK_ASSERT(more.start + more.bytes <= room->text_count);
    if (more.bytes == 0) return;
    if (slice->bytes == 0) {
        *slice = more;
        return;
    }
    if (slice->start + slice->bytes != more.start) {
        // The first one goes to the end if it is not there, and then the other one goes after it.
        if (slice->start + slice->bytes != room->text_count) {
            *slice = bk_snippet_put(room, bk_slice_name(room, *slice));
        }
        (void)bk_snippet_put(room, bk_slice_name(room, more));
        if (room->result != BK_OK) return;
    }
    slice->bytes += more.bytes;
}

// Lists ------------------------------------------------------------------------------------------

static uint32_t cell_add(bk_snippet_room *room, uint32_t marker) {
    BK_ASSERT(marker < room->markers_count);
    BK_ASSERT(room->cells_count <= room->cells_max);
    if (room->cells_count == room->cells_max) bk_snippet_full(room, BK_LIMIT_SNIPPET_MARKERS);
    if (room->result != BK_OK) return BK_MARKER_NONE;
    room->cells[room->cells_count] = (bk_cell){.marker = marker, .next = BK_MARKER_NONE};
    room->cells_count += 1U;
    return room->cells_count - 1U;
}

// Puts a cell, which has a marker already, at the end of a list.
static void list_link(bk_snippet_room *room, uint32_t parent, uint32_t cell) {
    BK_ASSERT(parent < room->markers_count);
    BK_ASSERT(cell < room->cells_count);
    bk_marker *into = &room->markers[parent];
    room->cells[cell].next = BK_MARKER_NONE;
    if (into->last == BK_MARKER_NONE) {
        into->first = cell;
    } else {
        room->cells[into->last].next = cell;
    }
    into->last = cell;
    into->count += 1U;
    bk_marker *child = &room->markers[room->cells[cell].marker];
    child->parent = parent;
    child->cell = cell;
}

static void list_add(bk_snippet_room *room, uint32_t parent, uint32_t child) {
    BK_ASSERT(parent != child || room->result != BK_OK);
    const uint32_t cell = cell_add(room, child);
    if (cell == BK_MARKER_NONE) return;
    BK_ASSERT(room->result == BK_OK);
    list_link(room, parent, cell);
}

// A list that others take as it was: the marker gets a copy to change, and only once.
static void list_split(bk_snippet_room *room, uint32_t parent) {
    bk_marker *self = &room->markers[parent];
    BK_ASSERT(self->count > 0);
    if (!self->is_default || self->is_split) return;
    uint32_t from = self->first;
    self->is_split = true;
    self->first = BK_MARKER_NONE;
    self->last = BK_MARKER_NONE;
    self->count = 0;
    while (from != BK_MARKER_NONE) {
        const bk_cell old = room->cells[from];
        list_add(room, parent, old.marker);
        from = old.next;
    }
    BK_ASSERT(self->count > 0 || room->result != BK_OK);
}

// Markers ----------------------------------------------------------------------------------------

uint32_t bk_marker_add(bk_snippet_room *room, bk_marker_kind kind) {
    BK_ASSERT(kind <= BK_MARKER_FORMAT);
    BK_ASSERT(room->markers_count > MARKER_LOST);
    if (room->markers_count == room->markers_max) bk_snippet_full(room, BK_LIMIT_SNIPPET_MARKERS);
    if (room->result != BK_OK) return MARKER_LOST;
    room->markers[room->markers_count] = (bk_marker){.parent = BK_MARKER_NONE,
        .cell = BK_MARKER_NONE,
        .first = BK_MARKER_NONE,
        .last = BK_MARKER_NONE,
        .transform = BK_MARKER_NONE,
        .chain = BK_MARKER_NONE,
        .kind = (uint8_t)kind};
    room->markers_count += 1U;
    return room->markers_count - 1U;
}

// The last child, if it is a text. A text that comes after is joined to it.
static bk_marker *last_text(const bk_snippet_room *room, uint32_t parent) {
    BK_ASSERT(parent < room->markers_count);
    const uint32_t last = room->markers[parent].last;
    if (last == BK_MARKER_NONE) return NULL;
    BK_ASSERT(last < room->cells_count);
    bk_marker *marker = &room->markers[room->cells[last].marker];
    return marker->kind == BK_MARKER_TEXT ? marker : NULL;
}

void bk_marker_append(bk_snippet_room *room, uint32_t parent, uint32_t child) {
    BK_ASSERT(child < room->markers_count);
    BK_ASSERT(room->markers[parent].kind != BK_MARKER_TEXT);
    if (room->result != BK_OK) return;
    const bk_marker *self = &room->markers[child];
    bk_marker *before = self->kind == BK_MARKER_TEXT ? last_text(room, parent) : NULL;
    if (before != NULL) {
        bk_slice_join(room, &before->text, self->text);
    } else {
        list_add(room, parent, child);
    }
}

void bk_marker_append_text(bk_snippet_room *room, uint32_t parent, bk_slice text) {
    BK_ASSERT(parent < room->markers_count);
    BK_ASSERT(room->markers[parent].kind != BK_MARKER_TEXT);
    if (room->result != BK_OK) return;
    bk_marker *before = last_text(room, parent);
    if (before != NULL) {
        bk_slice_join(room, &before->text, text);
        return;
    }
    const uint32_t child = bk_marker_add(room, BK_MARKER_TEXT);
    if (room->result != BK_OK) return;
    room->markers[child].text = text;
    list_add(room, parent, child);
}

void bk_marker_option_add(bk_snippet_room *room, uint32_t choice, bk_slice text) {
    BK_ASSERT(choice < room->markers_count);
    BK_ASSERT(text.bytes > 0 || room->result != BK_OK);
    const uint32_t option = bk_marker_add(room, BK_MARKER_TEXT);
    if (room->result != BK_OK) return;
    room->markers[option].text = text;
    BK_ASSERT(
        room->markers[choice].count == 0 || room->markers[choice].last + 1U == room->cells_count);
    list_add(room, choice, option);
}

bk_slice bk_marker_option(const bk_snippet_room *room, uint32_t choice, uint32_t index) {
    const bk_marker *self = &room->markers[choice];
    BK_ASSERT(self->kind == BK_MARKER_CHOICE);
    BK_ASSERT(index < self->count);
    const uint32_t cell = self->first + index;
    BK_ASSERT(cell <= self->last);
    const bk_marker *option = &room->markers[room->cells[cell].marker];
    BK_ASSERT(option->parent == choice);
    BK_ASSERT(option->cell == cell);
    return option->text;
}

void bk_marker_append_all(bk_snippet_room *room, uint32_t parent, uint32_t from) {
    BK_ASSERT(parent != from);
    BK_ASSERT(!room->markers[from].is_default);
    uint32_t cell = room->markers[from].first;
    while (cell != BK_MARKER_NONE && room->result == BK_OK) {
        const bk_cell moved = room->cells[cell];
        const bk_marker *child = &room->markers[moved.marker];
        bk_marker *before = child->kind == BK_MARKER_TEXT ? last_text(room, parent) : NULL;
        if (before != NULL) {
            bk_slice_join(room, &before->text, child->text);
        } else {
            list_link(room, parent, cell);
        }
        cell = moved.next;
    }
    room->markers[from].first = BK_MARKER_NONE;
    room->markers[from].last = BK_MARKER_NONE;
    room->markers[from].count = 0;
}

// `Transform.clone` keeps two flags. A transform never changes, so one that has no others is
// shared.
static uint32_t transform_clone(bk_snippet_room *room, uint32_t source) {
    if (source == BK_MARKER_NONE) return BK_MARKER_NONE;
    BK_ASSERT(room->markers[source].kind == BK_MARKER_TRANSFORM);
    const uint8_t flags = room->markers[source].shape &
                          (uint8_t)(BK_REGEX_GLOBAL | BK_REGEX_IGNORES_CASE);
    if (flags == room->markers[source].shape) return source;
    const uint32_t copy = bk_marker_add(room, BK_MARKER_TRANSFORM);
    if (room->result != BK_OK) return BK_MARKER_NONE;
    room->markers[copy] = room->markers[source];
    room->markers[copy].shape = flags;
    BK_ASSERT(copy != source);
    return copy;
}

// A copy of one marker without what is inside.
static uint32_t marker_copy(bk_snippet_room *room, uint32_t source) {
    BK_ASSERT(source < room->markers_count);
    BK_ASSERT(room->markers[source].kind != BK_MARKER_ROOT);
    const bk_marker from = room->markers[source];
    const uint32_t transform = transform_clone(room, from.transform);
    const uint32_t copy = bk_marker_add(room, (bk_marker_kind)from.kind);
    if (room->result != BK_OK) return MARKER_LOST;
    room->markers[copy].index = from.index;
    room->markers[copy].text = from.text;
    room->markers[copy].transform = transform;
    return copy;
}

uint32_t bk_marker_clone(bk_snippet_room *room, uint32_t source) {
    BK_ASSERT(source < room->markers_count);
    const uint32_t made = marker_copy(room, source);
    uint32_t from = source;
    uint32_t to = made;
    // Both trees at the same time: down, to the side, and up when there is nothing more.
    while (room->result == BK_OK) {
        uint32_t into = to;
        uint32_t cell = room->markers[from].first;
        while (cell == BK_MARKER_NONE && from != source) {
            cell = room->cells[room->markers[from].cell].next;
            from = room->markers[from].parent;
            to = room->markers[to].parent;
            into = to;
        }
        if (cell == BK_MARKER_NONE) break;
        from = room->cells[cell].marker;
        to = marker_copy(room, from);
        list_add(room, into, to);
    }
    BK_ASSERT(room->result != BK_OK || room->markers[made].count == room->markers[source].count);
    return room->result == BK_OK ? made : MARKER_LOST;
}

void bk_marker_replace(bk_snippet_room *room, uint32_t old, uint32_t with) {
    if (room->result != BK_OK) return;
    const uint32_t parent = room->markers[old].parent;
    BK_ASSERT(parent != BK_MARKER_NONE);
    BK_ASSERT(old != with);
    list_split(room, parent);
    if (room->result != BK_OK) return;
    const uint32_t cell = room->markers[old].cell;
    BK_ASSERT(room->cells[cell].marker == old);
    room->cells[cell].marker = with;
    room->markers[with].cell = cell;
    room->markers[with].parent = parent;
}

uint32_t bk_marker_replace_all(bk_snippet_room *room, uint32_t old, uint32_t from) {
    if (room->result != BK_OK) return BK_MARKER_NONE;
    const uint32_t parent = room->markers[old].parent;
    BK_ASSERT(parent != BK_MARKER_NONE);
    BK_ASSERT(room->markers[from].count > 0);
    list_split(room, parent);
    if (room->result != BK_OK) return BK_MARKER_NONE;
    bk_marker *source = &room->markers[from];
    bk_marker *into = &room->markers[parent];
    // The first one takes the cell of the old one, and the others come after it.
    const uint32_t cell = room->markers[old].cell;
    const uint32_t after = room->cells[cell].next;
    const uint32_t tail = source->count == 1U ? cell : source->last;
    room->cells[cell] = room->cells[source->first];
    room->markers[room->cells[cell].marker].cell = cell;
    room->cells[tail].next = after;
    if (into->last == cell) into->last = tail;
    into->count += source->count - 1U;
    for (uint32_t at = cell; at != after; at = room->cells[at].next) {
        room->markers[room->cells[at].marker].parent = parent;
    }
    source->first = BK_MARKER_NONE;
    source->last = BK_MARKER_NONE;
    source->count = 0;
    return tail;
}

void bk_marker_put_back(bk_snippet_room *room, uint32_t old, uint32_t last) {
    BK_ASSERT(old < room->markers_count);
    BK_ASSERT(last < room->cells_count);
    const uint32_t cell = room->markers[old].cell;
    bk_marker *into = &room->markers[room->markers[old].parent];
    for (uint32_t at = cell; at != last; at = room->cells[at].next) {
        BK_ASSERT(at != BK_MARKER_NONE);
        into->count -= 1U;
    }
    if (into->last == last) into->last = cell;
    room->cells[cell] = (bk_cell){.marker = old, .next = room->cells[last].next};
    BK_ASSERT(into->count > 0);
}

void bk_marker_text_set(bk_snippet_room *room, uint32_t marker, bk_slice text) {
    BK_ASSERT(marker < room->markers_count);
    BK_ASSERT(room->markers[marker].kind == BK_MARKER_VARIABLE);
    const uint32_t child = bk_marker_add(room, BK_MARKER_TEXT);
    if (room->result != BK_OK) return;
    room->markers[child].text = text;
    room->markers[marker].first = BK_MARKER_NONE;
    room->markers[marker].last = BK_MARKER_NONE;
    room->markers[marker].count = 0;
    list_add(room, marker, child);
}

// Reading a tree ---------------------------------------------------------------------------------

uint32_t bk_marker_next(const bk_snippet_room *room, uint32_t root, uint32_t at) {
    BK_ASSERT(root < room->markers_count);
    BK_ASSERT(at < room->markers_count);
    const bk_marker *self = &room->markers[at];
    if (self->kind != BK_MARKER_CHOICE && self->first != BK_MARKER_NONE) {
        return room->cells[self->first].marker;
    }
    while (at != root) {
        const uint32_t next = room->cells[room->markers[at].cell].next;
        if (next != BK_MARKER_NONE) return room->cells[next].marker;
        at = room->markers[at].parent;
    }
    return BK_MARKER_NONE;
}

bk_slice bk_marker_own_text(const bk_snippet_room *room, uint32_t marker) {
    BK_ASSERT(marker < room->markers_count);
    const bk_marker *self = &room->markers[marker];
    if (self->kind == BK_MARKER_TEXT) return self->text;
    if (self->kind != BK_MARKER_CHOICE) return (bk_slice){.start = 0, .bytes = 0};
    BK_ASSERT(self->count > 0);
    return room->markers[room->cells[self->first].marker].text;
}

uint32_t bk_snippet_write(const bk_snippet_room *room, uint32_t marker, uint8_t *to) {
    BK_ASSERT(marker < room->markers_count);
    BK_ASSERT(room->result == BK_OK);
    uint32_t bytes = 0;
    for (uint32_t at = marker; at != BK_MARKER_NONE; at = bk_marker_next(room, marker, at)) {
        const bk_name text = bk_slice_name(room, bk_marker_own_text(room, at));
        if (text.size > UINT32_MAX - bytes) {
            BK_ASSERT(to == NULL); // Nobody has that room.
            return UINT32_MAX;
        }
        if (to != NULL) bk_memory_copy(to + bytes, text.text, text.size);
        bytes += text.size;
    }
    return bytes;
}

uint32_t bk_marker_choice(const bk_snippet_room *room, uint32_t placeholder) {
    BK_ASSERT(placeholder < room->markers_count);
    const bk_marker *self = &room->markers[placeholder];
    BK_ASSERT(self->kind == BK_MARKER_PLACEHOLDER);
    if (self->count != 1U) return BK_MARKER_NONE;
    const uint32_t child = room->cells[self->first].marker;
    return room->markers[child].kind == BK_MARKER_CHOICE ? child : BK_MARKER_NONE;
}

int32_t bk_placeholder_compare(uint64_t one, uint64_t other) {
    BK_ASSERT(one < UINT64_MAX);
    BK_ASSERT(other < UINT64_MAX);
    if (one == other) return 0;
    if (one == 0) return 1;
    if (other == 0) return -1;
    return one < other ? -1 : 1;
}
