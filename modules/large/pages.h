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

#include <stdbool.h>
#include <stdint.h>

#define BK_LARGE_GROUP_PAGES 256U
#define BK_LARGE_NUMBERS_MAX (1U << 24U)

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
    uint32_t live;    // The ones that are not BK_LARGE_GONE.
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
    return page->number_and_flags & 255U;
}

static inline uint32_t bk_large_page_number(const bk_large_page *page) {
    return page->number_and_flags >> 8U;
}

static inline bool bk_large_page_is(const bk_large_page *page, uint32_t flag) {
    return (page->number_and_flags & flag) != 0;
}

void bk_large_page_flags_set(bk_large_page *page, uint32_t flags);

const bk_large_page *bk_large_pages_at(const bk_large_pages *pages, uint32_t index);

/// Changes one. Its number stays.
void bk_large_pages_set(bk_large_pages *pages, uint32_t index, const bk_large_page *page);

/// What there is before a page, or in all of them if `index` is their count.
bk_large_sums bk_large_pages_before(const bk_large_pages *pages, uint32_t index);

/// The page of a byte, which is not gone, and where it starts. At the end of the file it is the
/// last one.
uint32_t bk_large_pages_find(const bk_large_pages *pages, uint64_t byte, uint64_t *start);

/// The page that has the end of the line `line` - 1, and how many ends there are before it. False
/// if some page before it is not known, or if there are not so many.
bool bk_large_pages_find_line(
    const bk_large_pages *pages, uint64_t line, uint32_t *index, uint64_t *before);

/// The first page with a number, or with a larger one if there is none.
uint32_t bk_large_pages_from(const bk_large_pages *pages, uint32_t number);

/// The first page with a number, or the count of the pages if there is none.
uint32_t bk_large_pages_numbered(const bk_large_pages *pages, uint32_t number);

/// The next page that is not gone, from `index` on, or the count of the pages. And the last one
/// before `index`, or the count too.
uint32_t bk_large_pages_live_from(const bk_large_pages *pages, uint32_t index);
uint32_t bk_large_pages_live_before(const bk_large_pages *pages, uint32_t index);

/// The first one that nobody has read, from `index` on, or the count of the pages.
uint32_t bk_large_pages_unknown_from(const bk_large_pages *pages, uint32_t index);
