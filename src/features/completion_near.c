#include "features/completion_near.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "features/completion_list.h"
#include "features/completion_text.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NEAR_LATER UINT32_MAX // An item whose place was not looked at yet.

bk_completion_near bk_completion_near_create(bk_arena *arena, uint32_t count_max) {
    if (count_max == 0) return (bk_completion_near){.count_max = 0};
    const uint64_t bytes = (uint64_t)count_max * sizeof(uint32_t);
    const bk_completion_near near = {
        .slots = bk_arena_take(arena, 2U * bytes, alignof(uint32_t)),
        .same = bk_arena_take(arena, bytes, alignof(uint32_t)),
        .distances = bk_arena_take(arena, bytes, alignof(uint32_t)),
        .count_max = count_max,
    };
    BK_ASSERT((near.slots == NULL) == (near.same == NULL));
    BK_ASSERT((near.slots == NULL) == (near.distances == NULL));
    return near;
}

typedef struct near_search {
    bk_completion_near *near;
    const bk_completion_list *list;
    const bk_completion_near_ask *ask;
    uint32_t slots_count;
    uint32_t anchor; // The byte where the items were asked.
} near_search;

// The slot of a label: of the one that has it, or the free one where it goes.
static uint32_t near_slot(const near_search *search, bk_name label) {
    const uint32_t *slots = search->near->slots;
    const uint32_t hash = bk_completion_text_hash(label);
    BK_ASSERT(search->slots_count > search->list->count);
    uint32_t slot = (uint32_t)(((uint64_t)hash * search->slots_count) >> 32U);
    BK_ASSERT(slot < search->slots_count);
    // One of every two slots is free, so it ends.
    while (slots[slot] != 0) {
        const bk_name other = bk_completion_item_label(search->list, slots[slot] - 1U);
        if (bk_completion_text_is_same(other, label)) break;
        slot = slot + 1U == search->slots_count ? 0 : slot + 1U;
    }
    return slot;
}

// How many of the blocks do not have a word, without the ones around one that does not.
static uint32_t near_distance(const bk_completion_near_ask *ask, uint32_t start, uint32_t end) {
    uint32_t distance = ask->blocks_count;
    BK_ASSERT(start < end);
    BK_ASSERT(distance > 0);
    for (uint32_t index = 0; index < ask->blocks_count; index += 1U) {
        if (start < ask->blocks[index].start || end > ask->blocks[index].end) break;
        distance -= 1U;
    }
    return distance;
}

static void near_line(const near_search *search, bk_name line, uint32_t start) {
    const bk_completion_near_ask *ask = search->ask;
    bk_completion_near *near = search->near;
    bk_word word = {.end = 0};
    BK_ASSERT(line.text == ask->line);
    BK_ASSERT(near->count_max > 0);
    while (bk_language_word_next(ask->language, ask->room, line, word.end, &word)) {
        const bk_name text = {.text = &line.text[word.start], .size = word.end - word.start};
        const uint32_t item = near->slots[near_slot(search, text)];
        if (item == 0 || bk_completion_text_is_number(text)) continue;
        if (bk_completion_text_is_same(text, ask->word)) continue;
        // The last one before the cursor, or the first one after it if there is none.
        uint32_t *distance = &near->distances[item - 1U];
        if (*distance != BK_COMPLETION_FAR && start + word.start >= search->anchor) continue;
        *distance = near_distance(ask, start + word.start, start + word.end);
    }
}

// Looks for all the items that were asked at one place.
static void near_place(const near_search *search, uint32_t place) {
    const bk_completion_list *list = search->list;
    const bk_completion_near_ask *ask = search->ask;
    bk_completion_near *near = search->near;
    BK_ASSERT(list->count <= near->count_max);
    BK_ASSERT(ask->blocks_count > 0);
    bk_memory_zero(near->slots, (uint64_t)search->slots_count * sizeof(uint32_t));
    for (uint32_t index = 0; index < list->count; index += 1U) {
        if (list->items[index].place != place) continue;
        const uint32_t slot = near_slot(search, bk_completion_item_label(list, index));
        if (near->slots[slot] == 0) near->slots[slot] = index + 1U;
        near->same[index] = near->slots[slot] - 1U;
        near->distances[index] = BK_COMPLETION_FAR;
    }
    const bk_tree_sums first = bk_reader_place(ask->reader, (bk_byte){ask->blocks[0].start});
    const bk_tree_sums last = bk_reader_place(ask->reader, (bk_byte){ask->blocks[0].end});
    bk_line_bytes bytes = bk_reader_line(ask->reader, (bk_line){first.of[BK_SUM_BREAKS]});
    // The last line is not looked at, as in Monaco.
    for (uint32_t line = first.of[BK_SUM_BREAKS]; line < last.of[BK_SUM_BREAKS]; line += 1U) {
        const uint32_t size = bytes.end - bytes.start;
        const uint64_t copied = bk_reader_copy(
            ask->reader, (bk_byte){bytes.start}, ask->line, size);
        BK_ASSERT(copied == size);
        near_line(search, (bk_name){.text = ask->line, .size = size}, bytes.start);
        bytes = bk_reader_line_next(ask->reader, (bk_line){line + 1U}, bytes);
    }
}

// Whether every line fits in the room for one.
static bool near_fits(const bk_completion_near_ask *ask) {
    const bk_completion_block block = ask->blocks[0];
    BK_ASSERT(block.start <= block.end);
    BK_ASSERT(bk_reader_is_place(ask->reader, block.end));
    if (block.end - block.start > BK_COMPLETION_NEAR_BYTES_MAX) return false;
    const uint32_t first = bk_reader_place(ask->reader, (bk_byte){block.start}).of[BK_SUM_BREAKS];
    const uint32_t last = bk_reader_place(ask->reader, (bk_byte){block.end}).of[BK_SUM_BREAKS];
    bk_line_bytes bytes = bk_reader_line(ask->reader, (bk_line){first});
    for (uint32_t line = first; line < last; line += 1U) {
        if (bytes.end - bytes.start > ask->line_bytes_max) return false;
        bytes = bk_reader_line_next(ask->reader, (bk_line){line + 1U}, bytes);
    }
    return true;
}

const uint32_t *bk_completion_near_find(
    bk_completion_near *near, const bk_completion_list *list, const bk_completion_near_ask *ask) {
    BK_ASSERT(list->count <= list->count_max);
    BK_ASSERT(ask->line != NULL);
    if (ask->blocks_count == 0 || list->count == 0 || list->count > near->count_max) return NULL;
    if (!near_fits(ask)) return NULL;
    near_search search = {.near = near, .list = list, .ask = ask, .slots_count = 2U * list->count};
    for (uint32_t index = 0; index < list->count; index += 1U) {
        near->distances[index] = NEAR_LATER;
    }
    // The proposals that were kept from another time were asked at another place of the line. There
    // are as many places as sources, at most.
    for (uint32_t index = 0; index < list->count; index += 1U) {
        if (near->distances[index] != NEAR_LATER) continue;
        const bk_position place = {.line = {ask->line_at}, .column = list->items[index].place};
        search.anchor = bk_position_find(ask->reader, place, BK_ENCODING_UTF16).of[BK_SUM_BYTES];
        near_place(&search, list->items[index].place);
    }
    for (uint32_t index = 0; index < list->count; index += 1U) {
        near->distances[index] = near->distances[near->same[index]];
    }
    for (uint32_t index = 0; index < list->count; index += 1U) {
        if (list->items[index].kind == BK_COMPLETION_KEYWORD) {
            near->distances[index] = BK_COMPLETION_FAR;
        }
    }
    return near->distances;
}
