// The matches that find shows, in their order in the text, which follow the edits until the next
// search, as `FindDecorations` of Monaco. `docs/budgets/finding.md`.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_MATCHES_NONE UINT32_MAX

/// A place of the text, or one after it that is not a place, as a column past the end of a line or
/// the middle of a letter of two units. Then `byte` is the last place before it.
typedef struct bk_match_place {
    uint32_t byte;
    bool is_past;
} bk_match_place;

typedef struct bk_matches {
    bk_marks sets[2]; // The one that is seen, and the one that a search fills.
    uint32_t shown;
} bk_matches;

bk_matches bk_matches_create(bk_arena *arena, uint32_t count_max);

/// As `bk_marks_attach`, for the two sets.
bk_result bk_matches_attach(bk_matches *self, bk_document *document);
void bk_matches_detach(bk_matches *self, bk_document *document);

/// A search starts, and the old ones are still seen until `bk_matches_show`.
void bk_matches_start(bk_matches *self);
/// The next one. False if there are already `count_max`.
bool bk_matches_add(bk_matches *self, const bk_match *match);
void bk_matches_show(bk_matches *self);

uint32_t bk_matches_count(const bk_matches *self);
/// The marks of the ones that are seen. The index of each one is its number.
const bk_marks *bk_matches_marks(const bk_matches *self);
bk_match bk_matches_at(const bk_matches *self, uint32_t index);

/// The last one that ends before a place or at it, or the last of all. `BK_MATCHES_NONE` only if
/// there are none.
uint32_t bk_matches_before(const bk_matches *self, bk_match_place place);
/// The first one that starts at a place or after it, or the first of all.
uint32_t bk_matches_after(const bk_matches *self, bk_match_place place);

/// The one with the same range, or `BK_MATCHES_NONE`.
uint32_t bk_matches_find(const bk_matches *self, const bk_match *range);
/// The first one that touches a range, also with an end, or `BK_MATCHES_NONE`.
uint32_t bk_matches_touching(const bk_matches *self, const bk_match *range);
/// How many start before a range, or with it and end before it.
uint32_t bk_matches_rank(const bk_matches *self, const bk_match *range);
