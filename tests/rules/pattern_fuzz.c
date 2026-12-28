// Any pattern over any text. It ends, it does not touch what is not its own, and the marks, the
// pieces and the stops in the middle change nothing but the time.
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_hint.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/pieces.h"
#include "rules/workshop.h"
#include "test.h"

#include "base/grapheme.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define STEPS 20000U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

// Another text after the last letter that it looked at has the same answer.
static void reach_check(workshop *self, const bk_pattern *pattern, const bk_pattern_text *text,
    bk_match_result result, const uint32_t *places) {
    static const char *const ends[] = {"", "a", "\"", "\n", " b1", "\xC3\xA9)", "\xCC\x81"};
    static uint8_t other[4096 + 16];
    uint32_t kept = self->room_small.reach;
    TEST_CHECK(kept <= text->size_bytes);
    if (kept == text->size_bytes) return;
    kept += 1;
    while (kept < text->size_bytes && bk_utf8_is_tail(text->text[kept])) kept += 1;
    memcpy(other, text->text, kept);
    for (uint32_t end = 0; end < sizeof(ends) / sizeof(ends[0]); end += 1) {
        const uint32_t size = (uint32_t)strlen(ends[end]);
        memcpy(&other[kept], ends[end], size);
        const bk_pattern_text changed = {
            .text = other, .size_bytes = kept + size, .is_anchored = true};
        uint32_t found[2U * BK_PATTERN_GROUPS_MAX];
        self->room_small.steps_left = STEPS;
        const bk_match_result again = bk_pattern_match(pattern, &self->room_small, &changed, found);
        if (again == BK_MATCH_GAVE_UP) continue;
        TEST_CHECK(again == result);
        const size_t bytes = sizeof(uint32_t) * 2U * pattern->groups;
        TEST_CHECK(again == BK_MATCH_NONE || memcmp(found, places, bytes) == 0);
    }
}

// Whether a place is not in the middle of a letter with its marks.
static bool place_is_whole(const uint8_t *text, uint32_t size, uint32_t place) {
    bk_grapheme state = {0};
    TEST_CHECK(place <= size);
    if (place == 0 || place == size || text[place] < 0x80) return true;
    for (uint32_t at = 0; at < place;) {
        (void)bk_grapheme_next(&state, bk_utf8_point(&text[at]));
        at += bk_utf8_letter_bytes(&text[at], size - at);
    }
    return bk_grapheme_next(&state, bk_utf8_point(&text[place]));
}

// Letters, digits, and two scripts.
static uint32_t word_kind(void *context, uint32_t letter) {
    TEST_CHECK(context == NULL);
    TEST_CHECK(letter <= BK_PATTERN_POINT_MAX);
    if (letter >= '0' && letter <= '9') return 1;
    if ((letter | 0x20U) >= 'a' && (letter | 0x20U) <= 'z') return 2;
    return letter < 0x80U ? 0U : 3U + (letter % 2U);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static workshop *self = NULL;
    if (self == NULL) self = workshop_open();
    if (size_bytes < 2 || size_bytes > 4096) return -1;
    uint32_t flags = data[0] % 128U;
    if ((flags & BK_PATTERN_LINE_BY_LINE) != 0) flags &= ~BK_PATTERN_LINES;
    const uint32_t rest_bytes = (uint32_t)size_bytes - 2U;
    const uint32_t source_bytes = rest_bytes * data[1] / 256U;
    const uint8_t *text = &data[2U + source_bytes];
    const uint32_t text_bytes = rest_bytes - source_bytes;
    bk_pattern pattern;
    if (bk_pattern_compile(&self->shop, &data[2], source_bytes, flags, &pattern) !=
        BK_PATTERN_GOOD) {
        return 0;
    }
    if (!bk_utf8_is_valid(text, text_bytes)) return 0;
    pattern.words = (bk_pattern_words){.kind = word_kind};
    uint32_t places[3][2U * BK_PATTERN_GROUPS_MAX];
    bk_match_result results[3];
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        bk_pattern_room *room = turn == 0 ? &self->room : &self->room_small;
        room->steps_left = STEPS;
        const bk_pattern_text where = {.text = text, .size_bytes = text_bytes};
        results[turn] = bk_pattern_match(&pattern, room, &where, places[turn]);
    }
    if (results[0] == BK_MATCH_GAVE_UP || results[1] == BK_MATCH_GAVE_UP) return 0;
    TEST_CHECK(results[0] == results[1]);
    bk_pattern_text put = {.text = text, .size_bytes = text_bytes};
    if (text_bytes < 512) (void)pieces_put(text, text_bytes, 1U + (data[0] / 32U), &put);
    // What one start leaves for the next ones changes nothing either.
    bk_pattern_room_forget(&self->room);
    for (uint32_t at = 0; at <= text_bytes && text_bytes < 512; at += 1) {
        if (at < text_bytes && bk_utf8_is_tail(text[at])) continue;
        bk_pattern_text rest = {
            .text = &text[at], .size_bytes = text_bytes - at, .is_anchored = true};
        uint32_t rests[2][2U * BK_PATTERN_GROUPS_MAX];
        self->room_small.steps_left = STEPS;
        const bk_match_result alone = bk_pattern_match(
            &pattern, &self->room_small, &rest, rests[0]);
        if (alone != BK_MATCH_GAVE_UP) reach_check(self, &pattern, &rest, alone, rests[0]);
        rest.is_rest = true;
        self->room.steps_left = STEPS;
        const bk_match_result next = bk_pattern_match(&pattern, &self->room, &rest, rests[1]);
        if (alone == BK_MATCH_GAVE_UP || next == BK_MATCH_GAVE_UP) continue;
        TEST_CHECK(alone == next);
        const size_t size = sizeof(uint32_t) * 2U * pattern.groups;
        TEST_CHECK(alone == BK_MATCH_NONE || memcmp(rests[0], rests[1], size) == 0);
    }
    // With a hint it goes over the same places faster.
    pattern.hint = bk_pattern_hint_find(&self->shop, &pattern);
    pattern.has_hint = true;
    bk_pattern_run run;
    bk_pattern_run_open(&run, &pattern, &self->room, &put, places[2]);
    do {
        results[2] = bk_pattern_run_go(&run, 1U + (data[1] % 32U));
    } while (results[2] == BK_MATCH_MORE);
    TEST_CHECK(results[0] == results[2]);
    if (results[0] == BK_MATCH_NONE) return 0;
    if ((flags & BK_PATTERN_WHOLE_LETTERS) != 0 && places[0][0] == places[0][1]) {
        TEST_CHECK(place_is_whole(text, text_bytes, places[0][0]));
    }
    TEST_CHECK(memcmp(places[0], places[1], sizeof(uint32_t) * 2U * pattern.groups) == 0);
    TEST_CHECK(memcmp(places[0], places[2], sizeof(uint32_t) * 2U * pattern.groups) == 0);
    for (uint32_t index = 0; index < 2U * pattern.groups; index += 1) {
        TEST_CHECK(places[0][index] <= text_bytes || places[0][index] == BK_PLACE_NONE);
    }
    return 0;
}
