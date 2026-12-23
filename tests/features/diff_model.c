#include "features/diff_model.h"

#include "base/result.h"
#include "features/diff.h"
#include "features/diff_check.h"
#include "features/diff_side.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MODEL_TEXT_BYTES_MAX (1U << 13U)
#define MODEL_PIECE_BYTES_MAX 32U

typedef struct model_actions {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} model_actions;

// Zero when there are no more.
static uint32_t action_next(model_actions *actions) {
    if (actions->at == actions->count) return 0;
    actions->at += 1;
    return actions->bytes[actions->at - 1U];
}

// Few and small, so that they are often the same, with all that has its own rule: blanks, capitals,
// digits, separators, line breaks, and letters of several code points.
static const char *const pieces[] = {"\n", "a", "b", "\n", " ", "\t", "fooBar", "x1", ", ", "}",
    "\u00E9", "e\u0301", "\U0001F600", "\U0001F601", "\U0001F468\u200D\U0001F469", "\u3000",
    " \u0301", "\u1112\u1161", "return alpha + beta;\n", "    call(one, two);\n", "\n\n", "Z"};
#define PIECES (sizeof(pieces) / sizeof(pieces[0]))

typedef struct model_text {
    char bytes[MODEL_TEXT_BYTES_MAX + MODEL_PIECE_BYTES_MAX];
    uint32_t size;
} model_text;

static model_text model_texts[BK_DIFF_SIDES];

static void text_add(model_text *text, const char *piece, uint32_t size) {
    if (text->size + size > MODEL_TEXT_BYTES_MAX) return;
    memcpy(&text->bytes[text->size], piece, size);
    text->size += size;
    text->bytes[text->size] = 0;
}

// The first text comes from its pieces. The second one is the first one with some pieces changed,
// or with some of its lines in another place.
static void texts_make(model_actions *actions) {
    model_text *original = &model_texts[0];
    model_text *modified = &model_texts[1];
    static uint8_t chosen[MODEL_TEXT_BYTES_MAX];
    original->size = 0;
    original->bytes[0] = 0;
    modified->size = 0;
    modified->bytes[0] = 0;
    const uint32_t wanted = 4U * (action_next(actions) + 1U);
    uint32_t count = 0;
    while (count < wanted && actions->at < actions->count) {
        chosen[count] = (uint8_t)(action_next(actions) % PIECES);
        count += 1;
    }
    const uint32_t moved = count > 0 ? action_next(actions) % count : 0;
    const uint32_t every = 1U + (action_next(actions) % 16U);
    for (uint32_t at = 0; at < count; at += 1) {
        const char *piece = pieces[chosen[at]];
        text_add(original, piece, (uint32_t)strlen(piece));
        const char *other = pieces[chosen[(at + moved) % count]];
        const uint32_t change = at % every == 0 ? action_next(actions) : 0;
        if (change % 4U != 1U) text_add(modified, other, (uint32_t)strlen(other));
        if (change % 4U == 2U) {
            const char *added = pieces[change / 4U % PIECES];
            text_add(modified, added, (uint32_t)strlen(added));
        }
    }
}

// The same text in a tree with many small blocks.
static bk_document *document_in_pieces(app_memory *memory, const model_text *text) {
    bk_document *document = app_document(memory, "", 1U << 20U);
    uint32_t size = 0;
    char piece[MODEL_PIECE_BYTES_MAX + 8U];
    while (size < text->size) {
        uint32_t end = size + MODEL_PIECE_BYTES_MAX;
        if (end > text->size) end = text->size;
        while (end < text->size && ((uint8_t)text->bytes[end] & 0xC0U) == 0x80U) end += 1;
        memcpy(piece, &text->bytes[size], end - size);
        piece[end - size] = 0;
        app_edit(document, size, size, piece);
        size = end;
    }
    return document;
}

static uint32_t limit_of(model_actions *actions, uint32_t usual) {
    const uint32_t action = action_next(actions);
    return action % 3U == 0 ? 1U + (action / 3U) : usual;
}

static bk_diff_limits limits_of(model_actions *actions, bool are_small) {
    bk_diff_limits limits = bk_diff_usual_limits(MODEL_TEXT_BYTES_MAX, MODEL_TEXT_BYTES_MAX);
    limits.raw_max = MODEL_TEXT_BYTES_MAX;
    limits.parts_max = MODEL_TEXT_BYTES_MAX;
    limits.changes_max = MODEL_TEXT_BYTES_MAX;
    limits.pairs_max = MODEL_TEXT_BYTES_MAX;
    limits.snakes_max = 1U << 17U;
    if (!are_small) return limits;
    limits.units_max = limit_of(actions, limits.units_max);
    limits.changes_max = limit_of(actions, limits.changes_max);
    limits.parts_max = limit_of(actions, limits.parts_max);
    limits.raw_max = limit_of(actions, limits.raw_max);
    limits.pairs_max = limit_of(actions, limits.pairs_max);
    limits.snakes_max = limit_of(actions, limits.snakes_max);
    limits.moves_max = limit_of(actions, limits.moves_max);
    limits.mappings_max = limit_of(actions, limits.mappings_max);
    return limits;
}

// With just the steps that it needs, the answer is the same. With one less, it is late.
static void steps_check(diff_room *room, diff_pair *pair, const bk_diff_result *expected) {
    const uint64_t limit = pair->options.steps_max > 0 ? pair->options.steps_max : UINT64_MAX;
    const uint64_t used = limit - room->diff.steps.left;
    if (expected->is_late || expected->lacks_moves || used < 2U) return;
    pair->options.steps_max = used;
    const bk_diff_result same = diff_run(room, pair, 100000);
    diff_same_check(expected, &same);
    pair->options.steps_max = used - 1U;
    const bk_diff_result less = diff_run(room, pair, 100000);
    TEST_CHECK(less.is_late || less.lacks_moves);
}

void diff_model_run(const uint8_t *bytes, uint32_t bytes_count) {
    model_actions actions = {.bytes = bytes, .count = bytes_count};
    const uint32_t flags = action_next(&actions);
    const uint32_t steps = action_next(&actions);
    const uint32_t work = action_next(&actions);
    const bool has_small_limits = (flags & 32U) != 0;
    const bk_diff_limits limits = limits_of(&actions, has_small_limits);
    texts_make(&actions);
    app_memory memory = {0};
    bk_document *documents[BK_DIFF_SIDES];
    bk_document *others[BK_DIFF_SIDES];
    diff_pair pair = {.options = {.ignores_blanks = (flags & 1U) != 0,
                          .has_parts = (flags & 2U) != 0,
                          .has_moves = (flags & 4U) != 0,
                          .has_raw = (flags & 8U) != 0,
                          .steps_max = (flags & 16U) != 0 ? 1U + ((uint64_t)steps * steps) : 0}};
    diff_pair other = pair;
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const model_text *text = &model_texts[side];
        documents[side] = app_document(&memory, text->bytes, 1U << 20U);
        others[side] = document_in_pieces(&memory, text);
        pair.texts[side] = text->bytes;
        pair.readers[side] = bk_document_reader(documents[side]);
        other.texts[side] = text->bytes;
        other.readers[side] = bk_document_reader(others[side]);
    }
    diff_room room = diff_room_open(&limits);
    const bk_diff_result first = diff_run(&room, &pair, UINT32_MAX);
    diff_copied copy = diff_copy(&first);
    const bool is_same = strcmp(pair.texts[0], pair.texts[1]) == 0;
    const bool is_complete = !first.is_late && !first.is_coarse;
    if (is_same && is_complete) TEST_CHECK(first.changes_count == 0);
    if (!is_same && !pair.options.ignores_blanks) TEST_CHECK(first.changes_count > 0);
    if (pair.options.steps_max == 0) TEST_CHECK(!first.is_late);
    if (!has_small_limits) TEST_CHECK(!first.is_coarse);
    if (!has_small_limits && pair.options.steps_max == 0) TEST_CHECK(!first.lacks_moves);
    const bk_diff_result again = diff_run(&room, &other, 1U + (work * 3U));
    diff_same_check(&copy.result, &again);
    steps_check(&room, &other, &copy.result);
    diff_copy_close(&copy);
    diff_room_close(&room);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        TEST_CHECK(bk_document_destroy(documents[side]) == BK_OK);
        TEST_CHECK(bk_document_destroy(others[side]) == BK_OK);
    }
    TEST_CHECK(memory.alive == 0);
}
