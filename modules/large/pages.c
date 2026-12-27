#include "large/pages.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "large/count.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint32_t pages_groups(uint32_t count) {
    return (count + BK_LARGE_GROUP_PAGES - 1U) / BK_LARGE_GROUP_PAGES;
}

bk_large_pages bk_large_pages_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= BK_LARGE_NUMBERS_MAX);
    const uint32_t groups = pages_groups(count_max);
    return (bk_large_pages){
        .pages = bk_arena_take(
            arena, (uint64_t)count_max * sizeof(bk_large_page), alignof(bk_large_page)),
        .groups = bk_arena_take(
            arena, (uint64_t)groups * sizeof(bk_large_sums), alignof(bk_large_sums)),
        .count_max = count_max,
    };
}

void bk_large_page_flags_set(bk_large_page *page, uint32_t flags) {
    BK_ASSERT(page != NULL);
    BK_ASSERT(flags <= BK_LARGE_FLAGS);
    page->number_and_flags = (page->number_and_flags & ~BK_LARGE_FLAGS) | flags;
}

static bool pages_is_gone(const bk_large_page *page) {
    return bk_large_page_is(page, BK_LARGE_GONE);
}

static bool pages_is_empty(const bk_large_page *page) {
    return pages_is_gone(page) || page->bytes == 0;
}

static void pages_sum(bk_large_sums *sums, const bk_large_page *page) {
    BK_ASSERT(sums != NULL);
    if (pages_is_gone(page)) return;
    const bool is_known = bk_large_page_is(page, BK_LARGE_KNOWN);
    BK_ASSERT(is_known || page->breaks == 0);
    sums->bytes += page->bytes;
    sums->breaks += page->breaks;
    sums->counted += is_known ? page->bytes : 0U;
    sums->unknown += is_known ? 0U : 1U;
}

// The sums of the groups from the one of a page on.
static void pages_sum_from(bk_large_pages *pages, uint32_t index) {
    BK_ASSERT(pages->count <= pages->count_max);
    const uint32_t groups = pages_groups(pages->count);
    for (uint32_t group = index / BK_LARGE_GROUP_PAGES; group < groups; group += 1) {
        const uint32_t start = group * BK_LARGE_GROUP_PAGES;
        const uint32_t left = pages->count - start;
        const uint32_t count = left < BK_LARGE_GROUP_PAGES ? left : BK_LARGE_GROUP_PAGES;
        bk_large_sums sums = {.bytes = 0};
        for (uint32_t at = 0; at < count; at += 1) pages_sum(&sums, &pages->pages[start + at]);
        pages->groups[group] = sums;
    }
    BK_ASSERT(groups > 0);
}

void bk_large_pages_open(bk_large_pages *pages, uint64_t file_bytes, uint32_t page_bytes) {
    BK_ASSERT(page_bytes > 0);
    const uint64_t whole = (file_bytes + page_bytes - 1U) / page_bytes;
    BK_ASSERT(whole <= pages->count_max);
    pages->count = whole == 0 ? 1U : (uint32_t)whole;
    for (uint32_t index = 0; index < pages->count; index += 1) {
        const uint64_t where = (uint64_t)index * page_bytes;
        const uint64_t left = file_bytes - where;
        pages->pages[index] = (bk_large_page){
            .where = where,
            .bytes = left < page_bytes ? (uint32_t)left : page_bytes,
            .number_and_flags = index << BK_LARGE_NUMBER_SHIFT,
        };
    }
    pages_sum_from(pages, 0);
}

const bk_large_page *bk_large_pages_at(const bk_large_pages *pages, uint32_t index) {
    BK_ASSERT(pages != NULL);
    BK_ASSERT(index < pages->count);
    return &pages->pages[index];
}

void bk_large_pages_set(bk_large_pages *pages, uint32_t index, const bk_large_page *page) {
    BK_ASSERT(index < pages->count);
    bk_large_page *own = &pages->pages[index];
    BK_ASSERT(bk_large_page_number(own) == bk_large_page_number(page));
    bk_large_sums *group = &pages->groups[index / BK_LARGE_GROUP_PAGES];
    bk_large_sums before = {.bytes = 0};
    bk_large_sums after = {.bytes = 0};
    pages_sum(&before, own);
    pages_sum(&after, page);
    BK_ASSERT(group->bytes >= before.bytes);
    BK_ASSERT(group->breaks >= before.breaks);
    group->bytes = group->bytes - before.bytes + after.bytes;
    group->breaks = group->breaks - before.breaks + after.breaks;
    group->counted = group->counted - before.counted + after.counted;
    group->unknown = group->unknown - before.unknown + after.unknown;
    *own = *page;
}

void bk_large_pages_break_keep(bk_large_pages *pages, uint32_t index) {
    bk_large_page page = *bk_large_pages_at(pages, index);
    if (!bk_large_page_is(&page, BK_LARGE_AFTER_CR)) return;
    BK_ASSERT(index > 0);
    bk_large_page before = *bk_large_pages_at(pages, index - 1U);
    BK_ASSERT(!bk_large_page_is(&before, BK_LARGE_EDITED));
    BK_ASSERT(!bk_large_page_is(&before, BK_LARGE_PLUS));
    before.bytes += 1U;
    bk_large_page_flags_set(&before, bk_large_page_flags(&before) | BK_LARGE_PLUS);
    bk_large_pages_set(pages, index - 1U, &before);
    bk_large_page_flags_set(&page, bk_large_page_flags(&page) & ~BK_LARGE_AFTER_CR);
    bk_large_pages_set(pages, index, &page);
}

void bk_large_pages_split(bk_large_pages *pages, uint32_t index, uint32_t more) {
    BK_ASSERT(index < pages->count);
    BK_ASSERT(more <= pages->count_max - pages->count);
    const uint32_t after = pages->count - index - 1U;
    bk_memory_move(&pages->pages[index + 1U + more], &pages->pages[index + 1U],
        (uint64_t)after * sizeof(bk_large_page));
    for (uint32_t at = 1; at <= more; at += 1) pages->pages[index + at] = pages->pages[index];
    pages->count += more;
    pages_sum_from(pages, index);
}

bool bk_large_pages_add(bk_large_pages *pages, const bk_large_page *page) {
    BK_ASSERT(pages->count > 0);
    const uint32_t number = bk_large_page_number(&pages->pages[pages->count - 1U]) + 1U;
    if (pages->count == pages->count_max || number == BK_LARGE_NUMBERS_MAX) return false;
    bk_large_page *own = &pages->pages[pages->count];
    *own = *page;
    own->number_and_flags = (number << BK_LARGE_NUMBER_SHIFT) | bk_large_page_flags(page);
    pages->count += 1U;
    pages_sum_from(pages, pages->count - 1U);
    return true;
}

void bk_large_pages_number(bk_large_pages *pages) {
    BK_ASSERT(pages->count > 0);
    BK_ASSERT(pages->count <= BK_LARGE_NUMBERS_MAX);
    for (uint32_t index = 0; index < pages->count; index += 1) {
        bk_large_page *page = &pages->pages[index];
        page->number_and_flags = (index << BK_LARGE_NUMBER_SHIFT) | bk_large_page_flags(page);
    }
}

void bk_large_pages_cut(bk_large_pages *pages, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= pages->count);
    pages->count = count;
    pages_sum_from(pages, count - 1U);
}

// At the end of the table, where there is nothing.
void bk_large_pages_put_by(bk_large_pages *pages, uint32_t count, uint32_t room) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= pages->count);
    const uint32_t more = pages->count - count;
    BK_ASSERT(room <= pages->count_max - pages->count);
    bk_memory_move(&pages->pages[pages->count_max - more], &pages->pages[count],
        (uint64_t)more * sizeof(pages->pages[0]));
    bk_large_pages_cut(pages, count);
}

void bk_large_pages_put_back(bk_large_pages *pages, uint32_t count, uint32_t more) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= pages->count);
    BK_ASSERT(more <= pages->count_max - count);
    bk_memory_move(&pages->pages[count], &pages->pages[pages->count_max - more],
        (uint64_t)more * sizeof(pages->pages[0]));
    pages->count = count + more;
    pages_sum_from(pages, count - 1U);
}

void bk_large_pages_sweep(bk_large_pages *pages) {
    BK_ASSERT(pages->count > 0);
    uint32_t kept = 0;
    for (uint32_t index = 0; index < pages->count; index += 1) {
        if (pages_is_gone(&pages->pages[index])) continue;
        pages->pages[kept] = pages->pages[index];
        kept += 1U;
    }
    BK_ASSERT(kept > 0);
    pages->count = kept;
    pages_sum_from(pages, 0);
}

bk_large_sums bk_large_pages_before(const bk_large_pages *pages, uint32_t index) {
    BK_ASSERT(index <= pages->count);
    bk_large_sums sums = {.bytes = 0};
    const uint32_t groups = index / BK_LARGE_GROUP_PAGES;
    for (uint32_t group = 0; group < groups; group += 1) {
        const bk_large_sums *own = &pages->groups[group];
        sums.bytes += own->bytes;
        sums.breaks += own->breaks;
        sums.counted += own->counted;
        sums.unknown += own->unknown;
    }
    for (uint32_t at = groups * BK_LARGE_GROUP_PAGES; at < index; at += 1) {
        pages_sum(&sums, &pages->pages[at]);
    }
    BK_ASSERT(sums.counted <= sums.bytes);
    return sums;
}

uint32_t bk_large_pages_find(const bk_large_pages *pages, uint64_t byte, uint64_t *start) {
    BK_ASSERT(start != NULL);
    BK_ASSERT(pages->count > 0);
    const uint32_t groups = pages_groups(pages->count);
    uint32_t group = 0;
    uint64_t before = 0;
    while (group < groups && byte - before >= pages->groups[group].bytes) {
        before += pages->groups[group].bytes;
        group += 1;
    }
    for (uint32_t index = group * BK_LARGE_GROUP_PAGES; index < pages->count; index += 1) {
        const bk_large_page *page = &pages->pages[index];
        if (pages_is_gone(page)) continue;
        if (byte - before < page->bytes) {
            *start = before;
            return index;
        }
        before += page->bytes;
    }
    BK_ASSERT(byte == before); // The end of the file.
    uint32_t last = bk_large_pages_live_before(pages, pages->count);
    if (last == pages->count) last = 0;
    while (pages_is_gone(&pages->pages[last])) last += 1;
    BK_ASSERT(last < pages->count);
    *start = before - pages->pages[last].bytes;
    return last;
}

bool bk_large_pages_find_line(
    const bk_large_pages *pages, uint64_t line, uint32_t *index, uint64_t *before) {
    BK_ASSERT(line > 0);
    BK_ASSERT(index != NULL);
    BK_ASSERT(before != NULL);
    const uint32_t groups = pages_groups(pages->count);
    uint32_t group = 0;
    uint64_t breaks = 0;
    while (group < groups && breaks + pages->groups[group].breaks < line) {
        if (pages->groups[group].unknown > 0) return false;
        breaks += pages->groups[group].breaks;
        group += 1;
    }
    for (uint32_t at = group * BK_LARGE_GROUP_PAGES; at < pages->count; at += 1) {
        const bk_large_page *page = &pages->pages[at];
        if (pages_is_gone(page)) continue;
        if (!bk_large_page_is(page, BK_LARGE_KNOWN)) return false;
        if (breaks + page->breaks >= line) {
            *index = at;
            *before = breaks;
            return true;
        }
        breaks += page->breaks;
    }
    return false;
}

uint32_t bk_large_pages_from(const bk_large_pages *pages, uint32_t number) {
    BK_ASSERT(number < BK_LARGE_NUMBERS_MAX);
    uint32_t low = 0;
    uint32_t high = pages->count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (bk_large_page_number(&pages->pages[middle]) < number) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= pages->count);
    return low;
}

uint32_t bk_large_pages_numbered(const bk_large_pages *pages, uint32_t number) {
    const uint32_t low = bk_large_pages_from(pages, number);
    BK_ASSERT(low <= pages->count);
    if (low == pages->count) return low;
    return bk_large_page_number(&pages->pages[low]) == number ? low : pages->count;
}

uint32_t bk_large_pages_live_from(const bk_large_pages *pages, uint32_t index) {
    BK_ASSERT(index <= pages->count);
    uint32_t at = index;
    while (at < pages->count && pages_is_empty(&pages->pages[at])) {
        const bool is_start = at % BK_LARGE_GROUP_PAGES == 0;
        const bool is_empty = pages->groups[at / BK_LARGE_GROUP_PAGES].bytes == 0;
        at += is_start && is_empty ? BK_LARGE_GROUP_PAGES : 1U;
    }
    BK_ASSERT(at >= index);
    return at < pages->count ? at : pages->count;
}

uint32_t bk_large_pages_live_before(const bk_large_pages *pages, uint32_t index) {
    BK_ASSERT(index <= pages->count);
    uint32_t at = index;
    while (at > 0 && pages_is_empty(&pages->pages[at - 1U])) {
        const bool is_end = at % BK_LARGE_GROUP_PAGES == 0;
        const bool is_empty = pages->groups[(at - 1U) / BK_LARGE_GROUP_PAGES].bytes == 0;
        at -= is_end && is_empty ? BK_LARGE_GROUP_PAGES : 1U;
    }
    BK_ASSERT(at <= index);
    return at > 0 ? at - 1U : pages->count;
}

uint32_t bk_large_pages_unknown_from(const bk_large_pages *pages, uint32_t index) {
    BK_ASSERT(index <= pages->count);
    uint32_t at = index;
    while (at < pages->count) {
        const bk_large_page *page = &pages->pages[at];
        if (!pages_is_gone(page) && !bk_large_page_is(page, BK_LARGE_KNOWN)) return at;
        const bool is_start = at % BK_LARGE_GROUP_PAGES == 0;
        const bool is_known = pages->groups[at / BK_LARGE_GROUP_PAGES].unknown == 0;
        at += is_start && is_known ? BK_LARGE_GROUP_PAGES : 1U;
    }
    BK_ASSERT(at >= pages->count);
    return pages->count;
}
