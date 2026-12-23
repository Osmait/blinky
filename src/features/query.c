#include "features/query.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "features/find.h"
#include "rules/pattern.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HUNT_LINES 16U // That one call looks at, with the work of one.

bool bk_query_has_lines(const bk_query *query) {
    BK_ASSERT(query->text != NULL || query->text_bytes == 0);
    if (query->pattern != NULL) return (query->pattern->flags & BK_PATTERN_LINE_BY_LINE) == 0;
    for (uint32_t at = 0; at < query->text_bytes; at += 1) {
        if (query->text[at] == '\n') return true;
    }
    return false;
}

static void query_open(bk_query_run *run, const bk_query *query, const bk_reader *reader,
    bk_match range, uint32_t text_start) {
    BK_ASSERT(range.start.at <= range.end.at);
    BK_ASSERT(text_start <= range.start.at);
    run->is_literal = query->pattern == NULL;
    run->is_nothing = false;
    if (run->is_literal) {
        const bk_search_options options = {.pattern = query->text,
            .pattern_bytes = query->text_bytes,
            .ignores_case = query->ignores_case,
            .separators = query->separators,
            .separators_bytes = query->separators_bytes,
            .start = range.start,
            .end = range.end,
            .is_apart = text_start == range.start.at};
        // A text that is empty, or too long to be in any document, is nowhere.
        run->is_nothing = bk_search_open(reader, &options, &run->literal) != BK_OK;
        return;
    }
    const bk_finder_options options = {.pattern = query->pattern,
        .room = query->room,
        .separators = query->separators,
        .separators_bytes = query->separators_bytes,
        .text_start = {text_start},
        .start = range.start,
        .text_end = range.end};
    bk_finder_open(&run->find, reader, &options);
}

void bk_query_open(
    bk_query_run *run, const bk_query *query, const bk_reader *reader, bk_match range) {
    BK_ASSERT(bk_reader_is_place(reader, range.start.at));
    BK_ASSERT(bk_reader_is_place(reader, range.end.at));
    query_open(run, query, reader, range, range.start.at);
}

bk_search_state bk_query_next(bk_query_run *run, uint32_t work, bk_match *match) {
    BK_ASSERT(work > 0);
    BK_ASSERT(match != NULL);
    if (run->is_nothing) return BK_SEARCH_END;
    return run->is_literal ? bk_search_next(&run->literal, work, match)
                           : bk_finder_next(&run->find, work, match);
}

uint32_t bk_query_groups(const bk_query_run *run, const bk_query *query, const bk_match *match,
    bk_match *groups, uint32_t groups_max) {
    BK_ASSERT(groups_max > 0);
    BK_ASSERT(run->is_literal == (query->pattern == NULL));
    groups[0] = *match;
    if (run->is_literal) return 1;
    uint32_t count = query->pattern->groups;
    if (count > groups_max) count = groups_max;
    for (uint32_t group = 1; group < count; group += 1) {
        const bool has_part = bk_finder_group(&run->find, group, &groups[group]);
        if (!has_part) groups[group] = (bk_match){.start = {1}, .end = {0}};
    }
    return count;
}

// The part of the text of this turn. False if there are no more.
static bool hunt_turn(bk_query_hunt *hunt, uint32_t from) {
    BK_ASSERT(hunt->turns <= hunt->turns_max);
    if (hunt->turns == hunt->turns_max) return false;
    const uint32_t end = bk_reader_end(&hunt->reader).of[BK_SUM_BYTES];
    BK_ASSERT(from <= end);
    bk_match range = {.start = {0}, .end = {end}};
    const bool is_first = hunt->turns == 0;
    uint32_t text_start = 0;
    if (!hunt->is_back) {
        if (is_first) range.start.at = from;
        // Monaco cuts the text there for a literal of one line, so a word starts there too.
        if (is_first && !bk_query_has_lines(&hunt->query) && hunt->query.pattern == NULL) {
            text_start = from;
        }
    } else if (hunt->turns_max == 2) {
        if (is_first) range.end.at = from;
    } else {
        const uint32_t lines = bk_line_count(&hunt->reader);
        if (!is_first) hunt->line = hunt->line == 0 ? lines - 1U : hunt->line - 1U;
        const bk_line_bytes line = bk_reader_line(&hunt->reader, (bk_line){hunt->line});
        range = (bk_match){.start = {line.start}, .end = {is_first ? from : line.end}};
        text_start = line.start;
    }
    // Going on, a pattern sees what there is before the place, as `lastIndex` of JavaScript.
    query_open(&hunt->run, &hunt->query, &hunt->reader, range, text_start);
    hunt->turns += 1;
    return true;
}

void bk_query_hunt_open(bk_query_hunt *hunt, const bk_query *query, const bk_reader *reader,
    uint32_t from, bool is_back) {
    BK_ASSERT(bk_reader_is_place(reader, from));
    BK_ASSERT(query->text_bytes > 0 || query->pattern != NULL);
    hunt->query = *query;
    hunt->reader = *reader;
    hunt->is_back = is_back;
    hunt->has_found = false;
    hunt->line = bk_reader_place(reader, (bk_byte){from}).of[BK_SUM_BREAKS];
    hunt->turns = 0;
    // From the place and then all of it, or line by line up to the first one again, whole.
    const bool is_by_lines = is_back && !bk_query_has_lines(query);
    hunt->turns_max = is_by_lines ? bk_line_count(reader) + 1U : 2U;
    // With one line there are two turns as well: before the place, and all of the line.
    const bool has_turn = hunt_turn(hunt, from);
    BK_ASSERT(has_turn);
}

bk_search_state bk_query_hunt_next(bk_query_hunt *hunt, uint32_t work, bk_match *match) {
    BK_ASSERT(hunt->turns > 0);
    BK_ASSERT(work > 0);
    const uint32_t part = work < HUNT_LINES ? 1U : work / HUNT_LINES;
    for (uint32_t step = 0; step < HUNT_LINES; step += 1) {
        bk_match next;
        const bk_search_state state = bk_query_next(&hunt->run, part, &next);
        if (state == BK_SEARCH_MORE) continue;
        if (state == BK_SEARCH_FOUND) {
            hunt->found = next;
            hunt->has_found = true;
            if (hunt->is_back) continue; // There may be another one after it.
        }
        if (hunt->has_found) {
            *match = hunt->found;
            return BK_SEARCH_FOUND;
        }
        if (!hunt_turn(hunt, 0)) return BK_SEARCH_END;
    }
    return BK_SEARCH_MORE;
}
