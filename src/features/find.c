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

// The same limit as the colours have for a line, and some more for each byte. A repetition of a
// choice in a group takes 10 for each letter.
#define LINE_STEPS_MAX 2000000U
#define STEPS_PER_BYTE 16U
#define LOOK_STEPS 65536U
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

// Where the text that the pattern sees starts and ends in the document.
static bk_byte finder_start(const bk_finder *find) {
    BK_ASSERT(find->run.pieces == &find->reader);
    return (bk_byte){find->run.pieces_start};
}

static bk_byte finder_end(const bk_finder *find) {
    BK_ASSERT(find->run.size <= UINT32_MAX - find->run.pieces_start);
    return (bk_byte){find->run.pieces_start + find->run.size};
}

// The line of the document of the letter that has a byte.
static uint32_t find_line(const bk_finder *find, uint32_t at) {
    uint32_t byte = finder_start(find).at + at;
    BK_ASSERT(at <= find->run.size);
    for (uint32_t step = 0; !bk_reader_is_place(&find->reader, byte); step += 1) {
        BK_ASSERT(step < BK_UTF8_LETTER_BYTES_MAX);
        byte -= 1;
    }
    return bk_reader_place(&find->reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
}

// From here on, the steps are of another line.
static void find_line_start(bk_finder *find) {
    BK_ASSERT(find->run.start <= find->run.size);
    BK_ASSERT(find->run.steps >= find->line_steps);
    find->line_start = find->run.start;
    find->line_reach = find->run.start;
    find->line_looks = 0;
    find->line_steps = find->run.steps;
    find->is_line_left = false;
}

// Counts the line where it is, once.
static uint32_t find_line_left(bk_finder *find) {
    const uint32_t line = find_line(find, find->run.start);
    if (find_line(find, find->line_start) != line) find_line_start(find);
    BK_ASSERT(find->lines_left < UINT32_MAX);
    if (!find->is_line_left) find->lines_left += 1;
    find->is_line_left = true;
    BK_ASSERT(find->lines_left > 0);
    return line;
}

// Leaves the line where it is, which takes too long.
static void find_leave_line(bk_finder *find) {
    const uint32_t line = find_line_left(find);
    const uint32_t after = bk_reader_line(&find->reader, (bk_line){line}).end + 1U;
    BK_ASSERT(after > finder_start(find).at + find->run.start);
    if (after > finder_end(find).at) {
        find->has_ended = true;
        return;
    }
    bk_pattern_run_again(&find->run, after - finder_start(find).at);
    find_line_start(find);
    BK_ASSERT(!find->has_ended);
}

// A match from here needs more room than there is, and one from another place may not.
static void find_leave_place(bk_finder *find) {
    BK_ASSERT(!find->has_ended);
    (void)find_line_left(find);
    if (find->run.start == find->run.size) {
        find->has_ended = true;
        return;
    }
    const bk_byte place = {finder_start(find).at + find->run.start};
    const bk_chunk after = bk_reader_chunk_after(&find->reader, place);
    const uint32_t size_bytes = bk_utf8_letter_bytes(after.text, after.size_bytes);
    BK_ASSERT(size_bytes > 0);
    bk_pattern_run_again(&find->run, find->run.start + size_bytes);
}

// Where it stops to look at the steps of the line, however much work each call has.
static uint64_t find_look_at(const bk_finder *find) {
    BK_ASSERT(find->run.steps >= find->line_steps);
    BK_ASSERT(LINE_STEPS_MAX > LOOK_STEPS);
    return find->line_steps + (((uint64_t)find->line_looks + 1U) * LOOK_STEPS);
}

// A line has some steps, and more for each byte that the pattern goes over. So one that only goes
// on always gets to the end, and one that goes back again and again does not.
static void find_judge_line(bk_finder *find) {
    const bk_pattern_run *run = &find->run;
    const uint32_t reach = run->is_trying && run->at > run->start ? run->at : run->start;
    if (reach > find->line_reach) find->line_reach = reach;
    const uint64_t steps = run->steps - find->line_steps;
    find->line_looks = (uint32_t)(steps / LOOK_STEPS);
    BK_ASSERT(find->line_reach >= find->line_start);
    const uint64_t bytes = find->line_reach - find->line_start;
    // What the lines above did not use is not for this one.
    if (find_line(find, find->line_start) != find_line(find, run->start)) {
        find_line_start(find);
        return;
    }
    if (steps <= LINE_STEPS_MAX + (bytes * STEPS_PER_BYTE)) return;
    find_leave_line(find);
    BK_ASSERT(find->has_ended || find->line_looks == 0);
}

void bk_finder_open(bk_finder *find, const bk_reader *reader, const bk_finder_options *options) {
    BK_ASSERT(options->text_start.at <= options->start.at);
    BK_ASSERT(options->start.at <= options->text_end.at);
    BK_ASSERT(bk_reader_is_place(reader, options->text_start.at));
    BK_ASSERT(bk_reader_is_place(reader, options->text_end.at));
    BK_ASSERT(bk_reader_is_place(reader, options->start.at));
    find->reader = *reader;
    find->ends = options->ends;
    find->has_ended = false;
    find->lines_left = 0;
    const bk_pattern_text text = {.pieces = &find->reader,
        .pieces_start = options->text_start.at,
        .size_bytes = options->text_end.at - options->text_start.at,
        .from = options->start.at - options->text_start.at};
    bk_pattern_run_open(&find->run, options->pattern, options->room, &text, find->places);
    find->line_steps = 0;
    find_line_start(find);
}

void bk_finder_reader_set(bk_finder *find, const bk_reader *reader) {
    BK_ASSERT(find->run.pieces == &find->reader);
    BK_ASSERT(bk_reader_is_place(reader, finder_end(find).at));
    find->reader = *reader;
    bk_pattern_run_moved(&find->run);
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
    BK_ASSERT(place.at >= finder_start(find).at);
    BK_ASSERT(place.at <= finder_end(find).at);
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
    if (match->start.at > finder_start(find).at) {
        bk_letters letters = find_letters(find, match->start);
        bk_letters inside = letters;
        bool is_edge = bk_letters_back(&letters, &point) && point_is_separator(find, point, false);
        if (!is_edge && !is_empty) {
            is_edge = bk_letters_next(&inside, &point) && point_is_separator(find, point, true);
        }
        if (!is_edge) return false;
    }
    if (match->end.at == finder_end(find).at) return true;
    bk_letters letters = find_letters(find, match->end);
    bk_letters inside = letters;
    if (bk_letters_next(&letters, &point) && point_is_separator(find, point, false)) return true;
    if (is_empty) return false;
    return bk_letters_back(&inside, &point) && point_is_separator(find, point, true);
}

// Gets ready to look for the one after a match.
static void find_pass(bk_finder *find, const bk_match *match) {
    BK_ASSERT(!find->has_ended);
    BK_ASSERT(match->end.at <= finder_end(find).at);
    if (match->end.at == finder_end(find).at) {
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
    bk_pattern_run_again(&find->run, from - finder_start(find).at);
}

bk_byte bk_finder_place(const bk_finder *find) {
    const uint32_t start = finder_start(find).at;
    BK_ASSERT(find->run.start <= find->run.size);
    BK_ASSERT(find->run.start <= UINT32_MAX - start);
    return (bk_byte){start + find->run.start};
}

bool bk_finder_group(const bk_finder *find, uint32_t group, bk_match *match) {
    BK_ASSERT(match != NULL);
    BK_ASSERT(group < find->run.pattern->groups);
    const uint32_t at = 2U * group;
    const uint32_t start = find->places[at];
    const uint32_t end = find->places[at + 1U];
    if (start == BK_PLACE_NONE || end == BK_PLACE_NONE) return false;
    const uint32_t text_start = finder_start(find).at;
    *match = (bk_match){.start = {text_start + start}, .end = {text_start + end}};
    return true;
}

bk_search_state bk_finder_next(bk_finder *find, uint32_t work_steps, bk_match *match) {
    BK_ASSERT(work_steps > 0);
    BK_ASSERT(match != NULL);
    const uint64_t steps_max = find->run.steps + work_steps;
    while (!find->has_ended) {
        // It is the same place for any work, also after a match.
        const uint64_t look_at = find_look_at(find);
        if (find->run.steps >= look_at) {
            find_judge_line(find);
            continue;
        }
        if (find->run.steps >= steps_max) return BK_SEARCH_MORE;
        const uint64_t goal = steps_max < look_at ? steps_max : look_at;
        const bk_match_result result = bk_pattern_run_go(&find->run, goal - find->run.steps);
        if (result == BK_MATCH_NONE) {
            find->has_ended = true;
        } else if (result == BK_MATCH_GAVE_UP) {
            find_leave_place(find);
        } else if (result == BK_MATCH_FOUND) {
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
