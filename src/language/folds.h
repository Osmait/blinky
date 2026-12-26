// The folds of one editor: which ranges there are, which ones are folded, and how both follow the
// text. `FoldingController` and `FoldingModel` of Monaco, in steps that the app gives.
// `docs/budgets/folds.md` says what they cost. `fold_commands.h` folds and opens them.
//
// An edit moves the ranges with the text. The steps find them again, and then the new ones take
// their place at once and keep what was folded.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "language/fold_given.h"
#include "language/fold_ranges.h"
#include "language/fold_scan.h"
#include "language/indents.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

/// `foldingMaximumRegions` of Monaco goes from 10 to 65,000.
#define BK_FOLDS_LIMIT 5000U

typedef struct bk_folds_options {
    bool is_enabled;      // `folding`. Without it there are none, and nothing is remembered.
    bool uses_given;      // `foldingStrategy`: false for `indentation`.
    bool folds_imports;   // `foldingImportsByDefault`.
    bool opens_after_end; // `unfoldOnClickAfterEndOfLine`.
    uint32_t limit;       // `foldingMaximumRegions`, up to `limit_max`.
} bk_folds_options;

typedef struct bk_folds_limits {
    uint32_t limit_max;
    uint32_t kept_max; // Besides them, for what was made by hand or is not found any more.
} bk_folds_limits;

/// Where the ranges that were found come from.
typedef enum bk_folds_origin {
    BK_FOLDS_NOWHERE,
    BK_FOLDS_INDENTS,
    BK_FOLDS_GIVEN,
} bk_folds_origin;

typedef struct bk_folds {
    bk_document *document; // NULL if they follow none.
    bk_indents *indents;
    bk_folds_options options;
    uint32_t limit_max;
    bk_fold_list shown; // The ones that there are, moved by the edits.
    // What there is from the place of each end to the end of its line, in bytes. During an edit, a
    // place, if the flags say so.
    uint32_t *start_tails;
    uint32_t *end_tails;
    bk_fold_list next;  // What takes the place of `shown`.
    bk_fold_list kept;  // For merging.
    bk_fold_list found; // The last ones that were found, as they were.
    bk_folds_origin origin;
    uint64_t origin_version; // Of the lines, or of the document if the app gave them.
    uint32_t found_count;    // How many there would be without a limit.
    uint64_t none_version;   // The app has no ranges for this version of the document.
    bk_fold_scan scan;
    bool is_scanning;
    bool is_stale;           // The ones that are shown are not the ones of the text as it is now.
    bool is_ordered;         // And none crosses another. Otherwise an edit looks at all of them.
    bool is_sorted;          // By where they start, and no two start in the same line.
    bool has_folded_imports; // Only once, so that what a person opens stays open.
    uint32_t followed;       // Ranges that edits looked at since the last merge, if they were many.
    uint32_t left_out;       // In the last merge, because there was no room.
    uint64_t version;        // It goes up when something that is shown changes, but for an edit.
} bk_folds;

bk_folds bk_folds_create(bk_arena *arena, const bk_folds_limits *limits);

/// They follow the document of `indents`, which has to live longer, until `bk_folds_detach`. Their
/// address cannot change meanwhile. `BK_LIMIT_REACHED` if too many objects follow the document.
bk_result bk_folds_attach(bk_folds *folds, bk_indents *indents, const bk_folds_options *options);
void bk_folds_detach(bk_folds *folds);

/// With another limit, or when they are turned off or on, all of them are forgotten, as in Monaco.
void bk_folds_options_set(bk_folds *folds, const bk_folds_options *options);

typedef enum bk_folds_state {
    BK_FOLDS_DONE,        // Until the text changes.
    BK_FOLDS_MORE,        // There are more steps.
    BK_FOLDS_NEED_RANGES, // `bk_folds_give` for the text as it is now.
} bk_folds_state;

/// Whether the next step takes the new ranges. It is the only one that looks at `selected`.
bool bk_folds_joins_next(const bk_folds *folds);

/// Does a part of the work. When it ends, the new ranges take the place of the old ones: the ones
/// that something of `selected` is inside of open, unless they are as they were.
bk_folds_state bk_folds_step(bk_folds *folds, const bk_fold_lines *selected);

/// Whether the next step has nothing to do: the ranges are the ones of the text as it is now.
bool bk_folds_is_ready(const bk_folds *folds);

/// The ranges of the app for one version of the document, which are put in order in their own
/// place. With NULL there are none, and the indentation says them. `BK_INVALID` if the document has
/// another version now.
bk_result bk_folds_give(bk_folds *folds, uint64_t version, bk_fold_given *ranges, uint32_t count);

/// The app has other ranges for the same text: the steps ask for them again.
void bk_folds_forget_given(bk_folds *folds);

/// Lines that are hidden.
typedef struct bk_fold_hidden {
    uint32_t first;
    uint32_t last;
} bk_fold_hidden;

/// The lines that the folded ranges hide, in order and without the ones that are inside of others.
/// Between an edit and the steps they may be out of order, or cross each other.
/// `*next` starts at zero. False if there are no more.
bool bk_folds_hidden_next(const bk_folds *folds, uint32_t *next, bk_fold_hidden *hidden);

/// A walk by the ranges that may be around a line, from the last one to the first, for who looks at
/// where each one starts and ends. When some cross each other, it is by all of them.
uint32_t bk_folds_around_first(const bk_folds *folds, uint32_t line);
uint32_t bk_folds_around_next(const bk_folds *folds, uint32_t index);

/// The folded range that hides a line, the one around all of the others, or `BK_FOLD_NONE`.
uint32_t bk_folds_hiding(const bk_folds *folds, uint32_t line);

/// Takes the place of what is shown. For the commands: `next` has the new ones.
void bk_folds_publish(bk_folds *folds);

/// After some were folded or opened.
void bk_folds_touch(bk_folds *folds);
