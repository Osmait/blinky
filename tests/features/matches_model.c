#include "features/matches_model.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "features/matches.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/search.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define TEXT "0123456789abcdefghijklmnopqrstuvwxyz\n0123456789\n\nabcdef"
#define MATCHES_MAX 12U
#define TEXT_BYTES_MAX 1024U

static bool place_is_reached(bk_match_place place, uint32_t start) {
    return start > place.byte || (start == place.byte && !place.is_past);
}

void matches_model_check(const bk_matches *matches, bk_match_place place, const bk_match *range) {
    const uint32_t count = bk_matches_count(matches);
    uint32_t before = count == 0 ? BK_MATCHES_NONE : count - 1U;
    uint32_t after = count == 0 ? BK_MATCHES_NONE : 0;
    uint32_t same = BK_MATCHES_NONE;
    uint32_t touching = BK_MATCHES_NONE;
    uint32_t rank = 0;
    for (uint32_t turn = count; turn > 0; turn -= 1) {
        const uint32_t index = turn - 1U;
        const bk_match match = bk_matches_at(matches, index);
        const uint32_t start = match.start.at;
        const uint32_t end = match.end.at;
        if (place_is_reached(place, start)) after = index;
        if (start == range->start.at && end == range->end.at) same = index;
        if (end >= range->start.at && start <= range->end.at) touching = index;
        if (start < range->start.at || (start == range->start.at && end < range->end.at)) rank += 1;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        if (bk_matches_at(matches, index).end.at <= place.byte) before = index;
    }
    TEST_CHECK(bk_matches_before(matches, place) == before);
    TEST_CHECK(bk_matches_after(matches, place) == after);
    TEST_CHECK(bk_matches_find(matches, range) == same);
    TEST_CHECK(bk_matches_touching(matches, range) == touching);
    TEST_CHECK(bk_matches_rank(matches, range) == rank);
}

// Some matches in order, which may be empty or touch each other.
static void model_fill(bk_matches *matches, const uint8_t *data, uint32_t size, uint32_t end) {
    bk_matches_start(matches);
    uint32_t at = 0;
    uint32_t count = 0;
    for (uint32_t index = 0; index < size && at <= end; index += 1) {
        const uint32_t start = at + (data[index] & 7U);
        const uint32_t last = start + (data[index] >> 5U);
        if (last > end) break;
        const bk_match match = {.start = {start}, .end = {last}};
        const bool is_added = bk_matches_add(matches, &match);
        TEST_CHECK(is_added == (count < MATCHES_MAX));
        if (is_added) count += 1;
        at = last + (last == start ? 1U : 0U);
    }
    bk_matches_show(matches);
    TEST_CHECK(bk_matches_count(matches) == count);
}

void matches_model_play(const uint8_t *data, uint32_t size) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[8192];
    bk_memory_allow(memory, sizeof(memory)); // The one before left it closed.
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_matches matches = bk_matches_create(&arena, MATCHES_MAX);
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, TEXT, TEXT_BYTES_MAX);
    TEST_CHECK(bk_matches_attach(&matches, document) == BK_OK);
    uint32_t end = (uint32_t)sizeof(TEXT) - 1U;
    static const char *const texts[] = {"", "x", "\n", "yy", "a\nb"};
    static const uint32_t sizes[] = {0, 1, 1, 2, 3};
    for (uint32_t at = 0; at + 4U <= size; at += 4) {
        const uint8_t *step = &data[at];
        const uint32_t start = ((uint32_t)step[1] * (end + 1U)) >> 8U;
        uint32_t last = start + (step[2] & 15U);
        if (last > end) last = end;
        const uint32_t text = step[3] % 5U;
        if (step[0] % 4U == 0) {
            const uint32_t rest = size - at < 16U ? size - at : 16U;
            model_fill(&matches, step, rest, end);
        } else if (step[0] % 4U == 1U && end + 3U < TEXT_BYTES_MAX) {
            app_edit(document, start, last, texts[text]);
            end = end - (last - start) + sizes[text];
            last = start;
        }
        const bk_match range = {.start = {start}, .end = {last}};
        const bk_match_place place = {.byte = start, .is_past = (step[0] & 64U) != 0};
        matches_model_check(&matches, place, &range);
        const uint32_t count = bk_matches_count(&matches);
        if (count > 0) {
            // And with one that is there.
            const bk_match there = bk_matches_at(&matches, step[2] % count);
            matches_model_check(&matches, (bk_match_place){.byte = there.end.at}, &there);
        }
    }
    bk_matches_start(&matches);
    bk_matches_show(&matches);
    bk_matches_detach(&matches, document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    TEST_CHECK(app.alive == 0);
}
