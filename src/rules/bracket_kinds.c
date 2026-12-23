#include "rules/bracket_kinds.h"

#include "base/arena.h"
#include "base/assert.h"
#include "rules/grammar.h"
#include "rules/names.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint8_t bracket_kinds_lower(uint8_t byte) {
    const uint8_t lower = byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte + ('a' - 'A')) : byte;
    BK_ASSERT(lower >= byte);
    BK_ASSERT(lower - byte == 0 || lower - byte == 'a' - 'A');
    return lower;
}

bool bk_brackets_is_same_text(bk_name one, bk_name other) {
    BK_ASSERT(one.text != NULL || one.size == 0);
    BK_ASSERT(other.text != NULL || other.size == 0);
    if (one.size != other.size) return false;
    for (uint32_t at = 0; at < one.size; at += 1) {
        if (bracket_kinds_lower(one.text[at]) != bracket_kinds_lower(other.text[at])) return false;
    }
    return true;
}

// `\w` of JavaScript, without the flag `u`.
static bool bracket_kinds_is_word(uint8_t byte) {
    const uint8_t lower = bracket_kinds_lower(byte);
    const bool is_word = (lower >= 'a' && lower <= 'z') || (byte >= '0' && byte <= '9') ||
                         byte == '_';
    BK_ASSERT(!is_word || byte < 0x80U);
    return is_word;
}

// Making them ------------------------------------------------------------------------------------

static bool bracket_kinds_is_pair(const bk_pair *pair) {
    BK_ASSERT(pair != NULL);
    BK_ASSERT(pair->kind <= BK_PAIR_SURROUNDING);
    return pair->kind == BK_PAIR_BRACKET || pair->kind == BK_PAIR_COLORED;
}

uint32_t bk_bracket_kinds_room(const bk_pair *pairs, uint32_t pairs_count) {
    BK_ASSERT(pairs != NULL || pairs_count == 0);
    uint32_t count = 0;
    for (uint32_t index = 0; index < pairs_count; index += 1) {
        if (bracket_kinds_is_pair(&pairs[index])) count += 2U;
        if (count >= BK_BRACKET_KINDS_MAX) return BK_BRACKET_KINDS_MAX;
    }
    BK_ASSERT(count % 2U == 0);
    return count;
}

bk_bracket_kinds bk_bracket_kinds_create(bk_arena *arena, uint32_t kinds, uint32_t languages) {
    BK_ASSERT(languages <= BK_LANGUAGES_MAX);
    BK_ASSERT(kinds <= languages * BK_BRACKET_KINDS_MAX);
    return (bk_bracket_kinds){
        .kinds = bk_arena_take(
            arena, (uint64_t)sizeof(bk_bracket_kind) * (kinds + 1U), alignof(bk_bracket_kind)),
        .lists = bk_arena_take(
            arena, (uint64_t)sizeof(bk_bracket_list) * languages, alignof(bk_bracket_list)),
        .count = 1,
    };
}

// Whether one text comes after the other, as `sort` of JavaScript orders them.
static bool bracket_kinds_is_after(bk_name one, bk_name other) {
    BK_ASSERT(one.text != NULL);
    BK_ASSERT(other.text != NULL);
    const uint32_t size = one.size < other.size ? one.size : other.size;
    for (uint32_t at = 0; at < size; at += 1) {
        if (one.text[at] != other.text[at]) return one.text[at] > other.text[at];
    }
    return one.size > other.size;
}

// A text goes into its place among the ones of its language. One that closes stays so.
static void bracket_kinds_insert(
    bk_bracket_kinds *kinds, const bk_names *names, uint32_t name, bool is_close) {
    BK_ASSERT(name != BK_NAME_NONE);
    bk_bracket_list *list = &kinds->lists[kinds->kinds[0].language];
    BK_ASSERT(list->count <= BK_BRACKET_KINDS_MAX);
    bk_bracket_kind *own = &kinds->kinds[list->first];
    for (uint32_t index = 0; index < list->count; index += 1) {
        if (own[index].name != name) continue;
        own[index].is_close = own[index].is_close || is_close;
        return;
    }
    if (list->count == BK_BRACKET_KINDS_MAX) return;
    const bk_name text = bk_names_at(names, name);
    uint32_t at = list->count;
    while (at > 0 && bracket_kinds_is_after(text, bk_names_at(names, own[at - 1U].name))) {
        own[at] = own[at - 1U];
        at -= 1;
    }
    BK_ASSERT(text.size > 0);
    const uint8_t first = text.text[0];
    const uint8_t last = text.text[text.size - 1U];
    own[at] = (bk_bracket_kind){.name = name,
        .language = kinds->kinds[0].language,
        .size = text.size,
        .is_close = is_close,
        .is_bound_before = first == ' ' || bracket_kinds_is_word(first),
        .is_bound_after = last == ' ' || bracket_kinds_is_word(last)};
    list->count += 1;
}

static uint32_t bracket_kinds_find(
    const bk_bracket_kinds *kinds, const bk_bracket_list *list, uint32_t name) {
    BK_ASSERT(name != BK_NAME_NONE);
    BK_ASSERT(list->count <= BK_BRACKET_KINDS_MAX);
    for (uint32_t kind = list->first; kind < list->first + list->count; kind += 1) {
        if (kinds->kinds[kind].name == name) return kind;
    }
    return BK_BRACKET_NONE;
}

// What a pair says of its two texts. One of them may have had no room.
static void bracket_kinds_join(
    bk_bracket_kinds *kinds, const bk_bracket_list *list, const bk_pair *pair) {
    const uint32_t open = bracket_kinds_find(kinds, list, pair->open);
    const uint32_t close = bracket_kinds_find(kinds, list, pair->close);
    if (open == BK_BRACKET_NONE || close == BK_BRACKET_NONE) return;
    const uint32_t index = open - list->first;
    BK_ASSERT(index < BK_BRACKET_KINDS_MAX);
    BK_ASSERT(kinds->kinds[close].is_close);
    const uint64_t bit = 1ULL << (index % 64U);
    kinds->kinds[close].opens[index / 64U] |= bit;
    if (pair->kind == BK_PAIR_COLORED) kinds->kinds[close].colours[index / 64U] |= bit;
}

// `getToken` looks for the text in lower case, so one that is written with capitals is never found.
static uint32_t bracket_kinds_same(const bk_bracket_kinds *kinds, const bk_names *names,
    const bk_bracket_list *list, uint32_t kind) {
    BK_ASSERT(kind >= list->first);
    BK_ASSERT(kind < list->first + list->count);
    const bk_name text = bk_names_at(names, kinds->kinds[kind].name);
    for (uint32_t other = list->first; other < list->first + list->count; other += 1) {
        const bk_name lower = bk_names_at(names, kinds->kinds[other].name);
        if (!bk_brackets_is_same_text(text, lower)) continue;
        bool is_lower = true;
        for (uint32_t at = 0; at < lower.size; at += 1) {
            is_lower = is_lower && lower.text[at] == bracket_kinds_lower(lower.text[at]);
        }
        if (is_lower) return other;
    }
    return BK_BRACKET_NONE;
}

// What only is known once all of the language is there.
static void bracket_kinds_end(
    bk_bracket_kinds *kinds, const bk_names *names, bk_bracket_list *list) {
    BK_ASSERT(list->first + list->count == kinds->count);
    BK_ASSERT(list->starts[0] == 0);
    for (uint32_t index = 0; index < list->count; index += 1) {
        const uint32_t kind = list->first + index;
        BK_ASSERT(kind <= UINT16_MAX);
        bk_bracket_kind *own = &kinds->kinds[kind];
        own->index = (uint16_t)index;
        own->same = (uint16_t)bracket_kinds_same(kinds, names, list, kind);
        const uint8_t start = bracket_kinds_lower(bk_names_at(names, own->name).text[0]);
        const uint8_t other = start >= 'a' && start <= 'z' ? (uint8_t)(start - 32U) : start;
        list->starts[start / 64U] |= 1ULL << (start % 64U);
        list->starts[other / 64U] |= 1ULL << (other % 64U);
        for (uint32_t close = list->first; close < kinds->count; close += 1) {
            const bk_bracket_kind *closes = &kinds->kinds[close];
            const uint64_t left = closes->opens[index / 64U] & ~closes->colours[index / 64U];
            if (((left >> (index % 64U)) & 1U) != 0) own->is_doubtful = true;
        }
    }
}

void bk_bracket_kinds_add(bk_bracket_kinds *kinds, const bk_names *names,
    const bk_language *language, uint32_t language_index) {
    BK_ASSERT(kinds->count > 0);
    BK_ASSERT(language->pairs != NULL || language->pairs_count == 0);
    bk_bracket_list *list = &kinds->lists[language_index];
    *list = (bk_bracket_list){.first = kinds->count};
    kinds->kinds[0] = (bk_bracket_kind){.name = BK_NAME_NONE, .language = language_index};
    // `filterValidBrackets` leaves out the pairs with an empty text.
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (!bracket_kinds_is_pair(pair)) continue;
        if (bk_names_at(names, pair->open).size == 0) continue;
        if (bk_names_at(names, pair->close).size == 0) continue;
        bracket_kinds_insert(kinds, names, pair->open, false);
        bracket_kinds_insert(kinds, names, pair->close, true);
    }
    kinds->count += list->count;
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (bracket_kinds_is_pair(pair)) bracket_kinds_join(kinds, list, pair);
    }
    bracket_kinds_end(kinds, names, list);
}

// Reading them -----------------------------------------------------------------------------------

const bk_bracket_kind *bk_bracket_kind_at(const bk_languages *languages, uint32_t kind) {
    BK_ASSERT(kind != BK_BRACKET_NONE);
    BK_ASSERT(kind < languages->bracket_kinds.count);
    return &languages->bracket_kinds.kinds[kind];
}

uint32_t bk_bracket_kind_of(const bk_languages *languages, uint32_t language, uint32_t name) {
    BK_ASSERT(language < languages->count);
    BK_ASSERT(name != BK_NAME_NONE);
    const bk_bracket_kinds *kinds = &languages->bracket_kinds;
    return bracket_kinds_find(kinds, &kinds->lists[language], name);
}

bool bk_bracket_closes(const bk_bracket_kind *close, const bk_bracket_kind *open) {
    BK_ASSERT(close->is_close);
    BK_ASSERT(open->index < BK_BRACKET_KINDS_MAX);
    if (close->language != open->language) return false;
    return ((close->opens[open->index / 64U] >> (open->index % 64U)) & 1U) != 0;
}

bool bk_bracket_closes_coloured(const bk_bracket_kind *close, const bk_bracket_kind *open) {
    BK_ASSERT(close->is_close);
    BK_ASSERT(open->index < BK_BRACKET_KINDS_MAX);
    if (close->language != open->language) return false;
    return ((close->colours[open->index / 64U] >> (open->index % 64U)) & 1U) != 0;
}

// Whether there is a word boundary between `at - 1` and `at`, for `\b`. Monaco looks at the rest
// of the token as a text of its own, so what is before does not count.
static bool bracket_kinds_is_boundary(const bk_bracket_part *part, uint32_t at) {
    BK_ASSERT(at >= part->from);
    BK_ASSERT(at <= part->end);
    const bool is_word_before = at > part->from && bracket_kinds_is_word(part->line[at - 1U]);
    const bool is_word_after = at < part->end && bracket_kinds_is_word(part->line[at]);
    return is_word_before != is_word_after;
}

static bool bracket_kinds_is_at(
    const bk_bracket_kind *kind, bk_name text, const bk_bracket_part *part, uint32_t at) {
    BK_ASSERT(at < part->end);
    BK_ASSERT(text.size == kind->size);
    if (text.size > part->end - at) return false;
    const bk_name there = {.text = &part->line[at], .size = text.size};
    if (!bk_brackets_is_same_text(there, text)) return false;
    if (kind->is_bound_before && !bracket_kinds_is_boundary(part, at)) return false;
    return !kind->is_bound_after || bracket_kinds_is_boundary(part, at + text.size);
}

uint32_t bk_bracket_next(
    const bk_languages *languages, uint32_t language, bk_bracket_part *part, uint32_t *start) {
    BK_ASSERT(language < languages->count);
    BK_ASSERT(part->from <= part->end);
    const bk_bracket_kinds *kinds = &languages->bracket_kinds;
    const bk_bracket_list *list = &kinds->lists[language];
    for (uint32_t at = part->from; at < part->end; at += 1) {
        const uint8_t byte = part->line[at];
        if (((list->starts[byte / 64U] >> (byte % 64U)) & 1U) == 0) continue;
        for (uint32_t kind = list->first; kind < list->first + list->count; kind += 1) {
            const bk_bracket_kind *own = &kinds->kinds[kind];
            const bk_name text = bk_names_at(&languages->names, own->name);
            if (!bracket_kinds_is_at(own, text, part, at)) continue;
            // Without a bracket for its text in lower case, the rest of the token has none.
            part->from = own->same == BK_BRACKET_NONE ? part->end : at + own->size;
            *start = at;
            BK_ASSERT(part->from > at);
            return own->same;
        }
    }
    part->from = part->end;
    return BK_BRACKET_NONE;
}
