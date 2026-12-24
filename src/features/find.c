#include "features/find.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_hint.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The same limit as the colours have for a line.
#define LINE_STEPS_MAX 2000000U
#define WORD_STEPS 4U // Looking at both ends of a word.

bool bk_find_has_breaks(const uint8_t *source, uint32_t source_bytes) {
    BK_ASSERT(source != NULL);
    BK_ASSERT(source_bytes > 0);
    for (uint32_t at = 0; at < source_bytes; at += 1) {
        if (source[at] == '\n') return true;
        if (source[at] != '\\') continue;
        at += 1;
        if (at == source_bytes) return false;
        if (source[at] == 'n' || source[at] == 'r' || source[at] == 'W') return true;
    }
    return false;
}

bk_pattern_error bk_find_compile(bk_pattern_workshop *shop, const uint8_t *source,
    uint32_t source_bytes, bool ignores_case, bk_pattern *made) {
    BK_ASSERT(made != NULL);
    BK_ASSERT(source != NULL || source_bytes == 0);
    if (source_bytes == 0) return BK_PATTERN_WRONG;
    uint32_t flags = BK_PATTERN_UNICODE;
    if (ignores_case) flags |= BK_PATTERN_IGNORES_CASE;
    const bool has_breaks = bk_find_has_breaks(source, source_bytes);
    flags |= has_breaks ? BK_PATTERN_LINES : BK_PATTERN_LINE_BY_LINE;
    const bk_pattern_error error = bk_pattern_compile(shop, source, source_bytes, flags, made);
    if (error != BK_PATTERN_GOOD) return error;
    made->hint = bk_pattern_hint_find(shop, made);
    made->has_hint = true;
    return BK_PATTERN_GOOD;
}

void bk_finder_open(bk_finder *find, const bk_reader *reader, const bk_finder_options *options) {
    BK_ASSERT(options->text_start.at <= options->start.at);
    BK_ASSERT(options->start.at <= options->text_end.at);
    BK_ASSERT(bk_reader_is_place(reader, options->text_start.at));
    BK_ASSERT(bk_reader_is_place(reader, options->text_end.at));
    BK_ASSERT(bk_reader_is_place(reader, options->start.at));
    find->reader = *reader;
    find->ends = options->ends;
    find->text_start = options->text_start;
    find->text_end = options->text_end;
    find->has_ended = false;
    find->lines_left = 0;
    find->line_steps = 0;
    const bk_pattern_text text = {.pieces = &find->reader,
        .pieces_start = options->text_start.at,
        .size_bytes = options->text_end.at - options->text_start.at,
        .from = options->start.at - options->text_start.at};
    find->line_start = text.from;
    bk_pattern_run_open(&find->run, options->pattern, options->room, &text, find->places);
}

// The place in the document of the letter that has a byte.
static bk_byte find_letter(const bk_finder *find, uint32_t at) {
    uint32_t byte = find->text_start.at + at;
    BK_ASSERT(byte <= find->text_end.at);
    for (uint32_t step = 0; !bk_reader_is_place(&find->reader, byte); step += 1) {
        BK_ASSERT(step < BK_UTF8_LETTER_BYTES_MAX);
        byte -= 1;
    }
    return (bk_byte){byte};
}

// Leaves the line where it is, which takes too long.
static void find_leave_line(bk_finder *find) {
    const bk_byte place = find_letter(find, find->run.start);
    const uint32_t line = bk_reader_place(&find->reader, place).of[BK_SUM_BREAKS];
    const uint32_t after = bk_reader_line(&find->reader, (bk_line){line}).end + 1U;
    BK_ASSERT(after > place.at);
    BK_ASSERT(find->lines_left < UINT32_MAX);
    find->lines_left += 1;
    if (after > find->text_end.at) {
        find->has_ended = true;
        return;
    }
    const uint32_t from = after - find->text_start.at;
    bk_pattern_run_again(&find->run, from);
    find->line_start = from;
    find->line_steps = find->run.steps;
}

// It does not know yet. A line that has had all its steps is left behind.
static void find_judge_line(bk_finder *find) {
    BK_ASSERT(find->run.steps >= find->line_steps);
    if (find->run.steps - find->line_steps < LINE_STEPS_MAX) return;
    const bk_byte start = find_letter(find, find->line_start);
    const bk_byte place = find_letter(find, find->run.start);
    const uint32_t line = bk_reader_place(&find->reader, start).of[BK_SUM_BREAKS];
    if (bk_reader_place(&find->reader, place).of[BK_SUM_BREAKS] == line) {
        find_leave_line(find);
        return;
    }
    find->line_start = find->run.start;
    find->line_steps = find->run.steps;
}

// A line break is the end of a word only outside of a match, as in Monaco.
static bool point_is_separator(const bk_finder *find, uint32_t point, bool is_inside) {
    BK_ASSERT(find->ends != NULL);
    BK_ASSERT(point <= BK_PATTERN_POINT_MAX);
    if (is_inside && (point == '\n' || point == '\r')) return false;
    return bk_word_ends_has(find->ends, point);
}

// The letters around a place, which are often in the piece that the pattern has read.
static bk_letters find_letters(const bk_finder *find, bk_byte place) {
    const bk_pattern_run *run = &find->run;
    const uint32_t start = run->pieces_start + run->window_first;
    BK_ASSERT(place.at >= find->text_start.at);
    BK_ASSERT(place.at <= find->text_end.at);
    if (run->window_bytes == 0 || place.at < start || place.at - start > run->window_bytes) {
        return bk_letters_open(&find->reader, place);
    }
    return (bk_letters){.reader = &find->reader,
        .chunk = run->window,
        .chunk_start = start,
        .chunk_bytes = run->window_bytes,
        .place = place};
}

// Whether there are no more letters of a word at both sides of a match, or it ends one itself.
static bool match_is_word(const bk_finder *find, const bk_match *match) {
    const bool is_empty = match->start.at == match->end.at;
    uint32_t point = 0;
    BK_ASSERT(match->start.at <= match->end.at);
    if (match->start.at > find->text_start.at) {
        bk_letters letters = find_letters(find, match->start);
        bk_letters inside = letters;
        bool is_edge = bk_letters_back(&letters, &point) && point_is_separator(find, point, false);
        if (!is_edge && !is_empty) {
            is_edge = bk_letters_next(&inside, &point) && point_is_separator(find, point, true);
        }
        if (!is_edge) return false;
    }
    if (match->end.at == find->text_end.at) return true;
    bk_letters letters = find_letters(find, match->end);
    bk_letters inside = letters;
    if (bk_letters_next(&letters, &point) && point_is_separator(find, point, false)) return true;
    if (is_empty) return false;
    return bk_letters_back(&inside, &point) && point_is_separator(find, point, true);
}

// Gets ready to look for the one after a match.
static void find_pass(bk_finder *find, const bk_match *match) {
    BK_ASSERT(!find->has_ended);
    BK_ASSERT(match->end.at <= find->text_end.at);
    if (match->end.at == find->text_end.at) {
        find->has_ended = true;
        return;
    }
    uint32_t from = match->end.at;
    const bk_chunk after = bk_reader_chunk_after(&find->reader, match->end);
    const bool is_by_lines = (find->run.pattern->flags & BK_PATTERN_LINE_BY_LINE) != 0;
    // At the end of a line there is nothing more in it, not even something empty.
    const bool ends_line = is_by_lines && after.text[0] == '\n';
    if (ends_line || match->start.at == match->end.at) {
        from += bk_utf8_letter_bytes(after.text, after.size_bytes);
    }
    bk_pattern_run_again(&find->run, from - find->text_start.at);
}

bool bk_finder_group(const bk_finder *find, uint32_t group, bk_match *match) {
    BK_ASSERT(match != NULL);
    BK_ASSERT(group < find->run.pattern->groups);
    const uint32_t at = 2U * group;
    const uint32_t start = find->places[at];
    const uint32_t end = find->places[at + 1U];
    if (start == BK_PLACE_NONE || end == BK_PLACE_NONE) return false;
    const uint32_t text_start = find->text_start.at;
    *match = (bk_match){.start = {text_start + start}, .end = {text_start + end}};
    return true;
}

bk_search_state bk_finder_next(bk_finder *find, uint32_t work_steps, bk_match *match) {
    BK_ASSERT(work_steps > 0);
    BK_ASSERT(match != NULL);
    const uint64_t steps_max = find->run.steps + work_steps;
    while (!find->has_ended) {
        if (find->run.steps >= steps_max) return BK_SEARCH_MORE;
        const bk_match_result result = bk_pattern_run_go(&find->run, steps_max - find->run.steps);
        if (result == BK_MATCH_NONE) {
            find->has_ended = true;
        } else if (result == BK_MATCH_MORE) {
            find_judge_line(find);
        } else if (result == BK_MATCH_GAVE_UP) {
            find_leave_line(find);
        } else {
            const bool is_there = bk_finder_group(find, 0, match);
            BK_ASSERT(is_there);
            find_pass(find, match);
            if (find->ends == NULL) return BK_SEARCH_FOUND;
            find->run.steps += WORD_STEPS;
            if (match_is_word(find, match)) return BK_SEARCH_FOUND;
        }
    }
    return BK_SEARCH_END;
}
