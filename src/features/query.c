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

#define STEP_BYTES 256U // Of a literal, which take as long as a step of a pattern.
#define TURN_STEPS 16U  // Starting to look in another part.

bool bk_query_has_lines(const bk_query *query) {
    BK_ASSERT(query->text != NULL || query->text_bytes == 0);
    if (query->pattern != NULL) return (query->pattern->flags & BK_PATTERN_LINE_BY_LINE) == 0;
    for (uint32_t at = 0; at < query->text_bytes; at += 1) {
        if (query->text[at] == '\n') return true;
    }
    return false;
}

// Where a search looks inside of a text: a match starts and ends in `range`. A word starts or ends
// at an end of the text, and not where the search starts or stops in the middle of it.
typedef struct query_part {
    bk_match range;
    bk_match text;
} query_part;

static void query_open(
    bk_query_run *run, const bk_query *query, const bk_reader *reader, query_part part) {
    const bk_match range = part.range;
    BK_ASSERT(range.start.at <= range.end.at);
    BK_ASSERT(part.text.start.at <= range.start.at);
    BK_ASSERT(range.end.at <= part.text.end.at);
    run->is_literal = query->pattern == NULL;
    run->is_nothing = false;
    if (run->is_literal) {
        const bk_search_options options = {.pattern = query->text,
            .pattern_bytes = query->text_bytes,
            .ignores_case = query->ignores_case,
            .separators = query->ends.separators,
            .separators_bytes = query->ends.separators_bytes,
            .start = range.start,
            .end = range.end,
            .is_start_apart = range.start.at == part.text.start.at,
            .is_end_apart = range.end.at == part.text.end.at};
        // A text that is empty, or too long to be in any document, is nowhere.
        run->is_nothing = bk_search_open(reader, &options, &run->literal) != BK_OK;
        return;
    }
    const bk_finder_options options = {.pattern = query->pattern,
        .room = query->room,
        .ends = query->ends.separators == NULL ? NULL : &query->ends,
        .text_start = part.text.start,
        .start = range.start,
        .text_end = range.end,
        .is_cut = range.end.at != part.text.end.at};
    bk_finder_open(&run->find, reader, &options);
}

// Goes to another part of the same text. Going back over many lines, reading the literal again for
// each one would take longer than looking for it. False if it has to be opened.
static bool query_again(bk_query_run *run, query_part part) {
    BK_ASSERT(part.range.start.at <= part.range.end.at);
    BK_ASSERT(part.text.start.at <= part.range.start.at);
    if (!run->is_literal || run->is_nothing) return false;
    run->literal.options.start = part.range.start;
    run->literal.options.end = part.range.end;
    run->literal.options.is_start_apart = part.range.start.at == part.text.start.at;
    run->literal.options.is_end_apart = part.range.end.at == part.text.end.at;
    run->literal.at = part.range.start.at;
    return true;
}

void bk_query_open(
    bk_query_run *run, const bk_query *query, const bk_reader *reader, bk_match range) {
    BK_ASSERT(bk_reader_is_place(reader, range.start.at));
    BK_ASSERT(bk_reader_is_place(reader, range.end.at));
    query_open(run, query, reader, (query_part){.range = range, .text = range});
}

void bk_query_spend(uint32_t *work, uint64_t steps) {
    BK_ASSERT(work != NULL);
    BK_ASSERT(steps > 0);
    *work = steps < *work ? *work - (uint32_t)steps : 0;
}

bk_search_state bk_query_next(bk_query_run *run, uint32_t *work, bk_match *match) {
    BK_ASSERT(*work > 0);
    BK_ASSERT(match != NULL);
    bk_search_state state = BK_SEARCH_END;
    uint64_t steps = 1;
    if (run->is_literal && !run->is_nothing) {
        const uint64_t before = run->literal.done_bytes;
        const uint32_t bytes = *work < UINT32_MAX / STEP_BYTES ? *work * STEP_BYTES : UINT32_MAX;
        state = bk_search_next(&run->literal, bytes, match);
        steps += (run->literal.done_bytes - before) / STEP_BYTES;
    } else if (!run->is_nothing) {
        const uint64_t before = run->find.run.steps;
        state = bk_finder_next(&run->find, *work, match);
        steps += run->find.run.steps - before;
    }
    bk_query_spend(work, state == BK_SEARCH_MORE ? *work : steps);
    return state;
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
    query_part part = {.range = {.start = {0}, .end = {end}}, .text = {.start = {0}, .end = {end}}};
    const bool is_first = hunt->turns == 0;
    if (!hunt->is_back) {
        // Monaco cuts the text there for a literal of one line, and then a word starts there. Here
        // it does not: the box would go to what it does not show, and replace it.
        if (is_first) part.range.start.at = from;
    } else if (hunt->turns_max == 2) {
        if (is_first) part.range.end.at = from;
    } else {
        const uint32_t lines = bk_line_count(&hunt->reader);
        if (!is_first) hunt->line = hunt->line == 0 ? lines - 1U : hunt->line - 1U;
        const bk_line_bytes line = bk_reader_line(&hunt->reader, (bk_line){hunt->line});
        part.text = (bk_match){.start = {line.start}, .end = {line.end}};
        part.range = part.text;
        if (is_first) part.range.end.at = from;
    }
    // Going on, a pattern sees what there is before the place, as `lastIndex` of JavaScript.
    if (is_first || !query_again(&hunt->run, part)) {
        query_open(&hunt->run, &hunt->query, &hunt->reader, part);
    }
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

bk_search_state bk_query_hunt_next(bk_query_hunt *hunt, uint32_t *work, bk_match *match) {
    BK_ASSERT(hunt->turns > 0);
    BK_ASSERT(*work > 0);
    while (*work > 0) {
        bk_match next;
        const bk_search_state state = bk_query_next(&hunt->run, work, &next);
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
        if (*work > 0) bk_query_spend(work, TURN_STEPS);
    }
    return BK_SEARCH_MORE;
}
