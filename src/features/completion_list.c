#include "features/completion_list.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "edit/case_text.h"
#include "features/completion_order.h"
#include "features/completion_text.h"
#include "features/fuzzy_text.h"
#include "rules/names.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_completion_list bk_completion_list_create(
    bk_arena *arena, uint32_t count_max, uint32_t texts_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(texts_max > 0);
    const uint64_t count = count_max;
    return (bk_completion_list){
        .items = bk_arena_take(
            arena, count * sizeof(bk_completion_item), alignof(bk_completion_item)),
        .keys = bk_arena_take(arena, count * sizeof(uint64_t), alignof(uint64_t)),
        .order = bk_arena_take(arena, count * sizeof(uint32_t), alignof(uint32_t)),
        .spare = bk_arena_take(arena, count * sizeof(uint32_t), alignof(uint32_t)),
        .texts = bk_arena_take(arena, texts_max, 1),
        .count_max = count_max,
        .texts_max = texts_max,
    };
}

static bk_name list_text(const bk_completion_list *list, uint32_t start, uint32_t bytes) {
    BK_ASSERT(start <= list->texts_used);
    BK_ASSERT(bytes <= list->texts_used - start);
    return (bk_name){.text = &list->texts[start], .size = bytes};
}

bk_name bk_completion_item_label(const bk_completion_list *list, uint32_t index) {
    BK_ASSERT(index < list->count);
    BK_ASSERT(list->items[index].label_bytes > 0);
    return list_text(list, list->items[index].label, list->items[index].label_bytes);
}

bk_name bk_completion_item_filter(const bk_completion_list *list, uint32_t index) {
    BK_ASSERT(index < list->count);
    BK_ASSERT(list->count <= list->count_max);
    return list_text(list, list->items[index].filter, list->items[index].filter_bytes);
}

bk_name bk_completion_item_insert(const bk_completion_list *list, uint32_t index) {
    BK_ASSERT(index < list->count);
    BK_ASSERT(list->count <= list->count_max);
    return list_text(list, list->items[index].insert, list->items[index].insert_bytes);
}

// Adding -----------------------------------------------------------------------------------------

static bool list_is_line(const bk_completion_range *range, uint32_t line) {
    BK_ASSERT(range != NULL);
    BK_ASSERT(line < UINT32_MAX);
    return range->line == line && range->line_end == line && range->start <= range->end;
}

// `isInvalid` of `CompletionItem`.
static bool list_is_valid(const bk_completion_add *add, const bk_completion_proposal *proposal) {
    BK_ASSERT(proposal->kind < BK_COMPLETION_KINDS);
    BK_ASSERT(proposal->label.text != NULL || proposal->label.size == 0);
    if (proposal->label.size == 0) return false;
    if (!proposal->has_range) return true;
    return list_is_line(&proposal->range_insert, add->line) &&
           list_is_line(&proposal->range_replace, add->line) &&
           proposal->range_insert.start == proposal->range_replace.start;
}

// Where a text goes: at the end, or where one that is the same already is.
typedef struct list_room {
    bk_completion_list *list;
    bk_name label;
    uint32_t label_at;
    bool is_full;
} list_room;

static uint32_t list_put(list_room *room, bk_name text) {
    bk_completion_list *list = room->list;
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(list->texts_used <= list->texts_max);
    if (bk_completion_text_is_same(text, room->label)) return room->label_at;
    if (text.size > list->texts_max - list->texts_used) {
        room->is_full = true;
        return 0;
    }
    const uint32_t at = list->texts_used;
    bk_memory_copy(&list->texts[at], text.text, text.size);
    list->texts_used += text.size;
    return at;
}

// The text in lower case, which is the one that is ordered.
static uint32_t list_put_lower(list_room *room, bk_name text, uint32_t *bytes) {
    bk_completion_list *list = room->list;
    bk_case_out out = {.to = NULL};
    BK_ASSERT(text.size > 0);
    bk_case_lower(&out, text, 0, text.size, NULL, 0);
    *bytes = out.size;
    BK_ASSERT(list->texts_used <= list->texts_max);
    if (out.size > list->texts_max - list->texts_used) {
        room->is_full = true;
        return 0;
    }
    const uint32_t at = list->texts_used;
    out = (bk_case_out){.to = &list->texts[at]};
    bk_case_lower(&out, text, 0, text.size, NULL, 0);
    const bk_name lower = {.text = &list->texts[at], .size = out.size};
    if (bk_completion_text_is_same(lower, room->label)) return room->label_at;
    list->texts_used += out.size;
    return at;
}

static uint8_t list_flags(const bk_completion_add *add, const bk_completion_proposal *proposal) {
    uint32_t flags = 0;
    const bool has_filter = proposal->filter.text != NULL;
    BK_ASSERT(proposal->kind < BK_COMPLETION_KINDS);
    if (proposal->is_snippet) flags |= BK_COMPLETION_IS_SNIPPET;
    if (proposal->is_keeping_blanks) flags |= BK_COMPLETION_KEEPS_BLANKS;
    if (proposal->is_preselected) flags |= BK_COMPLETION_IS_PRESELECTED;
    if (proposal->has_edits) flags |= BK_COMPLETION_HAS_EDITS;
    if (add->is_incomplete) flags |= BK_COMPLETION_IS_INCOMPLETE;
    if (has_filter) flags |= BK_COMPLETION_HAS_FILTER;
    if (!has_filter || bk_completion_text_is_alike(proposal->filter, proposal->label)) {
        flags |= BK_COMPLETION_IS_ALIKE;
    }
    BK_ASSERT(flags <= UINT8_MAX);
    return (uint8_t)flags;
}

bool bk_completion_list_add(bk_completion_list *list, const bk_completion_add *add,
    const bk_completion_proposal *proposal) {
    BK_ASSERT(add->source < BK_COMPLETION_SOURCES_MAX);
    BK_ASSERT(add->word_start <= add->place);
    BK_ASSERT(add->place <= add->word_end);
    if (((add->hidden_kinds >> (uint32_t)proposal->kind) & 1U) != 0) return true;
    if (proposal->is_deprecated && !add->has_deprecated) return true;
    if (!list_is_valid(add, proposal)) {
        list->invalid_count += 1U;
        return true;
    }
    const uint32_t used = list->texts_used;
    const bool has_filter = proposal->filter.text != NULL;
    const bk_name filter = has_filter ? proposal->filter : proposal->label;
    list_room room = {.list = list, .is_full = list->count == list->count_max};
    bk_completion_item item = {
        .letters = bk_fuzzy_letters(filter),
        .label_bytes = proposal->label.size,
        .filter_bytes = filter.size,
        .insert_bytes = proposal->insert.size,
        .place = add->place,
        .start = proposal->has_range ? proposal->range_insert.start : add->word_start,
        .insert_end = proposal->has_range ? proposal->range_insert.end : add->place,
        .replace_end = proposal->has_range ? proposal->range_replace.end : add->word_end,
        .id = proposal->id,
        .source = (uint8_t)add->source,
        .kind = (uint8_t)proposal->kind,
        .flags = list_flags(add, proposal),
    };
    item.label = list_put(&room, proposal->label);
    room.label_at = item.label;
    room.label = proposal->label;
    if (!room.is_full) item.filter = list_put(&room, filter);
    if (!room.is_full) item.insert = list_put(&room, proposal->insert);
    const bk_name sort = proposal->sort.size > 0 ? proposal->sort : proposal->label;
    if (!room.is_full) item.sort = list_put_lower(&room, sort, &item.sort_bytes);
    if (room.is_full) {
        list->texts_used = used;
        list->missing_count += 1U;
        return false;
    }
    list->items[list->count] = item;
    list->count += 1U;
    return true;
}

// Order ------------------------------------------------------------------------------------------

// Puts the items as `order` says, which has every one of them once.
static void list_place(bk_completion_list *list) {
    uint32_t *order = list->order;
    BK_ASSERT(list->count <= list->count_max);
    BK_ASSERT(order != NULL);
    for (uint32_t at = 0; at < list->count; at += 1U) {
        if (order[at] == at) continue;
        const bk_completion_item first = list->items[at];
        uint32_t to = at;
        while (order[to] != at) {
            const uint32_t from = order[to];
            list->items[to] = list->items[from];
            order[to] = to;
            to = from;
        }
        list->items[to] = first;
        order[to] = to;
    }
}

static bool list_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_completion_list *list = context;
    BK_ASSERT(a < list->count);
    BK_ASSERT(b < list->count);
    if (list->keys[a] != list->keys[b]) return list->keys[a] > list->keys[b];
    const bk_completion_item *left = &list->items[a];
    const bk_completion_item *right = &list->items[b];
    const int32_t by_sort = bk_completion_text_compare(
        list_text(list, left->sort, left->sort_bytes),
        list_text(list, right->sort, right->sort_bytes));
    if (by_sort != 0) return by_sort > 0;
    const int32_t by_label = bk_completion_text_compare(
        bk_completion_item_label(list, a), bk_completion_item_label(list, b));
    if (by_label != 0) return by_label > 0;
    return left->kind > right->kind;
}

void bk_completion_list_sort(bk_completion_list *list, bk_completion_snippets snippets) {
    BK_ASSERT(list->count <= list->count_max);
    BK_ASSERT(snippets <= BK_COMPLETION_SNIPPETS_NONE);
    const bool is_top = snippets == BK_COMPLETION_SNIPPETS_TOP;
    const bool is_bottom = snippets == BK_COMPLETION_SNIPPETS_BOTTOM;
    for (uint32_t index = 0; index < list->count; index += 1U) {
        const bk_completion_item *item = &list->items[index];
        const bool is_snippet = item->kind == BK_COMPLETION_SNIPPET;
        const bool is_late = is_top ? !is_snippet : is_bottom && is_snippet;
        const uint64_t start = bk_completion_text_key(
            list_text(list, item->sort, item->sort_bytes));
        // The last bit of the text is for whoever is the same in all the others.
        list->keys[index] = (start >> 1U) | ((uint64_t)is_late << 63U);
        list->order[index] = index;
    }
    const bk_completion_order by = {.is_after = list_is_after, .context = list};
    bk_completion_order_join(&by, list->order, list->spare, list->count);
    list_place(list);
}

// Keeping ----------------------------------------------------------------------------------------

static bool list_is_text_after(const void *context, uint32_t a, uint32_t b) {
    const bk_completion_list *list = context;
    BK_ASSERT(a < list->count);
    BK_ASSERT(b < list->count);
    return list->items[a].label > list->items[b].label;
}

// Moves the texts of the items to the start, without the ones of the others.
static void list_pack(bk_completion_list *list) {
    BK_ASSERT(list->count <= list->count_max);
    BK_ASSERT(list->texts_used <= list->texts_max);
    for (uint32_t index = 0; index < list->count; index += 1U) list->order[index] = index;
    const bk_completion_order by = {.is_after = list_is_text_after, .context = list};
    bk_completion_order_join(&by, list->order, list->spare, list->count);
    uint32_t used = 0;
    for (uint32_t at = 0; at < list->count; at += 1U) {
        bk_completion_item *item = &list->items[list->order[at]];
        const uint32_t label = item->label;
        uint32_t end = label + item->label_bytes;
        if (item->filter != label) end = item->filter + item->filter_bytes;
        if (item->insert != label) end = item->insert + item->insert_bytes;
        if (item->sort != label) end = item->sort + item->sort_bytes;
        const uint32_t moved = label - used;
        bk_memory_move(&list->texts[used], &list->texts[label], end - label);
        item->label -= moved;
        item->filter -= moved;
        item->insert -= moved;
        item->sort -= moved;
        used += end - label;
    }
    list->texts_used = used;
}

void bk_completion_list_keep(
    bk_completion_list *list, uint64_t sources, const uint32_t *from, uint32_t from_count) {
    BK_ASSERT(from != NULL || from_count == list->count);
    BK_ASSERT(from_count <= list->count);
    BK_ASSERT(from == NULL || from != list->order);
    uint32_t ends[BK_COMPLETION_SOURCES_MAX + 1U] = {0};
    for (uint32_t at = 0; at < from_count; at += 1U) {
        const uint32_t source = list->items[from == NULL ? at : from[at]].source;
        if (((sources >> source) & 1U) != 0) ends[source + 1U] += 1U;
    }
    for (uint32_t source = 0; source < BK_COMPLETION_SOURCES_MAX; source += 1U) {
        ends[source + 1U] += ends[source];
    }
    const uint32_t kept = ends[BK_COMPLETION_SOURCES_MAX];
    // The keys say which ones are taken: the rest go after them, and then they are no more.
    for (uint32_t index = 0; index < list->count; index += 1U) list->keys[index] = 0;
    for (uint32_t at = 0; at < from_count; at += 1U) {
        const uint32_t index = from == NULL ? at : from[at];
        const uint32_t source = list->items[index].source;
        if (((sources >> source) & 1U) == 0) continue;
        list->order[ends[source]] = index;
        ends[source] += 1U;
        list->keys[index] = 1;
    }
    uint32_t last = kept;
    for (uint32_t index = 0; index < list->count; index += 1U) {
        if (list->keys[index] != 0) continue;
        list->order[last] = index;
        last += 1U;
    }
    BK_ASSERT(last == list->count);
    list_place(list);
    list->count = kept;
    list->invalid_count = 0;
    list->missing_count = 0;
    list_pack(list);
}
