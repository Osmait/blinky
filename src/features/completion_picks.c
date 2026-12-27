#include "features/completion_picks.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_text.h"
#include "rules/grammar.h"
#include "rules/names.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PICKS_SUFFIX_UNITS 9U  // Before the cursor, where Monaco starts to look for a blank.
#define PICKS_HASH 2166136261U // Of nothing (FNV-1a).

// What goes between the language and the word. A constant with its address would be written when
// the library is loaded, so it is made each time.
#define PICKS_SLASH ((bk_name){.text = (const uint8_t *)"/", .size = 1})

struct bk_completion_kept_pick {
    uint32_t start; // Its texts: the key, and then what it inserts.
    uint32_t key_bytes;
    uint32_t insert_bytes;
    uint32_t hash;  // Of the key.
    uint32_t touch; // The last one that was accepted has the largest. The ones restored have 0.
    uint8_t kind;
};

bk_completion_picks bk_completion_picks_create(
    bk_arena *arena, uint32_t count_max, uint32_t texts_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= UINT16_MAX);
    const uint32_t slots_count = 2U * count_max;
    bk_completion_picks picks = {
        .picks = bk_arena_take(arena, (uint64_t)count_max * sizeof(bk_completion_kept_pick),
            alignof(bk_completion_kept_pick)),
        .slots = bk_arena_take(arena, (uint64_t)slots_count * sizeof(uint16_t), alignof(uint16_t)),
        .texts = bk_arena_take(arena, texts_max, 1),
        .count_max = count_max,
        .slots_count = slots_count,
        .texts_max = texts_max,
    };
    if (picks.slots != NULL) {
        bk_memory_zero(picks.slots, (uint64_t)slots_count * sizeof(uint16_t));
    }
    return picks;
}

// The table of the keys
// ----------------------------------------------------------------------------

static bk_name picks_key(const bk_completion_picks *picks, uint32_t index) {
    const bk_completion_kept_pick *pick = &picks->picks[index];
    BK_ASSERT(index < picks->count);
    BK_ASSERT(pick->start + pick->key_bytes <= picks->texts_used);
    return (bk_name){.text = &picks->texts[pick->start], .size = pick->key_bytes};
}

static bk_name picks_insert(const bk_completion_picks *picks, uint32_t index) {
    const bk_completion_kept_pick *pick = &picks->picks[index];
    BK_ASSERT(index < picks->count);
    BK_ASSERT(pick->start + pick->key_bytes + pick->insert_bytes <= picks->texts_used);
    return (bk_name){
        .text = &picks->texts[pick->start + pick->key_bytes], .size = pick->insert_bytes};
}

// A key in two parts, that are looked for as one.
typedef struct picks_ask {
    bk_name language;
    bk_name rest;
    uint32_t hash;
} picks_ask;

static uint32_t picks_hash(uint32_t hash, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size; at += 1U) hash = (hash ^ text.text[at]) * 16777619U;
    BK_ASSERT(text.size <= INT32_MAX);
    return hash;
}

// The hash of the start of every key of a language.
static uint32_t picks_language_hash(bk_name language) {
    const uint32_t hash = picks_hash(PICKS_HASH, language);
    BK_ASSERT(language.size <= INT32_MAX);
    BK_ASSERT(language.size > 0 || hash == PICKS_HASH);
    return picks_hash(hash, PICKS_SLASH);
}

static bool picks_is_key(const bk_completion_picks *picks, uint32_t index, const picks_ask *ask) {
    const bk_name key = picks_key(picks, index);
    const uint32_t start = ask->language.size + 1U;
    BK_ASSERT(ask->language.text != NULL || ask->language.size == 0);
    BK_ASSERT(ask->rest.text != NULL || ask->rest.size == 0);
    return picks->picks[index].hash == ask->hash && key.size == start + ask->rest.size &&
           bk_memory_is_equal(key.text, ask->language.text, ask->language.size) &&
           key.text[ask->language.size] == '/' &&
           bk_memory_is_equal(&key.text[start], ask->rest.text, ask->rest.size);
}

static uint32_t picks_slot(const bk_completion_picks *picks, uint32_t hash) {
    BK_ASSERT(picks->slots_count > 0);
    BK_ASSERT(picks->count <= picks->count_max);
    return (uint32_t)(((uint64_t)hash * picks->slots_count) >> 32U);
}

static uint32_t picks_find(const bk_completion_picks *picks, const picks_ask *ask) {
    uint32_t slot = picks_slot(picks, ask->hash);
    BK_ASSERT(picks->count < picks->slots_count);
    for (uint32_t tries = 0; tries < picks->slots_count; tries += 1U) {
        const uint32_t kept = picks->slots[slot];
        if (kept == 0) return BK_INDEX_NONE;
        BK_ASSERT(kept <= picks->count);
        if (picks_is_key(picks, kept - 1U, ask)) return kept - 1U;
        slot = slot + 1U == picks->slots_count ? 0 : slot + 1U;
    }
    return BK_INDEX_NONE;
}

static void picks_index_add(bk_completion_picks *picks, uint32_t index) {
    BK_ASSERT(index < picks->count);
    BK_ASSERT(picks->count < picks->slots_count);
    uint32_t slot = picks_slot(picks, picks->picks[index].hash);
    while (picks->slots[slot] != 0) slot = slot + 1U == picks->slots_count ? 0 : slot + 1U;
    picks->slots[slot] = (uint16_t)(index + 1U);
}

// All of them again, after some of them went away: the others have another number.
static void picks_index(bk_completion_picks *picks) {
    bk_memory_zero(picks->slots, (uint64_t)picks->slots_count * sizeof(uint16_t));
    BK_ASSERT(picks->count <= picks->count_max);
    BK_ASSERT(picks->count_max < picks->slots_count);
    for (uint32_t index = 0; index < picks->count; index += 1U) picks_index_add(picks, index);
}

// Changes
// -------------------------------------------------------------------------------------------

void bk_completion_picks_open(bk_completion_picks *picks, bk_completion_selection selection) {
    BK_ASSERT(selection <= BK_COMPLETION_SELECT_RECENT_BY_PREFIX);
    BK_ASSERT(picks->slots != NULL);
    if (picks->selection == selection) return;
    picks->selection = selection;
    picks->count = 0;
    picks->texts_used = 0;
    picks->next = 0;
    picks_index(picks);
}

// Takes some of them away. Their texts are together.
static void picks_remove(bk_completion_picks *picks, uint32_t index, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(index + count <= picks->count);
    const uint32_t start = picks->picks[index].start;
    const uint32_t after = index + count;
    const uint32_t end = after < picks->count ? picks->picks[after].start : picks->texts_used;
    bk_memory_move(&picks->texts[start], &picks->texts[end], picks->texts_used - end);
    bk_memory_move(&picks->picks[index], &picks->picks[after],
        (uint64_t)(picks->count - after) * sizeof(picks->picks[0]));
    picks->count -= count;
    picks->texts_used -= end - start;
    for (uint32_t at = index; at < picks->count; at += 1U) picks->picks[at].start -= end - start;
    picks_index(picks);
}

static void picks_text(bk_completion_picks *picks, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(text.size <= picks->texts_max - picks->texts_used);
    bk_memory_copy(&picks->texts[picks->texts_used], text.text, text.size);
    picks->texts_used += text.size;
}

// False if it is larger than all the room. The one of before with its name goes in any case.
static bool picks_put(
    bk_completion_picks *picks, const picks_ask *ask, bk_name insert, uint32_t kind) {
    const uint32_t before = picks_find(picks, ask);
    BK_ASSERT(kind < BK_COMPLETION_KINDS);
    if (before != BK_INDEX_NONE) picks_remove(picks, before, 1);
    const uint64_t key_bytes = (uint64_t)ask->language.size + 1U + ask->rest.size;
    const uint64_t bytes = key_bytes + insert.size;
    const bool fits = bytes <= picks->texts_max;
    if (fits) {
        if (picks->count == picks->count_max) {
            // Many go at once, as `LRUCache` of Monaco does.
            const uint32_t left = (uint32_t)((((uint64_t)picks->count_max * 66U) + 50U) / 100U);
            picks_remove(picks, 0, picks->count + 1U - (left > 0 ? left : 1U));
        }
        uint32_t gone = 0;
        uint64_t free = picks->texts_max - picks->texts_used;
        while (free < bytes) {
            free += picks->picks[gone].key_bytes + picks->picks[gone].insert_bytes;
            gone += 1U;
        }
        if (gone > 0) picks_remove(picks, 0, gone);
        picks->picks[picks->count] = (bk_completion_kept_pick){.start = picks->texts_used,
            .key_bytes = (uint32_t)key_bytes,
            .insert_bytes = insert.size,
            .hash = ask->hash,
            .kind = (uint8_t)kind};
        picks_text(picks, ask->language);
        picks_text(picks, PICKS_SLASH);
        picks_text(picks, ask->rest);
        picks_text(picks, insert);
        picks->count += 1U;
        picks_index_add(picks, picks->count - 1U);
    }
    BK_ASSERT(picks->count <= picks->count_max);
    return fits;
}

void bk_completion_picks_add(bk_completion_picks *picks, const bk_completion_pick_place *place,
    const bk_completion_list *list, uint32_t item) {
    BK_ASSERT(item < list->count);
    BK_ASSERT(picks->selection <= BK_COMPLETION_SELECT_RECENT_BY_PREFIX);
    if (picks->selection == BK_COMPLETION_SELECT_FIRST) return;
    const bool is_by_prefix = picks->selection == BK_COMPLETION_SELECT_RECENT_BY_PREFIX;
    picks_ask ask = {.language = place->language,
        .rest = is_by_prefix ? place->word : bk_completion_item_label(list, item)};
    ask.hash = picks_hash(picks_language_hash(ask.language), ask.rest);
    const uint32_t count = picks->count;
    const bk_name insert = bk_completion_item_insert(list, item);
    if (!picks_put(picks, &ask, insert, list->items[item].kind)) return;
    BK_ASSERT(picks->count <= count + 1U);
    picks->next += 1U;
    picks->picks[picks->count - 1U].touch = picks->next;
}

// Selecting
// -----------------------------------------------------------------------------------------

// How many of the first ones have the best score. Only they may be selected.
static uint32_t picks_top(const bk_completion_model *model) {
    uint32_t count = 0;
    BK_ASSERT(model->is_ready);
    BK_ASSERT(model->shown_count > 0);
    const int32_t top = bk_completion_model_score(model, 0);
    while (count < model->shown_count && bk_completion_model_score(model, count) == top) {
        count += 1U;
    }
    return count;
}

static bool picks_is_preselected(const bk_completion_model *model, uint32_t at) {
    const uint32_t item = bk_completion_model_item(model, at);
    BK_ASSERT(item < model->list->count);
    BK_ASSERT(at < model->shown_count);
    return (model->list->items[item].flags & BK_COMPLETION_IS_PRESELECTED) != 0;
}

static uint32_t picks_first(const bk_completion_model *model) {
    const uint32_t top = picks_top(model);
    BK_ASSERT(top > 0);
    BK_ASSERT(top <= model->shown_count);
    for (uint32_t at = 0; at < top; at += 1U) {
        if (picks_is_preselected(model, at)) return at;
    }
    return 0;
}

static bool picks_is_item(const bk_completion_picks *picks, uint32_t index,
    const bk_completion_model *model, uint32_t at) {
    const uint32_t item = bk_completion_model_item(model, at);
    BK_ASSERT(index < picks->count);
    BK_ASSERT(item < model->list->count);
    if (picks->picks[index].kind != model->list->items[item].kind) return false;
    return bk_completion_text_is_same(
        picks_insert(picks, index), bk_completion_item_insert(model->list, item));
}

static uint32_t picks_recent(const bk_completion_picks *picks,
    const bk_completion_pick_place *place, const bk_completion_model *model) {
    const uint32_t top = picks_top(model);
    const uint32_t start = picks_language_hash(place->language);
    uint32_t best = BK_INDEX_NONE;
    uint32_t best_touch = 0;
    // Most of the labels have a length that no pick has.
    uint64_t sizes = 0;
    BK_ASSERT(top > 0);
    BK_ASSERT(picks->count <= picks->count_max);
    for (uint32_t index = 0; index < picks->count; index += 1U) {
        sizes |= UINT64_C(1) << (picks->picks[index].key_bytes % 64U);
    }
    for (uint32_t at = 0; at < top; at += 1U) {
        if (picks_is_preselected(model, at)) return at;
        const bk_name label = bk_completion_item_label(
            model->list, bk_completion_model_item(model, at));
        const uint32_t size = place->language.size + 1U + label.size;
        if (((sizes >> (size % 64U)) & 1U) == 0) continue;
        const picks_ask ask = {
            .language = place->language, .rest = label, .hash = picks_hash(start, label)};
        const uint32_t index = picks_find(picks, &ask);
        if (index == BK_INDEX_NONE) continue;
        const uint32_t touch = picks->picks[index].touch;
        if (best != BK_INDEX_NONE && touch <= best_touch) continue;
        if (!picks_is_item(picks, index, model, at)) continue;
        best = at;
        best_touch = touch;
    }
    return best == BK_INDEX_NONE ? 0 : best;
}

// The pick of the word, or of the longest text that the word starts by.
static uint32_t picks_by_prefix(
    const bk_completion_picks *picks, const bk_completion_pick_place *place) {
    const bk_name parts[] = {place->language, PICKS_SLASH, place->word};
    uint32_t best = BK_INDEX_NONE;
    BK_ASSERT(place->word.size > 0);
    BK_ASSERT(picks->count <= picks->count_max);
    for (uint32_t index = 0; index < picks->count; index += 1U) {
        const bk_name key = picks_key(picks, index);
        uint32_t at = 0;
        for (uint32_t part = 0; part < 3U && at < key.size; part += 1U) {
            const uint32_t left = key.size - at;
            const uint32_t size = left < parts[part].size ? left : parts[part].size;
            if (!bk_memory_is_equal(&key.text[at], parts[part].text, size)) break;
            at += size;
        }
        if (at < key.size) continue;
        if (best == BK_INDEX_NONE || key.size > picks->picks[best].key_bytes) best = index;
    }
    return best;
}

uint32_t bk_completion_picks_select(const bk_completion_picks *picks,
    const bk_completion_pick_place *place, const bk_completion_model *model) {
    BK_ASSERT(model->is_ready);
    BK_ASSERT(picks->selection <= BK_COMPLETION_SELECT_RECENT_BY_PREFIX);
    if (model->shown_count == 0) return 0;
    if (picks->selection == BK_COMPLETION_SELECT_RECENT && !place->is_after_blank) {
        return picks_recent(picks, place, model);
    }
    if (picks->selection == BK_COMPLETION_SELECT_RECENT_BY_PREFIX && place->word.size > 0) {
        const uint32_t index = picks_by_prefix(picks, place);
        for (uint32_t at = 0; index != BK_INDEX_NONE && at < model->shown_count; at += 1U) {
            if (picks_is_item(picks, index, model, at)) return at;
        }
    }
    return picks_first(model);
}

uint32_t bk_completion_picks_unit(uint32_t column, uint32_t line_units) {
    BK_ASSERT(column <= line_units);
    BK_ASSERT(line_units < UINT32_MAX);
    // `substr(column - 10, column - 1)` with columns from 1 on: before the ninth letter the start
    // is counted from the end of the line, and the length is the one up to the cursor.
    uint32_t start = 0;
    if (column >= PICKS_SUFFIX_UNITS) {
        start = column - PICKS_SUFFIX_UNITS;
    } else if (line_units > PICKS_SUFFIX_UNITS - column) {
        start = line_units - (PICKS_SUFFIX_UNITS - column);
    }
    const uint32_t left = line_units - start;
    const uint32_t size = column < left ? column : left;
    return size == 0 ? BK_INDEX_NONE : start + size - 1U;
}

// Saving
// --------------------------------------------------------------------------------------------

bk_completion_pick bk_completion_picks_at(const bk_completion_picks *picks, uint32_t at) {
    BK_ASSERT(at < picks->count);
    BK_ASSERT(picks->texts != NULL);
    return (bk_completion_pick){.key = picks_key(picks, at),
        .insert = picks_insert(picks, at),
        .kind = picks->picks[at].kind};
}

bool bk_completion_picks_has(const bk_completion_picks *picks, const bk_completion_pick *pick) {
    BK_ASSERT(picks->texts != NULL);
    BK_ASSERT(picks->texts_used <= picks->texts_max);
    return bk_memory_has(picks->texts, picks->texts_max, pick->key.text, pick->key.size) ||
           bk_memory_has(picks->texts, picks->texts_max, pick->insert.text, pick->insert.size);
}

void bk_completion_picks_restore(bk_completion_picks *picks, const bk_completion_pick *pick) {
    BK_ASSERT(pick->key.text != NULL || pick->key.size == 0);
    BK_ASSERT(!bk_completion_picks_has(picks, pick));
    // It comes from a file, so it may say anything. One without a key or a kind is not of anybody.
    uint32_t slash = 0;
    while (slash < pick->key.size && pick->key.text[slash] != '/') slash += 1U;
    if (slash == pick->key.size || pick->kind >= BK_COMPLETION_KINDS) return;
    const picks_ask ask = {.language = {.text = pick->key.text, .size = slash},
        .rest = {.text = &pick->key.text[slash + 1U], .size = pick->key.size - slash - 1U},
        .hash = picks_hash(PICKS_HASH, pick->key)};
    (void)picks_put(picks, &ask, pick->insert, pick->kind);
}
