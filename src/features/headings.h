// The headings of a text, to write them over a small picture of it: the lines as `// MARK: Tests`,
// and the regions as `// #region Tests`. `findSectionHeaders` of Monaco, with its rules for what
// the name of each one is.
//
// It reads the text once, in steps, and keeps nothing but where it is.
#pragma once

#include "base/units.h"
#include "features/find.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// What finds a heading, and which of its groups say something of it. Zero for none.
typedef struct bk_heading_pattern {
    const bk_pattern *pattern; // NULL for none of these headings.
    uint32_t label;            // Its name.
    uint32_t separator;        // If it has something, there is a line above the heading.
} bk_heading_pattern;

/// Compiles the pattern of the marks, `markSectionHeaderRegex`, whose groups are `label` and
/// `separator`. If it names a line break, `.` is one too. BK_PATTERN_WRONG also if it is blank, or
/// if it takes an empty text: it would be a heading everywhere. The result is of the workshop
/// until it is copied.
bk_pattern_error bk_heading_compile(bk_pattern_workshop *shop, bk_pattern_room *room,
    bk_name source, bk_pattern *made, bk_heading_pattern *marks);

/// Everything here belongs to the app, and has to last as long as the search.
typedef struct bk_headings_options {
    bk_heading_pattern regions; // The one that opens a region in the language. Without a label, it
                                // is what comes after it in the line.
    bk_heading_pattern marks;   // From `bk_heading_compile`.
    bk_pattern_room *room;      // Only for this search.
    // What a block comment starts and ends with. A mark inside of one does not have its end in the
    // name. Without one of them, nothing is taken out.
    bk_name comment_open;
    bk_name comment_close;
} bk_headings_options;

typedef struct bk_heading {
    bk_match range; // In the text.
    bk_match label; // Inside of the range. It may be empty if it has a line.
    bool has_line;  // A line goes above it.
    bool is_mark;   // Then it is only a heading if it is in a comment, which is not looked at here.
} bk_heading;

typedef enum bk_headings_state {
    BK_HEADINGS_FOUND,
    BK_HEADINGS_MORE, // It did its work, and there is text left.
    BK_HEADINGS_DONE,
} bk_headings_state;

/// What is known of the comments of a line, up to a place of it.
typedef struct bk_headings_comment {
    uint32_t line; // BK_INDEX_NONE for none.
    bk_byte from;  // What starts or ends a comment before it is counted.
    bool is_open;
} bk_headings_comment;

typedef struct bk_headings {
    bk_reader reader; // Valid as long as the text does not change. With a snapshot, until it goes.
    bk_headings_options options;
    uint32_t lines;
    uint32_t line; // The next one, or where the lines of `find` start.
    bool is_in_marks;
    bool is_finding;
    uint32_t line_free; // The first line after the last mark.
    bk_headings_comment comment;
    bk_finder find;
} bk_headings;

/// It points to itself, so it cannot be moved.
void bk_headings_open(
    bk_headings *headings, const bk_reader *reader, const bk_headings_options *options);

/// The next one: first all the regions, and then all the marks. It looks at `work` bytes more or
/// less, and at one line at least.
bk_headings_state bk_headings_next(bk_headings *headings, uint32_t work, bk_heading *heading);
