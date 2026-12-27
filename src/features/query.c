#include "features/query.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "features/find.h"
#include "rules/pattern.h"
#include "text/blocks.h"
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
// at an end of the text, and not where the search starts or stops in the middle of it. A pattern
// sees all of the text and may find what ends after `range`, which who asks leaves out.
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
        .text_end = part.text.end};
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

void bk_query_reader_set(bk_query_run *run, const bk_reader *reader) {
    BK_ASSERT(reader->nodes != NULL);
    BK_ASSERT(run->is_literal || !run->is_nothing);
    if (run->is_nothing) return;
    if (run->is_literal) {
        bk_search_reader_set(&run->literal, reader);
    } else {
        bk_finder_reader_set(&run->find, reader);
    }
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

// Goes to an area. Line by line, to its last one.
static void hunt_enter(bk_query_hunt *hunt, uint32_t area) {
    BK_ASSERT(area < hunt->places.areas_count);
    BK_ASSERT(hunt->places.areas != NULL);
    hunt->area = area;
    if (!hunt->is_by_lines) return;
    const bk_match range = hunt->places.areas[area];
    hunt->line_first = bk_reader_place(&hunt->reader, range.start).of[BK_SUM_BREAKS];
    hunt->line = bk_reader_place(&hunt->reader, range.end).of[BK_SUM_BREAKS];
}

// The area where it starts, and `from` goes to it if it was in none.
static void hunt_enter_first(bk_query_hunt *hunt) {
    bk_query_places *places = &hunt->places;
    const uint32_t last = places->areas_count - 1U;
    uint32_t area = places->is_back ? last : 0;
    if (places->is_back) {
        while (area > 0 && places->areas[area].start.at > places->from) area -= 1;
        if (places->areas[area].start.at > places->from) area = last;
        const bk_match range = places->areas[area];
        const bool is_inside = places->from >= range.start.at && places->from <= range.end.at;
        if (!is_inside) places->from = range.end.at;
    } else {
        // The place where the last one ends is still in it, but not what is after that place.
        const uint32_t least = places->is_past ? places->from + 1U : places->from;
        while (area < last && places->areas[area].end.at < least) area += 1;
        if (places->areas[area].end.at < least) {
            area = 0;
            places->from = places->areas[0].start.at;
        }
        const uint32_t start = places->areas[area].start.at;
        if (places->from < start) places->from = start;
    }
    hunt_enter(hunt, area);
    BK_ASSERT(places->from >= places->areas[area].start.at);
    BK_ASSERT(places->from <= places->areas[area].end.at);
}

static void hunt_enter_next(bk_query_hunt *hunt) {
    const uint32_t count = hunt->places.areas_count;
    BK_ASSERT(hunt->area < count);
    BK_ASSERT(!hunt->is_by_lines || hunt->line >= hunt->line_first);
    if (hunt->is_by_lines && hunt->line > hunt->line_first) {
        hunt->line -= 1;
    } else if (hunt->places.is_back) {
        hunt_enter(hunt, hunt->area == 0 ? count - 1U : hunt->area - 1U);
    } else {
        hunt_enter(hunt, hunt->area + 1U == count ? 0 : hunt->area + 1U);
    }
}

// Where to look from for what is at `from` or after it. A match before that place may go over it,
// and then there is none that starts inside: so from a place where no match goes over, as the start
// of a line, if none has a line break. Who looks leaves out what is before `from`.
static uint32_t hunt_start(const bk_query_hunt *hunt, uint32_t area_start) {
    const bk_query_places *places = &hunt->places;
    BK_ASSERT(!places->is_back);
    BK_ASSERT(places->from >= area_start);
    uint32_t start = places->known;
    if (!bk_query_has_lines(&hunt->query)) {
        const uint32_t line =
            bk_reader_place(&hunt->reader, (bk_byte){places->from}).of[BK_SUM_BREAKS];
        start = bk_reader_line(&hunt->reader, (bk_line){line}).start;
    }
    if (start < area_start) start = area_start;
    return start < places->from ? start : places->from;
}

// The part of the text of this turn. False if there are no more.
static bool hunt_turn(bk_query_hunt *hunt) {
    BK_ASSERT(hunt->turns <= hunt->turns_max);
    if (hunt->turns == hunt->turns_max) return false;
    const bool is_first = hunt->turns == 0;
    if (!is_first) hunt_enter_next(hunt);
    const bk_query_places *places = &hunt->places;
    bk_match text = places->areas[hunt->area];
    if (hunt->is_by_lines) {
        const bk_line_bytes line = bk_reader_line(&hunt->reader, (bk_line){hunt->line});
        if (text.start.at < line.start) text.start.at = line.start;
        if (text.end.at > line.end) text.end.at = line.end;
    }
    query_part part = {.range = text, .text = text};
    // Monaco cuts the text there for a literal of one line, and then a word starts there. Here it
    // does not: the box would go to what it does not show, and replace it. A pattern sees what
    // there is before the place, as `lastIndex` of JavaScript. Going back it sees what there is
    // after it too, and in Monaco it does not: `$` and `\b` would be at any place (#627).
    if (is_first && places->is_back) part.range.end.at = places->from;
    if (is_first && !places->is_back) part.range.start.at = hunt_start(hunt, text.start.at);
    if (is_first || !query_again(&hunt->run, part)) {
        query_open(&hunt->run, &hunt->query, &hunt->reader, part);
    }
    hunt->end = part.range.end;
    hunt->turns += 1;
    return true;
}

// Each part once, and the first one again, whole.
static uint32_t hunt_turns(const bk_query_hunt *hunt) {
    const bk_query_places *places = &hunt->places;
    BK_ASSERT(places->areas_count > 0);
    if (!hunt->is_by_lines) return places->areas_count + 1U;
    uint32_t turns = 1;
    for (uint32_t index = 0; index < places->areas_count; index += 1) {
        const bk_match range = places->areas[index];
        const uint32_t first = bk_reader_place(&hunt->reader, range.start).of[BK_SUM_BREAKS];
        const uint32_t last = bk_reader_place(&hunt->reader, range.end).of[BK_SUM_BREAKS];
        BK_ASSERT(first <= last);
        turns += last - first + 1U;
    }
    return turns;
}

void bk_query_hunt_open(bk_query_hunt *hunt, const bk_query *query, const bk_reader *reader,
    const bk_query_places *places) {
    BK_ASSERT(bk_reader_is_place(reader, places->from));
    BK_ASSERT(places->areas_count > 0);
    BK_ASSERT(query->text_bytes > 0 || query->pattern != NULL);
    hunt->query = *query;
    hunt->reader = *reader;
    hunt->places = *places;
    hunt->has_found = false;
    hunt->is_by_lines = places->is_back && !bk_query_has_lines(query);
    hunt->turns = 0;
    hunt->turns_max = hunt_turns(hunt);
    hunt_enter_first(hunt);
    if (hunt->is_by_lines) {
        const bk_byte from = {hunt->places.from};
        hunt->line = bk_reader_place(reader, from).of[BK_SUM_BREAKS];
    }
    const bool has_turn = hunt_turn(hunt);
    BK_ASSERT(has_turn);
}

void bk_query_hunt_reader_set(bk_query_hunt *hunt, const bk_reader *reader) {
    BK_ASSERT(hunt->turns > 0);
    BK_ASSERT(hunt->turns <= hunt->turns_max);
    hunt->reader = *reader;
    bk_query_reader_set(&hunt->run, reader);
}

// Whether a pattern is already after the place where it stops, and so is all that is left of it.
static bool hunt_is_past(const bk_query_hunt *hunt, bk_search_state state, const bk_match *match) {
    BK_ASSERT(hunt->turns > 0);
    if (state == BK_SEARCH_FOUND) return match->end.at > hunt->end.at;
    if (hunt->run.is_literal || state == BK_SEARCH_END) return false;
    BK_ASSERT(!hunt->run.is_nothing);
    return bk_finder_place(&hunt->run.find).at > hunt->end.at;
}

bk_search_state bk_query_hunt_next(bk_query_hunt *hunt, uint32_t *work, bk_match *match) {
    BK_ASSERT(hunt->turns > 0);
    BK_ASSERT(*work > 0);
    while (*work > 0) {
        bk_match next;
        const bk_search_state state = bk_query_next(&hunt->run, work, &next);
        const bool is_past = hunt_is_past(hunt, state, &next);
        if (state == BK_SEARCH_MORE && !is_past) continue;
        const bool is_first = hunt->turns == 1 && !hunt->places.is_back;
        if (state == BK_SEARCH_FOUND && is_first && next.start.at < hunt->places.from) continue;
        if (state == BK_SEARCH_FOUND && !is_past) {
            hunt->found = next;
            hunt->has_found = true;
            if (hunt->places.is_back) continue; // There may be another one after it.
        }
        if (hunt->has_found) {
            *match = hunt->found;
            return BK_SEARCH_FOUND;
        }
        if (!hunt_turn(hunt)) return BK_SEARCH_END;
        if (*work > 0) bk_query_spend(work, TURN_STEPS);
    }
    return BK_SEARCH_MORE;
}
