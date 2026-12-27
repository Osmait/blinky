// How each line starts: how deep it is, and whether it has anything else. Folds and guides need
// nothing else of the text, so it is read once and not after each edit. `docs/budgets/folds.md`
// says what it costs.
//
// It follows its document. What is known is always the first lines: the steps read the rest.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

/// Any line that starts with more blanks is as deep as this.
#define BK_HEAD_DEPTH_MAX 16383U
/// What is after so many blanks is not looked at: the line has text there.
#define BK_HEAD_BLANKS_MAX 16384U
#define BK_INDENTS_LINES_MAX (1U << 29U)
#define BK_INDENTS_PAGE_LINES 1024U

typedef enum bk_head_kind {
    BK_HEAD_TEXT,
    BK_HEAD_BLANK,  // Only spaces and tabs, or nothing.
    BK_HEAD_OPENS,  // The mark where a region starts, as `#region`.
    BK_HEAD_CLOSES, // The one where it ends.
} bk_head_kind;

typedef struct bk_head {
    bk_head_kind kind;
    uint32_t depth; // Visible columns before its first letter: `computeIndentLevel`. Zero if blank.
} bk_head;

/// Some lines in a row, as they are kept.
typedef struct bk_heads {
    const uint16_t *of; // Valid until the next change. `bk_head_of` says what each one is.
    uint32_t line;      // The first one.
    uint32_t lines;
} bk_heads;

typedef struct bk_indents_limits {
    uint32_t lines_max;      // The ones after them are never known.
    uint32_t line_bytes_max; // A longer line is not looked at for the mark of a region.
    uint32_t pattern_ways_max;
    uint32_t pattern_marks_words;
} bk_indents_limits;

typedef struct bk_indents_rules {
    const bk_languages *languages; // They have to live as long as this. NULL if there are none.
    uint32_t language;             // `BK_INDEX_NONE` if it has none.
    uint32_t tab_size;             // At least 1.
} bk_indents_rules;

typedef struct bk_indents {
    bk_document *document; // NULL if it follows none.
    bk_indents_rules rules;
    bk_tree_nodes nodes; // The items are the pages, and add up their lines and the ones with text.
    uint32_t root;
    uint16_t *heads;     // Of every page.
    uint32_t *page_next; // Of a free one, the next free one.
    uint32_t pages_max;
    uint32_t pages_top; // From this one on, nobody has used them.
    uint32_t pages_free;
    uint32_t free_first;
    uint32_t lines_max;
    uint32_t known;   // The lines before this one.
    uint64_t version; // It goes up when some line that is known starts in another way, or is
                      // another one.
    uint8_t *line;    // One that is in several pieces of the text.
    uint32_t line_bytes_max;
    bk_pattern_room room;
    uint16_t *fresh; // What goes in some pages.
    // Known lines that a command changed, and that are read when it ends: a command over every
    // line, or with many edits in one, reads them in one walk.
    uint32_t touched;
    uint32_t touched_lines;
} bk_indents;

/// Where the lines are kept.
typedef struct bk_indents_room {
    uint16_t *heads;
    uint32_t *page_next;
    bk_tree_nodes nodes;
    uint32_t pages_max;
    uint32_t lines_max;
} bk_indents_room;

bk_indents bk_indents_create(bk_arena *arena, const bk_indents_limits *limits);

/// Over an arena that measures it only counts.
bk_indents_room bk_indents_room_create(bk_arena *arena, uint32_t lines_max);

/// Goes to a larger room, and what is known stays so. The one before is not used any more.
void bk_indents_grow(bk_indents *indents, const bk_indents_room *room);

/// From now on it follows a document, until `bk_indents_detach`. Its address cannot change
/// meanwhile. `BK_LIMIT_REACHED` if too many objects follow it. It reads nothing yet.
bk_result bk_indents_attach(
    bk_indents *indents, bk_document *document, const bk_indents_rules *rules);
void bk_indents_detach(bk_indents *indents);

/// Another tab or another language. If something is different, every line is read again.
void bk_indents_rules_set(bk_indents *indents, const bk_indents_rules *rules);

/// Reads up to `BK_INDENTS_PAGE_LINES` lines more. False if there are none left, or no room.
bool bk_indents_step(bk_indents *indents);

/// Whether the steps have nothing else to do. Some lines may not be known: they do not fit.
bool bk_indents_is_done(const bk_indents *indents);

/// Whether every line of the text is known.
bool bk_indents_is_whole(const bk_indents *indents);

bk_head bk_head_of(uint16_t kept);

/// How a line of the text starts, which is read if it is not known.
bk_head bk_indents_at(bk_indents *indents, const bk_reader *reader, bk_line line);

/// The language of the text, or NULL.
const bk_language *bk_indents_language(const bk_indents *indents);

/// The letters of a line, valid until the next call or the next change. False if there are more
/// than `line_bytes_max`.
bool bk_indents_text(bk_indents *indents, const bk_reader *reader, bk_line line, bk_name *text);

/// The known lines that are together with one of them.
bk_heads bk_indents_around(const bk_indents *indents, uint32_t line);

/// The closest line that has text, before one or after it, or `UINT32_MAX` if there is none. Only
/// the known ones are looked at, and `line` is one of them.
uint32_t bk_indents_text_before(const bk_indents *indents, uint32_t line);
uint32_t bk_indents_text_after(const bk_indents *indents, uint32_t line);
