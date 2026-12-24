// Whether a line has a quote and a `\n` that is written in it, which is what
// `wrapOnEscapedLineFeeds` looks at. Of the long lines it is kept, and after an edit only what
// changed is read.
#pragma once

#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// As many as the long lines that a view knows at the same time.
#define BK_ESCAPES_LINES 4U

typedef struct bk_escapes_line {
    uint32_t line;
    uint32_t quote;  // Where there is one, from the start of the line, or UINT32_MAX.
    uint32_t escape; // The same of a `\n`.
    uint32_t from;   // What nobody read yet.
    uint32_t to;
    bool is_used;
} bk_escapes_line;

typedef struct bk_escapes {
    bk_escapes_line lines[BK_ESCAPES_LINES];
    uint32_t next; // The one that another line takes.
} bk_escapes;

/// The answer for a line of the text as it is now. `escapes` heard of every edit, or it is NULL:
/// then all of the line is read.
bool bk_escapes_has(
    bk_escapes *escapes, const bk_reader *reader, uint32_t line, bk_line_bytes bytes);

/// Whether something is kept of a line.
bool bk_escapes_has_line(const bk_escapes *escapes, uint32_t line);

/// An edit inside of one line, in bytes from its start.
typedef struct bk_escapes_edit {
    uint32_t line;
    uint32_t start;
    uint32_t end_old;
    uint32_t end_new;
} bk_escapes_edit;

void bk_escapes_change(bk_escapes *escapes, const bk_escapes_edit *edit);

/// An edit that took some lines away after `line` and put others. That one is another line now.
void bk_escapes_lines_change(bk_escapes *escapes, uint32_t line, uint32_t removed, uint32_t added);

void bk_escapes_clear(bk_escapes *escapes);
