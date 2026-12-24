#include "features/diff_words.h"

#include "base/assert.h"
#include "base/memory.h"
#include "features/diff_side.h"
#include "features/diff_slice.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct words_scan {
    const bk_diff_slice *slices;
    const bk_diff_list *list;
    bk_diff_list *extra;
    bool is_part;
    uint32_t next;                     // The equal text that is next.
    uint32_t done[BK_DIFF_SIDES];      // Up to where the words were looked at.
    bk_diff_range word[BK_DIFF_SIDES]; // The last word that was found, to not find it again.
} words_scan;

// The texts between the changes, which are one more than them. The last one has the size that is
// left in the first side.
static bk_diff_pair words_equal(const words_scan *scan, uint32_t index) {
    const bk_diff_list *list = scan->list;
    bk_diff_pair equal = {0};
    BK_ASSERT(index <= list->count);
    BK_ASSERT(list->count <= list->max);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t rest = scan->slices[0].count -
                              (list->count > 0 ? list->items[list->count - 1U].of[0].end : 0);
        equal.of[side].start = index > 0 ? list->items[index - 1U].of[side].end : 0;
        equal.of[side].end = index < list->count ? list->items[index].of[side].start
                                                 : equal.of[side].start + rest;
    }
    return equal;
}

// The words at a place of each side. False if one of them has none.
static bool words_find(words_scan *scan, const uint32_t *units, bk_diff_pair *words) {
    BK_ASSERT(units != NULL);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t unit = units[side];
        bk_diff_range *word = &scan->word[side];
        const bk_diff_slice *slice = &scan->slices[side];
        // Two places of a long word are in the same one. So are two of a part, but for the capital
        // at its start, that has no part of its own.
        bool is_there = unit >= word->start && unit < word->end;
        if (is_there && scan->is_part) is_there = !bk_diff_letter_is_capital(slice->letters[unit]);
        if (!is_there && !bk_diff_slice_word(slice, unit, scan->is_part, word)) return false;
        words->of[side] = *word;
        BK_ASSERT(word->start <= word->end);
    }
    return true;
}

static uint32_t words_common(const bk_diff_pair *words, const bk_diff_pair *equal) {
    uint32_t common = 0;
    BK_ASSERT(equal->of[0].start <= equal->of[0].end);
    BK_ASSERT(equal->of[1].start <= equal->of[1].end);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_diff_range word = words->of[side];
        const bk_diff_range same = equal->of[side];
        const uint32_t start = word.start > same.start ? word.start : same.start;
        const uint32_t end = word.end < same.end ? word.end : same.end;
        if (end > start) common += end - start;
    }
    return common;
}

// Takes the words at a place, and the ones that go on in the equal texts after it. If they are
// different enough, they are one more change. False if there is no room for it.
static bool words_look(words_scan *scan, const uint32_t *units, const bk_diff_pair *equal) {
    bk_diff_pair words = {0};
    if (units[0] < scan->done[0] || units[1] < scan->done[1]) return true;
    if (!words_find(scan, units, &words)) return true;
    uint64_t common = words_common(&words, equal);
    BK_ASSERT(scan->next <= scan->list->count + 1U);
    while (scan->next <= scan->list->count) {
        const bk_diff_pair next = words_equal(scan, scan->next);
        bk_diff_pair more = {0};
        if (words_common(&words, &next) == 0) break;
        const uint32_t starts[BK_DIFF_SIDES] = {next.of[0].start, next.of[1].start};
        if (!words_find(scan, starts, &more)) break;
        common += words_common(&more, &next);
        words = bk_diff_pair_join(&words, &more);
        if (words.of[0].end < next.of[0].end) break;
        scan->next += 1;
    }
    const uint64_t all = (uint64_t)bk_diff_range_count(words.of[0]) +
                         bk_diff_range_count(words.of[1]);
    scan->done[0] = words.of[0].end;
    scan->done[1] = words.of[1].end;
    BK_ASSERT(common <= UINT64_MAX / 3U);
    if (common * 3U >= all * 2U && !(scan->is_part && common < all)) return true;
    return bk_diff_list_add(scan->extra, &words);
}

// Both lists in one, where the changes that touch are one.
static bool words_merge(const bk_diff_list *list, const bk_diff_list *extra, bk_diff_list *made) {
    uint32_t first = 0;
    uint32_t second = 0;
    made->count = 0;
    BK_ASSERT(made->items != list->items);
    BK_ASSERT(made->items != extra->items);
    while (first < list->count || second < extra->count) {
        const bool is_first = first < list->count &&
                              (second == extra->count || list->items[first].of[0].start <
                                                             extra->items[second].of[0].start);
        const bk_diff_pair *next = is_first ? &list->items[first] : &extra->items[second];
        if (is_first) {
            first += 1;
        } else {
            second += 1;
        }
        bk_diff_pair *last = made->count > 0 ? &made->items[made->count - 1U] : NULL;
        if (last != NULL && last->of[0].end >= next->of[0].start) {
            *last = bk_diff_pair_join(last, next);
        } else if (!bk_diff_list_add(made, next)) {
            return false;
        }
    }
    return true;
}

bool bk_diff_words(const bk_diff_slice *slices, const bk_diff_list *list, bool is_part,
    bk_diff_list *extra, bk_diff_list *made) {
    words_scan scan = {.slices = slices, .list = list, .extra = extra, .is_part = is_part};
    extra->count = 0;
    BK_ASSERT(list->count <= list->max);
    BK_ASSERT(extra->items != list->items);
    while (scan.next <= list->count) {
        const bk_diff_pair equal = words_equal(&scan, scan.next);
        scan.next += 1;
        if (bk_diff_range_is_empty(equal.of[0])) continue;
        const uint32_t starts[BK_DIFF_SIDES] = {equal.of[0].start, equal.of[1].start};
        if (!words_look(&scan, starts, &equal)) return false;
        // It is not empty, so before its end there is a letter that is the same in both.
        BK_ASSERT(equal.of[1].end > 0);
        const uint32_t ends[BK_DIFF_SIDES] = {equal.of[0].end - 1U, equal.of[1].end - 1U};
        if (!words_look(&scan, ends, &equal)) return false;
    }
    return words_merge(list, extra, made);
}

static bool whole_is_cut(const bk_diff_slice *slices, uint32_t first, uint32_t second) {
    BK_ASSERT(first <= slices[0].count);
    BK_ASSERT(second <= slices[1].count);
    return bk_diff_slice_is_cut(&slices[0], first) && bk_diff_slice_is_cut(&slices[1], second);
}

// Whether two changes have the same text between them.
static bool words_are_apart(
    const bk_diff_slice *slices, const bk_diff_pair *first, const bk_diff_pair *second) {
    const uint32_t start = first->of[0].end;
    const uint32_t other = first->of[1].end;
    BK_ASSERT(second->of[0].start <= slices[0].count);
    BK_ASSERT(second->of[1].start <= slices[1].count);
    if (second->of[0].start < start || second->of[1].start < other) return false;
    const uint32_t count = second->of[0].start - start;
    if (second->of[1].start - other != count) return false;
    return bk_memory_is_equal(
        &slices[0].letters[start], &slices[1].letters[other], (uint64_t)count * sizeof(uint16_t));
}

// The parts of words can grow more in one side than in the other one, and then what is between two
// changes is not the same in both, so they do not make the second text. Monaco leaves it so. Here
// they are one change.
static void words_mend(const bk_diff_slice *slices, bk_diff_list *list) {
    const bk_diff_pair start = {0};
    const bk_diff_pair end = {{{.start = slices[0].count, .end = slices[0].count},
        {.start = slices[1].count, .end = slices[1].count}}};
    uint32_t kept = 1;
    BK_ASSERT(list->count > 0);
    BK_ASSERT(list->count <= list->max);
    bk_diff_pair *first = &list->items[0];
    if (!words_are_apart(slices, &start, first)) *first = bk_diff_pair_join(&start, first);
    for (uint32_t at = 1; at < list->count; at += 1) {
        const bk_diff_pair pair = list->items[at];
        bk_diff_pair *last = &list->items[kept - 1U];
        if (words_are_apart(slices, last, &pair)) {
            list->items[kept] = pair;
            kept += 1;
        } else {
            *last = bk_diff_pair_join(last, &pair);
        }
    }
    list->count = kept;
    bk_diff_pair *last = &list->items[kept - 1U];
    if (!words_are_apart(slices, last, &end)) *last = bk_diff_pair_join(last, &end);
}

void bk_diff_words_whole(const bk_diff_slice *slices, bk_diff_list *list) {
    uint32_t kept = 0;
    uint32_t first = 0; // Where the change before ends.
    uint32_t second = 0;
    BK_ASSERT(list->count <= list->max);
    if (list->count > 0) words_mend(slices, list);
    if (slices[0].is_plain && slices[1].is_plain) return;
    for (uint32_t at = 0; at < list->count; at += 1) {
        bk_diff_pair pair = list->items[at];
        BK_ASSERT(first <= pair.of[0].start);
        BK_ASSERT(second <= pair.of[1].start);
        while (pair.of[0].start > first && pair.of[1].start > second &&
               !whole_is_cut(slices, pair.of[0].start, pair.of[1].start)) {
            pair.of[0].start -= 1;
            pair.of[1].start -= 1;
        }
        const bool is_last = at + 1U == list->count;
        const uint32_t end_first = is_last ? slices[0].count : list->items[at + 1U].of[0].start;
        const uint32_t end_second = is_last ? slices[1].count : list->items[at + 1U].of[1].start;
        while (pair.of[0].end < end_first && pair.of[1].end < end_second &&
               !whole_is_cut(slices, pair.of[0].end, pair.of[1].end)) {
            pair.of[0].end += 1;
            pair.of[1].end += 1;
        }
        const bool touches = kept > 0 && pair.of[0].start == first && pair.of[1].start == second;
        if (touches) {
            list->items[kept - 1U] = bk_diff_pair_join(&list->items[kept - 1U], &pair);
        } else {
            list->items[kept] = pair;
            kept += 1;
        }
        first = pair.of[0].end;
        second = pair.of[1].end;
    }
    list->count = kept;
}
