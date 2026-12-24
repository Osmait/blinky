// Any pattern over any text in pieces, with calls of any size. It finds what the model finds.
#include "base/units.h"
#include "base/utf8.h"
#include "features/find.h"
#include "features/find_model.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/pieces.h"
#include "rules/workshop.h"
#include "test.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CALLS_MAX 200000U
#define SLOW_STEPS 2000000U // Of one line: `LINE_STEPS_MAX` of `find.c`.

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static workshop *self = NULL;
    static find_model model;
    static bk_finder find;
    if (self == NULL) self = workshop_open();
    if (size_bytes < 3 || size_bytes > 1024) return -1;
    const bool ignores_case = (data[0] & 1U) != 0;
    const bool has_words = (data[0] & 6U) == 0;
    const uint32_t rest_bytes = (uint32_t)size_bytes - 3U;
    const uint8_t *source = &data[3];
    const uint32_t source_bytes = rest_bytes * data[1] / 256U;
    const find_model_text text = {.text = (const char *)&source[source_bytes],
        .size = rest_bytes - source_bytes,
        .separators = has_words ? "-.()" : NULL};
    if (!bk_utf8_is_valid((const uint8_t *)text.text, text.size)) return 0;
    bk_pattern pattern;
    if (bk_find_compile(&self->shop, source, source_bytes, ignores_case, &pattern) !=
        BK_PATTERN_GOOD) {
        return 0;
    }
    const uint32_t flags = pattern.flags & ~BK_PATTERN_LINE_BY_LINE;
    find_model_text lines = text;
    lines.is_by_lines = flags != pattern.flags;
    bk_pattern plain;
    TEST_CHECK(
        bk_pattern_compile(&self->shop, source, source_bytes, flags, &plain) == BK_PATTERN_GOOD);
    find_model_run(&model, &self->room, &plain, &lines);
    if (model.has_given_up) return 0;
    TEST_CHECK(bk_find_compile(&self->shop, source, source_bytes, ignores_case, &pattern) ==
               BK_PATTERN_GOOD);
    bk_pattern_text put;
    if (!pieces_put((const uint8_t *)text.text, text.size, 1U + (data[0] / 8U), &put)) return 0;
    const bk_word_ends ends = bk_word_ends_of((const uint8_t *)text.separators, has_words ? 4 : 0);
    const bk_finder_options options = {.pattern = &pattern,
        .room = &self->room,
        .ends = has_words ? &ends : NULL,
        .text_start = {put.pieces_start},
        .start = {put.pieces_start},
        .text_end = {put.pieces_start + text.size}};
    bk_finder_open(&find, put.pieces, &options);
    uint32_t count = 0;
    bk_match match;
    bk_search_state state = BK_SEARCH_MORE;
    for (uint32_t call = 0; call < CALLS_MAX && state != BK_SEARCH_END; call += 1) {
        state = bk_finder_next(&find, 1U + (data[2] * 8U), &match);
        if (state != BK_SEARCH_FOUND) continue;
        // It left a line that took too long, and then it goes on with the matches of the next ones.
        const uint32_t start = match.start.at - put.pieces_start;
        while (find.lines_left > 0 && count < model.count && model.starts[count] < start)
            count += 1;
        TEST_CHECK(count < model.count);
        TEST_CHECK(match.start.at - put.pieces_start == model.starts[count]);
        TEST_CHECK(match.end.at - put.pieces_start == model.ends[count]);
        count += 1;
    }
    if (find.lines_left > 0) {
        TEST_CHECK(find.run.steps >= SLOW_STEPS);
        return 0;
    }
    TEST_CHECK(state != BK_SEARCH_END || count == model.count);
    return 0;
}
