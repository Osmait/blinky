#include "language/fold_commands.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/units.h"
#include "base/utf8.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "language/indents.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

// The flags of a range during a command. No edit happens meanwhile, so nobody else uses them.
#define IS_CHOSEN 16U
#define WAS_SEEN 32U
#define WAS_CENTER 64U
#define HASH_START 149417U
#define CHECKSUMS 1000000U
#define OF_COMMAND (IS_CHOSEN | WAS_SEEN | WAS_CENTER)

// Choosing ---------------------------------------------------------------------------------------

static bool shown_is_collapsed(const bk_folds *folds, uint32_t index) {
    BK_ASSERT(index < folds->shown.count);
    return (folds->shown.flags[index] & BK_FOLD_IS_COLLAPSED) != 0;
}

static void shown_mark(bk_folds *folds, uint32_t index, uint32_t flag) {
    BK_ASSERT(index < folds->shown.count);
    BK_ASSERT((flag & ~OF_COMMAND) == 0);
    folds->shown.flags[index] = (uint8_t)(folds->shown.flags[index] | flag);
}

// Whether a command had it already.
static bool shown_see(bk_folds *folds, uint32_t index) {
    BK_ASSERT(index < folds->shown.count);
    const bool was_seen = (folds->shown.flags[index] & WAS_CENTER) != 0;
    shown_mark(folds, index, WAS_CENTER);
    BK_ASSERT((folds->shown.flags[index] & WAS_CENTER) != 0);
    return was_seen;
}

// The ones inside of a range go just after it.
static bool shown_is_inside(const bk_fold_list *shown, uint32_t index, uint32_t around) {
    BK_ASSERT(index > around);
    BK_ASSERT(index < shown->count);
    const uint32_t parent = bk_fold_list_parent(shown, index);
    return parent != BK_FOLD_NONE && parent >= around;
}

// `toggleCollapseState`: the chosen ones change, and it is said once.
static bool chosen_toggle(bk_folds *folds) {
    bk_fold_list *shown = &folds->shown;
    BK_ASSERT(shown->count <= shown->count_max);
    uint32_t count = 0;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        uint32_t flags = shown->flags[index];
        if ((flags & IS_CHOSEN) != 0) {
            flags ^= BK_FOLD_IS_COLLAPSED;
            count += 1;
        }
        shown->flags[index] = (uint8_t)(flags & ~OF_COMMAND);
    }
    BK_ASSERT(count <= shown->count);
    if (count == 0) return false;
    bk_folds_touch(folds);
    return true;
}

// How deep the next range is, after the one before it in the list.
static uint32_t level_next(const bk_fold_list *shown, uint32_t index, uint32_t level) {
    BK_ASSERT(index > 0);
    BK_ASSERT(level > 0);
    BK_ASSERT(level <= index);
    const uint32_t parent = bk_fold_list_parent(shown, index);
    uint32_t at = index - 1U;
    while (at != BK_FOLD_NONE && at != parent) {
        at = bk_fold_list_parent(shown, at);
        level -= 1;
    }
    return level + 1U;
}

// `getRegionsInside`: the ones inside of a range that are not as they should be, up to a level.
static void choose_inside(bk_folds *folds, uint32_t around, bool collapses, uint32_t levels) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(around < shown->count);
    BK_ASSERT(levels > 0);
    uint32_t level = 1; // The one of `around`.
    for (uint32_t index = around + 1U; index < shown->count; index += 1) {
        if (!shown_is_inside(shown, index, around)) break;
        level = level_next(shown, index, level);
        if (level <= levels && shown_is_collapsed(folds, index) != collapses) {
            shown_mark(folds, index, IS_CHOSEN);
        }
    }
}

// Without a range around them the levels go from 1 on, and Monaco leaves the last one out.
static void choose_all(bk_folds *folds, bool collapses, uint32_t levels) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(shown->count <= shown->count_max);
    uint32_t level = 1;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        if (index > 0) level = level_next(shown, index, level);
        if (level < levels && shown_is_collapsed(folds, index) != collapses) {
            shown_mark(folds, index, IS_CHOSEN);
        }
    }
}

static uint32_t lines_at(const bk_fold_lines *lines, uint32_t at) {
    BK_ASSERT(at < lines->count);
    BK_ASSERT(at == 0 || lines->of[at - 1U] <= lines->of[at]);
    return lines->of[at];
}

// Commands ---------------------------------------------------------------------------------------

bool bk_folds_fold(bk_folds *folds, const bk_fold_lines *lines) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(lines->of != NULL || lines->count == 0);
    for (uint32_t at = 0; at < lines->count; at += 1) {
        uint32_t index = bk_fold_list_find(shown, lines_at(lines, at));
        // Who came from below went on, or found an open one.
        while (index != BK_FOLD_NONE && shown_is_collapsed(folds, index)) {
            index = shown_see(folds, index) ? BK_FOLD_NONE : bk_fold_list_parent(shown, index);
        }
        if (index != BK_FOLD_NONE) shown_mark(folds, index, IS_CHOSEN);
    }
    return chosen_toggle(folds);
}

bool bk_folds_set_up(bk_folds *folds, bool collapses, uint32_t levels, const bk_fold_lines *lines) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(levels > 0);
    for (uint32_t at = 0; at < lines->count; at += 1) {
        uint32_t index = bk_fold_list_find(shown, lines_at(lines, at));
        // The lines of the same range do the same.
        if (index == BK_FOLD_NONE || shown_see(folds, index)) continue;
        for (uint32_t level = 0; level < levels && index != BK_FOLD_NONE; level += 1) {
            if (shown_is_collapsed(folds, index) != collapses) shown_mark(folds, index, IS_CHOSEN);
            index = bk_fold_list_parent(shown, index);
        }
    }
    return chosen_toggle(folds);
}

bool bk_folds_set_down(
    bk_folds *folds, bool collapses, uint32_t levels, const bk_fold_lines *lines) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(levels > 0);
    // Only an app may ask for no line at all: an editor always has a cursor.
    if (lines->count == 0) {
        choose_all(folds, collapses, levels);
        return chosen_toggle(folds);
    }
    for (uint32_t at = 0; at < lines->count; at += 1) {
        const uint32_t index = bk_fold_list_find(&folds->shown, lines_at(lines, at));
        if (index == BK_FOLD_NONE || shown_see(folds, index)) continue;
        if (shown_is_collapsed(folds, index) != collapses) shown_mark(folds, index, IS_CHOSEN);
        choose_inside(folds, index, collapses, levels);
    }
    return chosen_toggle(folds);
}

bool bk_folds_toggle(bk_folds *folds, uint32_t levels, const bk_fold_lines *lines) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(levels > 0);
    for (uint32_t at = 0; at < lines->count; at += 1) {
        const uint32_t index = bk_fold_list_find(&folds->shown, lines_at(lines, at));
        if (index == BK_FOLD_NONE || shown_see(folds, index)) continue;
        shown_mark(folds, index, IS_CHOSEN);
        choose_inside(folds, index, !shown_is_collapsed(folds, index), levels);
    }
    return chosen_toggle(folds);
}

bool bk_folds_fold_level(bk_folds *folds, uint32_t level, const bk_fold_lines *lines) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(level > 0);
    uint32_t level_now = 1;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        if (index > 0) level_now = level_next(shown, index, level_now);
        if (level_now != level || shown_is_collapsed(folds, index)) continue;
        if (bk_fold_lines_have(lines, shown->starts[index], shown->ends[index])) continue;
        shown_mark(folds, index, IS_CHOSEN);
    }
    return chosen_toggle(folds);
}

// The ones that are around a range or inside of it, with itself, were seen.
static void see_related(bk_folds *folds, uint32_t index) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(index < shown->count);
    BK_ASSERT((shown->flags[index] & WAS_CENTER) != 0 || shown->flags[index] < IS_CHOSEN);
    for (uint32_t inside = index + 1U; inside < shown->count; inside += 1) {
        if (!shown_is_inside(shown, inside, index)) break;
        shown_mark(folds, inside, WAS_SEEN);
    }
    while (index != BK_FOLD_NONE) {
        shown_mark(folds, index, WAS_SEEN);
        index = bk_fold_list_parent(shown, index);
    }
}

bool bk_folds_set_rest(bk_folds *folds, bool collapses, const bk_fold_lines *lines) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(lines->of != NULL || lines->count == 0);
    for (uint32_t at = 0; at < lines->count; at += 1) {
        const uint32_t index = bk_fold_list_find(shown, lines_at(lines, at));
        if (index != BK_FOLD_NONE && !shown_see(folds, index)) see_related(folds, index);
    }
    for (uint32_t index = 0; index < shown->count; index += 1) {
        if ((shown->flags[index] & WAS_SEEN) != 0) continue;
        if (shown_is_collapsed(folds, index) != collapses) shown_mark(folds, index, IS_CHOSEN);
    }
    return chosen_toggle(folds);
}

// By what they are -------------------------------------------------------------------------------

// `hasTypes`: once one has a kind, the text is not looked at.
static bool shown_have_kinds(const bk_fold_list *shown) {
    BK_ASSERT(shown->count <= shown->count_max);
    for (uint32_t index = 0; index < shown->count; index += 1) {
        if (shown->kinds[index] != BK_FOLD_PLAIN) return true;
    }
    return false;
}

static bool toggle_kind(bk_folds *folds, uint32_t kind, bool collapses) {
    BK_ASSERT(kind != BK_FOLD_PLAIN);
    BK_ASSERT(folds->document != NULL);
    for (uint32_t index = 0; index < folds->shown.count; index += 1) {
        if (folds->shown.kinds[index] != kind) continue;
        if (shown_is_collapsed(folds, index) != collapses) shown_mark(folds, index, IS_CHOSEN);
    }
    return chosen_toggle(folds);
}

// Whether a line starts with a text, after any white space.
static bool line_starts_with(bk_name line, bk_name token) {
    BK_ASSERT(token.size > 0);
    uint32_t at = 0;
    while (at < line.size && bk_letter_is_space(bk_utf8_point(&line.text[at]))) {
        at += bk_utf8_letter_bytes(&line.text[at], line.size - at);
    }
    BK_ASSERT(at <= line.size);
    if (line.size - at < token.size) return false;
    return bk_memory_is_equal(&line.text[at], token.text, token.size);
}

bool bk_folds_fold_comments(bk_folds *folds) {
    BK_ASSERT(folds->document != NULL);
    if (shown_have_kinds(&folds->shown)) return toggle_kind(folds, BK_FOLD_COMMENT, true);
    const bk_language *language = bk_indents_language(folds->indents);
    if (language == NULL) return false;
    const bk_name token = bk_names_at(
        &folds->indents->rules.languages->names, language->own.comment_open);
    if (token.size == 0) return false;
    const bk_reader reader = bk_document_reader(folds->document);
    for (uint32_t index = 0; index < folds->shown.count; index += 1) {
        if (shown_is_collapsed(folds, index)) continue;
        bk_name line;
        const bk_line start = {folds->shown.starts[index]};
        if (!bk_indents_text(folds->indents, &reader, start, &line)) continue;
        if (line_starts_with(line, token)) shown_mark(folds, index, IS_CHOSEN);
    }
    return chosen_toggle(folds);
}

bool bk_folds_set_regions(bk_folds *folds, bool collapses) {
    BK_ASSERT(folds->document != NULL);
    if (shown_have_kinds(&folds->shown)) return toggle_kind(folds, BK_FOLD_REGION, collapses);
    bk_indents *indents = folds->indents;
    const bk_language *language = bk_indents_language(indents);
    if (language == NULL || language->own.fold_open == 0) return false;
    const bk_reader reader = bk_document_reader(folds->document);
    BK_ASSERT(language->own.fold_open <= language->own_patterns_count);
    BK_ASSERT(indents->document == folds->document);
    for (uint32_t index = 0; index < folds->shown.count; index += 1) {
        if (shown_is_collapsed(folds, index) == collapses) continue;
        bk_name line;
        const bk_line start = {folds->shown.starts[index]};
        if (!bk_indents_text(indents, &reader, start, &line)) continue;
        if (!bk_language_matches(language, &indents->room, language->own.fold_open, line)) continue;
        shown_mark(folds, index, IS_CHOSEN);
    }
    return chosen_toggle(folds);
}

bool bk_folds_toggle_imports(bk_folds *folds) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(folds->shown.count <= folds->shown.count_max);
    for (uint32_t index = 0; index < folds->shown.count; index += 1) {
        if (folds->shown.kinds[index] == BK_FOLD_IMPORTS) shown_mark(folds, index, IS_CHOSEN);
    }
    folds->is_stale = folds->options.is_enabled;
    return chosen_toggle(folds);
}

// Going from one to another ----------------------------------------------------------------------

uint32_t bk_folds_parent_line(const bk_folds *folds, uint32_t line) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    uint32_t index = bk_fold_list_find(shown, line);
    if (index != BK_FOLD_NONE && shown->starts[index] == line) {
        index = bk_fold_list_parent(shown, index);
    }
    BK_ASSERT(index == BK_FOLD_NONE || shown->starts[index] <= line);
    return index == BK_FOLD_NONE ? BK_FOLD_NONE : shown->starts[index];
}

uint32_t bk_folds_previous_line(const bk_folds *folds, uint32_t line) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    const uint32_t from = bk_fold_list_from(shown, line);
    const bool is_start = from < shown->count && shown->starts[from] == line;
    if (from == 0) return BK_FOLD_NONE;
    if (!is_start) return shown->starts[from - 1U];
    // The one before with the same parent. What is between both is inside of it.
    const uint32_t parent = bk_fold_list_parent(shown, from);
    uint32_t index = from - 1U;
    while (index != BK_FOLD_NONE && index != parent) {
        const uint32_t around = bk_fold_list_parent(shown, index);
        if (around == parent) return shown->starts[index];
        BK_ASSERT(around == BK_FOLD_NONE || around < index);
        index = around;
    }
    return BK_FOLD_NONE;
}

uint32_t bk_folds_next_line(const bk_folds *folds, uint32_t line) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    uint32_t index = bk_fold_list_from(shown, line);
    if (index == shown->count) return BK_FOLD_NONE;
    if (shown->starts[index] != line) return shown->starts[index];
    const uint32_t parent = bk_fold_list_parent(shown, index);
    BK_ASSERT(parent == BK_FOLD_NONE || parent < index);
    // The first one that is not inside of it, if it has the same parent.
    uint32_t next = index + 1U;
    while (next < shown->count && shown_is_inside(shown, next, index)) next += 1;
    if (next == shown->count || bk_fold_list_parent(shown, next) != parent) return BK_FOLD_NONE;
    return shown->starts[next];
}

// Cursors and the mouse --------------------------------------------------------------------------

bool bk_folds_reveal(bk_folds *folds, const bk_fold_lines *lines) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    for (uint32_t at = 0; at < lines->count; at += 1) {
        const uint32_t line = lines_at(lines, at);
        uint32_t index = bk_folds_around_first(folds, line);
        while (index != BK_FOLD_NONE) {
            const bool has_line = shown->starts[index] < line && line <= shown->ends[index];
            if (has_line && shown_is_collapsed(folds, index)) shown_mark(folds, index, IS_CHOSEN);
            index = bk_folds_around_next(folds, index);
        }
    }
    BK_ASSERT(shown->count <= shown->count_max);
    return chosen_toggle(folds);
}

uint32_t bk_folds_seen_line(const bk_folds *folds, uint32_t line) {
    BK_ASSERT(folds->document != NULL);
    uint32_t seen = line;
    uint32_t hiding = bk_folds_hiding(folds, seen);
    // When two cross, the line where one starts may be inside of the other one.
    while (hiding != BK_FOLD_NONE) {
        BK_ASSERT(folds->shown.starts[hiding] < seen);
        seen = folds->shown.starts[hiding];
        hiding = bk_folds_hiding(folds, seen);
    }
    return seen;
}

// The ones that are not around it nor inside of it: the folded ones, or else all of them.
static void press_around(bk_folds *folds, uint32_t index) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(index < shown->count);
    see_related(folds, index);
    BK_ASSERT((shown->flags[index] & WAS_SEEN) != 0);
    bool has_collapsed = false;
    for (uint32_t other = 0; other < shown->count; other += 1) {
        const bool was_seen = (shown->flags[other] & WAS_SEEN) != 0;
        if (!was_seen && shown_is_collapsed(folds, other)) has_collapsed = true;
    }
    for (uint32_t other = 0; other < shown->count; other += 1) {
        if ((shown->flags[other] & WAS_SEEN) != 0) continue;
        if (!has_collapsed || shown_is_collapsed(folds, other)) {
            shown_mark(folds, other, IS_CHOSEN);
        }
    }
}

bool bk_folds_press(bk_folds *folds, const bk_fold_press *press) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    const uint32_t index = bk_fold_list_find(shown, press->line);
    if (index == BK_FOLD_NONE || shown->starts[index] != press->line) return false;
    const bool is_collapsed = shown_is_collapsed(folds, index);
    // Away from the icon it only opens.
    if (press->where != BK_FOLD_CLICK_ICON && !is_collapsed) return false;
    if (press->where == BK_FOLD_CLICK_AFTER && !folds->options.opens_after_end) return false;
    if (press->is_around) {
        press_around(folds, index);
        return chosen_toggle(folds);
    }
    bool has_inside = false;
    if (press->is_recursive) {
        choose_inside(folds, index, !is_collapsed, BK_FOLD_LEVELS_ALL);
        for (uint32_t inside = index + 1U; inside < shown->count; inside += 1) {
            if ((shown->flags[inside] & IS_CHOSEN) != 0) has_inside = true;
        }
    }
    // The ones inside fold first, and it folds when all of them are.
    if (is_collapsed || !has_inside) shown_mark(folds, index, IS_CHOSEN);
    BK_ASSERT(shown->count <= shown->count_max);
    return chosen_toggle(folds);
}

// By hand ----------------------------------------------------------------------------------------

static bool kept_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_fold_list *kept = context;
    BK_ASSERT(a < kept->count);
    BK_ASSERT(b < kept->count);
    return kept->starts[a] > kept->starts[b];
}

static void kept_swap(void *context, uint32_t a, uint32_t b) {
    bk_fold_list *kept = context;
    BK_ASSERT(a < kept->count);
    BK_ASSERT(b < kept->count);
    const uint32_t start = kept->starts[a];
    const uint32_t end = kept->ends[a];
    kept->starts[a] = kept->starts[b];
    kept->ends[a] = kept->ends[b];
    kept->starts[b] = start;
    kept->ends[b] = end;
}

// Joins the ones of `kept` with the ones that there are.
static bk_result kept_merge(bk_folds *folds) {
    const bk_reader reader = bk_document_reader(folds->document);
    BK_ASSERT(folds->options.is_enabled);
    BK_ASSERT(folds->kept.count <= folds->kept.count_max);
    const bk_fold_merge merge = {
        .found = &folds->shown, .kept = &folds->kept, .lines = bk_line_count(&reader)};
    const uint32_t left_out = bk_fold_list_merge(&merge, &folds->next);
    bk_folds_publish(folds);
    return left_out > 0 ? BK_LIMIT_REACHED : BK_OK;
}

bk_result bk_folds_make(
    bk_folds *folds, const bk_fold_selection *selections, uint32_t count, uint32_t *line) {
    bk_fold_list *kept = &folds->kept;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(selections != NULL || count == 0);
    *line = BK_FOLD_NONE;
    kept->count = 0;
    if (!folds->options.is_enabled) return BK_NOTHING_TO_DO;
    uint32_t left_out = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_fold_selection *selection = &selections[at];
        BK_ASSERT(selection->first_line <= selection->last_line);
        const uint32_t cut = selection->ends_at_start ? 1U : 0U;
        if (selection->last_line <= selection->first_line + cut) continue;
        *line = selection->first_line;
        if (kept->count == kept->count_max) {
            left_out += 1;
            continue;
        }
        const uint32_t index = kept->count;
        kept->starts[index] = selection->first_line;
        kept->ends[index] = selection->last_line - cut;
        kept->kinds[index] = BK_FOLD_PLAIN;
        kept->flags[index] = BK_FOLD_IS_COLLAPSED | BK_FOLD_IS_MADE;
        kept->count += 1;
    }
    if (kept->count == 0) return BK_NOTHING_TO_DO;
    const bk_sort_by by = {.is_after = kept_is_after, .swap = kept_swap, .context = kept};
    bk_sort(&by, kept->count);
    const bk_result result = kept_merge(folds);
    return left_out > 0 ? BK_LIMIT_REACHED : result;
}

// Whether something selected touches a range.
static bool range_is_selected(
    const bk_fold_range *fold, const bk_fold_selection *selections, uint32_t count) {
    BK_ASSERT(fold != NULL);
    BK_ASSERT(selections != NULL || count == 0);
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_fold_selection *selection = &selections[at];
        if (selection->is_empty || selection->first_line > fold->end_line) continue;
        if (selection->last_line >= fold->start_line) return true;
    }
    return false;
}

void bk_folds_remove_made(bk_folds *folds, const bk_fold_selection *selections, uint32_t count) {
    const uint32_t by_hand = BK_FOLD_IS_MADE | BK_FOLD_IS_RECOVERED;
    bk_fold_list *shown = &folds->shown;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(selections != NULL || count == 0);
    if (!folds->options.is_enabled) return;
    folds->is_stale = true;
    bool removes_all = false;
    for (uint32_t at = 0; at < count; at += 1) {
        if (!selections[at].is_empty) continue;
        uint32_t index = bk_fold_list_find(shown, selections[at].first_line);
        while (index != BK_FOLD_NONE && (shown->flags[index] & by_hand) == 0) {
            index = bk_fold_list_parent(shown, index);
        }
        if (index == BK_FOLD_NONE) {
            removes_all = true;
        } else {
            shown_mark(folds, index, IS_CHOSEN);
        }
    }
    bk_fold_list *next = &folds->next;
    next->count = 0;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        const uint32_t flags = shown->flags[index];
        const bk_fold_range fold = bk_fold_list_at(shown, index);
        const bool is_chosen = removes_all || (flags & IS_CHOSEN) != 0;
        if (fold.source != BK_FOLD_FOUND &&
            (is_chosen || range_is_selected(&fold, selections, count))) {
            continue;
        }
        // An edit may have left them out of order, and so they stay until the next step.
        next->starts[next->count] = fold.start_line;
        next->ends[next->count] = fold.end_line;
        next->kinds[next->count] = (uint8_t)fold.kind;
        next->flags[next->count] = (uint8_t)(flags & ~OF_COMMAND);
        next->count += 1;
    }
    BK_ASSERT(next->count <= shown->count);
    bk_folds_publish(folds);
}

// From one session to the next -------------------------------------------------------------------

// `stringHash` of Monaco, letter by letter, as units of UTF-16.
static uint32_t hash_line(const bk_reader *reader, uint32_t line, uint32_t hash) {
    const bk_line_bytes bytes = bk_reader_line(reader, (bk_line){line});
    uint32_t at = bytes.start;
    while (at < bytes.end) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){at});
        const uint32_t rest = bytes.end - at;
        const uint32_t size = chunk.size_bytes < rest ? chunk.size_bytes : rest;
        BK_ASSERT(size > 0);
        for (uint32_t inside = 0; inside < size;) {
            const uint32_t point = bk_utf8_point(&chunk.text[inside]);
            const bool is_pair = point > UINT16_MAX;
            const uint32_t first = is_pair ? 0xD800U + ((point - 0x10000U) >> 10U) : point;
            hash = (hash * 31U) + first;
            if (is_pair) hash = (hash * 31U) + 0xDC00U + ((point - 0x10000U) & 0x3FFU);
            inside += bk_utf8_letter_bytes(&chunk.text[inside], size - inside);
        }
        at += size;
    }
    BK_ASSERT(at == bytes.end);
    return hash;
}

// Of the first line that a range hides, and of the last one.
static int32_t range_checksum(const bk_reader *reader, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(end < bk_line_count(reader));
    const uint32_t hash = hash_line(reader, end, hash_line(reader, start + 1U, HASH_START));
    // The same bits with a sign, as in JavaScript, where what is left has it too.
    if (hash > INT32_MAX) return -(int32_t)((0U - hash) % CHECKSUMS);
    return (int32_t)(hash % CHECKSUMS);
}

uint32_t bk_folds_save(const bk_folds *folds, bk_fold_saved *saved, uint32_t max) {
    const uint32_t wants = BK_FOLD_IS_COLLAPSED | BK_FOLD_IS_MADE | BK_FOLD_IS_RECOVERED;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(saved != NULL || max == 0);
    const bk_reader reader = bk_document_reader(folds->document);
    uint32_t count = 0;
    for (uint32_t index = 0; index < folds->shown.count; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(&folds->shown, index);
        const bool is_kept = (folds->shown.flags[index] & wants) != 0;
        if (!is_kept || fold.start_line >= fold.end_line) continue;
        if (count < max) {
            saved[count] = (bk_fold_saved){.start_line = fold.start_line,
                .end_line = fold.end_line,
                .checksum = range_checksum(&reader, fold.start_line, fold.end_line),
                .source = (uint32_t)fold.source,
                .is_collapsed = fold.is_collapsed ? 1U : 0U};
        }
        count += 1;
    }
    BK_ASSERT(count <= folds->shown.count);
    return count;
}

bk_result bk_folds_restore(
    bk_folds *folds, const bk_fold_saved *saved, uint32_t count, bool has_folded_imports) {
    bk_fold_list *kept = &folds->kept;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(saved != NULL || count == 0);
    for (uint32_t at = 1; at < count; at += 1) {
        if (saved[at].start_line < saved[at - 1U].start_line) return BK_INVALID;
    }
    if (!folds->options.is_enabled) return BK_NOTHING_TO_DO;
    folds->has_folded_imports = has_folded_imports;
    if (count == 0) return BK_NOTHING_TO_DO;
    const bk_reader reader = bk_document_reader(folds->document);
    const uint32_t lines = bk_line_count(&reader);
    uint32_t left_out = 0;
    kept->count = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_fold_saved *one = &saved[at];
        if (one->start_line >= one->end_line || one->end_line >= lines) continue;
        const bool is_same = one->checksum == 0 ||
                             one->checksum ==
                                 range_checksum(&reader, one->start_line, one->end_line);
        if (!is_same) continue;
        if (kept->count == kept->count_max) {
            left_out += 1;
            continue;
        }
        const bk_fold_range fold = {.start_line = one->start_line,
            .end_line = one->end_line,
            .source = (bk_fold_source)one->source,
            .is_collapsed = one->is_collapsed != 0};
        bk_fold_list_add(kept, &fold);
    }
    const bk_result result = kept_merge(folds);
    return left_out > 0 ? BK_LIMIT_REACHED : result;
}
