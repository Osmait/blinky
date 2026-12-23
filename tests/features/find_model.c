#include "features/find_model.h"

#include "base/utf8.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define STEPS_MAX 200000U

typedef struct model_line {
    const char *text;
    uint32_t size;
    uint32_t start; // In the whole text.
} model_line;

static bool is_separator(const char *separators, char letter) {
    return letter == ' ' || letter == '\t' || (letter != 0 && strchr(separators, letter) != NULL);
}

static bool is_break(char letter) {
    return letter == '\n' || letter == '\r';
}

static bool is_word(const char *separators, const model_line *line, uint32_t start, uint32_t end) {
    if (separators == NULL) return true;
    const char *text = line->text;
    const bool has_letters = end > start;
    bool is_edge = start == 0 || is_separator(separators, text[start - 1U]) ||
                   is_break(text[start - 1U]) ||
                   (has_letters && is_separator(separators, text[start]));
    if (!is_edge) return false;
    is_edge = end == line->size || is_separator(separators, text[end]) || is_break(text[end]) ||
              (has_letters && is_separator(separators, text[end - 1U]));
    return is_edge;
}

// The rules of `Searcher`.
static void line_run(find_model *self, bk_pattern_room *room, const bk_pattern *pattern,
    const char *separators, const model_line *line) {
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    uint32_t from = 0;
    uint32_t last_start = UINT32_MAX;
    uint32_t last_end = UINT32_MAX;
    while (last_end != line->size && from <= line->size) {
        const bk_pattern_text text = {
            .text = (const uint8_t *)line->text, .size_bytes = line->size, .from = from};
        room->steps_left = STEPS_MAX;
        const bk_match_result result = bk_pattern_match(pattern, room, &text, places);
        if (result == BK_MATCH_NONE) return;
        if (result != BK_MATCH_FOUND || self->count == FIND_MODEL_MATCHES_MAX) {
            self->has_given_up = true;
            return;
        }
        const bool is_again = places[0] == last_start && places[1] == last_end;
        last_start = places[0];
        last_end = places[1];
        from = last_end;
        if (is_again) {
            TEST_CHECK(last_start == last_end);
            from += bk_utf8_letter_bytes(&text.text[from], line->size - from);
            continue;
        }
        if (!is_word(separators, line, last_start, last_end)) continue;
        self->starts[self->count] = line->start + last_start;
        self->ends[self->count] = line->start + last_end;
        self->count += 1;
    }
}

void find_model_run(find_model *self, bk_pattern_room *room, const bk_pattern *pattern,
    const find_model_text *text) {
    self->count = 0;
    self->has_given_up = false;
    TEST_CHECK((pattern->flags & BK_PATTERN_LINE_BY_LINE) == 0);
    model_line line = {.text = text->text, .size = text->size};
    if (!text->is_by_lines) {
        line_run(self, room, pattern, text->separators, &line);
        return;
    }
    while (!self->has_given_up) {
        const uint32_t rest = text->size - line.start;
        const char *next = rest > 0 ? memchr(line.text, '\n', rest) : NULL;
        line.size = next == NULL ? rest : (uint32_t)(next - line.text);
        line_run(self, room, pattern, text->separators, &line);
        if (next == NULL) return;
        line.start += line.size + 1U;
        line.text = &text->text[line.start];
    }
}
