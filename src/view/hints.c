#include "view/hints.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/utf8.h"
#include "text/marks.h"
#include "view/line_rows.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Before each text, to find its hint when the texts move to one side.
typedef struct hint_header {
    uint32_t index; // `NOBODY` if the hint was removed.
    uint32_t bytes; // With what is left until the next header.
} hint_header;

#define NOBODY UINT32_MAX
#define HEADER_BYTES ((uint32_t)sizeof(hint_header))

static uint32_t hint_room(uint32_t text_bytes) {
    BK_ASSERT(text_bytes <= BK_HINT_BYTES_MAX);
    // The next header starts where a number may.
    const uint32_t padded = (text_bytes + HEADER_BYTES - 1U) / HEADER_BYTES * HEADER_BYTES;
    BK_ASSERT(padded >= text_bytes);
    return HEADER_BYTES + padded;
}

static hint_header header_read(const bk_hints *hints, uint32_t at) {
    BK_ASSERT(at % HEADER_BYTES == 0);
    BK_ASSERT(at + HEADER_BYTES <= hints->text_end);
    hint_header header;
    bk_memory_copy(&header, &hints->text[at], HEADER_BYTES);
    return header;
}

static void header_write(bk_hints *hints, uint32_t at, hint_header header) {
    BK_ASSERT(at % HEADER_BYTES == 0);
    BK_ASSERT(at + HEADER_BYTES <= hints->text_max);
    bk_memory_copy(&hints->text[at], &header, HEADER_BYTES);
}

bk_hints bk_hints_create(bk_arena *arena, uint32_t hints_max, uint32_t text_max) {
    BK_ASSERT(hints_max <= BK_MARKS_MAX);
    BK_ASSERT(text_max <= UINT32_MAX / 2U);
    BK_ASSERT(text_max > 0);
    const uint32_t text_bytes = (text_max + HEADER_BYTES - 1U) / HEADER_BYTES * HEADER_BYTES;
    return (bk_hints){
        .marks = bk_marks_create(arena, hints_max),
        .entries = bk_arena_take(
            arena, (uint64_t)hints_max * sizeof(bk_hint_entry), alignof(bk_hint_entry)),
        .line = bk_arena_take(
            arena, (uint64_t)hints_max * sizeof(bk_hint_place), alignof(bk_hint_place)),
        .text = bk_arena_take(arena, text_bytes, alignof(hint_header)),
        .text_max = text_bytes,
    };
}

// The texts go one after the other again. It costs as much as all of them, and it leaves room for
// what was removed since the last time.
static void hints_compact(bk_hints *hints) {
    uint32_t from = 0;
    uint32_t to = 0;
    while (from < hints->text_end) {
        const hint_header header = header_read(hints, from);
        const uint32_t room = HEADER_BYTES + header.bytes;
        BK_ASSERT(to <= from);
        if (header.index != NOBODY) {
            BK_ASSERT(hints->entries[header.index].at == from + HEADER_BYTES);
            if (to < from) bk_memory_move(&hints->text[to], &hints->text[from], room);
            hints->entries[header.index].at = to + HEADER_BYTES;
            to += room;
        }
        from += room;
    }
    BK_ASSERT(to == hints->text_used);
    hints->text_end = to;
}

static bool hint_is_valid(const bk_hint_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(options->stops <= BK_HINT_STOPS_NONE);
    if (options->text_bytes == 0) return options->width > 0;
    for (uint32_t at = 0; at < options->text_bytes; at += 1) {
        if (options->text[at] == '\n' || options->text[at] == '\r') return false;
    }
    return bk_utf8_is_valid(options->text, options->text_bytes);
}

bk_result bk_hints_add(bk_hints *hints, const bk_hint_options *options, bk_mark *added) {
    BK_ASSERT(added != NULL);
    BK_ASSERT(hints->text_used <= hints->text_end);
    if (options->text_bytes > BK_HINT_BYTES_MAX) return BK_LIMIT_REACHED;
    if (!hint_is_valid(options)) return BK_INVALID;
    const uint32_t room = hint_room(options->text_bytes);
    if (room > hints->text_max - hints->text_used) return BK_LIMIT_REACHED;
    const bk_result result = bk_marks_add(&hints->marks, &options->mark, added);
    if (result != BK_OK) return result;
    if (room > hints->text_max - hints->text_end) hints_compact(hints);

    const uint32_t at = hints->text_end;
    header_write(hints, at, (hint_header){.index = added->index, .bytes = room - HEADER_BYTES});
    if (options->text_bytes > 0) {
        bk_memory_copy(&hints->text[at + HEADER_BYTES], options->text, options->text_bytes);
    }
    hints->text_end += room;
    hints->text_used += room;
    hints->turns += 1;
    hints->entries[added->index] = (bk_hint_entry){
        .at = at + HEADER_BYTES,
        .bytes = options->text_bytes,
        .width = options->width,
        .stops = (uint16_t)options->stops,
        .is_after = options->is_after,
        .turn = hints->turns,
    };
    return BK_OK;
}

void bk_hints_remove(bk_hints *hints, bk_mark hint) {
    BK_ASSERT(bk_marks_is_used(&hints->marks, hint));
    const uint32_t at = hints->entries[hint.index].at - HEADER_BYTES;
    hint_header header = header_read(hints, at);
    BK_ASSERT(header.index == hint.index);
    header.index = NOBODY;
    header_write(hints, at, header);
    BK_ASSERT(hints->text_used >= HEADER_BYTES + header.bytes);
    hints->text_used -= HEADER_BYTES + header.bytes;
    bk_marks_remove(&hints->marks, hint);
}

void bk_hints_clear(bk_hints *hints) {
    BK_ASSERT(hints->text_used <= hints->text_end);
    BK_ASSERT(hints->text_end <= hints->text_max);
    bk_marks_clear(&hints->marks);
    hints->text_end = 0;
    hints->text_used = 0;
}

// By place, then the ones before a mark, and then the one that came first.
static bool hint_goes_after(const void *context, uint32_t a, uint32_t b) {
    const bk_hints *hints = context;
    const bk_hint_place *left = &hints->line[a];
    const bk_hint_place *right = &hints->line[b];
    if (left->at != right->at) return left->at > right->at;
    BK_ASSERT(left->index != right->index);
    const bk_hint_entry *left_entry = &hints->entries[left->index];
    const bk_hint_entry *right_entry = &hints->entries[right->index];
    if (left_entry->is_after != right_entry->is_after) return left_entry->is_after;
    BK_ASSERT(left_entry->turn != right_entry->turn);
    return left_entry->turn > right_entry->turn;
}

static void hint_swap(void *context, uint32_t a, uint32_t b) {
    bk_hints *hints = context;
    BK_ASSERT(a < hints->marks.count);
    BK_ASSERT(b < hints->marks.count);
    const bk_hint_place place = hints->line[a];
    hints->line[a] = hints->line[b];
    hints->line[b] = place;
}

uint32_t bk_hints_find(bk_hints *hints, bk_mark_range range, const bk_hint_place **found) {
    BK_ASSERT(found != NULL);
    uint32_t count = 0;
    bool is_sorted = true;
    bk_marks_walk walk = bk_marks_search(&hints->marks, range);
    bk_mark_found mark;
    while (bk_marks_next(&hints->marks, &walk, &mark)) {
        const uint32_t index = mark.mark.index;
        const uint32_t at = hints->entries[index].is_after ? mark.range.end : mark.range.start;
        if (at < range.start || at > range.end) continue;
        BK_ASSERT(count < hints->marks.count_max);
        hints->line[count] = (bk_hint_place){.at = at, .index = index};
        if (count > 0) is_sorted = is_sorted && !hint_goes_after(hints, count - 1U, count);
        count += 1;
    }
    if (!is_sorted) {
        const bk_sort_by by = {.is_after = hint_goes_after, .swap = hint_swap, .context = hints};
        bk_sort(&by, count);
    }
    *found = hints->line;
    return count;
}

const bk_hint_entry *bk_hints_entry(const bk_hints *hints, uint32_t index) {
    BK_ASSERT(index < hints->marks.count_top);
    BK_ASSERT(hints->marks.nodes[index].age % 2U == 1U);
    return &hints->entries[index];
}

const uint8_t *bk_hints_text(const bk_hints *hints, uint32_t index) {
    const bk_hint_entry *entry = bk_hints_entry(hints, index);
    BK_ASSERT(entry->at >= HEADER_BYTES);
    BK_ASSERT(entry->at + entry->bytes <= hints->text_end);
    return &hints->text[entry->at];
}

uint32_t bk_hints_look(const bk_hints *hints, uint32_t index) {
    BK_ASSERT(index < hints->marks.count_top);
    BK_ASSERT(hints->marks.nodes[index].age % 2U == 1);
    return hints->marks.nodes[index].value;
}
