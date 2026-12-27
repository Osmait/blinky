#include "language/fold_scan.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "language/fold_ranges.h"
#include "language/indents.h"
#include "rules/grammar.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define AROUND (-1)
#define REGION_END (-2)

// Collecting -------------------------------------------------------------------------------------

// Takes out the ones that cannot be chosen any more: what comes later is above, and goes before
// them if it is as deep.
static void finds_squeeze(bk_fold_scan *scan) {
    const bk_fold_share share = bk_fold_share_of(scan->counts, BK_FOLD_DEPTHS_COUNTED, scan->limit);
    uint32_t of_level = share.of_level;
    uint32_t to = scan->finds_count;
    for (uint32_t at = scan->finds_count; at > 0; at -= 1) {
        const bk_fold_find find = scan->finds[at - 1U];
        const bool is_last = find.depth == share.level && of_level > 0;
        if (find.depth >= share.level && !is_last) continue;
        if (is_last) of_level -= 1;
        to -= 1;
        scan->finds[to] = find;
    }
    scan->finds_count -= to;
    BK_ASSERT(scan->finds_count <= scan->limit);
    BK_ASSERT(scan->finds_count < scan->finds_max);
    bk_memory_move(
        scan->finds, &scan->finds[to], sizeof(bk_fold_find) * (uint64_t)scan->finds_count);
}

static void finds_add(bk_fold_scan *scan, uint32_t line, uint32_t end, uint32_t depth) {
    BK_ASSERT(line < end);
    BK_ASSERT(end < scan->open[0].line);
    if (scan->finds_count == scan->finds_max) finds_squeeze(scan);
    scan->finds[scan->finds_count] = (bk_fold_find){
        .start_line = line, .end_line = end, .depth = depth};
    scan->finds_count += 1;
    scan->found += 1;
    if (depth < BK_FOLD_DEPTHS_COUNTED) scan->counts[depth] += 1;
}

// One line after another -------------------------------------------------------------------------

static void open_push(bk_fold_scan *scan, int32_t depth, uint32_t line) {
    BK_ASSERT(depth != AROUND);
    if (scan->open_count == BK_FOLD_DEPTH_MAX) {
        if (depth == REGION_END) scan->marks_lost += 1;
        scan->is_deep = true;
        return;
    }
    BK_ASSERT(scan->open_count > 0);
    scan->open[scan->open_count] = (bk_fold_open){.depth = depth, .end_above = line, .line = line};
    scan->open_count += 1;
}

// The mark where a region starts. False if it has no end, and then it is a line as any other.
static bool scan_region(bk_fold_scan *scan, uint32_t line, uint32_t depth) {
    uint32_t at = scan->open_count - 1U;
    while (at > 0 && scan->open[at].depth != REGION_END) at -= 1;
    if (at == 0) return false;
    BK_ASSERT(scan->open[at].line > line);
    BK_ASSERT(at < scan->open_count);
    finds_add(scan, line, scan->open[at].line, depth);
    scan->open_count = at + 1U;
    scan->open[at] = (bk_fold_open){.depth = (int32_t)depth, .end_above = line, .line = line};
    return true;
}

static void scan_level(bk_fold_scan *scan, uint32_t line, uint32_t depth) {
    const int32_t level = (int32_t)depth;
    BK_ASSERT(level >= 0);
    BK_ASSERT(scan->open_count > 0);
    if (scan->open[scan->open_count - 1U].depth > level) {
        while (scan->open[scan->open_count - 1U].depth > level) scan->open_count -= 1;
        const uint32_t end = scan->open[scan->open_count - 1U].end_above - 1U;
        // Where the text goes on without being known, nobody knows where this one ends.
        const bool is_known = scan->is_whole || scan->open_count > 1U;
        if (end > line && is_known) finds_add(scan, line, end, depth);
    }
    bk_fold_open *last = &scan->open[scan->open_count - 1U];
    if (last->depth == level) {
        last->end_above = line;
    } else {
        open_push(scan, level, line);
    }
}

static void scan_line(bk_fold_scan *scan, uint32_t line, bk_head head) {
    BK_ASSERT(line < scan->open[0].line);
    BK_ASSERT(scan->open_count > 0);
    if (scan->marks_lost > 0) {
        if (head.kind == BK_HEAD_CLOSES) scan->marks_lost += 1;
        if (head.kind == BK_HEAD_OPENS) scan->marks_lost -= 1;
        return;
    }
    switch (head.kind) {
    case BK_HEAD_BLANK:
        if (scan->is_off_side) scan->open[scan->open_count - 1U].end_above = line;
        return;
    case BK_HEAD_CLOSES:
        open_push(scan, REGION_END, line);
        return;
    case BK_HEAD_OPENS:
        if (scan_region(scan, line, head.depth)) return;
        break;
    case BK_HEAD_TEXT:
        break;
    }
    scan_level(scan, line, head.depth);
}

// The whole text ---------------------------------------------------------------------------------

bk_fold_scan bk_fold_scan_create(bk_arena *arena, uint32_t limit_max) {
    BK_ASSERT(limit_max > 0);
    BK_ASSERT(limit_max <= BK_FOLDS_MAX);
    const uint32_t finds_max = 2U * limit_max;
    return (bk_fold_scan){
        .open = bk_arena_take(
            arena, sizeof(bk_fold_open) * (uint64_t)BK_FOLD_DEPTH_MAX, alignof(bk_fold_open)),
        .finds = bk_arena_take(
            arena, sizeof(bk_fold_find) * (uint64_t)finds_max, alignof(bk_fold_find)),
        .finds_max = finds_max,
        .counts = bk_arena_take(
            arena, sizeof(uint32_t) * (uint64_t)BK_FOLD_DEPTHS_COUNTED, alignof(uint32_t)),
    };
}

void bk_fold_scan_start(bk_fold_scan *scan, const bk_indents *indents, uint32_t limit) {
    BK_ASSERT(limit > 0);
    BK_ASSERT(limit <= scan->finds_max / 2U);
    const bk_language *language = bk_indents_language(indents);
    bk_memory_zero(scan->counts, sizeof(uint32_t) * (uint64_t)BK_FOLD_DEPTHS_COUNTED);
    scan->open[0] = (bk_fold_open){
        .depth = AROUND, .end_above = indents->known, .line = indents->known};
    scan->open_count = 1;
    scan->marks_lost = 0;
    scan->finds_count = 0;
    scan->limit = limit;
    scan->found = 0;
    scan->line = indents->known;
    scan->is_off_side = language != NULL && (language->own.flags & BK_OWN_OFF_SIDE) != 0;
    scan->is_whole = bk_indents_is_whole(indents);
    scan->is_deep = false;
    scan->version = indents->version;
}

bool bk_fold_scan_step(bk_fold_scan *scan, const bk_indents *indents) {
    BK_ASSERT(scan->version == indents->version);
    BK_ASSERT(scan->line <= indents->known);
    if (scan->line == 0) return false;
    const uint32_t end = scan->line > BK_FOLD_SCAN_LINES ? scan->line - BK_FOLD_SCAN_LINES : 0;
    while (scan->line > end) {
        const bk_heads heads = bk_indents_around(indents, scan->line - 1U);
        const uint32_t first = heads.line > end ? heads.line : end;
        for (uint32_t line = scan->line; line > first; line -= 1) {
            scan_line(scan, line - 1U, bk_head_of(heads.of[line - 1U - heads.line]));
        }
        scan->line = first;
    }
    return true;
}

void bk_fold_scan_give(const bk_fold_scan *scan, bk_fold_list *list) {
    BK_ASSERT(scan->line == 0);
    BK_ASSERT(scan->limit <= list->count_max);
    // With no more than the limit, all of them, also the ones that are too deep to be counted.
    const bool is_all = scan->found <= scan->limit;
    bk_fold_share share = {.level = UINT32_MAX};
    if (!is_all) share = bk_fold_share_of(scan->counts, BK_FOLD_DEPTHS_COUNTED, scan->limit);
    list->count = 0;
    for (uint32_t at = scan->finds_count; at > 0; at -= 1) {
        const bk_fold_find *find = &scan->finds[at - 1U];
        const bool is_last = find->depth == share.level && share.of_level > 0;
        if (find->depth >= share.level && !is_last) continue;
        if (is_last) share.of_level -= 1;
        const bk_fold_range fold = {.start_line = find->start_line, .end_line = find->end_line};
        bk_fold_list_add(list, &fold);
    }
}
