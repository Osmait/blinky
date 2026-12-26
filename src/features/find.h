// Finds a pattern in a document, a part in each call. `docs/budgets/find.md` has the rules, and
// `text/search.h` does the same with a literal text, which is faster.
#pragma once

#include "base/units.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>

// Whether a pattern names a line break. `\W` may be one, and Monaco counts it, but not `\s`.
bool bk_find_has_breaks(const uint8_t *source, uint32_t source_bytes);

/// Compiles what somebody wrote, as Monaco reads it: if it names a line break it goes over the
/// whole text, and if not, over each line apart. The result is of the workshop until it is copied.
/// `BK_PATTERN_WRONG` if it is empty.
bk_pattern_error bk_find_compile(bk_pattern_workshop *shop, const uint8_t *source,
    uint32_t source_bytes, bool ignores_case, bk_pattern *made);

/// Everything here belongs to the app, and has to last as long as the search.
typedef struct bk_finder_options {
    const bk_pattern *pattern; // From `bk_find_compile`.
    bk_pattern_room *room;     // Only for this search.
    const bk_word_ends *ends;  // Only whole words, or NULL for any.
    // The text that the pattern sees, and the first place where a match may start. All of them are
    // places of the document.
    bk_byte text_start;
    bk_byte text_end;
    bk_byte start;
    bool is_cut; // The text goes on after `text_end`: a word ends there only if its letters say so.
} bk_finder_options;

typedef struct bk_finder {
    bk_reader reader; // Of a snapshot, or of a document until its next change or question of room.
    const bk_word_ends *ends; // The one of the options.
    bk_pattern_run run;
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    uint32_t
        lines_left; // They may have more matches: the pattern takes too long, or too much room.
    uint32_t line_start; // Where it was when it started to count the steps of a line.
    uint32_t line_reach; // The furthest place where it has been seen since then.
    uint32_t line_looks; // How many times it has looked at the steps since then.
    uint64_t line_steps; // The steps that it had.
    bool is_line_left;   // The line is already in `lines_left`.
    bool has_ended;
    bool is_cut; // The one of the options.
} bk_finder;

_Static_assert(sizeof(bk_finder) < 512, "docs/budgets/find.md");

/// It points to itself, so it cannot be moved.
void bk_finder_open(bk_finder *find, const bk_reader *reader, const bk_finder_options *options);

/// The same text is in another place: a document that is asked for room may move its letters.
void bk_finder_reader_set(bk_finder *find, const bk_reader *reader);

/// Does so many steps more or less. A step is some 10 to 50 nanoseconds.
bk_search_state bk_finder_next(bk_finder *find, uint32_t work_steps, bk_match *match);

/// A group of the last match, where zero is the whole of it. False if it did not take part.
bool bk_finder_group(const bk_finder *find, uint32_t group, bk_match *match);
