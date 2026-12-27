// The part of `blinky.h` about folds, over `src/language/folds.h`. The view of the editor hides
// what they fold, with `src/view/folding.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "language/fold_commands.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/folding.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FOLDS_LIMIT_MAX 65000U // `foldingMaximumRegions`.
#define FOLDS_KEPT_USUAL 500U
#define FOLDS_FLAGS_ALL 15U
#define FOLDS_DO_LAST BLK_FOLDS_DO_GO_NEXT

_Static_assert(FOLDS_FLAGS_ALL == (2U * BLK_FOLDS_OPENS_AFTER_END) - 1U, "all of them");
_Static_assert(BLK_FOLD_RECOVERED == (uint32_t)BK_FOLD_RECOVERED, "the same number");
_Static_assert(BLK_FOLDS_ALL_LEVELS == BK_FOLD_LEVELS_ALL, "the same number");
_Static_assert(BLK_FOLDS_NEEDS_RANGES == (uint32_t)BK_FOLDS_NEED_RANGES, "the same number");
_Static_assert(BLK_FOLDS_PRESS_AFTER == (uint32_t)BK_FOLD_CLICK_AFTER, "the same number");
_Static_assert(BLK_FOLD_OWN == BK_FOLD_OWN, "the same number");
_Static_assert(BLK_FOLD_REGION == BK_FOLD_REGION, "the same number");

// One block of the allocator of the app: this, then its parts.
typedef struct api_folds {
    bk_folds folds;
    bk_folding folding; // Of the view of the editor, if it has one.
    blk_allocator allocator;
    uint64_t memory_bytes;
    blk_editor *owner;
    bk_editor *editor;           // The same one.
    blk_selection *selections;   // One for each cursor, and so are the next ones.
    bk_fold_selection *selected; // In the order of the text.
    uint32_t *lines;
    uint32_t cursors_max;
} api_folds;

typedef struct folds_limits {
    bk_folds_limits folds;
    uint32_t cursors_max;
} folds_limits;

static api_folds *folds_of(blk_folds *folds) {
    BK_ASSERT(folds != NULL);
    api_folds *same = (api_folds *)folds;
    BK_ASSERT(same->memory_bytes > sizeof(*same));
    BK_ASSERT(same->folds.document != NULL);
    return same;
}

static const api_folds *folds_of_const(const blk_folds *folds) {
    BK_ASSERT(folds != NULL);
    const api_folds *same = (const api_folds *)folds;
    BK_ASSERT(same->memory_bytes > sizeof(*same));
    return same;
}

const bk_fold_list *bk_api_folds_shown(const blk_folds *folds) {
    const api_folds *self = folds_of_const(folds);
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->folds.document != NULL);
    return &self->folds.shown;
}

static bk_folds_options folds_options_inside(uint32_t flags, uint32_t limit) {
    BK_ASSERT((flags & ~FOLDS_FLAGS_ALL) == 0);
    BK_ASSERT(limit > 0);
    return (bk_folds_options){.is_enabled = (flags & BLK_FOLDS_OFF) == 0,
        .uses_given = (flags & BLK_FOLDS_HAS_RANGES) != 0,
        .folds_imports = (flags & BLK_FOLDS_FOLDS_IMPORTS) != 0,
        .opens_after_end = (flags & BLK_FOLDS_OPENS_AFTER_END) != 0,
        .limit = limit};
}

// What is selected ---------------------------------------------------------------------------

static bk_fold_selection folds_selection(const bk_reader *reader, blk_selection selection) {
    const bool is_forward = selection.anchor <= selection.cursor;
    const uint64_t first = is_forward ? selection.anchor : selection.cursor;
    const uint64_t last = is_forward ? selection.cursor : selection.anchor;
    BK_ASSERT(last <= UINT32_MAX);
    const bk_tree_sums start = bk_reader_place(reader, (bk_byte){(uint32_t)first});
    const bk_tree_sums end = bk_reader_place(reader, (bk_byte){(uint32_t)last});
    const uint32_t line = end.of[BK_SUM_BREAKS];
    BK_ASSERT(start.of[BK_SUM_BREAKS] <= line);
    return (bk_fold_selection){.first_line = start.of[BK_SUM_BREAKS],
        .last_line = line,
        .ends_at_start = bk_reader_line(reader, (bk_line){line}).start == (uint32_t)last,
        .is_empty = first == last};
}

static bool folds_is_after(const void *context, uint32_t a, uint32_t b) {
    const api_folds *self = context;
    BK_ASSERT(a < self->cursors_max);
    BK_ASSERT(b < self->cursors_max);
    return self->selected[a].first_line > self->selected[b].first_line;
}

static void folds_swap(void *context, uint32_t a, uint32_t b) {
    const api_folds *self = context;
    BK_ASSERT(a < self->cursors_max);
    BK_ASSERT(b < self->cursors_max);
    const bk_fold_selection one = self->selected[a];
    self->selected[a] = self->selected[b];
    self->selected[b] = one;
}

// Reads the selections of the editor, by the line where they start. Gives how many. Of those that
// start in one line, only one may reach another line, so their order says nothing.
static uint32_t folds_selections(api_folds *self) {
    const uint32_t count = blk_editor_selections(self->owner, self->selections, self->cursors_max);
    const bk_reader reader = bk_document_reader(self->folds.document);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= self->cursors_max);
    bool is_sorted = true;
    for (uint32_t index = 0; index < count; index += 1) {
        self->selected[index] = folds_selection(&reader, self->selections[index]);
        is_sorted = is_sorted && (index == 0 || !folds_is_after(self, index - 1U, index));
    }
    // The app gives them in any order, and the main one goes first.
    const bk_sort_by by = {.is_after = folds_is_after, .swap = folds_swap, .context = self};
    if (!is_sorted) bk_sort(&by, count);
    for (uint32_t index = 0; index < count; index += 1) {
        self->lines[index] = self->selected[index].first_line;
    }
    return count;
}

// The view -----------------------------------------------------------------------------------

// Hides in the view what is folded now, and takes the selections out of it.
static void folds_show(api_folds *self, bool moves_cursors) {
    BK_ASSERT(!self->editor->is_in_sequence);
    if (self->folding.document == NULL || !bk_folding_apply(&self->folding)) return;
    if (!moves_cursors || self->folding.count == 0) return;
    const uint32_t count = blk_editor_selections(self->owner, self->selections, self->cursors_max);
    BK_ASSERT(count <= self->cursors_max);
    bool has_moved = false;
    for (uint32_t index = 0; index < count; index += 1) {
        blk_selection *one = &self->selections[index];
        const bk_byte anchor = bk_folding_place(&self->folding, (bk_byte){(uint32_t)one->anchor});
        const bk_byte cursor = bk_folding_place(&self->folding, (bk_byte){(uint32_t)one->cursor});
        if (anchor.at != one->anchor || cursor.at != one->cursor) has_moved = true;
        *one = (blk_selection){.anchor = anchor.at, .cursor = cursor.at};
    }
    if (!has_moved) return;
    const blk_result result = blk_editor_select(self->owner, self->selections, count, NULL);
    BK_ASSERT(result == BLK_OK);
}

bk_result bk_api_folds_view_set(blk_folds *folds, blk_view *view) {
    api_folds *self = folds_of(folds);
    if (self->folding.document != NULL) bk_folding_detach(&self->folding);
    BK_ASSERT(self->folding.document == NULL);
    if (view == NULL) return BK_OK;
    const bk_result result = bk_folding_attach(
        &self->folding, bk_api_view_projection(view), &self->folds);
    if (result != BK_OK) return result;
    (void)bk_folding_apply(&self->folding);
    BK_ASSERT(self->folding.document == self->folds.document);
    return BK_OK;
}

// The object ---------------------------------------------------------------------------------

static blk_result folds_options_check(const blk_folds_options *options) {
    BK_ASSERT(options != NULL);
    if (options->reserved != 0) return BLK_UNSUPPORTED;
    if (options->editor == NULL) return BLK_INVALID;
    if ((options->flags & ~FOLDS_FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    if (options->limit > FOLDS_LIMIT_MAX || options->limit_max > FOLDS_LIMIT_MAX)
        return BLK_INVALID;
    const uint32_t limit = options->limit > 0 ? options->limit : BK_FOLDS_LIMIT;
    if (options->limit_max > 0 && options->limit_max < limit) return BLK_INVALID;
    BK_ASSERT(limit <= FOLDS_LIMIT_MAX);
    return options->kept_max <= BK_FOLDS_MAX ? BLK_OK : BLK_INVALID;
}

static folds_limits folds_limits_of(const blk_folds_options *options) {
    const uint32_t limit = options->limit > 0 ? options->limit : BK_FOLDS_LIMIT;
    const uint32_t kept = options->kept_max > 0 ? options->kept_max : FOLDS_KEPT_USUAL;
    BK_ASSERT(limit <= FOLDS_LIMIT_MAX);
    BK_ASSERT(kept <= BK_FOLDS_MAX);
    return (folds_limits){
        .folds = {.limit_max = options->limit_max > 0 ? options->limit_max : limit,
            .kept_max = kept},
        .cursors_max = bk_api_editor(options->editor)->cursors.count_max};
}

// The same layout when it measures and when it makes.
static api_folds *folds_layout(bk_arena *arena, const folds_limits *limits) {
    const uint64_t cursors = limits->cursors_max;
    BK_ASSERT(cursors > 0);
    api_folds *self = bk_arena_take(arena, sizeof(api_folds), alignof(api_folds));
    blk_selection *selections = bk_arena_take(
        arena, sizeof(blk_selection) * cursors, alignof(blk_selection));
    bk_fold_selection *selected = bk_arena_take(
        arena, sizeof(bk_fold_selection) * cursors, alignof(bk_fold_selection));
    uint32_t *lines = bk_arena_take(arena, sizeof(uint32_t) * cursors, alignof(uint32_t));
    const bk_folds folds = bk_folds_create(arena, &limits->folds);
    const bk_folding folding = bk_folding_create(
        arena, limits->folds.limit_max + limits->folds.kept_max);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    if (self == NULL) return NULL;
    self->folds = folds;
    self->folding = folding;
    self->selections = selections;
    self->selected = selected;
    self->lines = lines;
    self->cursors_max = limits->cursors_max;
    return self;
}

static bk_result folds_attach_all(api_folds *self, const blk_folds_options *options) {
    const uint32_t limit = options->limit > 0 ? options->limit : BK_FOLDS_LIMIT;
    const bk_folds_options inside = folds_options_inside(options->flags, limit);
    BK_ASSERT(self->folds.document == NULL);
    bk_result result = bk_folds_attach(
        &self->folds, bk_api_editor_indents(options->editor), &inside);
    if (result != BK_OK) return result;
    blk_view *view = bk_api_editor_view(options->editor);
    if (view == NULL) return BK_OK;
    result = bk_api_folds_view_set((blk_folds *)self, view);
    if (result != BK_OK) bk_folds_detach(&self->folds);
    BK_ASSERT((result == BK_OK) == (self->folds.document != NULL));
    return result;
}

blk_result blk_folds_create(const blk_folds_options *options, blk_folds **folds) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(folds != NULL);
    blk_folds_options own;
    blk_result known = bk_app_folds_options_read(&own, options);
    if (known == BLK_OK) known = folds_options_check(&own);
    if (known != BLK_OK) return known;
    if (bk_api_editor_indents(own.editor) == NULL) return BLK_INVALID;
    if (bk_api_editor_folds(own.editor) != NULL) return BLK_BUSY;
    const folds_limits limits = folds_limits_of(&own);
    if (limits.folds.limit_max > BK_FOLDS_MAX - limits.folds.kept_max) return BLK_INVALID;
    bk_arena arena = bk_arena_measure();
    (void)folds_layout(&arena, &limits);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_folds *self = folds_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = own.allocator;
    self->memory_bytes = arena.size_bytes;
    self->owner = own.editor;
    self->editor = bk_api_editor(own.editor);
    const bk_result result = folds_attach_all(self, &own);
    if (result != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    *folds = (blk_folds *)self;
    bk_api_editor_folds_set(own.editor, *folds);
    return BLK_OK;
}

void blk_folds_destroy(blk_folds *folds) {
    api_folds *self = folds_of(folds);
    BK_ASSERT(bk_api_editor_folds(self->owner) == folds);
    bk_api_editor_folds_set(self->owner, NULL);
    if (self->folding.document != NULL) bk_folding_detach(&self->folding);
    bk_folds_detach(&self->folds);
    BK_ASSERT(self->folds.document == NULL);
    bk_app_memory_release(&self->allocator, self, self->memory_bytes);
}

blk_result blk_folds_settings_set(blk_folds *folds, uint32_t flags, uint32_t limit) {
    api_folds *self = folds_of(folds);
    const uint32_t asked = limit > 0 ? limit : BK_FOLDS_LIMIT;
    if ((flags & ~FOLDS_FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    if (asked > self->folds.limit_max) return BLK_INVALID;
    if (self->editor->is_in_sequence) return BLK_BUSY;
    const bk_folds_options inside = folds_options_inside(flags, asked);
    bk_folds_options_set(&self->folds, &inside);
    folds_show(self, true);
    BK_ASSERT(self->folds.options.limit == asked);
    return BLK_OK;
}

uint32_t blk_folds_settings_get(const blk_folds *folds, uint32_t *limit) {
    const bk_folds_options *options = &folds_of_const(folds)->folds.options;
    BK_ASSERT(options->limit > 0);
    if (limit != NULL) *limit = options->limit;
    const uint32_t flags = (options->is_enabled ? 0U : BLK_FOLDS_OFF) |
                           (options->uses_given ? BLK_FOLDS_HAS_RANGES : 0U) |
                           (options->folds_imports ? BLK_FOLDS_FOLDS_IMPORTS : 0U) |
                           (options->opens_after_end ? BLK_FOLDS_OPENS_AFTER_END : 0U);
    BK_ASSERT((flags & ~FOLDS_FLAGS_ALL) == 0);
    return flags;
}

// The ranges ---------------------------------------------------------------------------------

blk_result blk_folds_step(blk_folds *folds, uint32_t *state) {
    api_folds *self = folds_of(folds);
    BK_ASSERT(state != NULL);
    *state = BLK_FOLDS_MORE;
    if (self->editor->is_in_sequence) return BLK_BUSY;
    // An app calls this in each frame, and there may be thousands of cursors.
    const uint32_t count = bk_folds_joins_next(&self->folds) ? folds_selections(self) : 0;
    const bk_fold_lines lines = {.of = self->lines, .count = count};
    const bk_folds_state now = bk_folds_step(&self->folds, &lines);
    *state = (uint32_t)now;
    folds_show(self, true);
    BK_ASSERT(*state <= BLK_FOLDS_NEEDS_RANGES);
    return BLK_OK;
}

blk_result blk_folds_give(
    blk_folds *folds, uint64_t document_version, blk_fold_given *ranges, uint32_t count) {
    api_folds *self = folds_of(folds);
    if (!self->folds.options.uses_given || (ranges == NULL && count > 0)) return BLK_INVALID;
    for (uint32_t index = 0; index < count; index += 1) {
        if (ranges[index].kind > UINT8_MAX) return BLK_INVALID;
    }
    if (document_version != self->folds.document->version) return BLK_NOTHING_TO_DO;
    const bk_result result = bk_folds_give(&self->folds, document_version, ranges, count);
    BK_ASSERT(result == BK_OK || result == BK_NOTHING_TO_DO);
    return bk_api_result(result);
}

void blk_folds_forget_given(blk_folds *folds) {
    api_folds *self = folds_of(folds);
    BK_ASSERT(self->folds.indents != NULL);
    bk_folds_forget_given(&self->folds);
    BK_ASSERT(self->folds.document != NULL);
}

// Commands -----------------------------------------------------------------------------------

// Whether the ranges are the ones of the text. As the steps say it, without doing anything.
static bool folds_are_ready(const api_folds *self) {
    const bk_folds *folds = &self->folds;
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(folds->indents != NULL);
    return !self->editor->is_in_sequence && bk_folds_is_ready(folds);
}

static bool folds_line_is_good(const api_folds *self, uint32_t line) {
    BK_ASSERT(self->folds.document != NULL);
    BK_ASSERT(self->folds.indents != NULL);
    const bk_reader reader = bk_document_reader(self->folds.document);
    return line <= bk_reader_end(&reader).of[BK_SUM_BREAKS];
}

static blk_result folds_command_check(const api_folds *self, const blk_folds_command *command) {
    BK_ASSERT(command != NULL);
    if (command->kind > FOLDS_DO_LAST) return BLK_UNSUPPORTED;
    if (command->lines == NULL) return command->lines_count == 0 ? BLK_OK : BLK_INVALID;
    for (uint32_t index = 1; index < command->lines_count; index += 1) {
        if (command->lines[index - 1U] > command->lines[index]) return BLK_INVALID;
    }
    BK_ASSERT(command->kind <= FOLDS_DO_LAST);
    // They are in order, so the others are in the text too.
    const uint32_t count = command->lines_count;
    return (count == 0 || folds_line_is_good(self, command->lines[count - 1U])) ? BLK_OK
                                                                                : BLK_INVALID;
}

static void folds_cursor_go(api_folds *self, uint32_t line) {
    const bk_reader reader = bk_document_reader(self->folds.document);
    BK_ASSERT(line <= bk_reader_end(&reader).of[BK_SUM_BREAKS]);
    const uint32_t start = bk_reader_line(&reader, (bk_line){line}).start;
    const blk_selection there = {.anchor = start, .cursor = start};
    const blk_result result = blk_editor_select(self->owner, &there, 1, NULL);
    BK_ASSERT(result == BLK_OK);
}

static blk_result folds_go(api_folds *self, uint32_t kind) {
    const uint32_t count = blk_editor_selections(self->owner, self->selections, 1);
    BK_ASSERT(count > 0);
    const bk_reader reader = bk_document_reader(self->folds.document);
    const uint32_t from = folds_selection(&reader, self->selections[0]).first_line;
    uint32_t line = BK_FOLD_NONE;
    if (kind == BLK_FOLDS_DO_GO_PARENT) line = bk_folds_parent_line(&self->folds, from);
    if (kind == BLK_FOLDS_DO_GO_PREVIOUS) line = bk_folds_previous_line(&self->folds, from);
    if (kind == BLK_FOLDS_DO_GO_NEXT) line = bk_folds_next_line(&self->folds, from);
    if (line == BK_FOLD_NONE) return BLK_NOTHING_TO_DO;
    BK_ASSERT(line <= bk_reader_end(&reader).of[BK_SUM_BREAKS]);
    folds_cursor_go(self, line);
    // Monaco opens it a moment later, because the cursor moved.
    const bk_fold_lines there = {.of = &line, .count = 1};
    (void)bk_folds_reveal(&self->folds, &there);
    return BLK_OK;
}

static blk_result folds_make(api_folds *self) {
    const uint32_t count = folds_selections(self);
    BK_ASSERT(count > 0);
    uint32_t line = BK_FOLD_NONE;
    const uint64_t version = self->folds.version;
    const bk_result result = bk_folds_make(&self->folds, self->selected, count, &line);
    if (line != BK_FOLD_NONE) folds_cursor_go(self, line);
    if (result != BK_OK) return bk_api_result(result);
    BK_ASSERT(self->folds.version >= version);
    return self->folds.version == version ? BLK_NOTHING_TO_DO : BLK_OK;
}

// The ones that fold and open. True if something changed.
static bool folds_command(
    bk_folds *folds, uint32_t kind, uint32_t levels_asked, const bk_fold_lines *lines) {
    const uint32_t levels = levels_asked > 0 ? levels_asked : 1U;
    const bk_fold_lines none = {.of = NULL, .count = 0};
    BK_ASSERT(lines->of != NULL);
    BK_ASSERT(kind <= BLK_FOLDS_DO_TOGGLE_IMPORTS);
    switch (kind) {
    case BLK_FOLDS_DO_FOLD:
        if (levels_asked == 0) return bk_folds_fold(folds, lines);
        return bk_folds_set_down(folds, true, levels, lines);
    case BLK_FOLDS_DO_UNFOLD:
        return bk_folds_set_down(folds, false, levels, lines);
    case BLK_FOLDS_DO_FOLD_UP:
        return bk_folds_set_up(folds, true, levels, lines);
    case BLK_FOLDS_DO_UNFOLD_UP:
        return bk_folds_set_up(folds, false, levels, lines);
    case BLK_FOLDS_DO_TOGGLE:
        return bk_folds_toggle(folds, levels, lines);
    case BLK_FOLDS_DO_FOLD_LEVEL:
        return bk_folds_fold_level(folds, levels, lines);
    case BLK_FOLDS_DO_FOLD_ALL:
        return bk_folds_set_down(folds, true, BK_FOLD_LEVELS_ALL, &none);
    case BLK_FOLDS_DO_UNFOLD_ALL:
        return bk_folds_set_down(folds, false, BK_FOLD_LEVELS_ALL, &none);
    case BLK_FOLDS_DO_FOLD_REST:
        return bk_folds_set_rest(folds, true, lines);
    case BLK_FOLDS_DO_UNFOLD_REST:
        return bk_folds_set_rest(folds, false, lines);
    case BLK_FOLDS_DO_FOLD_COMMENTS:
        return bk_folds_fold_comments(folds);
    case BLK_FOLDS_DO_FOLD_REGIONS:
        return bk_folds_set_regions(folds, true);
    case BLK_FOLDS_DO_UNFOLD_REGIONS:
        return bk_folds_set_regions(folds, false);
    default:
        return bk_folds_toggle_imports(folds);
    }
}

blk_result blk_folds_do(blk_folds *folds, const blk_folds_command *command) {
    api_folds *self = folds_of(folds);
    BK_ASSERT(command != NULL);
    blk_folds_command own;
    blk_result known = bk_app_folds_command_read(&own, command);
    if (known != BLK_OK) return known;
    known = folds_command_check(self, &own);
    if (known != BLK_OK) return known;
    if (!folds_are_ready(self)) return BLK_BUSY;
    const uint32_t kind = own.kind;
    blk_result result = BLK_OK;
    if (kind >= BLK_FOLDS_DO_GO_PARENT) {
        result = folds_go(self, kind);
    } else if (kind == BLK_FOLDS_DO_MAKE) {
        result = folds_make(self);
    } else if (kind == BLK_FOLDS_DO_REMOVE_MADE) {
        const uint64_t version = self->folds.version;
        const uint32_t count = folds_selections(self);
        bk_folds_remove_made(&self->folds, self->selected, count);
        if (self->folds.version == version) result = BLK_NOTHING_TO_DO;
    } else {
        bk_fold_lines lines = {.of = own.lines, .count = own.lines_count};
        if (lines.count == 0) {
            lines = (bk_fold_lines){.of = self->lines, .count = folds_selections(self)};
        }
        const bool has_changed = folds_command(&self->folds, kind, own.levels, &lines);
        if (!has_changed) result = BLK_NOTHING_TO_DO;
    }
    folds_show(self, true);
    if (self->folding.document != NULL) bk_api_view_reveal_main(bk_api_editor_view(self->owner));
    BK_ASSERT(!self->editor->is_in_sequence);
    return result;
}

blk_result blk_folds_press_do(blk_folds *folds, const blk_folds_press *press) {
    api_folds *self = folds_of(folds);
    BK_ASSERT(press != NULL);
    blk_folds_press own;
    const blk_result known = bk_app_folds_press_read(&own, press);
    if (known != BLK_OK) return known;
    if (own.where > BLK_FOLDS_PRESS_AFTER) return BLK_UNSUPPORTED;
    if (!folds_line_is_good(self, own.line)) return BLK_INVALID;
    if (!folds_are_ready(self)) return BLK_BUSY;
    const bk_fold_press inside = {.line = own.line,
        .where = (bk_fold_click)own.where,
        .is_around = own.is_around != 0,
        .is_recursive = own.is_recursive != 0};
    const bool has_changed = bk_folds_press(&self->folds, &inside);
    folds_show(self, true);
    BK_ASSERT(self->folds.document != NULL);
    return has_changed ? BLK_OK : BLK_NOTHING_TO_DO;
}

blk_result blk_folds_reveal(blk_folds *folds) {
    api_folds *self = folds_of(folds);
    if (!folds_are_ready(self)) return BLK_BUSY;
    const uint32_t count = folds_selections(self);
    BK_ASSERT(count > 0);
    const bk_fold_lines lines = {.of = self->lines, .count = count};
    if (!bk_folds_reveal(&self->folds, &lines)) return BLK_NOTHING_TO_DO;
    folds_show(self, true);
    if (self->folding.document != NULL) bk_api_view_reveal_main(bk_api_editor_view(self->owner));
    return BLK_OK;
}

// What there is ------------------------------------------------------------------------------

blk_result blk_folds_info_get(const blk_folds *folds, blk_folds_info *info) {
    const api_folds *self = folds_of_const(folds);
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_folds_info_fits(info);
    if (known != BLK_OK) return known;
    const blk_folds_info own = {.count = self->folds.shown.count,
        .found = self->folds.found_count,
        .left_out = self->folds.left_out,
        .hidden_left_out = self->folding.left_out,
        .is_stale = bk_folds_is_ready(&self->folds) ? 0U : 1U,
        .has_folded_imports = self->folds.has_folded_imports ? 1U : 0U,
        .version = self->folds.version};
    bk_app_folds_info_write(info, &own);
    BK_ASSERT(own.count <= self->folds.shown.count_max);
    return BLK_OK;
}

static blk_fold fold_of_range(const bk_fold_range *range) {
    BK_ASSERT(range->start_line <= range->end_line);
    BK_ASSERT((uint32_t)range->source <= BLK_FOLD_RECOVERED);
    return (blk_fold){.start_line = range->start_line,
        .end_line = range->end_line,
        .kind = range->kind,
        .source = (uint32_t)range->source,
        .is_collapsed = range->is_collapsed ? 1U : 0U};
}

blk_result blk_folds_get(const blk_folds *folds, uint32_t at, blk_fold *fold) {
    const api_folds *self = folds_of_const(folds);
    BK_ASSERT(fold != NULL);
    if (at >= self->folds.shown.count) return BLK_INVALID;
    const bk_fold_range range = bk_fold_list_at(&self->folds.shown, at);
    // An edit may have left it with one line, until the steps look for them again.
    BK_ASSERT(range.start_line < range.end_line || self->folds.is_stale);
    *fold = fold_of_range(&range);
    return BLK_OK;
}

blk_result blk_folds_at_line(const blk_folds *folds, uint32_t line, blk_fold *fold) {
    const api_folds *self = folds_of_const(folds);
    BK_ASSERT(fold != NULL);
    const bk_fold_list *shown = &self->folds.shown;
    // There is more than one only if an edit joined their lines, or left them out of order.
    for (uint32_t at = blk_folds_from(folds, line); at < shown->count; at += 1) {
        const bk_fold_range range = bk_fold_list_at(shown, at);
        if (range.start_line > line && self->folds.is_sorted) break;
        if (range.start_line != line || range.end_line == line) continue;
        *fold = fold_of_range(&range);
        BK_ASSERT(fold->end_line > line);
        return BLK_OK;
    }
    return BLK_NOTHING_TO_DO;
}

uint32_t blk_folds_from(const blk_folds *folds, uint32_t line) {
    const api_folds *self = folds_of_const(folds);
    // An edit may have changed their order, until the steps look for them again.
    const bool is_sorted = self->folds.is_sorted;
    const uint32_t from = is_sorted ? bk_fold_list_from(&self->folds.shown, line) : 0;
    BK_ASSERT(from <= self->folds.shown.count);
    BK_ASSERT(self->folds.shown.count <= self->folds.shown.count_max);
    return from;
}

uint32_t blk_folds_save(const blk_folds *folds, blk_fold_saved *saved, uint32_t saved_max) {
    const api_folds *self = folds_of_const(folds);
    BK_ASSERT(saved != NULL || saved_max == 0);
    BK_ASSERT(self->folds.document != NULL);
    return bk_folds_save(&self->folds, saved, saved_max);
}

blk_result blk_folds_restore(
    blk_folds *folds, const blk_fold_saved *saved, uint32_t count, uint32_t has_folded_imports) {
    api_folds *self = folds_of(folds);
    BK_ASSERT(saved != NULL || count == 0);
    for (uint32_t index = 0; index < count; index += 1) {
        if (saved[index].source > BLK_FOLD_RECOVERED) return BLK_UNSUPPORTED;
    }
    if (self->editor->is_in_sequence) return BLK_BUSY;
    const bk_result result = bk_folds_restore(&self->folds, saved, count, has_folded_imports != 0);
    folds_show(self, false);
    BK_ASSERT(result != BK_BUSY);
    return bk_api_result(result);
}
