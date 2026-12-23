#include "features/completion_model.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "features/completion_list.h"
#include "features/completion_order.h"
#include "features/completion_text.h"
#include "features/fuzzy.h"
#include "features/fuzzy_text.h"
#include "rules/names.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MODEL_GRACEFUL_MAX 2000U // With more, letters are not swapped.
#define MODEL_NO_WORD (-100)     // The score of everything when nothing is written.
#define MODEL_DISTANCE_BITS 22U
#define MODEL_SCORE_MAX INT16_MAX

// What an order says: first whether it is a snippet that goes last, then the score, and then how
// far it is. The lowest goes first.
static uint64_t model_key(bool is_late, int32_t score, uint32_t distance) {
    BK_ASSERT(score >= INT16_MIN);
    BK_ASSERT(score <= MODEL_SCORE_MAX);
    BK_ASSERT(distance < (1U << MODEL_DISTANCE_BITS));
    const uint64_t worse = (uint64_t)((int64_t)MODEL_SCORE_MAX - score);
    return ((uint64_t)is_late << (MODEL_DISTANCE_BITS + 16U)) | (worse << MODEL_DISTANCE_BITS) |
           distance;
}

void bk_completion_model_create(
    bk_completion_model *model, bk_arena *arena, bk_completion_list *list) {
    BK_ASSERT(list != NULL);
    BK_ASSERT(list->count_max > 0);
    *model = (bk_completion_model){.list = list};
    model->fuzzy = bk_fuzzy_room_create(arena);
    const uint64_t count = list->count_max;
    model->own = bk_arena_take(arena, count * sizeof(uint32_t), alignof(uint32_t));
    model->line = bk_arena_take(arena, BK_COMPLETION_LINE_BYTES_MAX, 1);
}

void bk_completion_model_open(bk_completion_model *model,
    const bk_completion_model_options *options, const uint32_t *distances) {
    BK_ASSERT(options->snippets <= BK_COMPLETION_SNIPPETS_NONE);
    BK_ASSERT(model->own != NULL);
    model->options = *options;
    model->distances = distances;
    model->shown = model->own;
    model->from = model->list->order;
    model->spare = model->list->spare;
    model->shown_count = 0;
    model->from_count = 0;
    model->line_bytes = 0;
    model->column = 0;
    model->is_from_all = true;
    model->is_ready = false;
    for (uint32_t source = 0; source < BK_COMPLETION_SOURCES_MAX; source += 1U) {
        model->sources[source] = (bk_completion_source){.count = 0};
    }
}

// Reads the last units before the cursor, up to so many blanks of which do not count.
static void model_pattern(bk_completion_model *model, uint32_t units) {
    const bk_name line = {.text = model->line, .size = model->line_bytes};
    BK_ASSERT(units > 0);
    BK_ASSERT(model->line_bytes <= BK_COMPLETION_LINE_BYTES_MAX);
    if (model->pattern_units == units) return;
    const uint32_t start = bk_completion_text_from_end(line, units);
    const bk_name word = {.text = &model->line[start], .size = model->line_bytes - start};
    // A word that starts before what is kept is not known, and nothing matches.
    const bool is_cut = model->line_bytes == BK_COMPLETION_LINE_BYTES_MAX && start == 0;
    bk_fuzzy_pattern_read(
        &model->pattern, is_cut ? (bk_name){.text = word.text} : word, model->is_graceful_now);
    uint32_t blanks = 0;
    while (blanks < word.size && (word.text[blanks] == ' ' || word.text[blanks] == '\t')) {
        blanks += 1U;
    }
    model->pattern_units = units;
    model->pattern_blanks = blanks;
    model->pattern_start = UINT32_MAX;
}

static bool model_match(
    bk_completion_model *model, bk_name word, int32_t *score, bk_fuzzy_places *places) {
    const bk_fuzzy_ask ask = {.word = &model->word,
        .pattern_start = model->pattern_start,
        .options = {.is_weak_allowed = model->options.is_weak_allowed, .is_whole_better = true}};
    BK_ASSERT(model->pattern_units > 0);
    BK_ASSERT(ask.pattern_start < model->pattern_units);
    bk_fuzzy_read(&model->word, word);
    if (model->is_graceful_now) {
        return bk_fuzzy_graceful(&model->fuzzy, &model->pattern, &ask, true, score, places);
    }
    return bk_fuzzy_score(&model->fuzzy, &model->pattern.text, &ask, score, places);
}

// Reads the word that an item is compared with. False if there is nothing to compare.
static bool model_word(bk_completion_model *model, const bk_completion_item *item) {
    BK_ASSERT(model->list->count > 0);
    BK_ASSERT(model->from_count > 0);
    if (model->column <= item->start) return false;
    const uint32_t units = model->column - item->start;
    model_pattern(model, units);
    // Blanks do not count until where the list was asked.
    const uint32_t before = item->place > item->start ? item->place - item->start : 0;
    const uint32_t start = before < model->pattern_blanks ? before : model->pattern_blanks;
    if (start >= units) return false;
    if (model->pattern_start != start) {
        model->pattern_start = start;
        const uint32_t count = model->pattern.text.count;
        model->pattern_letters = bk_fuzzy_letters_from(
            &model->pattern.text, start < count ? start : count);
    }
    return true;
}

static bool model_score(bk_completion_model *model, uint32_t index, int32_t *score) {
    const bk_completion_item *item = &model->list->items[index];
    BK_ASSERT(index < model->list->count);
    BK_ASSERT(score != NULL);
    *score = MODEL_NO_WORD;
    if (!model_word(model, item)) return true;
    // Most of them end here: they lack a letter.
    if ((model->pattern_letters & ~item->letters) != 0) return false;
    return model_match(model, bk_completion_item_filter(model->list, index), score, NULL);
}

static void model_line(bk_completion_model *model, const bk_completion_line *line) {
    BK_ASSERT(line->text.size <= BK_COMPLETION_LINE_BYTES_MAX);
    BK_ASSERT(line->text.text != NULL || line->text.size == 0);
    bk_memory_copy(model->line, line->text.text, line->text.size);
    model->line_bytes = line->text.size;
    model->column = line->column;
    model->pattern_units = 0;
}

static void model_run(bk_completion_model *model, const bk_completion_line *line, bool is_all) {
    bk_completion_list *list = model->list;
    BK_ASSERT(list->count <= list->count_max);
    BK_ASSERT(model->shown_count <= list->count);
    model_line(model, line);
    if (!is_all) {
        uint32_t *shown = model->shown;
        model->shown = model->from;
        model->from = shown;
    }
    model->is_from_all = is_all;
    model->from_count = is_all ? list->count : model->shown_count;
    const uint32_t looked_at = model->from_count + (is_all ? list->invalid_count : 0U);
    model->is_graceful_now = model->options.is_graceful && looked_at <= MODEL_GRACEFUL_MAX;
    for (uint32_t source = 0; source < BK_COMPLETION_SOURCES_MAX; source += 1U) {
        model->sources[source] = (bk_completion_source){.count = 0};
    }
    const bool is_top = model->options.snippets == BK_COMPLETION_SNIPPETS_TOP;
    const bool is_bottom = model->options.snippets == BK_COMPLETION_SNIPPETS_BOTTOM;
    uint32_t count = 0;
    for (uint32_t at = 0; at < model->from_count; at += 1U) {
        const uint32_t index = is_all ? at : model->from[at];
        const bk_completion_item *item = &list->items[index];
        bk_completion_source *source = &model->sources[item->source];
        if (source->count == 0) {
            source->is_incomplete = (item->flags & BK_COMPLETION_IS_INCOMPLETE) != 0;
        }
        source->count += 1U;
        int32_t score = 0;
        if (!model_score(model, index, &score)) continue;
        const bool is_snippet = item->kind == BK_COMPLETION_SNIPPET;
        const uint32_t distance = model->distances == NULL ? 0U : model->distances[index];
        list->keys[index] = model_key(
            is_top ? !is_snippet : is_bottom && is_snippet, score, distance);
        model->shown[count] = index;
        count += 1U;
    }
    uint32_t *ordered = bk_completion_order_keys(list->keys, model->shown, model->spare, count);
    if (ordered != model->shown) {
        model->spare = model->shown;
        model->shown = ordered;
    }
    model->shown_count = count;
    model->is_ready = true;
}

void bk_completion_model_filter(bk_completion_model *model, const bk_completion_line *line) {
    BK_ASSERT(line->text.size <= BK_COMPLETION_LINE_BYTES_MAX);
    BK_ASSERT(model->shown != NULL);
    const bk_name before = {.text = model->line, .size = model->line_bytes};
    const bool is_same = model->is_ready && model->column == line->column &&
                         bk_completion_text_is_same(before, line->text);
    if (is_same) return;
    model_run(model, line, !model->is_ready || line->column <= model->column);
}

void bk_completion_model_filter_all(bk_completion_model *model, const bk_completion_line *line) {
    BK_ASSERT(line->text.size <= BK_COMPLETION_LINE_BYTES_MAX);
    BK_ASSERT(model->shown != NULL);
    model_run(model, line, true);
}

uint32_t bk_completion_model_item(const bk_completion_model *model, uint32_t at) {
    BK_ASSERT(model->is_ready);
    BK_ASSERT(at < model->shown_count);
    return model->shown[at];
}

int32_t bk_completion_model_score(const bk_completion_model *model, uint32_t at) {
    const uint64_t key = model->list->keys[bk_completion_model_item(model, at)];
    const int32_t worse = (int32_t)((key >> MODEL_DISTANCE_BITS) & UINT16_MAX);
    BK_ASSERT(model->is_ready);
    BK_ASSERT(worse <= UINT16_MAX);
    return MODEL_SCORE_MAX - worse;
}

// The byte where each unit starts, for the ones that matched, that go from the last to the first.
static void model_bytes(
    bk_name label, const bk_fuzzy_places *units, uint32_t *places, uint32_t *count) {
    BK_ASSERT(units->count <= BK_FUZZY_LETTERS_MAX);
    BK_ASSERT(*count == 0);
    uint32_t left = units->count;
    uint32_t unit = 0;
    for (uint32_t byte = 0; byte < label.size && left > 0; byte += 1U) {
        // A letter of two units starts by a byte that counts twice, and the others do not count.
        const uint8_t first = label.text[byte];
        if ((first & 0xC0U) == 0x80U) continue;
        unit += first >= 0xF0U ? 2U : 1U;
        bool is_in = false;
        while (left > 0 && units->at[left - 1U] < unit) {
            left -= 1U;
            is_in = true;
        }
        if (is_in) {
            places[*count] = byte;
            *count += 1U;
        }
    }
}

void bk_completion_model_places(
    bk_completion_model *model, uint32_t at, uint32_t *places, uint32_t *count) {
    const uint32_t index = bk_completion_model_item(model, at);
    const bk_completion_item *item = &model->list->items[index];
    const bk_name label = bk_completion_item_label(model->list, index);
    bk_fuzzy_places units = {.count = 0};
    BK_ASSERT(places != NULL);
    BK_ASSERT(count != NULL);
    *count = 0;
    if (!model_word(model, item)) return;
    if ((item->flags & BK_COMPLETION_IS_ALIKE) != 0) {
        int32_t score = 0;
        const bool is_match = model_match(
            model, bk_completion_item_filter(model->list, index), &score, &units);
        BK_ASSERT(is_match);
        BK_ASSERT(score == bk_completion_model_score(model, at));
    } else {
        // It matched by another text, so the label has what it has.
        bk_fuzzy_read(&model->word, label);
        const bk_fuzzy_ask ask = {.word = &model->word, .pattern_start = model->pattern_start};
        (void)bk_fuzzy_any(&model->fuzzy, &model->pattern.text, &ask, &units);
    }
    model_bytes(label, &units, places, count);
}

uint64_t bk_completion_model_incomplete(const bk_completion_model *model) {
    uint64_t sources = 0;
    BK_ASSERT(model->is_ready);
    BK_ASSERT(model->from_count <= model->list->count);
    for (uint32_t source = 0; source < BK_COMPLETION_SOURCES_MAX; source += 1U) {
        if (model->sources[source].is_incomplete) sources |= UINT64_C(1) << source;
    }
    return sources;
}

void bk_completion_model_keep(bk_completion_model *model, uint64_t sources) {
    bk_completion_list *list = model->list;
    BK_ASSERT(model->is_ready);
    BK_ASSERT(model->from_count <= list->count);
    model->is_ready = false;
    if (model->is_from_all) {
        bk_completion_list_keep(list, sources, NULL, list->count);
        return;
    }
    // The list writes over its own two.
    if (model->from != model->own) {
        bk_memory_copy(model->own, model->from, (uint64_t)model->from_count * sizeof(uint32_t));
    }
    bk_completion_list_keep(list, sources, model->own, model->from_count);
}
