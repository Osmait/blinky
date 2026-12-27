#include "features/outline.h"

#include "blinky.h"

#include "base/assert.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define OUTLINE_TAKEN_MAX 16U

bool bk_outline_is_good(const blk_symbol *symbols, uint32_t count) {
    BK_ASSERT(symbols != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    uint32_t depth_max = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_symbol *symbol = &symbols[index];
        if (symbol->start > symbol->end || symbol->depth > depth_max) return false;
        depth_max = symbol->depth + 1U;
    }
    return true;
}

// Monaco: `compareRangesUsingStarts`.
static bool outline_is_before(const blk_outline_mark *mark, uint64_t start, uint64_t end) {
    BK_ASSERT(mark->start <= mark->end);
    BK_ASSERT(start <= end);
    return mark->start < start || (mark->start == start && mark->end < end);
}

bool bk_outline_marks_are_good(const blk_outline_mark *marks, uint32_t count) {
    BK_ASSERT(marks != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_outline_mark *mark = &marks[index];
        if (mark->start > mark->end) return false;
        if (index > 0 && outline_is_before(mark, mark[-1].start, mark[-1].end)) return false;
    }
    return true;
}

uint32_t bk_outline_at(const blk_symbol *symbols, uint32_t count, uint64_t place) {
    BK_ASSERT(symbols != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    BK_ASSERT(count == 0 || symbols[0].depth == 0);
    uint32_t found = BK_INDEX_NONE;
    uint32_t depth = 0; // Of the ones that may have it.
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_symbol *symbol = &symbols[index];
        if (symbol->depth < depth) break; // All the ones inside of the last one were seen.
        if (symbol->depth > depth) continue;
        if (place < symbol->start || place > symbol->end) continue;
        found = index;
        depth += 1;
    }
    return found;
}

// The one that each symbol is inside of.
static void outline_parents(blk_symbol *symbols, uint32_t count) {
    BK_ASSERT(symbols != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t parent = index == 0 ? BK_INDEX_NONE : index - 1U;
        while (parent != BK_INDEX_NONE && symbols[parent].depth >= symbols[index].depth) {
            parent = symbols[parent].parent;
        }
        symbols[index].parent = parent;
        symbols[index].marks = 0;
        symbols[index].severity = 0;
    }
}

// Monaco: `areIntersecting`. Two that only touch are not.
static bool outline_is_over(const blk_outline_mark *mark, const blk_symbol *symbol) {
    BK_ASSERT(mark->start <= mark->end);
    BK_ASSERT(symbol->start <= symbol->end);
    return mark->end > symbol->start && symbol->end > mark->start;
}

static uint32_t outline_first(
    const blk_outline_mark *marks, uint32_t count, const blk_symbol *symbol) {
    uint32_t low = 0;
    uint32_t high = count;
    BK_ASSERT(symbol->start <= symbol->end);
    while (low < high) {
        const uint32_t middle = low + ((high - low) >> 1U);
        if (outline_is_before(&marks[middle], symbol->start, symbol->end)) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= count);
    return low;
}

// A part of the problems where none is of a parent any more: the symbols inside of it took them
// all, and it never gets one back. So the next symbol goes over it in one step.
typedef struct outline_taken {
    uint32_t parent;
    uint32_t start;
    uint32_t end;
} outline_taken;

// Two parts that touch are one. If they do not, only the new one is kept: it is nearer.
static void outline_taken_add(outline_taken *taken, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(taken->start <= taken->end);
    if (start <= taken->end && end >= taken->start) {
        if (taken->start < start) start = taken->start;
        if (taken->end > end) end = taken->end;
    }
    taken->start = start;
    taken->end = end;
}

// The first one that a symbol takes from the ones of its parent. The marks before are not all
// looked at: `reach` says when none of them gets to the symbol, and `taken` which ones are of
// others. From `free` to the answer none is of its parent.
static uint32_t outline_run_start(const blk_outline_mark *marks, uint32_t count,
    const blk_symbol *symbol, const outline_taken *taken, uint32_t *free, uint64_t *looks) {
    const uint32_t first = outline_first(marks, count, symbol);
    BK_ASSERT(first <= count);
    BK_ASSERT(taken->parent == symbol->parent);
    *free = first;
    uint32_t at = first;
    while (at < count && marks[at].start == symbol->start && marks[at].end == symbol->end) {
        *looks += 1;
        if (at >= taken->start && at < taken->end) {
            at = taken->end;
            continue;
        }
        if (marks[at].symbol == symbol->parent) return first; // The same range: none before it.
        at += 1;
    }
    at = first;
    while (at > 0 && marks[at - 1U].reach > symbol->start) {
        *looks += 1;
        if (at > taken->start && at <= taken->end) {
            at = taken->start;
            continue;
        }
        const blk_outline_mark *mark = &marks[at - 1U];
        if (mark->symbol == symbol->parent) {
            // Only the last one before it, as in Monaco.
            if (!outline_is_over(mark, symbol)) break;
            *free = at - 1U;
            return at - 1U;
        }
        at -= 1;
    }
    *free = at;
    return first;
}

// Gives a symbol the problems of its parent that it is over. Answers how many it looked at.
static uint64_t outline_take(blk_symbol *symbols, uint32_t index, blk_outline_mark *marks,
    uint32_t marks_count, outline_taken *taken) {
    blk_symbol *symbol = &symbols[index];
    if (symbol->parent != BK_INDEX_NONE && symbols[symbol->parent].marks == 0) return 0;
    uint64_t looks = 0;
    uint32_t free = 0;
    uint32_t at = outline_run_start(marks, marks_count, symbol, taken, &free, &looks);
    BK_ASSERT(free <= at);
    while (at < marks_count) {
        blk_outline_mark *mark = &marks[at];
        looks += 1;
        // The ones after the end of the symbol belong to nobody yet, and may be many.
        if (mark->start >= symbol->end && mark->start > symbol->start) break;
        if (at >= taken->start && at < taken->end) {
            at = taken->end;
            continue;
        }
        if (mark->symbol != symbol->parent) {
            at += 1;
            continue;
        }
        if (!outline_is_over(mark, symbol)) break;
        at += 1;
        mark->symbol = index;
        symbol->marks += 1;
        if (symbol->parent != BK_INDEX_NONE) symbols[symbol->parent].marks -= 1;
        if (mark->severity > symbol->severity) symbol->severity = mark->severity;
    }
    BK_ASSERT(at <= marks_count);
    outline_taken_add(taken, free, at);
    return looks;
}

uint64_t bk_outline_mark(
    blk_symbol *symbols, uint32_t count, blk_outline_mark *marks, uint32_t marks_count) {
    BK_ASSERT(bk_outline_is_good(symbols, count));
    BK_ASSERT(bk_outline_marks_are_good(marks, marks_count));
    outline_parents(symbols, count);
    uint64_t reach = 0;
    for (uint32_t index = 0; index < marks_count; index += 1) {
        if (marks[index].end > reach) reach = marks[index].end;
        marks[index].reach = reach;
        marks[index].symbol = BK_INDEX_NONE;
    }
    // One for each depth. The deepest ones share the last one.
    outline_taken taken[OUTLINE_TAKEN_MAX];
    for (uint32_t depth = 0; depth < OUTLINE_TAKEN_MAX; depth += 1) {
        taken[depth] = (outline_taken){.parent = BK_INDEX_NONE};
    }
    uint64_t looks = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t depth = symbols[index].depth;
        outline_taken *own = &taken[depth < OUTLINE_TAKEN_MAX ? depth : OUTLINE_TAKEN_MAX - 1U];
        if (own->parent != symbols[index].parent) {
            *own = (outline_taken){.parent = symbols[index].parent};
        }
        looks += outline_take(symbols, index, marks, marks_count, own);
    }
    return looks;
}
