#include "language/grow.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/word_at.h"
#include "language/bracket_pairs.h"
#include "language/grow_ranges.h"
#include "rules/language.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_grow bk_grow_create(bk_arena *arena, uint32_t cursors_max) {
    BK_ASSERT(cursors_max > 0);
    BK_ASSERT(arena != NULL);
    const uint64_t selections = sizeof(bk_selection) * (uint64_t)cursors_max;
    return (bk_grow){
        .origins = bk_arena_take(arena, selections, alignof(bk_selection)),
        .wanted = bk_arena_take(arena, selections, alignof(bk_selection)),
        .shown = bk_arena_take(arena, selections, alignof(bk_selection)),
        .steps = bk_arena_take(arena, sizeof(uint32_t) * (uint64_t)cursors_max, alignof(uint32_t)),
        .room = bk_arena_take(
            arena, sizeof(bk_grow_range) * (uint64_t)BK_GROW_ROOM, alignof(bk_grow_range)),
        .count_max = cursors_max,
    };
}

static uint32_t grow_byte(const bk_reader *reader, bk_spot spot) {
    const bk_line_bytes line = bk_reader_line(reader, spot.line);
    BK_ASSERT(spot.column <= line.end - line.start);
    BK_ASSERT(line.start <= line.end);
    return line.start + spot.column;
}

static bk_spot grow_spot(const bk_reader *reader, uint32_t byte) {
    BK_ASSERT(bk_reader_is_place(reader, byte));
    const bk_line line = {bk_reader_place(reader, (bk_byte){byte}).of[BK_SUM_BREAKS]};
    const uint32_t start = bk_reader_line(reader, line).start;
    BK_ASSERT(start <= byte);
    return (bk_spot){.line = line, .column = byte - start};
}

static bool selection_is_same(const bk_selection *a, const bk_selection *b) {
    return bk_spot_is_same(a->anchor, b->anchor) && bk_spot_is_same(a->place, b->place);
}

// Whether the selections of the editor, in `wanted`, are the ones that it left.
static bool grow_goes_on(const bk_grow *grow, uint32_t count, const bk_document *document) {
    BK_ASSERT(count <= grow->count_max);
    BK_ASSERT(grow->count <= grow->count_max);
    if (grow->count == 0 || grow->shown_count != count) return false;
    if (grow->document != document || grow->version != document->version) return false;
    for (uint32_t index = 0; index < count; index += 1) {
        if (!selection_is_same(&grow->shown[index], &grow->wanted[index])) return false;
    }
    return true;
}

// The next range that is another one, from the inside out or back. Zero is the selection where it
// started, and only the ones with all of it count.
static uint32_t grow_step(const bk_grow_ranges *ranges, bk_grow_range origin, uint32_t from,
    bool is_growing, bk_grow_range *range) {
    BK_ASSERT(ranges->count > 0);
    BK_ASSERT(origin.start <= origin.end);
    uint32_t step = 0;
    bk_grow_range before = origin; // The one before the one of now, or that one if there is none.
    bk_grow_range now = origin;
    for (uint32_t index = 0; index < ranges->count; index += 1) {
        const bk_grow_range next = ranges->of[index];
        if (next.start > origin.start || next.end < origin.end) continue;
        if (next.start == now.start && next.end == now.end) continue;
        if (step == from) {
            *range = is_growing ? next : before;
            if (is_growing) return step + 1U;
            return step == 0 ? 0 : step - 1U;
        }
        step += 1;
        before = now;
        now = next;
    }
    // Fewer than the steps: the brackets or the words changed, as when the colours of a line come.
    BK_ASSERT(step <= from);
    *range = is_growing ? now : before;
    return is_growing || step == 0 ? step : step - 1U;
}

static void grow_one(bk_grow *grow, const bk_grow_place *place, uint32_t index, bool is_growing) {
    BK_ASSERT(index < grow->count);
    const bk_reader *reader = place->moves->reader;
    const bk_selection origin = grow->origins[index];
    const bk_grow_range first = {.start = grow_byte(reader, bk_selection_first(&origin)),
        .end = grow_byte(reader, bk_selection_last(&origin))};
    const bk_grow_ranges ranges = bk_grow_ranges_find(place, grow->room);
    bk_grow_range range;
    grow->steps[index] = grow_step(&ranges, first, grow->steps[index], is_growing, &range);
    BK_ASSERT(range.start <= first.start);
    BK_ASSERT(first.end <= range.end);
    // The first one goes from its start to its end too, as in Monaco.
    grow->wanted[index] = (bk_selection){
        .anchor = grow_spot(reader, range.start), .place = grow_spot(reader, range.end)};
}

bk_done bk_grow_do(bk_grow *grow, bk_bracket_pairs *pairs, bk_editor *editor,
    bk_grow_options options, bool is_growing) {
    BK_ASSERT(pairs == NULL || pairs->document == editor->document);
    BK_ASSERT(grow->count_max > 0);
    if (editor->is_in_sequence) return (bk_done){.result = BK_BUSY, .is_open = true};
    const uint32_t count = bk_editor_selections(editor, grow->wanted, grow->count_max);
    if (count > grow->count_max) return (bk_done){.result = BK_LIMIT_REACHED};
    if (!grow_goes_on(grow, count, editor->document)) {
        for (uint32_t index = 0; index < count; index += 1) {
            grow->origins[index] = grow->wanted[index];
            grow->steps[index] = 0;
        }
        grow->count = count;
        grow->document = editor->document;
        grow->version = editor->document->version;
    }
    uint32_t lines = UINT32_MAX;
    if (pairs != NULL) (void)bk_bracket_pairs_run(pairs, &lines);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    for (uint32_t index = 0; index < grow->count; index += 1) {
        const bk_spot spot = grow->origins[index].place;
        bk_word word;
        const bool has_word = bk_word_at_spot(editor, spot, &word) == BK_OK;
        const bk_grow_place place = {.moves = &moves,
            .spot = spot,
            .word = has_word ? &word : NULL,
            .pairs = pairs,
            .options = options};
        grow_one(grow, &place, index, is_growing);
    }
    // As in Monaco, nothing moves on the screen.
    const bk_done done = bk_editor_select(editor, grow->wanted, grow->count);
    grow->shown_count = bk_editor_selections(editor, grow->shown, grow->count_max);
    BK_ASSERT(grow->shown_count <= grow->count);
    return done;
}
