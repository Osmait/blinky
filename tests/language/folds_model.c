#include "language/folds_model.h"

#include "base/memory.h"
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "language/fold_commands.h"
#include "language/fold_given.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "language/heads.h"
#include "language/indents.h"
#include "test.h"
#include "text/anchors.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/line_edits.h"
#include "text/marker.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINE_EDITS_MAX 8U // The document tells so many changes one by one.
#define TEXT_BYTES_MAX 8000U
#define LINES_MAX 8192U
#define LIMIT_MAX 40U
#define KEPT_MAX 60U
#define RANGES_MAX (LIMIT_MAX + KEPT_MAX)
#define EVERY_MAX (2U * LINES_MAX)
#define EDITS_MAX 3U
#define PICKED_MAX 6U
#define GIVEN_MAX 80U
#define MEMORY_BYTES (1U << 20U)
#define NONE UINT32_MAX

// The lines count from 0, as ours.
typedef struct slow_range {
    uint32_t start;
    uint32_t end;
    uint32_t kind;
    uint32_t depth;
    uint32_t place_start; // Units of UTF-16 before it.
    uint32_t place_end;
    bk_fold_source source;
    bool is_collapsed;
    bool grows;
} slow_range;

typedef struct slow_list {
    slow_range of[EVERY_MAX];
    uint32_t count;
} slow_list;

typedef struct saved_text {
    uint8_t of[256];
    uint32_t size;
} saved_text;

typedef struct folds_source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} folds_source;

typedef struct folds_model {
    bk_document *document;
    bk_indents indents;
    bk_folds folds;
    bk_indents_rules rules;
    bk_folds_options options;
    bool is_stale;
    bool has_folded_imports;
    uint32_t left_out;
    bool has_given; // The app gave ranges for this text, and they are in `found`.
} folds_model;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_folds[MEMORY_BYTES];
static bk_head heads[LINES_MAX];
static slow_list shown;
static slow_list found;
static slow_list kept;
static slow_list there; // What was shown, for a merge.
static bool merged_closed[EVERY_MAX];
static uint32_t merge_left_out;
static slow_list merged;
static bool chosen[EVERY_MAX];
static bk_fold_saved saved_list[RANGES_MAX];
static uint32_t saved_count;
static saved_text saved_texts[RANGES_MAX];
static uint64_t seen;

uint64_t folds_model_seen(void) {
    return seen;
}

static uint32_t pick(folds_source *from, uint32_t limit) {
    const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
    from->at += 1;
    return byte % limit;
}

static uint32_t pick_wide(folds_source *from, uint32_t limit) {
    const uint32_t high = pick(from, 256);
    return ((high << 8U) | pick(from, 256)) % limit;
}

static uint32_t model_lines(const folds_model *self) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_line_count(&reader);
}

// Finding ----------------------------------------------------------------------------------------

static void slow_add(slow_list *list, const slow_range *range) {
    TEST_CHECK(list->count < EVERY_MAX);
    list->of[list->count] = *range;
    list->count += 1;
}

typedef struct slow_open {
    int32_t depth;
    uint32_t end_above;
    uint32_t line;
} slow_open;

// `computeRanges`. The ranges come from the last one to the first one.
static void slow_find(const folds_model *self, slow_list *list) {
    static slow_open open[LINES_MAX + 1U];
    const uint32_t lines = heads_read(self->document, &self->rules, heads, LINES_MAX);
    TEST_CHECK(lines <= LINES_MAX);
    uint32_t count = 1;
    open[0] = (slow_open){.depth = -1, .end_above = lines, .line = lines};
    list->count = 0;
    for (uint32_t line = lines; line > 0;) {
        line -= 1;
        TEST_CHECK(count > 0);
        TEST_CHECK(count <= LINES_MAX);
        const bk_head head = heads[line];
        const int32_t depth = (int32_t)head.depth;
        if (head.kind == BK_HEAD_BLANK) {
            if (self->rules.language == HEADS_PYTHON) open[count - 1U].end_above = line;
            continue;
        }
        if (head.kind == BK_HEAD_CLOSES) {
            open[count] = (slow_open){.depth = -2, .end_above = line, .line = line};
            count += 1;
            continue;
        }
        if (head.kind == BK_HEAD_OPENS) {
            uint32_t at = count - 1U;
            while (at > 0 && open[at].depth != -2) at -= 1;
            if (at > 0) {
                const slow_range range = {.start = line, .end = open[at].line, .depth = head.depth};
                slow_add(list, &range);
                open[at] = (slow_open){.depth = depth, .end_above = line, .line = line};
                count = at + 1U;
                continue;
            }
        }
        if (open[count - 1U].depth > depth) {
            while (count > 1 && open[count - 1U].depth > depth) count -= 1;
            const uint32_t end = open[count - 1U].end_above - 1U;
            const slow_range range = {.start = line, .end = end, .depth = head.depth};
            if (end > line) slow_add(list, &range);
        }
        if (open[count - 1U].depth == depth) {
            open[count - 1U].end_above = line;
        } else {
            open[count] = (slow_open){.depth = depth, .end_above = line, .line = line};
            count += 1;
        }
    }
    for (uint32_t at = 0; at < list->count / 2U; at += 1) {
        const slow_range first = list->of[at];
        list->of[at] = list->of[list->count - 1U - at];
        list->of[list->count - 1U - at] = first;
    }
}

// The ones that are less deep, and of the last depth the first ones.
static void slow_limit(slow_list *list, uint32_t limit) {
    if (list->count <= limit) return;
    uint32_t count = 0;
    for (uint32_t at = 0; at < list->count; at += 1) {
        uint32_t before = 0;
        for (uint32_t other = 0; other < list->count; other += 1) {
            const bool is_less = list->of[other].depth < list->of[at].depth;
            const bool is_same = list->of[other].depth == list->of[at].depth;
            if (is_less || (is_same && other < at)) before += 1;
        }
        chosen[at] = before < limit;
    }
    for (uint32_t at = 0; at < list->count; at += 1) {
        if (!chosen[at]) continue;
        list->of[count] = list->of[at];
        count += 1;
    }
    list->count = count;
}

// The ones that are good, in the order of where they start.
static uint32_t slow_order(
    const slow_range *given, uint32_t count, uint32_t lines, slow_range *order) {
    uint32_t good = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        if (given[at].end <= given[at].start || given[at].end >= lines) continue;
        uint32_t to = good;
        while (to > 0 && order[to - 1U].start > given[at].start) {
            order[to] = order[to - 1U];
            to -= 1;
        }
        order[to] = given[at];
        good += 1;
    }
    return good;
}

// `sanitizeRanges`, with every one that is open in a list.
static void slow_sanitize(
    const slow_range *given, uint32_t count, uint32_t lines, slow_list *list) {
    static slow_range order[GIVEN_MAX];
    static slow_range open[GIVEN_MAX + 1U];
    const uint32_t good = slow_order(given, count, lines, order);
    uint32_t level = 0;
    list->count = 0;
    for (uint32_t at = 0; at < good; at += 1) {
        slow_range range = order[at];
        if (level > 0 && range.start <= open[level - 1U].start) continue;
        const uint32_t before = level;
        while (level > 0 && range.start > open[level - 1U].end) level -= 1;
        // It crosses the last one: it neither goes inside nor after, but is one of the ranges.
        // Monaco does not look at the ones around that one.
        const bool is_crossed = level > 0 && level == before && range.end > open[level - 1U].end;
        range.depth = is_crossed ? level - 1U : level;
        slow_add(list, &range);
        if (is_crossed) continue;
        TEST_CHECK(level < GIVEN_MAX);
        open[level] = range;
        level += 1;
    }
}

// Merging ----------------------------------------------------------------------------------------

static bool slow_starts_inside(const bk_fold_lines *lines, uint32_t first, uint32_t last) {
    for (uint32_t at = 0; at < lines->count; at += 1) {
        if (lines->of[at] >= first && lines->of[at] <= last) return true;
    }
    return false;
}

static bool slow_is_crossed(const slow_range *a, const slow_list *b, uint32_t from) {
    for (uint32_t at = from; at < b->count; at += 1) {
        if (b->of[at].start > a->end) return false;
        if (b->of[at].source == BK_FOLD_MADE && b->of[at].end > a->end) return true;
    }
    return false;
}

// What stays of one that has the same first line as a new one.
static slow_range slow_same(
    const slow_range *old, const slow_range *now, const bk_fold_lines *selected) {
    if (old->source == BK_FOLD_MADE) return *old;
    slow_range use = *now;
    const bool is_open = use.end != old->end &&
                         slow_starts_inside(selected, use.start + 1U, use.end + 1U);
    use.is_collapsed = old->is_collapsed && !is_open;
    use.source = BK_FOLD_FOUND;
    return use;
}

// Adds one if it goes well with the ones that are around it. Also one that is not added closes the
// ones that end before it, which matters when they are not in order.
static void slow_merge_add(uint32_t lines, const slow_range *use) {
    uint32_t last = NONE;
    for (uint32_t at = 0; at < merged.count; at += 1) {
        if (merged.of[at].end < use->start) merged_closed[at] = true;
        if (!merged_closed[at]) last = at;
    }
    if (use->end <= use->start || use->end >= lines) return;
    if (merged.count > 0 && merged.of[merged.count - 1U].start >= use->start) return;
    if (last != NONE && merged.of[last].end < use->end) return;
    if (merged.count == RANGES_MAX) {
        merge_left_out += 1;
        return;
    }
    merged_closed[merged.count] = false;
    slow_add(&merged, use);
}

// By where they start. The ones of the same line stay as they were.
static void slow_sort(slow_list *list) {
    for (uint32_t at = 1; at < list->count; at += 1) {
        const slow_range range = list->of[at];
        uint32_t to = at;
        for (; to > 0 && list->of[to - 1U].start > range.start; to -= 1) {
            list->of[to] = list->of[to - 1U];
        }
        list->of[to] = range;
    }
}

// `sanitizeAndMerge`, where the ones around are looked for among all of them. In Monaco nobody puts
// what is kept in order.
static void slow_merge(
    uint32_t lines, const slow_list *a, slow_list *b, const bk_fold_lines *selected) {
    slow_sort(b);
    uint32_t next_a = 0;
    uint32_t next_b = 0;
    merged.count = 0;
    merge_left_out = 0;
    while (next_a < a->count || next_b < b->count) {
        const slow_range *one = next_a < a->count ? &a->of[next_a] : NULL;
        const slow_range *two = next_b < b->count ? &b->of[next_b] : NULL;
        if (two != NULL && (one == NULL || one->start >= two->start)) {
            slow_range use = *two;
            next_b += 1;
            if (one != NULL && one->start == two->start) {
                use = slow_same(two, one, selected);
                next_a += 1;
            } else if (use.is_collapsed && use.source == BK_FOLD_FOUND) {
                use.source = BK_FOLD_RECOVERED;
            }
            slow_merge_add(lines, &use);
        } else {
            next_a += 1;
            if (!slow_is_crossed(one, b, next_b)) slow_merge_add(lines, one);
        }
    }
}

// What grows is what `FoldingDecorationProvider` says.
static void slow_grow(void) {
    uint32_t hidden = 0;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        slow_range *range = &shown.of[at];
        const bool is_hidden = range->end < hidden;
        range->grows = !is_hidden && (range->is_collapsed || range->source != BK_FOLD_FOUND);
        if (range->is_collapsed && !is_hidden) hidden = range->end + 1U;
    }
}

// `updatePost`: every place goes to the end of its line.
static void slow_publish(const folds_model *self, const slow_list *list) {
    const bk_reader reader = bk_document_reader(self->document);
    if (list != &shown) memcpy(&shown, list, sizeof(shown));
    for (uint32_t at = 0; at < shown.count; at += 1) {
        slow_range *range = &shown.of[at];
        range->place_start = bk_line_end(&reader, (bk_line){range->start}).of[BK_SUM_UNITS];
        range->place_end = bk_line_end(&reader, (bk_line){range->end}).of[BK_SUM_UNITS];
    }
    slow_grow();
}

static void slow_update(folds_model *self, const bk_fold_lines *selected) {
    if (self->options.folds_imports && !self->has_folded_imports) {
        for (uint32_t at = 0; at < found.count; at += 1) {
            if (found.of[at].kind != BK_FOLD_IMPORTS) continue;
            found.of[at].is_collapsed = true;
            self->has_folded_imports = true;
        }
    }
    kept.count = 0;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        slow_range range = shown.of[at];
        if (!range.is_collapsed && range.source == BK_FOLD_FOUND) continue;
        if (range.is_collapsed && slow_starts_inside(selected, range.start + 1U, range.end)) {
            range.is_collapsed = false;
        }
        slow_add(&kept, &range);
    }
    slow_merge(model_lines(self), &found, &kept, selected);
    self->left_out = merge_left_out;
    slow_publish(self, &merged);
    for (uint32_t at = 0; at < found.count; at += 1) found.of[at].is_collapsed = false;
    self->is_stale = false;
}

// Following the text -----------------------------------------------------------------------------

static void slow_follow(folds_model *self, bool moves_all) {
    const bk_reader reader = bk_document_reader(self->document);
    for (uint32_t step = 0; step < self->document->changes_count; step += 1) {
        const bk_change *change = &self->document->changes[step];
        for (uint32_t at = 0; at < shown.count; at += 1) {
            slow_range *range = &shown.of[at];
            const bk_side start = range->grows ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
            const bk_side end = range->grows ? BK_SIDE_AFTER : BK_SIDE_BEFORE;
            range->place_start = marker_move(range->place_start, start, change, moves_all);
            range->place_end = marker_move(range->place_end, end, change, moves_all);
            if (range->place_end < range->place_start) range->place_end = range->place_start;
        }
    }
    for (uint32_t at = 0; at < shown.count; at += 1) {
        slow_range *range = &shown.of[at];
        range->start = bk_unit_find(&reader, (bk_unit){range->place_start}).of[BK_SUM_BREAKS];
        range->end = bk_unit_find(&reader, (bk_unit){range->place_end}).of[BK_SUM_BREAKS];
    }
    self->is_stale = true;
    self->has_given = false;
}

static void model_edit(folds_model *self, folds_source *from) {
    static const char *const texts[] = {"", "", "", "x", " ", "\n", "\n", "\n  a", "\n\n\n", "\t",
        "#region\n", "\n#endregion", "a\n  b\n    c\n  d\n", "/* e\n  f\n*/\n",
        "\n    g\n      h\n", "i\n\n\n  j\n\nk\n"};
    const uint32_t texts_count = sizeof(texts) / sizeof(texts[0]);
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const bool moves_all = pick(from, 8) == 0;
    blk_edit edits[EDITS_MAX];
    const uint32_t count = 1U + pick(from, EDITS_MAX);
    uint32_t start = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t line = pick_wide(from, bk_line_count(&reader));
        const bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){line});
        const uint32_t where = pick(from, 4);
        uint32_t place = where < 2 ? bytes.end : bytes.start;
        if (where == 3) place += pick_wide(from, bytes.end - bytes.start + 1U);
        if (place < start) place = start;
        while (!bk_reader_is_place(&reader, place)) place -= 1;
        const uint32_t kind = pick(from, 32);
        uint32_t end = place;
        if (kind < 12) end += pick(from, 24);
        if (kind == 12) end += pick_wide(from, size + 1U);
        if (end > size) end = size;
        while (!bk_reader_is_place(&reader, end)) end -= 1;
        const char *text = texts[pick(from, texts_count)];
        edits[index] = (blk_edit){.start = place,
            .end = end,
            .text = (const uint8_t *)text,
            .text_bytes = strlen(text),
            .flags = moves_all ? BLK_EDIT_MOVES_ANCHORS : 0U};
        start = end;
    }
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    const uint64_t version = self->document->version;
    bk_answer answer;
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
    if (self->document->version != version) slow_follow(self, moves_all);
}

// A command over many lines, as an indent.
static void model_lines_edit(folds_model *self, folds_source *from) {
    blk_edit edits[LINE_EDITS_MAX];
    test_random random = {.state = 1U + pick_wide(from, 65536U)};
    const uint32_t count = line_edits(self->document, &random, edits, LINE_EDITS_MAX);
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    const uint64_t version = self->document->version;
    bk_answer answer;
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
    if (self->document->version != version) slow_follow(self, false);
}

// Commands ---------------------------------------------------------------------------------------

static bool slow_has(const slow_range *outer, const slow_range *inner) {
    return outer->start <= inner->start && inner->end <= outer->end;
}

// Whether the list is as a new one: only then the commands of both are the same.
static bool slow_is_nested(void) {
    for (uint32_t at = 0; at < shown.count; at += 1) {
        const slow_range *one = &shown.of[at];
        if (one->end <= one->start) return false;
        if (at > 0 && shown.of[at - 1U].start >= one->start) return false;
        for (uint32_t before = 0; before < at; before += 1) {
            const slow_range *other = &shown.of[before];
            if (other->end >= one->start && other->end < one->end) return false;
        }
    }
    return true;
}

// The smallest one that has a line: the last one that starts before.
static uint32_t slow_at(uint32_t line) {
    uint32_t found_at = NONE;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        if (shown.of[at].start <= line && line <= shown.of[at].end) found_at = at;
    }
    return found_at;
}

static uint32_t slow_parent(uint32_t index) {
    uint32_t parent = NONE;
    for (uint32_t at = 0; at < index; at += 1) {
        if (slow_has(&shown.of[at], &shown.of[index])) parent = at;
    }
    return parent;
}

// How many ranges there are around one, with itself.
static uint32_t slow_level(uint32_t index) {
    uint32_t level = 1;
    for (uint32_t at = 0; at < index; at += 1) {
        if (slow_has(&shown.of[at], &shown.of[index])) level += 1;
    }
    return level;
}

static bool slow_toggle(void) {
    bool has_any = false;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        if (chosen[at]) shown.of[at].is_collapsed = !shown.of[at].is_collapsed;
        has_any = has_any || chosen[at];
    }
    if (has_any) slow_grow();
    return has_any;
}

static void slow_choose_inside(uint32_t around, bool collapses, uint32_t levels) {
    const uint32_t level = slow_level(around);
    for (uint32_t at = around + 1U; at < shown.count; at += 1) {
        if (!slow_has(&shown.of[around], &shown.of[at])) continue;
        const bool is_near = slow_level(at) - level < levels;
        if (is_near && shown.of[at].is_collapsed != collapses) chosen[at] = true;
    }
}

static void model_set_down(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    const bool collapses = pick(from, 2) == 0;
    const uint32_t levels = pick(from, 2) == 0 ? BK_FOLD_LEVELS_ALL : 1U + pick(from, 3);
    const bk_fold_lines none = {.count = 0};
    const bool is_all = pick(from, 4) == 0;
    for (uint32_t at = 0; at < shown.count && is_all; at += 1) {
        chosen[at] = slow_level(at) < levels && shown.of[at].is_collapsed != collapses;
    }
    for (uint32_t at = 0; at < lines->count && !is_all; at += 1) {
        const uint32_t index = slow_at(lines->of[at]);
        if (index == NONE) continue;
        if (shown.of[index].is_collapsed != collapses) chosen[index] = true;
        slow_choose_inside(index, collapses, levels);
    }
    TEST_CHECK(bk_folds_set_down(&self->folds, collapses, levels, is_all ? &none : lines) ==
               slow_toggle());
}

static void model_set_up(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    const bool collapses = pick(from, 2) == 0;
    const uint32_t levels = 1U + pick(from, 3);
    for (uint32_t at = 0; at < lines->count; at += 1) {
        uint32_t index = slow_at(lines->of[at]);
        for (uint32_t level = 1; index != NONE && level <= levels; level += 1) {
            if (shown.of[index].is_collapsed != collapses) chosen[index] = true;
            index = slow_parent(index);
        }
    }
    TEST_CHECK(bk_folds_set_up(&self->folds, collapses, levels, lines) == slow_toggle());
}

static void model_fold(folds_model *self, const bk_fold_lines *lines) {
    for (uint32_t at = 0; at < lines->count; at += 1) {
        uint32_t index = slow_at(lines->of[at]);
        while (index != NONE && shown.of[index].is_collapsed) index = slow_parent(index);
        if (index != NONE) chosen[index] = true;
    }
    TEST_CHECK(bk_folds_fold(&self->folds, lines) == slow_toggle());
}

static void model_toggle(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    const uint32_t levels = pick(from, 2) == 0 ? 1U : BK_FOLD_LEVELS_ALL;
    for (uint32_t at = 0; at < lines->count; at += 1) {
        const uint32_t index = slow_at(lines->of[at]);
        if (index == NONE) continue;
        chosen[index] = true;
        slow_choose_inside(index, !shown.of[index].is_collapsed, levels);
    }
    TEST_CHECK(bk_folds_toggle(&self->folds, levels, lines) == slow_toggle());
}

static void model_level(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    const uint32_t level = 1U + pick(from, 4);
    for (uint32_t at = 0; at < shown.count; at += 1) {
        const slow_range *range = &shown.of[at];
        if (slow_level(at) != level || range->is_collapsed) continue;
        chosen[at] = !slow_starts_inside(lines, range->start, range->end);
    }
    TEST_CHECK(bk_folds_fold_level(&self->folds, level, lines) == slow_toggle());
}

static void model_rest(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    const bool collapses = pick(from, 2) == 0;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        const slow_range *range = &shown.of[at];
        bool is_apart = true;
        for (uint32_t line = 0; line < lines->count; line += 1) {
            const uint32_t index = slow_at(lines->of[line]);
            if (index == NONE) continue;
            const slow_range *center = &shown.of[index];
            if (slow_has(range, center) || slow_has(center, range)) is_apart = false;
        }
        chosen[at] = is_apart && range->is_collapsed != collapses;
    }
    TEST_CHECK(bk_folds_set_rest(&self->folds, collapses, lines) == slow_toggle());
}

static bool slow_line_starts(const folds_model *self, uint32_t line, const char *token) {
    const bk_reader reader = bk_document_reader(self->document);
    const bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){line});
    uint32_t size = 0;
    const uint8_t *text = heads_text(self->document, &size);
    uint32_t at = bytes.start;
    while (at < bytes.end && (text[at] == ' ' || text[at] == '\t')) at += 1;
    const uint32_t length = (uint32_t)strlen(token);
    return bytes.end - at >= length && memcmp(&text[at], token, length) == 0;
}

static void model_kinds(folds_model *self, folds_source *from) {
    const uint32_t action = pick(from, 4);
    const bool is_comment = action == 0;
    const bool collapses = action < 3;
    bool has_kinds = false;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        if (shown.of[at].kind != BK_FOLD_PLAIN) has_kinds = true;
    }
    const uint32_t kind = is_comment ? BK_FOLD_COMMENT : BK_FOLD_REGION;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        const slow_range *range = &shown.of[at];
        if (range->is_collapsed == collapses) continue;
        chosen[at] = range->kind == kind;
        if (has_kinds || self->rules.languages == NULL) continue;
        const char *token = self->rules.language == HEADS_CSHARP ? "/*" : "'''";
        const bk_reader reader = bk_document_reader(self->document);
        const bk_head head = bk_indents_at(&self->indents, &reader, (bk_line){range->start});
        chosen[at] = is_comment ? slow_line_starts(self, range->start, token)
                                : head.kind == BK_HEAD_OPENS;
    }
    const bool changed = is_comment ? bk_folds_fold_comments(&self->folds)
                                    : bk_folds_set_regions(&self->folds, collapses);
    TEST_CHECK(changed == slow_toggle());
}

static void model_imports(folds_model *self) {
    for (uint32_t at = 0; at < shown.count; at += 1) {
        chosen[at] = shown.of[at].kind == BK_FOLD_IMPORTS;
    }
    TEST_CHECK(bk_folds_toggle_imports(&self->folds) == slow_toggle());
    self->is_stale = true;
}

static void model_reveal(folds_model *self, const bk_fold_lines *lines) {
    for (uint32_t at = 0; at < shown.count; at += 1) {
        const slow_range *range = &shown.of[at];
        const bool has_line = slow_starts_inside(lines, range->start + 1U, range->end);
        chosen[at] = range->is_collapsed && has_line;
    }
    TEST_CHECK(bk_folds_reveal(&self->folds, lines) == slow_toggle());
}

static void model_press(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    static const bk_fold_click wheres[] = {
        BK_FOLD_CLICK_ICON, BK_FOLD_CLICK_END, BK_FOLD_CLICK_AFTER};
    bk_fold_press press = {.line = lines->of[0]};
    press.where = wheres[pick(from, 3)];
    press.is_around = pick(from, 4) == 0;
    press.is_recursive = pick(from, 3) == 0;
    const uint32_t index = slow_at(press.line);
    const bool is_start = index != NONE && shown.of[index].start == press.line;
    const bool is_collapsed = is_start && shown.of[index].is_collapsed;
    const bool can_open = press.where == BK_FOLD_CLICK_END || self->options.opens_after_end;
    if (is_start && (press.where == BK_FOLD_CLICK_ICON || (is_collapsed && can_open))) {
        const slow_range center = shown.of[index];
        uint32_t count = 0;
        for (uint32_t at = 0; at < shown.count && press.is_around; at += 1) {
            const slow_range *range = &shown.of[at];
            if (slow_has(range, &center) || slow_has(&center, range)) continue;
            chosen[at] = range->is_collapsed;
            count += range->is_collapsed ? 1U : 0U;
        }
        for (uint32_t at = 0; at < shown.count && press.is_around && count == 0; at += 1) {
            const slow_range *range = &shown.of[at];
            chosen[at] = !slow_has(range, &center) && !slow_has(&center, range);
        }
        for (uint32_t at = index + 1U; at < shown.count && !press.is_around; at += 1) {
            if (!press.is_recursive || !slow_has(&center, &shown.of[at])) continue;
            chosen[at] = shown.of[at].is_collapsed == is_collapsed;
            count += chosen[at] ? 1U : 0U;
        }
        if (!press.is_around && (is_collapsed || count == 0)) chosen[index] = true;
    }
    TEST_CHECK(bk_folds_press(&self->folds, &press) == slow_toggle());
}

static uint32_t slow_next(uint32_t line) {
    const uint32_t index = slow_at(line);
    const bool is_start = index != NONE && shown.of[index].start == line;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        if (shown.of[at].start <= line) continue;
        if (!is_start || slow_parent(at) == slow_parent(index)) return shown.of[at].start;
    }
    return NONE;
}

static uint32_t slow_previous(uint32_t line) {
    const uint32_t index = slow_at(line);
    const bool is_start = index != NONE && shown.of[index].start == line;
    for (uint32_t at = shown.count; at > 0; at -= 1) {
        if (shown.of[at - 1U].start >= line) continue;
        if (!is_start || slow_parent(at - 1U) == slow_parent(index)) return shown.of[at - 1U].start;
    }
    return NONE;
}

static void model_go(const folds_model *self, const bk_fold_lines *lines) {
    for (uint32_t at = 0; at < lines->count; at += 1) {
        const uint32_t line = lines->of[at];
        uint32_t index = slow_at(line);
        if (index != NONE && shown.of[index].start == line) index = slow_parent(index);
        const uint32_t parent = index == NONE ? NONE : shown.of[index].start;
        TEST_CHECK(bk_folds_parent_line(&self->folds, line) == parent);
        TEST_CHECK(bk_folds_next_line(&self->folds, line) == slow_next(line));
        TEST_CHECK(bk_folds_previous_line(&self->folds, line) == slow_previous(line));
    }
}

static uint32_t model_selections(
    folds_source *from, const bk_fold_lines *lines, bk_fold_selection *selections) {
    // The range around a cursor depends on which one is inside of which.
    const bool is_nested = slow_is_nested();
    uint32_t count = 0;
    for (uint32_t at = 0; at + 1U < lines->count; at += 2) {
        const bool is_empty = pick(from, 3) == 0 && is_nested;
        const bool ends_at_start = pick(from, 2) == 0 && lines->of[at] < lines->of[at + 1U];
        selections[count] = (bk_fold_selection){.first_line = lines->of[at],
            .last_line = is_empty ? lines->of[at] : lines->of[at + 1U],
            .ends_at_start = !is_empty && ends_at_start,
            .is_empty = is_empty};
        count += 1;
    }
    return count;
}

static void model_make(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    bk_fold_selection selections[PICKED_MAX];
    const uint32_t count = model_selections(from, lines, selections);
    const bk_fold_lines none = {.count = 0};
    uint32_t expected = NONE;
    kept.count = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_fold_selection *one = &selections[at];
        const slow_range range = {.start = one->first_line,
            .end = one->ends_at_start ? one->last_line - 1U : one->last_line,
            .source = BK_FOLD_MADE,
            .is_collapsed = true};
        if (range.end <= range.start) continue;
        slow_add(&kept, &range);
        expected = range.start;
    }
    // Two may start in the same line, and then the order is of whoever selects.
    for (uint32_t at = 1; at < kept.count; at += 1) {
        if (kept.of[at].start == kept.of[at - 1U].start) return;
    }
    uint32_t line = 0;
    const bk_result result = bk_folds_make(&self->folds, selections, count, &line);
    TEST_CHECK(line == expected);
    if (kept.count == 0) {
        TEST_CHECK(result == BK_NOTHING_TO_DO);
        return;
    }
    memcpy(&there, &shown, sizeof(there));
    slow_merge(model_lines(self), &there, &kept, &none);
    self->left_out = merge_left_out;
    slow_publish(self, &merged);
    TEST_CHECK(result == (self->left_out > 0 ? BK_LIMIT_REACHED : BK_OK));
}

static void model_remove(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    bk_fold_selection selections[PICKED_MAX];
    const uint32_t count = model_selections(from, lines, selections);
    bool removes_all = false;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_fold_selection *one = &selections[at];
        uint32_t index = one->is_empty ? slow_at(one->first_line) : NONE;
        while (index != NONE && shown.of[index].source == BK_FOLD_FOUND) index = slow_parent(index);
        if (index != NONE) chosen[index] = true;
        if (one->is_empty && index == NONE) removes_all = true;
        for (uint32_t other = 0; other < shown.count && !one->is_empty; other += 1) {
            const slow_range *range = &shown.of[other];
            const bool is_out = one->first_line > range->end || range->start > one->last_line;
            if (!is_out) chosen[other] = true;
        }
    }
    uint32_t left = 0;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        if (shown.of[at].source != BK_FOLD_FOUND && (removes_all || chosen[at])) continue;
        shown.of[left] = shown.of[at];
        left += 1;
    }
    shown.count = left;
    bk_folds_remove_made(&self->folds, selections, count);
    slow_publish(self, &shown);
    self->is_stale = true;
}

// The two lines whose sum is kept, or false if they are too long for the test.
static bool slow_saved_text(const folds_model *self, const bk_fold_saved *one, saved_text *text) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t lines[] = {one->start_line + 1U, one->end_line};
    uint32_t size = 0;
    const uint8_t *all = heads_text(self->document, &size);
    text->size = 0;
    for (uint32_t at = 0; at < 2; at += 1) {
        const bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){lines[at]});
        const uint32_t line_bytes = bytes.end - bytes.start;
        if (line_bytes > sizeof(text->of) - text->size) return false;
        memcpy(&text->of[text->size], &all[bytes.start], line_bytes);
        text->size += line_bytes;
    }
    return true;
}

static void model_save(const folds_model *self) {
    saved_count = bk_folds_save(&self->folds, saved_list, RANGES_MAX);
    uint32_t count = 0;
    for (uint32_t at = 0; at < shown.count; at += 1) {
        const slow_range *range = &shown.of[at];
        if (!range->is_collapsed && range->source == BK_FOLD_FOUND) continue;
        if (range->start >= range->end) continue;
        TEST_CHECK(count < saved_count);
        bk_fold_saved *one = &saved_list[count];
        TEST_CHECK(one->start_line == range->start);
        TEST_CHECK(one->end_line == range->end);
        TEST_CHECK(one->is_collapsed == range->is_collapsed);
        TEST_CHECK(one->source == range->source);
        if (!slow_saved_text(self, one, &saved_texts[count])) one->checksum = 0;
        count += 1;
    }
    TEST_CHECK(count == saved_count);
}

static void model_restore(folds_model *self, folds_source *from) {
    const bk_fold_lines none = {.count = 0};
    const uint32_t lines = model_lines(self);
    const bool has_folded_imports = pick(from, 2) == 0;
    bool is_ordered = true;
    kept.count = 0;
    for (uint32_t at = 0; at < saved_count; at += 1) {
        const bk_fold_saved *one = &saved_list[at];
        const slow_range range = {.start = one->start_line,
            .end = one->end_line,
            .source = (bk_fold_source)one->source,
            .is_collapsed = one->is_collapsed};
        if (at > 0 && one->start_line < saved_list[at - 1U].start_line) is_ordered = false;
        if (range.end >= lines) continue;
        saved_text now = {.size = 0};
        const bool fits = slow_saved_text(self, one, &now);
        const saved_text *old = &saved_texts[at];
        const bool is_same = fits && now.size == old->size &&
                             memcmp(now.of, old->of, now.size) == 0;
        if (one->checksum == 0 || is_same) slow_add(&kept, &range);
    }
    const bk_result result = bk_folds_restore(
        &self->folds, saved_list, saved_count, has_folded_imports);
    if (!is_ordered) {
        TEST_CHECK(result == BK_INVALID);
        return;
    }
    self->has_folded_imports = has_folded_imports;
    if (saved_count == 0) {
        TEST_CHECK(result == BK_NOTHING_TO_DO);
        return;
    }
    memcpy(&there, &shown, sizeof(there));
    slow_merge(model_lines(self), &there, &kept, &none);
    self->left_out = merge_left_out;
    slow_publish(self, &merged);
}

static void merge_list(folds_source *from, slow_list *slow, bool is_found) {
    slow->count = 0;
    const uint32_t count = pick(from, 24);
    uint32_t start = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        // Edits may leave the ones that are kept out of order.
        const bool goes_back = !is_found && pick(from, 6) == 0;
        start = goes_back ? start / 2U : start + pick(from, 6);
        const bk_fold_source sources[] = {BK_FOLD_FOUND, BK_FOLD_MADE, BK_FOLD_RECOVERED};
        slow_range range = {.start = start, .end = start + pick(from, 24)};
        range.kind = pick(from, 5);
        range.source = sources[pick(from, 3)];
        range.is_collapsed = pick(from, 2) == 0;
        slow_add(slow, &range);
    }
}

static void merge_copy(const slow_list *slow, bk_fold_list *list) {
    for (uint32_t at = 0; at < slow->count; at += 1) {
        const slow_range *range = &slow->of[at];
        uint32_t flags = range->is_collapsed ? BK_FOLD_IS_COLLAPSED : 0U;
        if (range->source == BK_FOLD_MADE) flags |= BK_FOLD_IS_MADE;
        if (range->source == BK_FOLD_RECOVERED) flags |= BK_FOLD_IS_RECOVERED;
        list->starts[at] = range->start;
        list->ends[at] = range->end;
        list->kinds[at] = (uint8_t)range->kind;
        list->flags[at] = (uint8_t)flags;
        list->parents[at] = UINT16_MAX;
    }
    list->count = slow->count;
}

void folds_model_merge(const uint8_t *actions, uint32_t action_bytes) {
    folds_source from = {.bytes = actions, .count = action_bytes};
    while (from.at < from.count) {
        bk_arena arena = bk_arena_open(memory_of_folds, sizeof(memory_of_folds));
        bk_fold_list a = bk_fold_list_create(&arena, 24);
        bk_fold_list b = bk_fold_list_create(&arena, 24);
        bk_fold_list both = bk_fold_list_create(&arena, RANGES_MAX);
        merge_list(&from, &found, true);
        merge_list(&from, &kept, false);
        merge_copy(&found, &a);
        merge_copy(&kept, &b);
        const uint32_t picked[] = {pick(&from, 60), 100, 120};
        const uint32_t lines = 1U + pick(&from, 160);
        const bk_fold_merge merge = {
            .found = &a, .kept = &b, .lines = lines, .selected = {.of = picked, .count = 3}};
        slow_merge(lines, &found, &kept, &merge.selected);
        TEST_CHECK(bk_fold_list_merge(&merge, &both) == 0);
        TEST_CHECK(both.count == merged.count);
        (void)bk_fold_list_nest(&both);
        memcpy(&shown, &merged, sizeof(shown));
        for (uint32_t at = 0; at < merged.count; at += 1) {
            const bk_fold_range fold = bk_fold_list_at(&both, at);
            const slow_range *range = &merged.of[at];
            TEST_CHECK(fold.start_line == range->start && fold.end_line == range->end);
            TEST_CHECK(fold.source == range->source && fold.kind == range->kind);
            TEST_CHECK(fold.is_collapsed == range->is_collapsed);
            TEST_CHECK(bk_fold_list_parent(&both, at) == slow_parent(at));
        }
        for (uint32_t line = 0; line < 170; line += 1) {
            TEST_CHECK(bk_fold_list_find(&both, line) == slow_at(line));
        }
        bk_memory_allow(arena.memory, arena.size_bytes);
    }
}

// The run ----------------------------------------------------------------------------------------

// An edit only looks at the ranges that it touched: nesting all of them again says the same.
static void model_nest_check(const bk_folds *folds) {
    static uint32_t starts[RANGES_MAX];
    static uint32_t ends[RANGES_MAX];
    static uint16_t parents[RANGES_MAX];
    const bk_fold_list *list = &folds->shown;
    TEST_CHECK(list->count <= RANGES_MAX);
    bk_fold_list again = *list;
    again.starts = starts;
    again.ends = ends;
    again.parents = parents;
    memcpy(starts, list->starts, list->count * sizeof(starts[0]));
    memcpy(ends, list->ends, list->count * sizeof(ends[0]));
    TEST_CHECK(bk_fold_list_nest(&again) == folds->is_ordered);
    TEST_CHECK(memcmp(parents, list->parents, list->count * sizeof(parents[0])) == 0);
}

static void model_check(const folds_model *self) {
    const bk_fold_list *list = &self->folds.shown;
    model_nest_check(&self->folds);
    TEST_CHECK(list->count == shown.count);
    for (uint32_t at = 0; at < shown.count; at += 1) {
        const bk_fold_range fold = bk_fold_list_at(list, at);
        const slow_range *range = &shown.of[at];
        TEST_CHECK(fold.start_line == range->start);
        TEST_CHECK(fold.end_line == range->end);
        TEST_CHECK(fold.kind == range->kind);
        TEST_CHECK(fold.source == range->source);
        TEST_CHECK(fold.is_collapsed == range->is_collapsed);
        seen += 1;
    }
    const uint32_t lines = model_lines(self);
    static bool hidden[LINES_MAX];
    TEST_CHECK(lines <= LINES_MAX);
    memset(hidden, 0, sizeof(hidden));
    const bool is_nested = slow_is_nested();
    uint32_t last = 0;
    uint32_t next = 0;
    bk_fold_hidden range;
    while (bk_folds_hidden_next(&self->folds, &next, &range)) {
        TEST_CHECK(range.first <= range.last && range.last < lines);
        if (is_nested) TEST_CHECK(range.first > last);
        last = range.last;
        for (uint32_t line = range.first; line <= range.last; line += 1) hidden[line] = true;
    }
    for (uint32_t line = 0; line < lines; line += 1) {
        uint32_t hiding = NONE;
        for (uint32_t at = shown.count; at > 0; at -= 1) {
            const slow_range *one = &shown.of[at - 1U];
            if (one->is_collapsed && one->start < line && line <= one->end) hiding = at - 1U;
        }
        TEST_CHECK(hidden[line] == (hiding != NONE));
        if (!is_nested) continue;
        TEST_CHECK(bk_folds_hiding(&self->folds, line) == hiding);
        const uint32_t above = hiding == NONE ? line : shown.of[hiding].start;
        TEST_CHECK(bk_folds_seen_line(&self->folds, line) == above);
    }
}

static bk_fold_lines model_lines_pick(
    const folds_model *self, folds_source *from, uint32_t lines[PICKED_MAX]) {
    const uint32_t count = 1U + pick(from, PICKED_MAX);
    const uint32_t total = model_lines(self);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t line = pick_wide(from, total);
        uint32_t to = at;
        while (to > 0 && lines[to - 1U] > line) {
            lines[to] = lines[to - 1U];
            to -= 1;
        }
        lines[to] = line;
    }
    return (bk_fold_lines){.of = lines, .count = count};
}

static void model_give(folds_model *self, folds_source *from) {
    static bk_fold_given given[GIVEN_MAX];
    static slow_range slow[GIVEN_MAX];
    const uint32_t count = pick(from, GIVEN_MAX);
    const uint32_t lines = model_lines(self);
    if (pick(from, 5) == 0) {
        TEST_CHECK(bk_folds_give(&self->folds, self->document->version, NULL, 0) == BK_OK);
        slow_find(self, &found);
        slow_limit(&found, self->options.limit);
        return;
    }
    const uint32_t kinds = pick(from, 2) == 0 ? 1U : 5U;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t start = pick_wide(from, lines);
        const uint32_t end = start + pick(from, 1U + pick(from, 40));
        const uint8_t kind = (uint8_t)pick(from, kinds);
        given[at] = (bk_fold_given){.start_line = start, .end_line = end, .kind = kind};
        slow[at] = (slow_range){.start = start, .end = end, .kind = kind};
    }
    TEST_CHECK(
        bk_folds_give(&self->folds, self->document->version + 1U, given, count) == BK_INVALID);
    TEST_CHECK(bk_folds_give(&self->folds, self->document->version, given, count) == BK_OK);
    slow_sanitize(slow, count, lines, &found);
    self->has_given = true;
    TEST_CHECK(self->folds.found_count == found.count);
    slow_limit(&found, self->options.limit);
}

// Only the step that takes the new ranges gets what is selected, as an app has it.
static bk_folds_state model_ask(folds_model *self, const bk_fold_lines *lines) {
    static const bk_fold_lines none = {.of = NULL, .count = 0};
    const uint64_t version = self->folds.version;
    const bool joins = bk_folds_joins_next(&self->folds);
    const bk_folds_state state = bk_folds_step(&self->folds, joins ? lines : &none);
    TEST_CHECK(joins ? state == BK_FOLDS_DONE : self->folds.version == version);
    TEST_CHECK(!joins || !bk_folds_joins_next(&self->folds));
    return state;
}

// Until the ranges are the ones of the text as it is now.
static void model_settle(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    if (!self->options.is_enabled) {
        TEST_CHECK(model_ask(self, lines) == BK_FOLDS_DONE);
        return;
    }
    if (!self->is_stale) {
        // Nothing happens until something changes.
        TEST_CHECK(model_ask(self, lines) == BK_FOLDS_DONE);
        if (pick(from, 2) == 0) return;
    }
    if (!self->is_stale && !self->options.uses_given) {
        // Nobody looks at the ranges of the app, so it does not matter that there are others.
        bk_folds_forget_given(&self->folds);
        TEST_CHECK(model_ask(self, lines) == BK_FOLDS_DONE);
        return;
    }
    if (self->is_stale && self->has_given && self->options.uses_given && pick(from, 2) == 0) {
        // The ranges that the app gave are still good.
        TEST_CHECK(model_ask(self, lines) == BK_FOLDS_DONE);
        slow_update(self, lines);
        return;
    }
    bk_folds_forget_given(&self->folds);
    self->has_given = false;
    bk_folds_state state = model_ask(self, lines);
    TEST_CHECK((state == BK_FOLDS_NEED_RANGES) == self->options.uses_given);
    if (state == BK_FOLDS_NEED_RANGES) {
        model_give(self, from);
    } else {
        slow_find(self, &found);
        slow_limit(&found, self->options.limit);
    }
    for (uint32_t step = 0; state != BK_FOLDS_DONE; step += 1) {
        TEST_CHECK(step < 1000);
        state = model_ask(self, lines);
    }
    slow_update(self, lines);
    TEST_CHECK(self->folds.left_out == self->left_out);
    TEST_CHECK(self->folds.has_folded_imports == self->has_folded_imports);
}

static void model_options(folds_model *self, folds_source *from) {
    bk_folds_options options = self->options;
    const uint32_t chosen_option = pick(from, 8);
    if (chosen_option == 0) options.is_enabled = !options.is_enabled;
    if (chosen_option == 1) options.limit = 1U + pick(from, LIMIT_MAX);
    if (chosen_option == 2 || chosen_option == 3) options.uses_given = !options.uses_given;
    if (chosen_option == 4) options.folds_imports = !options.folds_imports;
    if (chosen_option == 5) options.opens_after_end = !options.opens_after_end;
    if (chosen_option > 5) {
        const uint32_t language = pick(from, 3);
        const bk_indents_rules rules = heads_rules(language, 1U + pick(from, 8));
        const bool is_same = rules.languages == self->rules.languages &&
                             rules.language == self->rules.language &&
                             rules.tab_size == self->rules.tab_size;
        self->rules = rules;
        bk_indents_rules_set(&self->indents, &self->rules);
        // With the same ones nothing happens, as in Monaco.
        if (is_same) return;
        self->is_stale = true;
        self->has_given = false;
        return;
    }
    const bool is_other = options.is_enabled != self->options.is_enabled ||
                          options.limit != self->options.limit;
    bk_folds_options_set(&self->folds, &options);
    if (is_other) {
        shown.count = 0;
        self->has_folded_imports = false;
        self->has_given = false;
    }
    if (options.uses_given != self->options.uses_given) self->has_given = false;
    if (is_other || options.uses_given != self->options.uses_given) self->is_stale = true;
    self->options = options;
}

static void model_command(folds_model *self, folds_source *from, const bk_fold_lines *lines) {
    memset(chosen, 0, sizeof(chosen));
    // The ones that go by lines and not by what is inside of what work in any order.
    const uint32_t action = pick(from, 16);
    if (action < 12 && !slow_is_nested()) return;
    switch (action) {
    case 0:
    case 1:
        model_fold(self, lines);
        break;
    case 2:
        model_set_up(self, from, lines);
        break;
    case 3:
    case 4:
        model_set_down(self, from, lines);
        break;
    case 5:
        model_toggle(self, from, lines);
        break;
    case 6:
        model_level(self, from, lines);
        break;
    case 7:
        model_rest(self, from, lines);
        break;
    case 8:
        model_kinds(self, from);
        break;
    case 9:
        model_imports(self);
        break;
    case 10:
        model_reveal(self, lines);
        break;
    case 11:
        model_press(self, from, lines);
        break;
    case 12:
    case 13:
        if (self->options.is_enabled) model_make(self, from, lines);
        break;
    case 14:
        if (self->options.is_enabled) model_remove(self, from, lines);
        break;
    default:
        if (self->options.is_enabled) model_restore(self, from);
        break;
    }
}

static void model_step(folds_model *self, folds_source *from) {
    uint32_t picked[PICKED_MAX];
    const uint32_t action = pick(from, 32);
    const bk_fold_lines lines = model_lines_pick(self, from, picked);
    bk_answer answer;
    if (action == 5 || action == 6) {
        // The input that `folds_test` keeps does not have these numbers.
        model_lines_edit(self, from);
    } else if (action < 9) {
        model_edit(self, from);
    } else if (action == 9) {
        if (bk_document_undo(self->document, &answer) == BK_OK) slow_follow(self, false);
    } else if (action == 10) {
        if (bk_document_redo(self->document, &answer) == BK_OK) slow_follow(self, false);
    } else if (action < 18) {
        model_settle(self, from, &lines);
    } else if (action == 18) {
        model_options(self, from);
    } else if (action == 19) {
        model_save(self);
    } else if (action == 20) {
        if (slow_is_nested()) model_go(self, &lines);
    } else {
        model_command(self, from, &lines);
    }
}

void folds_model_run(const uint8_t *actions, uint32_t action_bytes) {
    folds_source from = {.bytes = actions, .count = action_bytes};
    app_memory memory = {.allocations = 0};
    seen = 0;
    shown.count = 0;
    saved_count = 0;
    const bk_indents_limits limits = {.lines_max = LINES_MAX,
        .line_bytes_max = BK_HEAD_BLANKS_MAX,
        .pattern_ways_max = 256,
        .pattern_marks_words = 1024};
    const bk_folds_limits folds_limits = {.limit_max = LIMIT_MAX, .kept_max = KEPT_MAX};
    bk_arena arena = bk_arena_open(memory_of_folds, sizeof(memory_of_folds));
    const uint32_t language = pick(&from, 3);
    const uint32_t tab_size = 1U + pick(&from, 8);
    const bool uses_given = pick(&from, 3) == 0;
    const uint32_t limit = 1U + pick(&from, 2U * LIMIT_MAX);
    folds_model self = {
        .document = app_document(&memory,
            "a\n  b\n    c\n    d\n  e\n\n  f\n    g\n\nh\n#region\n  i\n#endregion\nj\n  k\n",
            TEXT_BYTES_MAX),
        .indents = bk_indents_create(&arena, &limits),
        .folds = bk_folds_create(&arena, &folds_limits),
        .rules = heads_rules(language, tab_size),
        .options = {.is_enabled = true,
            .uses_given = uses_given,
            .limit = limit < LIMIT_MAX ? limit : LIMIT_MAX},
        .is_stale = true,
    };
    TEST_CHECK(bk_indents_attach(&self.indents, self.document, &self.rules) == BK_OK);
    TEST_CHECK(bk_folds_attach(&self.folds, &self.indents, &self.options) == BK_OK);
    while (from.at < from.count) {
        model_step(&self, &from);
        model_check(&self);
    }
    bk_folds_detach(&self.folds);
    bk_indents_detach(&self.indents);
    bk_memory_allow(arena.memory, arena.size_bytes);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
}
