#include "features/completion_model_slow.h"

#include "base/arena.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_text.h"
#include "features/fuzzy.h"
#include "features/fuzzy_text.h"
#include "rules/names.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ITEMS_MAX 48U
#define TEXTS_MAX 400U
#define LINE_MAX 24U
#define ROOM_BYTES (1U << 18U)
#define SOURCES 4U
#define PLACE 6U // Where every list is asked, in units.

typedef struct slow_item {
    bk_completion_proposal proposal;
    uint32_t source;
    uint32_t distance;
    int32_t score;
    bool is_incomplete;
} slow_item;

typedef struct slow {
    const uint8_t *bytes;
    uint32_t bytes_count;
    uint32_t at;
    slow_item items[ITEMS_MAX]; // In their first order.
    uint32_t count;
    uint32_t shown[ITEMS_MAX];
    uint32_t shown_count;
    uint32_t from[ITEMS_MAX];
    uint32_t from_count;
    char line[LINE_MAX + 8U];
    uint32_t line_bytes;
    uint32_t column; // Of the last time that it was filtered.
    char line_before[LINE_MAX + 8U];
    uint32_t line_before_bytes;
    bool is_ready;
    uint32_t next_id;
    bk_completion_model_options options;
    bk_completion_list list;
    bk_completion_model model;
    bk_fuzzy_room fuzzy;
    uint32_t distances[ITEMS_MAX];
} slow;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[ROOM_BYTES];

static uint32_t byte_next(slow *self, uint32_t most) {
    const uint32_t byte = self->at < self->bytes_count ? self->bytes[self->at] : 0;
    self->at += 1;
    return byte % most;
}

static bk_name text_next(slow *self) {
    static const char *const texts[] = {"foo", "Foo", "fooBar", "foobar", "FOOBAR", "f", "getFoo",
        "o", "barFoo", "a_b", "ab", "\u00C9a", "\u00E9a", "\u0130f", "\U0001F600f", "\uE001",
        "\u039F\u03A3", "\u03BF\u03C2", "oof", "of", "    foo", "foo\u00E9"};
    const char *text = texts[byte_next(self, sizeof(texts) / sizeof(texts[0]))];
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

// Order ------------------------------------------------------------------------------------------

// The units of UTF-16 one by one, as JavaScript does.
static int32_t units_compare(bk_name a, bk_name b, bool is_lower) {
    static bk_fuzzy_text left;
    static bk_fuzzy_text right;
    bk_fuzzy_read(&left, a);
    bk_fuzzy_read(&right, b);
    const uint16_t *a_units = is_lower ? left.lower : left.units;
    const uint16_t *b_units = is_lower ? right.lower : right.units;
    const uint32_t a_count = is_lower ? left.lower_count : left.count;
    const uint32_t b_count = is_lower ? right.lower_count : right.count;
    for (uint32_t at = 0; at < a_count && at < b_count; at += 1) {
        if (a_units[at] != b_units[at]) return a_units[at] < b_units[at] ? -1 : 1;
    }
    if (a_count == b_count) return 0;
    return a_count < b_count ? -1 : 1;
}

static int32_t snippets_compare(const slow *self, uint32_t a_kind, uint32_t b_kind) {
    const bool is_a = a_kind == BK_COMPLETION_SNIPPET;
    const bool is_b = b_kind == BK_COMPLETION_SNIPPET;
    if (is_a == is_b) return 0;
    if (self->options.snippets == BK_COMPLETION_SNIPPETS_TOP) return is_a ? -1 : 1;
    if (self->options.snippets == BK_COMPLETION_SNIPPETS_BOTTOM) return is_a ? 1 : -1;
    return 0;
}

static bool is_first_after(const slow *self, const slow_item *a, const slow_item *b) {
    const bk_completion_proposal *left = &a->proposal;
    const bk_completion_proposal *right = &b->proposal;
    int32_t order = snippets_compare(self, left->kind, right->kind);
    if (order == 0) {
        order = units_compare(left->sort.size > 0 ? left->sort : left->label,
            right->sort.size > 0 ? right->sort : right->label, true);
    }
    if (order == 0) order = units_compare(left->label, right->label, false);
    if (order == 0) return left->kind > right->kind;
    return order > 0;
}

static void first_order(slow *self) {
    for (uint32_t at = 1; at < self->count; at += 1) {
        const slow_item item = self->items[at];
        uint32_t to = at;
        while (to > 0 && is_first_after(self, &self->items[to - 1U], &item)) {
            self->items[to] = self->items[to - 1U];
            to -= 1U;
        }
        self->items[to] = item;
    }
}

static bool is_shown_after(const slow *self, uint32_t a, uint32_t b) {
    const slow_item *left = &self->items[a];
    const slow_item *right = &self->items[b];
    const int32_t order = snippets_compare(self, left->proposal.kind, right->proposal.kind);
    if (order != 0) return order > 0;
    if (left->score != right->score) return left->score < right->score;
    return left->distance > right->distance;
}

// The filter -------------------------------------------------------------------------------------

static bool is_match(slow *self, slow_item *item) {
    static bk_fuzzy_pattern pattern;
    static bk_fuzzy_text word;
    const uint32_t start = item->proposal.range_insert.start;
    const bk_name line = {.text = (const uint8_t *)self->line, .size = self->line_bytes};
    item->score = -100;
    if (self->column <= start) return true;
    const uint32_t units = self->column - start;
    const uint32_t from = bk_completion_text_from_end(line, units);
    const bk_name typed = {.text = &line.text[from], .size = line.size - from};
    uint32_t blanks = 0;
    while (start + blanks < PLACE && blanks < typed.size && typed.text[blanks] == ' ') blanks += 1;
    if (blanks >= units) return true;
    const bool is_graceful = self->options.is_graceful;
    bk_fuzzy_pattern_read(&pattern, typed, true);
    const bool has_filter = item->proposal.filter.text != NULL;
    bk_fuzzy_read(&word, has_filter ? item->proposal.filter : item->proposal.label);
    const bk_fuzzy_ask ask = {.word = &word,
        .pattern_start = blanks,
        .options = {.is_weak_allowed = self->options.is_weak_allowed, .is_whole_better = true}};
    return is_graceful ? bk_fuzzy_graceful(&self->fuzzy, &pattern, &ask, true, &item->score, NULL)
                       : bk_fuzzy_score(&self->fuzzy, &pattern.text, &ask, &item->score, NULL);
}

static void slow_filter(slow *self, bool is_forced) {
    const uint32_t before = self->column;
    const bool is_same_line = self->line_bytes == self->line_before_bytes &&
                              memcmp(self->line, self->line_before, self->line_bytes) == 0;
    const bk_name line = {.text = (const uint8_t *)self->line, .size = self->line_bytes};
    self->column = bk_completion_text_units(line);
    if (!is_forced && self->is_ready && before == self->column && is_same_line) return;
    const bool is_all = is_forced || !self->is_ready || self->column <= before;
    self->from_count = is_all ? self->count : self->shown_count;
    for (uint32_t at = 0; at < self->from_count; at += 1) {
        self->from[at] = is_all ? at : self->shown[at];
    }
    self->shown_count = 0;
    for (uint32_t at = 0; at < self->from_count; at += 1) {
        const uint32_t index = self->from[at];
        if (!is_match(self, &self->items[index])) continue;
        uint32_t to = self->shown_count;
        while (to > 0 && is_shown_after(self, self->shown[to - 1U], index)) {
            self->shown[to] = self->shown[to - 1U];
            to -= 1U;
        }
        self->shown[to] = index;
        self->shown_count += 1U;
    }
    memcpy(self->line_before, self->line, self->line_bytes);
    self->line_before_bytes = self->line_bytes;
    self->is_ready = true;
}

// Both -------------------------------------------------------------------------------------------

static void texts_are_same(bk_name a, bk_name b) {
    TEST_CHECK(a.size == b.size);
    TEST_CHECK(a.size == 0 || memcmp(a.text, b.text, a.size) == 0);
}

static void lists_are_same(const slow *self) {
    TEST_CHECK(self->list.count == self->count);
    for (uint32_t at = 0; at < self->count; at += 1) {
        const bk_completion_proposal *proposal = &self->items[at].proposal;
        TEST_CHECK(self->list.items[at].id == proposal->id);
        TEST_CHECK(self->list.items[at].source == self->items[at].source);
        texts_are_same(bk_completion_item_label(&self->list, at), proposal->label);
        texts_are_same(bk_completion_item_insert(&self->list, at), proposal->insert);
        texts_are_same(bk_completion_item_filter(&self->list, at),
            proposal->filter.text != NULL ? proposal->filter : proposal->label);
    }
}

static void answers_are_same(slow *self) {
    TEST_CHECK(self->model.shown_count == self->shown_count);
    uint64_t incomplete = 0;
    for (uint32_t at = 0; at < self->from_count; at += 1) {
        const slow_item *item = &self->items[self->from[at]];
        if (item->is_incomplete) incomplete |= UINT64_C(1) << item->source;
    }
    TEST_CHECK(bk_completion_model_incomplete(&self->model) == incomplete);
    for (uint32_t at = 0; at < self->shown_count; at += 1) {
        TEST_CHECK(bk_completion_model_item(&self->model, at) == self->shown[at]);
        TEST_CHECK(
            bk_completion_model_score(&self->model, at) == self->items[self->shown[at]].score);
        uint32_t places[BK_FUZZY_LETTERS_MAX];
        uint32_t count = 0;
        bk_completion_model_places(&self->model, at, places, &count);
        const bk_name label = self->items[self->shown[at]].proposal.label;
        for (uint32_t place = 0; place < count; place += 1) {
            TEST_CHECK(places[place] < label.size);
            TEST_CHECK((label.text[places[place]] & 0xC0U) != 0x80U);
            TEST_CHECK(place == 0 || places[place - 1U] < places[place]);
        }
    }
}

static void step_filter(slow *self, bool is_forced) {
    const bk_name text = {.text = (const uint8_t *)self->line, .size = self->line_bytes};
    const bk_completion_line line = {.text = text, .column = bk_completion_text_units(text)};
    if (is_forced) {
        bk_completion_model_filter_all(&self->model, &line);
    } else {
        bk_completion_model_filter(&self->model, &line);
    }
    slow_filter(self, is_forced);
    answers_are_same(self);
}

static uint32_t texts_size(const bk_completion_proposal *proposal) {
    const bk_name sort = proposal->sort.size > 0 ? proposal->sort : proposal->label;
    // As much as it may take. What it takes less is seen by how many fit in the end.
    return (proposal->label.size * 2U) + proposal->filter.size + (sort.size * 3U) +
           proposal->insert.size;
}

static void step_add(slow *self, uint32_t source, bool is_incomplete) {
    slow_item item = {.source = source, .is_incomplete = is_incomplete};
    bk_completion_proposal *proposal = &item.proposal;
    const uint32_t start = byte_next(self, PLACE + 1U);
    *proposal = (bk_completion_proposal){.label = text_next(self),
        .insert = text_next(self),
        .kind = byte_next(self, 3) == 0 ? BK_COMPLETION_SNIPPET : BK_COMPLETION_TEXT,
        .range_insert = {.start = start, .end = PLACE},
        .range_replace = {.start = start, .end = PLACE + byte_next(self, 3)},
        .has_range = true,
        .id = self->next_id};
    if (byte_next(self, 3) == 0) proposal->filter = text_next(self);
    if (byte_next(self, 3) == 0) proposal->sort = text_next(self);
    const bk_completion_add add = {.source = source,
        .is_incomplete = is_incomplete,
        .place = PLACE,
        .word_start = PLACE,
        .word_end = PLACE};
    const bool has_room = self->count < ITEMS_MAX &&
                          texts_size(proposal) <= TEXTS_MAX - self->list.texts_used;
    const uint32_t missing = self->list.missing_count;
    const bool is_in = bk_completion_list_add(&self->list, &add, proposal);
    TEST_CHECK(is_in || !has_room);
    TEST_CHECK(self->list.missing_count == missing + (is_in ? 0U : 1U));
    self->next_id += 1;
    if (!is_in) return;
    self->items[self->count] = item;
    self->count += 1;
}

// Asks some sources again: the others keep what matched, as `providerItemsToReuse`.
static void step_ask(slow *self) {
    static slow_item kept[ITEMS_MAX];
    const uint32_t asked = 1U + byte_next(self, (1U << SOURCES) - 1U);
    uint32_t count = 0;
    if (self->is_ready) {
        for (uint32_t source = 0; source < SOURCES; source += 1) {
            for (uint32_t at = 0; at < self->from_count; at += 1) {
                const slow_item *item = &self->items[self->from[at]];
                if (item->source != source || ((asked >> source) & 1U) != 0) continue;
                kept[count] = *item;
                count += 1;
            }
        }
        bk_completion_model_keep(&self->model, ~(uint64_t)asked);
        memcpy(self->items, kept, count * sizeof(kept[0]));
    } else {
        bk_completion_list_keep(&self->list, 0, NULL, self->list.count);
    }
    self->count = count;
    lists_are_same(self);
    for (uint32_t source = 0; source < SOURCES; source += 1) {
        if (((asked >> source) & 1U) == 0) continue;
        const bool is_incomplete = byte_next(self, 2) == 0;
        for (uint32_t left = byte_next(self, 9); left > 0; left -= 1) {
            step_add(self, source, is_incomplete);
        }
    }
    const uint32_t snippets = byte_next(self, BK_COMPLETION_SNIPPETS_NONE);
    self->options = (bk_completion_model_options){.snippets = (bk_completion_snippets)snippets,
        .is_graceful = byte_next(self, 2) == 0,
        .is_weak_allowed = byte_next(self, 2) == 0};
    first_order(self);
    bk_completion_list_sort(&self->list, self->options.snippets);
    lists_are_same(self);
    const bool has_distances = byte_next(self, 2) == 0;
    for (uint32_t at = 0; at < self->count; at += 1) {
        self->items[at].distance = has_distances ? byte_next(self, 3) : 0;
        self->distances[at] = self->items[at].distance;
    }
    bk_completion_model_open(&self->model, &self->options, has_distances ? self->distances : NULL);
    self->is_ready = false;
    self->shown_count = 0;
    step_filter(self, false);
}

static void step_type(slow *self) {
    static const char *const letters[] = {"f", "o", "O", "F", "b", "a", "r", " ", "\u00E9", "_"};
    const char *letter = letters[byte_next(self, sizeof(letters) / sizeof(letters[0]))];
    const uint32_t size = (uint32_t)strlen(letter);
    if (self->line_bytes + size > LINE_MAX) return;
    memcpy(&self->line[self->line_bytes], letter, size);
    self->line_bytes += size;
}

static void step_erase(slow *self) {
    const bk_name line = {.text = (const uint8_t *)self->line, .size = self->line_bytes};
    self->line_bytes = bk_completion_text_from_end(line, 1);
}

void completion_model_slow_run(const uint8_t *bytes, uint32_t bytes_count) {
    static slow self;
    self = (slow){.bytes = bytes, .bytes_count = bytes_count};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    self.list = bk_completion_list_create(&arena, ITEMS_MAX, TEXTS_MAX);
    bk_completion_model_create(&self.model, &arena, &self.list);
    self.fuzzy = bk_fuzzy_room_create(&arena);
    memcpy(self.line, "   x f", PLACE);
    self.line_bytes = PLACE;
    step_ask(&self);
    while (self.at < bytes_count) {
        switch (byte_next(&self, 10)) {
        case 0:
            step_ask(&self);
            break;
        case 1:
        case 2:
            step_erase(&self);
            break;
        case 3:
            step_filter(&self, true);
            break;
        default:
            step_type(&self);
            break;
        }
        step_filter(&self, false);
    }
}
