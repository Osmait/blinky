// The whole file as a list of pages, in order. For each one it has where its bytes are, how many
// they are, and how many lines, with their sums for each group of 256 pages. So finding a byte or a
// line goes over the groups and then over one of them: 600 and 256 steps with 10 GB.
//
// Everything is counted as the file would be saved now. A page that nobody has read counts with the
// bytes that it should have, and its lines are not known.
//
// A page has a number that never changes, and the numbers go up along the file. One that grows too
// much becomes several with the same number, one after the other.
#pragma once

#include "base/arena.h"
#include "large/count.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LARGE_GROUP_PAGES 256U
#define BK_LARGE_NUMBERS_MAX (1U << 23U)
#define BK_LARGE_NUMBER_SHIFT 9U
#define BK_LARGE_NOWHERE UINT64_MAX

typedef struct bk_large_page {
    // A byte of the file. In an edited page, its first piece in the room of edited text, or
    // BK_LARGE_NOWHERE while the window has its text.
    uint64_t where;
    uint32_t bytes;
    uint32_t breaks; // Zero until it is known.
    uint32_t sum;    // Of the bytes of the file. Zero if it is not known.
    uint32_t number_and_flags;
} bk_large_page;

typedef struct bk_large_sums {
    uint64_t bytes;
    uint64_t breaks;
    uint64_t counted; // Of the bytes, the ones of the pages that are known.
    uint32_t unknown; // Pages that nobody has read.
} bk_large_sums;

typedef struct bk_large_pages {
    bk_large_page *pages;
    bk_large_sums *groups;
    uint32_t count;
    uint32_t count_max;
} bk_large_pages;

bk_large_pages bk_large_pages_create(bk_arena *arena, uint32_t count_max);

/// The pages of a file that nobody has read. There is always one at least.
void bk_large_pages_open(bk_large_pages *pages, uint64_t file_bytes, uint32_t page_bytes);

static inline uint32_t bk_large_page_flags(const bk_large_page *page) {
    return page->number_and_flags & BK_LARGE_FLAGS;
}

static inline uint32_t bk_large_page_number(const bk_large_page *page) {
    return page->number_and_flags >> BK_LARGE_NUMBER_SHIFT;
}

static inline bool bk_large_page_is(const bk_large_page *page, uint32_t flag) {
    return (page->number_and_flags & flag) != 0;
}

void bk_large_page_flags_set(bk_large_page *page, uint32_t flags);

/// How many bytes one that nobody edited has in the file.
static inline uint32_t bk_large_page_file_bytes(const bk_large_page *page) {
    return page->bytes - (bk_large_page_is(page, BK_LARGE_PLUS) ? 1U : 0U);
}

/// How long the text of an edited one is, also once it is saved. If the file grew at its end, it is
/// as long at least. Undo finds its places with this, so a page that another one with its number
/// follows never forgets its lines, unless it has nothing.
static inline uint32_t bk_large_page_edited_bytes(const bk_large_page *page) {
    return bk_large_page_file_bytes(page) -
           (bk_large_page_is(page, BK_LARGE_PAIRS) ? page->breaks : 0U);
}

const bk_large_page *bk_large_pages_at(const bk_large_pages *pages, uint32_t index);

/// Changes one. Its number stays.
void bk_large_pages_set(bk_large_pages *pages, uint32_t index, const bk_large_page *page);

/// What was before a page in the file is not there any more, or the page is not. If the one before
/// it ends with half of a line break, it keeps it with the other half of its own: BK_LARGE_PLUS.
void bk_large_pages_break_keep(bk_large_pages *pages, uint32_t index);

/// Puts some copies of a page after it. The caller changes them later.
void bk_large_pages_split(bk_large_pages *pages, uint32_t index, uint32_t more);

/// Adds one at the end, with the next number. False if there is no room.
bool bk_large_pages_add(bk_large_pages *pages, const bk_large_page *page);

/// Gives them new numbers, when nobody remembers the old ones: no two are the same.
void bk_large_pages_number(bk_large_pages *pages);

/// Takes out the ones from `count` on.
void bk_large_pages_cut(bk_large_pages *pages, uint32_t count);

/// The same, but they can come back as long as `room` pages at most are added in the middle. There
/// has to be a place for all of them.
void bk_large_pages_put_by(bk_large_pages *pages, uint32_t count, uint32_t room);
/// So many pages come back, after the first `count`.
void bk_large_pages_put_back(bk_large_pages *pages, uint32_t count, uint32_t more);

/// Takes out for good the ones that are BK_LARGE_GONE, but leaves one page at least.
void bk_large_pages_sweep(bk_large_pages *pages);

/// What there is before a page, or in all of them if `index` is their count.
bk_large_sums bk_large_pages_before(const bk_large_pages *pages, uint32_t index);

/// The page of a byte, and where it starts. At the end of the file it is the last one that has
/// something. If there is nothing at all, it is the first one that is not gone.
uint32_t bk_large_pages_find(const bk_large_pages *pages, uint64_t byte, uint64_t *start);

/// The page that has the end of the line `line` - 1, and how many ends there are before it. False
/// if some page before it is not known, or if there are not so many.
bool bk_large_pages_find_line(
    const bk_large_pages *pages, uint64_t line, uint32_t *index, uint64_t *before);

/// The first page with a number, or with a larger one if there is none.
uint32_t bk_large_pages_from(const bk_large_pages *pages, uint32_t number);

/// The first page with a number, or the count of the pages if there is none.
uint32_t bk_large_pages_numbered(const bk_large_pages *pages, uint32_t number);

/// The next page that has something and is not gone, from `index` on, or the count of the pages.
/// And the last one before `index`, or the count too.
uint32_t bk_large_pages_live_from(const bk_large_pages *pages, uint32_t index);
uint32_t bk_large_pages_live_before(const bk_large_pages *pages, uint32_t index);

/// The first one that nobody has read, from `index` on, or the count of the pages.
uint32_t bk_large_pages_unknown_from(const bk_large_pages *pages, uint32_t index);
