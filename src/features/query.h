// What somebody searches, literal or a pattern, in one part of a text or going around from a place,
// as `findMatches`, `findNextMatch` and `findPreviousMatch` of the model of Monaco.
// `docs/budgets/finding.md`.
#pragma once

#include "features/find.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>

/// Everything here has to last as long as its searches.
typedef struct bk_query {
    const uint8_t *text; // Of a literal: with `\n` in each line break.
    uint32_t text_bytes; // Zero finds nothing.
    bool ignores_case;
    const bk_pattern *pattern; // From `bk_find_compile`, or NULL if it is a literal.
    bk_pattern_room *room;     // Only for one search at a time.
    bk_word_ends ends;         // Only whole words, or without separators for any.
} bk_query;

/// Whether a match may go over more than one line, so that lines are not looked at apart.
bool bk_query_has_lines(const bk_query *query);

typedef struct bk_query_run {
    bool is_literal;
    bool is_nothing;
    bk_search literal;
    bk_finder find;
} bk_query_run;

/// The matches of a part of the text, which are the ones of that text alone. It points to itself,
/// so it cannot be moved. The reader has to last as long as it does.
void bk_query_open(
    bk_query_run *run, const bk_query *query, const bk_reader *reader, bk_match range);

/// The same text is in another place: a document that is asked for room may move its letters, and
/// its version is the same. So who goes on over a document, and not over a snapshot, says where the
/// text is before each part of the work.
void bk_query_reader_set(bk_query_run *run, const bk_reader *reader);

/// Does so many steps, more or less, and takes the ones that it did from `work`, which is not zero:
/// one at least, and all of them if it answers `BK_SEARCH_MORE`. A step is some 10 to 50
/// nanoseconds: one of a pattern, or 256 bytes of a literal.
bk_search_state bk_query_next(bk_query_run *run, uint32_t *work, bk_match *match);

/// Takes some steps from the ones that are left.
void bk_query_spend(uint32_t *work, uint64_t steps);

/// The groups of the last match, `BK_PATTERN_GROUPS_MAX` at most, and answers how many. One that
/// did not take part starts after its end.
uint32_t bk_query_groups(const bk_query_run *run, const bk_query *query, const bk_match *match,
    bk_match *groups, uint32_t groups_max);

/// Where a hunt starts, and the parts of the text where it goes: in order and without any letter in
/// two of them. Each one is a text by itself, as in `bk_query_open`. There is one at least, and
/// they last as long as the hunt.
typedef struct bk_query_places {
    const bk_match *areas;
    uint32_t areas_count;
    uint32_t from;
    // Where a match that is known ends, in the same area and before `from`, or zero. What goes over
    // lines is looked for from there on, and not from the start of the area.
    uint32_t known;
    bool is_past; // It is after the start of the letter at `from`.
    bool is_back;
} bk_query_places;

/// The first match from a place, or the last one before it, going around the parts once. They are
/// the ones that a search of all the text finds: with `aa` in `aaa`, there is none at the second
/// letter, also if it is asked from there.
typedef struct bk_query_hunt {
    bk_query query;
    bk_reader reader;
    bk_query_run run;
    bk_query_places places; // `from` is in one of the areas.
    uint32_t area;          // The one of now.
    bk_byte end;            // Where a match of this turn ends at most.
    bool has_found;         // Going back, one that may not be the last.
    bk_match found;
    bool is_by_lines;    // Going back, each line is looked at apart.
    uint32_t line;       // Then, the one of now.
    uint32_t line_first; // And the first one of the area.
    uint32_t turns;
    uint32_t turns_max;
} bk_query_hunt;

/// It cannot be moved either. From a place out of the areas it starts at the next one, or at the
/// end of the one before going back.
void bk_query_hunt_open(bk_query_hunt *hunt, const bk_query *query, const bk_reader *reader,
    const bk_query_places *places);

/// As `bk_query_reader_set`.
void bk_query_hunt_reader_set(bk_query_hunt *hunt, const bk_reader *reader);

/// `BK_SEARCH_FOUND` once, or `BK_SEARCH_END` if there is none in all the areas. `work` is as in
/// `bk_query_next`.
bk_search_state bk_query_hunt_next(bk_query_hunt *hunt, uint32_t *work, bk_match *match);
