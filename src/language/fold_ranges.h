// A list of ranges that can be folded, and how a new list takes the place of an old one without
// losing what a person folded: `FoldingRegions` of Monaco.
//
// They are in order of their first line, no two have the same one, and each one is inside of
// another or apart from it. Its first line is always seen, and the others are hidden while it is
// folded.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_FOLD_NONE UINT32_MAX
/// Of one list. The parent of each one is kept in two bytes.
#define BK_FOLDS_MAX 65534U

/// What a range is, if whoever gives it knows. From `BK_FOLD_OWN` to 255 they are of the app.
#define BK_FOLD_PLAIN 0U
#define BK_FOLD_COMMENT 1U
#define BK_FOLD_IMPORTS 2U
#define BK_FOLD_REGION 3U
#define BK_FOLD_OWN 4U

typedef enum bk_fold_source {
    BK_FOLD_FOUND,     // From the indentation, or from the app.
    BK_FOLD_MADE,      // By a person, from what was selected.
    BK_FOLD_RECOVERED, // It was found and folded once. Now nobody finds it, and it is still there.
} bk_fold_source;

typedef struct bk_fold_range {
    uint32_t start_line;
    uint32_t end_line; // The last one.
    uint32_t kind;
    bk_fold_source source;
    bool is_collapsed;
} bk_fold_range;

#define BK_FOLD_IS_COLLAPSED 1U
#define BK_FOLD_IS_MADE 2U
#define BK_FOLD_IS_RECOVERED 4U

typedef struct bk_fold_list {
    uint32_t *starts;
    uint32_t *ends;
    uint16_t *parents; // `UINT16_MAX` if there is none.
    uint8_t *kinds;
    uint8_t *flags; // From 8 on, they are of whoever has the list.
    uint32_t count;
    uint32_t count_max;
} bk_fold_list;

/// The first lines of what is selected, in order. The same one may be more than once.
typedef struct bk_fold_lines {
    const uint32_t *of;
    uint32_t count;
} bk_fold_lines;

bk_fold_list bk_fold_list_create(bk_arena *arena, uint32_t count_max);

bk_fold_range bk_fold_list_at(const bk_fold_list *list, uint32_t index);

/// After the last one, which does not start after it. There has to be room.
void bk_fold_list_add(bk_fold_list *list, const bk_fold_range *fold);

/// Says again which one each one is inside of: `ensureParentIndices`. False if they are not as they
/// should be, which only edits do: one starts before the one before it, or crosses another one. One
/// may start where another one ends: the ones around any line are still around each other.
bool bk_fold_list_nest(bk_fold_list *list);

/// Whether one is after the one before it and inside of the same one as when they were nested, if
/// the ones before it are too. If all of them are, nesting them again would change nothing.
bool bk_fold_list_is_next(const bk_fold_list *list, uint32_t index);

/// Whether each one starts after the one before it. They may cross.
bool bk_fold_list_is_sorted(const bk_fold_list *list);

/// The one around another one, or `BK_FOLD_NONE`.
uint32_t bk_fold_list_parent(const bk_fold_list *list, uint32_t index);

/// The first one that starts at a line or after it, or how many there are.
uint32_t bk_fold_list_from(const bk_fold_list *list, uint32_t line);

/// The smallest one that has a line, or `BK_FOLD_NONE`.
uint32_t bk_fold_list_find(const bk_fold_list *list, uint32_t line);

/// Whether some line goes from one to another, both of them included.
bool bk_fold_lines_have(const bk_fold_lines *lines, uint32_t first, uint32_t last);

/// Which ranges stay when there are more than the limit: all the ones of the levels before one, and
/// the first ones of that level. The rest are too deep.
typedef struct bk_fold_share {
    uint32_t level;
    uint32_t of_level;
} bk_fold_share;

/// `toIndentRanges`, with how many there are of each level.
bk_fold_share bk_fold_share_of(const uint32_t *counts, uint32_t levels, uint32_t limit);

typedef struct bk_fold_merge {
    const bk_fold_list *found; // Every one that there is now.
    bk_fold_list *kept;        // What was folded or made by hand, in any order. It is put in order
                               // here, and its parents are lost.
    uint32_t lines;            // Of the text.
    bk_fold_lines selected;    // One that has changed around them opens.
} bk_fold_merge;

/// `sanitizeAndMerge`: both lists in one. What is made by hand wins. Answers how many were left out
/// because `merged` has no room. What each one is inside of is for `bk_fold_list_nest`.
uint32_t bk_fold_list_merge(const bk_fold_merge *of, bk_fold_list *merged);
