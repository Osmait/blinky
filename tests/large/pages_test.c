#include "large/pages.h"

#include "base/arena.h"
#include "large/count.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define PAGES_MAX 2000U
#define ROOM_BYTES (1U << 17U)

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t room[ROOM_BYTES];

static bk_large_pages open_file(uint64_t file_bytes, uint32_t page_bytes, uint32_t count_max) {
    bk_arena arena = bk_arena_open(room, sizeof(room));
    bk_large_pages pages = bk_large_pages_create(&arena, count_max);
    bk_large_pages_open(&pages, file_bytes, page_bytes);
    return pages;
}

// The slow and simple way: going over all of them.
static void check_byte(const bk_large_pages *pages, uint64_t byte) {
    uint64_t before = 0;
    uint32_t expected = pages->count;
    uint32_t last = 0;
    for (uint32_t index = 0; index < pages->count; index += 1) {
        const bk_large_page *page = &pages->pages[index];
        if (bk_large_page_is(page, BK_LARGE_GONE)) continue;
        last = index;
        if (byte < before + page->bytes) {
            expected = index;
            break;
        }
        before += page->bytes;
    }
    if (expected == pages->count) {
        expected = last;
        before -= pages->pages[last].bytes;
    }
    uint64_t start = 0;
    TEST_CHECK(bk_large_pages_find(pages, byte, &start) == expected);
    TEST_CHECK(start == before);
}

static void check_line(const bk_large_pages *pages, uint64_t line) {
    uint64_t before = 0;
    uint32_t expected = pages->count;
    for (uint32_t index = 0; index < pages->count; index += 1) {
        const bk_large_page *page = &pages->pages[index];
        if (bk_large_page_is(page, BK_LARGE_GONE)) continue;
        if (!bk_large_page_is(page, BK_LARGE_KNOWN)) break;
        if (before + page->breaks >= line) {
            expected = index;
            break;
        }
        before += page->breaks;
    }
    uint32_t index = 0;
    uint64_t start = 0;
    const bool is_found = bk_large_pages_find_line(pages, line, &index, &start);
    TEST_CHECK(is_found == (expected != pages->count));
    TEST_CHECK(!is_found || (index == expected && start == before));
}

static bool is_live(const bk_large_page *page) {
    return page->bytes > 0 && !bk_large_page_is(page, BK_LARGE_GONE);
}

// How many are not gone.
static uint32_t kept_count(const bk_large_pages *pages) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < pages->count; index += 1) {
        count += bk_large_page_is(&pages->pages[index], BK_LARGE_GONE) ? 0U : 1U;
    }
    return count;
}

static void check_places(const bk_large_pages *pages, uint32_t index) {
    uint32_t live = index;
    while (live < pages->count && !is_live(&pages->pages[live])) live += 1;
    TEST_CHECK(bk_large_pages_live_from(pages, index) == live);
    uint32_t back = index;
    while (back > 0 && !is_live(&pages->pages[back - 1U])) back -= 1;
    TEST_CHECK(bk_large_pages_live_before(pages, index) == (back > 0 ? back - 1U : pages->count));
    uint32_t unknown = index;
    bk_large_sums sums = {.bytes = 0};
    for (uint32_t at = 0; at < index; at += 1) {
        const bk_large_page *page = &pages->pages[at];
        if (bk_large_page_is(page, BK_LARGE_GONE)) continue;
        sums.bytes += page->bytes;
        sums.breaks += page->breaks;
        sums.unknown += bk_large_page_is(page, BK_LARGE_KNOWN) ? 0U : 1U;
        sums.counted += bk_large_page_is(page, BK_LARGE_KNOWN) ? page->bytes : 0U;
    }
    for (; unknown < pages->count; unknown += 1) {
        const uint32_t flags = bk_large_page_flags(&pages->pages[unknown]);
        if ((flags & (BK_LARGE_GONE | BK_LARGE_KNOWN)) == 0) break;
    }
    TEST_CHECK(bk_large_pages_unknown_from(pages, index) == unknown);
    const bk_large_sums before = bk_large_pages_before(pages, index);
    TEST_CHECK(before.bytes == sums.bytes && before.breaks == sums.breaks);
    TEST_CHECK(before.unknown == sums.unknown);
    TEST_CHECK(before.counted == sums.counted);
}

static void change_one(bk_large_pages *pages, test_random *random) {
    const uint32_t index = test_random_next(random) % pages->count;
    bk_large_page page = *bk_large_pages_at(pages, index);
    const uint32_t action = test_random_next(random) % 8U;
    uint32_t flags = bk_large_page_flags(&page);
    if (action < 4) {
        flags |= BK_LARGE_KNOWN;
        page.breaks = test_random_next(random) % 9U;
        page.bytes = page.breaks + (test_random_next(random) % 50U);
    } else if (action == 4) {
        flags &= ~BK_LARGE_KNOWN;
        page.breaks = 0;
    } else if (action == 5 && kept_count(pages) > 1) {
        flags |= BK_LARGE_GONE;
    } else if (action == 6) {
        flags &= ~BK_LARGE_GONE;
    } else if (action == 7 && pages->count + 3U <= pages->count_max) {
        bk_large_pages_split(pages, index, 1U + (test_random_next(random) % 3U));
        return;
    }
    bk_large_page_flags_set(&page, flags);
    bk_large_pages_set(pages, index, &page);
}

// A long stretch that is gone, as a deletion leaves it.
static void take_many(bk_large_pages *pages, test_random *random) {
    const uint32_t start = test_random_next(random) % pages->count;
    for (uint32_t index = start; index < pages->count && index < start + 700U; index += 1) {
        if (kept_count(pages) == 1) return;
        bk_large_page page = *bk_large_pages_at(pages, index);
        bk_large_page_flags_set(&page, bk_large_page_flags(&page) | BK_LARGE_GONE);
        bk_large_pages_set(pages, index, &page);
    }
}

static void random_changes_equal_the_slow_way(void) {
    for (uint32_t seed = 1; seed <= 12; seed += 1) {
        test_random random = {.state = seed};
        const uint32_t count = 1U + (test_random_next(&random) % 1500U);
        bk_large_pages pages = open_file((uint64_t)count * 40U, 40, PAGES_MAX);
        for (uint32_t step = 0; step < 1500; step += 1) {
            change_one(&pages, &random);
            if (step % 500U == 250U) take_many(&pages, &random);
            const bk_large_sums all = bk_large_pages_before(&pages, pages.count);
            check_byte(&pages, test_random_next(&random) % (all.bytes + 1U));
            check_line(&pages, 1U + (test_random_next(&random) % (all.breaks + 2U)));
            check_places(&pages, test_random_next(&random) % (pages.count + 1U));
        }
        const bk_large_sums before = bk_large_pages_before(&pages, pages.count);
        const uint32_t kept = kept_count(&pages);
        bk_large_pages_sweep(&pages);
        const bk_large_sums after = bk_large_pages_before(&pages, pages.count);
        TEST_CHECK(pages.count == kept && kept_count(&pages) == kept);
        TEST_CHECK(after.bytes == before.bytes && after.breaks == before.breaks);
    }
}

static void numbers_stay(void) {
    bk_large_pages pages = open_file(1000, 100, 16);
    TEST_CHECK(pages.count == 10);
    bk_large_pages_split(&pages, 3, 2);
    TEST_CHECK(pages.count == 12);
    TEST_CHECK(bk_large_pages_numbered(&pages, 3) == 3);
    TEST_CHECK(bk_large_pages_numbered(&pages, 4) == 6);
    TEST_CHECK(bk_large_pages_numbered(&pages, 10) == pages.count);
    const bk_large_page last = {.where = 1000, .bytes = 7};
    TEST_CHECK(bk_large_pages_add(&pages, &last));
    TEST_CHECK(bk_large_pages_numbered(&pages, 10) == 12);
    TEST_CHECK(bk_large_pages_before(&pages, 12).bytes == 1200);
    TEST_CHECK(bk_large_pages_before(&pages, 13).bytes == 1207);
    // The numbers of the ones that went away are not found.
    bk_large_page gone = *bk_large_pages_at(&pages, 6);
    bk_large_page_flags_set(&gone, BK_LARGE_GONE);
    bk_large_pages_set(&pages, 6, &gone);
    bk_large_pages_sweep(&pages);
    TEST_CHECK(bk_large_pages_numbered(&pages, 4) == pages.count);
    TEST_CHECK(bk_large_pages_numbered(&pages, 5) == 6);
}

static void places_have_64_bits(void) {
    const uint64_t tera = (uint64_t)1 << 40U;
    bk_large_pages pages = open_file(tera - 5U, 1U << 30U, 1024);
    TEST_CHECK(pages.count == 1024);
    uint64_t start = 0;
    TEST_CHECK(bk_large_pages_find(&pages, tera - 6U, &start) == 1023);
    TEST_CHECK(start == tera - ((uint64_t)1 << 30U));
    TEST_CHECK(bk_large_pages_find(&pages, tera - 5U, &start) == 1023);
}

static void an_empty_file_has_a_page(void) {
    bk_large_pages pages = open_file(0, 100, 4);
    uint64_t start = 1;
    TEST_CHECK(pages.count == 1);
    TEST_CHECK(bk_large_pages_find(&pages, 0, &start) == 0 && start == 0);
    while (bk_large_pages_add(&pages, &(bk_large_page){.bytes = 1})) TEST_CHECK(pages.count <= 4);
    TEST_CHECK(pages.count == 4);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_changes_equal_the_slow_way),
        TEST_CASE(numbers_stay),
        TEST_CASE(places_have_64_bits),
        TEST_CASE(an_empty_file_has_a_page),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
