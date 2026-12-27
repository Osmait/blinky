#include "features/headings.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "features/find.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_hint.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/pattern_set.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The marks are looked for in so many lines at once, and the next ones start before those end. A
// heading over the end of some lines is whole in the next ones, if it has no more than what they
// share. They are the numbers of Monaco: with others, a pattern could take something else.
#define MARK_LINES 100U
#define MARK_LINES_SHARED 5U
#define REGION_STEPS_MAX 1000000U // Of one line, as in the other questions about a language.
#define LINE_WORK 16U             // What a line costs besides its bytes.

// The pattern ------------------------------------------------------------------------------------

static bool source_is_blank(bk_name source) {
    BK_ASSERT(source.text != NULL || source.size == 0);
    uint32_t at = 0;
    while (at < source.size) {
        const uint32_t bytes = bk_utf8_letter_bytes(&source.text[at], source.size - at);
        if (bytes == 0 || !bk_letter_is_space(bk_utf8_point(&source.text[at]))) return false;
        at += bytes;
    }
    BK_ASSERT(at == source.size);
    return true;
}

bk_pattern_error bk_heading_compile(bk_pattern_workshop *shop, bk_pattern_room *room,
    bk_name source, bk_pattern *made, bk_heading_pattern *marks) {
    BK_ASSERT(made != NULL);
    BK_ASSERT(marks != NULL);
    if (source_is_blank(source)) return BK_PATTERN_WRONG;
    uint32_t flags = BK_PATTERN_LINES;
    if (bk_find_has_breaks(source.text, source.size)) flags |= BK_PATTERN_DOT_ALL;
    const bk_pattern_error error = bk_pattern_compile(shop, source.text, source.size, flags, made);
    if (error != BK_PATTERN_GOOD) return error;
    made->hint = bk_pattern_hint_find(shop, made);
    made->has_hint = true;
    static const uint8_t nothing[1] = {0};
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text empty = {.text = nothing, .size_bytes = 0};
    room->steps_left = REGION_STEPS_MAX;
    if (bk_pattern_match(made, room, &empty, places) != BK_MATCH_NONE) return BK_PATTERN_WRONG;
    *marks = (bk_heading_pattern){.pattern = made,
        .label = bk_pattern_group_named(shop, "label"),
        .separator = bk_pattern_group_named(shop, "separator")};
    return BK_PATTERN_GOOD;
}

// Parts of the text ------------------------------------------------------------------------------

static bool part_is_empty(const bk_match *part) {
    BK_ASSERT(part->start.at <= part->end.at);
    return part->start.at == part->end.at;
}

// Takes the blanks out of the end of a part.
static void part_trim_end(const bk_reader *reader, bk_match *part) {
    BK_ASSERT(part->start.at <= part->end.at);
    bk_letters letters = bk_letters_open(reader, part->end);
    uint32_t point = 0;
    while (part->start.at < part->end.at && bk_letters_back(&letters, &point)) {
        if (!bk_letter_is_space(point)) break;
        part->end = letters.place;
    }
    BK_ASSERT(part->start.at <= part->end.at);
}

static void part_trim_start(const bk_reader *reader, bk_match *part) {
    BK_ASSERT(part->start.at <= part->end.at);
    bk_letters letters = bk_letters_open(reader, part->start);
    uint32_t point = 0;
    while (part->start.at < part->end.at && bk_letters_next(&letters, &point)) {
        if (!bk_letter_is_space(point)) break;
        part->start = letters.place;
    }
    BK_ASSERT(part->start.at <= part->end.at);
}

// Takes the dashes out of both ends, and says whether it started with one.
static bool part_trim_dashes(const bk_reader *reader, bk_match *part) {
    BK_ASSERT(part->start.at <= part->end.at);
    const uint32_t start = part->start.at;
    bk_letters letters = bk_letters_open(reader, part->start);
    uint32_t point = 0;
    while (part->start.at < part->end.at && bk_letters_next(&letters, &point) && point == '-') {
        part->start = letters.place;
    }
    letters = bk_letters_open(reader, part->end);
    while (part->start.at < part->end.at && bk_letters_back(&letters, &point) && point == '-') {
        part->end = letters.place;
    }
    BK_ASSERT(part->start.at <= part->end.at);
    return part->start.at > start;
}

static bool part_ends_with(const bk_reader *reader, const bk_match *part, bk_name token) {
    BK_ASSERT(token.size > 0);
    BK_ASSERT(part->start.at <= part->end.at);
    if (part->end.at - part->start.at < token.size) return false;
    const uint32_t first = part->end.at - token.size;
    if (!bk_reader_is_place(reader, first)) return false;
    bk_letters letters = bk_letters_open(reader, (bk_byte){first});
    uint32_t at = 0;
    while (at < token.size) {
        uint32_t point = 0;
        if (!bk_letters_next(&letters, &point)) return false;
        const uint32_t bytes = bk_utf8_letter_bytes(&token.text[at], token.size - at);
        if (bytes == 0 || point != bk_utf8_point(&token.text[at])) return false;
        at += bytes;
    }
    return true;
}

// Marks ------------------------------------------------------------------------------------------

// Where what is after a place may start with something that is not whole before it.
static bk_byte comment_rest(
    const bk_reader *reader, bk_byte from, bk_byte place, uint32_t token_bytes) {
    BK_ASSERT(token_bytes > 0);
    BK_ASSERT(from.at <= place.at);
    if (place.at - from.at < token_bytes) return from;
    bk_byte rest = {place.at - (token_bytes - 1U)};
    while (!bk_reader_is_place(reader, rest.at)) rest.at -= 1;
    return rest;
}

// Whether the text before a place of a line leaves a block comment open. What starts one and what
// ends it are looked for by turns, so they may be the same. It goes on from where it was: a line
// may have many marks that are no headings.
static bool mark_is_in_comment(bk_headings *headings, bk_byte place) {
    const bk_reader *reader = &headings->reader;
    bk_headings_comment *known = &headings->comment;
    const uint32_t line = bk_reader_place(reader, place).of[BK_SUM_BREAKS];
    if (known->line != line || place.at < known->from.at) {
        *known = (bk_headings_comment){
            .line = line, .from = {bk_reader_line(reader, (bk_line){line}).start}};
    }
    BK_ASSERT(known->from.at <= place.at);
    while (known->from.at < place.at) {
        const bk_name token = known->is_open ? headings->options.comment_close
                                             : headings->options.comment_open;
        const bk_search_options asked = {
            .pattern = token.text, .pattern_bytes = token.size, .start = known->from, .end = place};
        bk_search search;
        if (bk_search_open(reader, &asked, &search) != BK_OK) break;
        bk_match match;
        if (bk_search_next(&search, UINT32_MAX, &match) != BK_SEARCH_FOUND) {
            known->from = comment_rest(reader, known->from, place, token.size);
            break;
        }
        BK_ASSERT(match.end.at > known->from.at);
        known->is_open = !known->is_open;
        known->from = match.end;
    }
    return known->is_open;
}

// Takes the end of the comment out of the name of a mark, which may have some of it in what it has
// before the name.
static void mark_strip(const bk_reader *reader, bk_name close, const bk_match *separator,
    bool is_joined, bk_heading *heading) {
    BK_ASSERT(close.size > 0);
    BK_ASSERT(heading->is_mark);
    bk_match label = heading->label;
    part_trim_end(reader, &label);
    if (part_ends_with(reader, &label, close)) {
        label.end.at -= close.size;
        part_trim_end(reader, &label);
        heading->label = label;
        return;
    }
    if (!is_joined || label.end.at - label.start.at >= close.size) return;
    const bk_match both = {.start = separator->start, .end = label.end};
    BK_ASSERT(both.start.at <= both.end.at);
    if (!part_ends_with(reader, &both, close)) return;
    bk_match left = {.start = both.start, .end = {both.end.at - close.size}};
    part_trim_end(reader, &left);
    heading->has_line = !part_is_empty(&left);
    heading->label.end = heading->label.start;
}

static bool mark_group(const bk_headings *headings, uint32_t group, bk_match *part) {
    BK_ASSERT(headings->is_finding);
    BK_ASSERT(group < BK_PATTERN_GROUPS_MAX);
    return group > 0 && bk_finder_group(&headings->find, group, part);
}

// Whether what the pattern found is a heading.
static bool mark_read(bk_headings *headings, const bk_match *match, bk_heading *heading) {
    const bk_reader *reader = &headings->reader;
    const bk_headings_options *options = &headings->options;
    BK_ASSERT(match->start.at <= match->end.at);
    BK_ASSERT(options->marks.pattern != NULL);
    // Monaco asks this at the end, and it is the same: in a long line only the first one costs.
    const uint32_t line = bk_reader_place(reader, match->start).of[BK_SUM_BREAKS];
    if (line < headings->line_free) return false;
    bk_match separator = {.start = match->end, .end = match->end};
    const bool has_separator = mark_group(headings, options->marks.separator, &separator);
    *heading = (bk_heading){.range = *match,
        .label = {.start = match->end, .end = match->end},
        .has_line = !part_is_empty(&separator),
        .is_mark = true};
    const bool has_label = mark_group(headings, options->marks.label, &heading->label);
    if (options->comment_open.size > 0 && options->comment_close.size > 0) {
        bk_byte captured = match->end;
        if (separator.start.at < captured.at) captured = separator.start;
        if (heading->label.start.at < captured.at) captured = heading->label.start;
        if (mark_is_in_comment(headings, captured)) {
            const bool is_joined = has_separator && has_label &&
                                   separator.end.at == heading->label.start.at;
            mark_strip(reader, options->comment_close, &separator, is_joined, heading);
        }
    }
    if (part_is_empty(&heading->label) && !heading->has_line) return false;
    headings->line_free = bk_reader_place(reader, match->end).of[BK_SUM_BREAKS] + 1U;
    return true;
}

static void headings_marks_open(bk_headings *headings) {
    BK_ASSERT(!headings->is_finding);
    BK_ASSERT(headings->line < headings->lines);
    const uint32_t left = headings->lines - headings->line;
    const uint32_t last = headings->line + (left < MARK_LINES ? left : MARK_LINES) - 1U;
    const bk_byte start = {bk_reader_line(&headings->reader, (bk_line){headings->line}).start};
    const bk_finder_options options = {.pattern = headings->options.marks.pattern,
        .room = headings->options.room,
        .text_start = start,
        .text_end = {bk_reader_line(&headings->reader, (bk_line){last}).end},
        .start = start};
    bk_finder_open(&headings->find, &headings->reader, &options);
    headings->is_finding = true;
}

static bk_headings_state headings_marks_next(
    bk_headings *headings, uint32_t *work, bk_heading *heading) {
    BK_ASSERT(headings->options.marks.pattern != NULL);
    while (headings->line < headings->lines) {
        if (*work == 0) return BK_HEADINGS_MORE;
        if (!headings->is_finding) headings_marks_open(headings);
        const uint64_t steps = headings->find.run.steps;
        bk_match match;
        const bk_search_state state = bk_finder_next(&headings->find, *work, &match);
        BK_ASSERT(headings->find.run.steps >= steps);
        const uint64_t done = headings->find.run.steps - steps + LINE_WORK;
        *work = done < *work ? *work - (uint32_t)done : 0;
        if (state == BK_SEARCH_FOUND && mark_read(headings, &match, heading)) {
            return BK_HEADINGS_FOUND;
        }
        if (state != BK_SEARCH_END) continue;
        headings->is_finding = false;
        headings->line += MARK_LINES - MARK_LINES_SHARED;
    }
    return BK_HEADINGS_DONE;
}

// Regions ----------------------------------------------------------------------------------------

static bool region_read(bk_headings *headings, bk_line_bytes line, bk_heading *heading) {
    const bk_heading_pattern *regions = &headings->options.regions;
    BK_ASSERT(regions->pattern != NULL);
    BK_ASSERT(regions->label < regions->pattern->groups);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text text = {.pieces = &headings->reader,
        .pieces_start = line.start,
        .size_bytes = line.end - line.start};
    headings->options.room->steps_left = REGION_STEPS_MAX;
    if (bk_pattern_match(regions->pattern, headings->options.room, &text, places) !=
        BK_MATCH_FOUND) {
        return false;
    }
    bk_match range = {.start = {line.start + places[1]}, .end = {line.end}};
    const uint32_t label = 2U * regions->label;
    const bool has_label = label > 0 && places[label] != BK_PLACE_NONE &&
                           places[label + 1U] != BK_PLACE_NONE;
    if (has_label) {
        range.start.at = line.start + places[label];
        range.end.at = line.start + places[label + 1U];
    }
    if (part_is_empty(&range)) return false;
    *heading = (bk_heading){.range = range, .label = range};
    part_trim_end(&headings->reader, &heading->label);
    part_trim_start(&headings->reader, &heading->label);
    heading->has_line = part_trim_dashes(&headings->reader, &heading->label);
    return heading->has_line || !part_is_empty(&heading->label);
}

static bk_headings_state headings_regions_next(
    bk_headings *headings, uint32_t *work, bk_heading *heading) {
    BK_ASSERT(!headings->is_in_marks);
    BK_ASSERT(!headings->is_finding);
    while (headings->line < headings->lines) {
        if (*work == 0) return BK_HEADINGS_MORE;
        const bk_line_bytes line = bk_reader_line(&headings->reader, (bk_line){headings->line});
        const uint32_t done = line.end - line.start + LINE_WORK;
        *work = done < *work ? *work - done : 0;
        headings->line += 1;
        if (region_read(headings, line, heading)) return BK_HEADINGS_FOUND;
    }
    return BK_HEADINGS_DONE;
}

// All of them ------------------------------------------------------------------------------------

void bk_headings_open(
    bk_headings *headings, const bk_reader *reader, const bk_headings_options *options) {
    BK_ASSERT(options->room != NULL);
    BK_ASSERT(
        options->marks.pattern == NULL || options->marks.label < options->marks.pattern->groups);
    headings->reader = *reader;
    headings->options = *options;
    headings->lines = bk_reader_end(reader).of[BK_SUM_BREAKS] + 1U;
    headings->line = options->regions.pattern == NULL ? headings->lines : 0;
    headings->is_in_marks = false;
    headings->is_finding = false;
    headings->line_free = 0;
    headings->comment = (bk_headings_comment){.line = BK_INDEX_NONE};
}

bk_headings_state bk_headings_next(bk_headings *headings, uint32_t work, bk_heading *heading) {
    BK_ASSERT(work > 0);
    BK_ASSERT(heading != NULL);
    uint32_t left = work;
    if (!headings->is_in_marks) {
        const bk_headings_state state = headings_regions_next(headings, &left, heading);
        if (state != BK_HEADINGS_DONE) return state;
        headings->is_in_marks = true;
        headings->line = 0;
    }
    if (headings->options.marks.pattern == NULL) return BK_HEADINGS_DONE;
    BK_ASSERT(headings->line_free <= headings->lines);
    return headings_marks_next(headings, &left, heading);
}
