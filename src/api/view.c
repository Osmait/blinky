// The part of `blinky.h` about views: what an editor shows. Here is the object, its settings, the
// widths of the letters and what is on the screen. `view_items.c` has what the app adds to it, and
// `view_frame.c` what it paints.
#include "api/view.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/divide.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/users.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "edit/spots.h"
#include "language/bracket_find.h"
#include "language/bracket_guides.h"
#include "language/given_tokens.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/cursor_rows.h"
#include "view/decorations.h"
#include "view/frame.h"
#include "view/heights.h"
#include "view/layers.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_guides.h"
#include "view/row_order.h"
#include "view/row_pieces.h"
#include "view/scroll.h"
#include "view/showing.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/widths.h"
#include "view/wrap_column.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SPANS_USUAL 73728U // Enough for the longest text, with the usual zones.
#define ZONES_USUAL 1024U
#define TALL_USUAL 1024U
#define HINTS_USUAL 16384U
#define HINT_BYTES_USUAL 1048576U // 1 MiB.
#define LETTERS_USUAL 16384U
#define ROWS_USUAL 512U
#define TEXT_USUAL 524288U // 512 KiB.
#define ROW_BYTES_USUAL 10000U
#define PIECES_USUAL 32768U
#define TOKENS_USUAL ROW_BYTES_USUAL // One for each byte: a row is never cut.
#define DECORATIONS_USUAL 16384U
#define SELECTIONS_SEEN_USUAL 10000U
#define COLOUR_LINES_USUAL 1000U
#define GUIDES_USUAL 4096U
// No limit of the app may be higher, so that no size overflows.
#define VIEW_LIMIT_MAX (1U << 24U)
#define UNITS_MAX 1024U
// A tab of 100 of these, twice, is still a width.
#define LETTER_UNITS_MAX (1U << 23U)
#define VIEW_FLAGS_ALL 2047U

_Static_assert(VIEW_FLAGS_ALL == 2U * BLK_VIEW_KEEPS_BREAKS - 1U, "every flag of a view");
_Static_assert(BLK_FOLLOWERS_MAX == BK_FOLLOWERS_MAX, "the same number");
_Static_assert(BLK_WRAP_INHERIT == (uint32_t)BK_WRAP_INHERIT, "the same number");
_Static_assert(BLK_WRAP_INDENT_DEEP == (uint32_t)BK_WRAPPING_INDENT_DEEP, "the same number");
_Static_assert(BLK_WHITESPACE_ALL == (uint32_t)BK_BLANKS_ALL, "the same number");
_Static_assert(BLK_FONT_BOLD_ITALIC == (uint32_t)BK_FONT_BOLD_ITALIC, "the same number");
_Static_assert(
    BLK_REVEAL_NEAR_TOP_OUTSIDE == (uint32_t)BK_SCROLL_NEAR_TOP_OUTSIDE, "the same number");
_Static_assert(sizeof(((blk_letter_width *)0)->text) == BK_WIDTH_TEXT_BYTES, "the same letter");

api_view *bk_api_view(blk_view *view) {
    BK_ASSERT(view != NULL);
    api_view *same = (api_view *)view;
    BK_ASSERT(same->owner != NULL);
    BK_ASSERT(same->projection.document != NULL);
    return same;
}

bk_users *bk_api_view_users(blk_view *view) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->allocator.release != NULL);
    return &self->users;
}

const api_view *bk_api_view_const(const blk_view *view) {
    BK_ASSERT(view != NULL);
    const api_view *same = (const api_view *)view;
    BK_ASSERT(same->owner != NULL);
    BK_ASSERT(same->projection.document != NULL);
    return same;
}

// Settings ---------------------------------------------------------------------------------------

blk_result blk_view_settings_usual(blk_view_settings *settings) {
    BK_ASSERT(settings != NULL);
    const blk_result known = bk_app_view_settings_fits(settings);
    if (known != BLK_OK) return known;
    const blk_view_settings own = {.flags = BLK_VIEW_PAST_LAST_LINE | BLK_VIEW_SHOWS_CONTROL,
        .units = 1,
        .wrap_override_first = BLK_WRAP_INHERIT,
        .wrap_override_last = BLK_WRAP_INHERIT,
        .wrap_column = 80,
        .wrap_indent = BLK_WRAP_INDENT_SAME,
        .columns_after = 4,
        .reveal_left = 30,
        .reveal_right = 15,
        .whitespace = BLK_WHITESPACE_SELECTED,
        .colour_lines = COLOUR_LINES_USUAL};
    BK_ASSERT(own.row_height == 0); // Only the app knows it.
    bk_app_view_settings_write(settings, &own);
    return BLK_OK;
}

static bool letters_are_good(const blk_view_settings *settings) {
    BK_ASSERT(settings != NULL);
    if (settings->units == 0 || settings->units > UNITS_MAX) return false;
    if (settings->narrow == 0 || settings->narrow > LETTER_UNITS_MAX) return false;
    if (settings->wide == 0 || settings->wide > LETTER_UNITS_MAX) return false;
    return settings->control > 0 && settings->control <= LETTER_UNITS_MAX;
}

static bool pixels_are_good(const blk_view_settings *settings) {
    BK_ASSERT(settings != NULL);
    const uint32_t pixels[] = {settings->width, settings->height, settings->row_height,
        settings->space_top, settings->space_bottom, settings->bar_width, settings->bar_height,
        settings->rows_around, settings->reveal_left, settings->reveal_right,
        settings->columns_after};
    for (uint32_t at = 0; at < sizeof(pixels) / sizeof(pixels[0]); at += 1) {
        if (pixels[at] > BK_HEIGHT_MAX) return false;
    }
    return settings->row_height > 0;
}

static blk_result view_settings_check(const blk_view_settings *settings, uint32_t row_bytes_max) {
    BK_ASSERT(settings != NULL);
    BK_ASSERT(row_bytes_max > 0);
    if (settings->flags > VIEW_FLAGS_ALL) return BLK_UNSUPPORTED;
    if (settings->row_bytes_max > row_bytes_max) return BLK_INVALID;
    if (settings->wrap > BLK_WRAP_BOUNDED) return BLK_UNSUPPORTED;
    if (settings->wrap_override_first > BLK_WRAP_INHERIT) return BLK_UNSUPPORTED;
    if (settings->wrap_override_last > BLK_WRAP_INHERIT) return BLK_UNSUPPORTED;
    if (settings->wrap_indent > BLK_WRAP_INDENT_DEEP) return BLK_UNSUPPORTED;
    if (settings->whitespace > BLK_WHITESPACE_ALL) return BLK_UNSUPPORTED;
    if (settings->direction > BLK_DIRECTION_BY_TEXT || settings->reserved != 0)
        return BLK_UNSUPPORTED;
    if (!pixels_are_good(settings) || !letters_are_good(settings)) return BLK_INVALID;
    const blk_piece *before = &settings->break_before;
    const blk_piece *after = &settings->break_after;
    const bool keeps = (settings->flags & BLK_VIEW_KEEPS_BREAKS) != 0;
    if (keeps && (before->text != NULL || after->text != NULL)) return BLK_INVALID;
    return (bk_api_text_is_good(before->text, before->text_bytes) &&
               bk_api_text_is_good(after->text, after->text_bytes))
               ? BLK_OK
               : BLK_INVALID;
}

static bool has_flag(const blk_view_settings *settings, uint32_t flag) {
    BK_ASSERT(flag > 0);
    BK_ASSERT(flag <= VIEW_FLAGS_ALL);
    return (settings->flags & flag) != 0;
}

static bk_wrap_found wrap_of(const blk_view_settings *settings) {
    BK_ASSERT(settings->narrow > 0);
    BK_ASSERT(settings->units > 0);
    const bk_wrap_options options = {.wrap = (bk_wrap)settings->wrap,
        .override_first = (bk_wrap)settings->wrap_override_first,
        .override_last = (bk_wrap)settings->wrap_override_last,
        .column = settings->wrap_column,
        .width = settings->width,
        .bar_width = settings->bar_width,
        .narrow = settings->narrow,
        .units = settings->units,
        .has_indicator = has_flag(settings, BLK_VIEW_WRAP_INDICATOR),
        .is_for_long_lines = has_flag(settings, BLK_VIEW_IS_FOR_LONG_LINES)};
    return bk_wrap_find(&options);
}

// `now` has the ones of the view, or NULL while it is made, when nobody asks to keep them.
static bk_result break_letters_set(bk_wrapping_letters *letters, const blk_view_settings *settings,
    const bk_wrapping_letters *now) {
    BK_ASSERT(letters != NULL);
    if (has_flag(settings, BLK_VIEW_KEEPS_BREAKS)) {
        BK_ASSERT(now != NULL);
        *letters = *now;
        return BK_OK;
    }
    const uint8_t *before = settings->break_before.text;
    uint32_t before_bytes = (uint32_t)settings->break_before.text_bytes;
    if (before == NULL) before = bk_wrapping_letters_usual(BK_WRAPPING_BEFORE, &before_bytes);
    const uint8_t *after = settings->break_after.text;
    uint32_t after_bytes = (uint32_t)settings->break_after.text_bytes;
    if (after == NULL) after = bk_wrapping_letters_usual(BK_WRAPPING_AFTER, &after_bytes);
    BK_ASSERT(after != NULL);
    return bk_wrapping_letters_set(letters, before, before_bytes, after, after_bytes);
}

// How its lines wrap. `rules` has the classes of the letters already.
static void rules_fill(api_view *self, const blk_view_settings *settings, bk_line_rules *rules) {
    BK_ASSERT(self->editor->settings.tab_size > 0);
    const bk_wrap_found wrap = wrap_of(settings);
    const bool is_measured = has_flag(settings, BLK_VIEW_MEASURES_LETTERS);
    rules->widths = (bk_wrapping_widths){.narrow = settings->narrow,
        .wide = settings->wide,
        .control = settings->control,
        .tab_size = self->editor->settings.tab_size};
    rules->letter_widths = is_measured ? &self->widths : NULL;
    rules->indent = (bk_wrapping_indent)settings->wrap_indent;
    rules->row_width = (uint64_t)wrap.column * settings->narrow;
    rules->is_keeping_words = has_flag(settings, BLK_VIEW_KEEPS_WORDS);
    rules->is_cutting_escaped = has_flag(settings, BLK_VIEW_CUTS_ESCAPED);
    BK_ASSERT(rules->widths.narrow > 0);
}

static bool letters_are_same(const bk_wrapping_letters *a, const bk_wrapping_letters *b) {
    BK_ASSERT(a->others_count <= BK_WRAPPING_LETTERS_MAX);
    BK_ASSERT(b->others_count <= BK_WRAPPING_LETTERS_MAX);
    if (a->others_count != b->others_count) return false;
    for (uint32_t at = 0; at < sizeof(a->low); at += 1) {
        if (a->low[at] != b->low[at]) return false;
    }
    for (uint32_t at = 0; at < a->others_count; at += 1) {
        if (a->others[at] != b->others[at]) return false;
    }
    return true;
}

static bool rules_are_same(const bk_line_rules *a, const bk_line_rules *b) {
    BK_ASSERT(a->widths.narrow > 0);
    BK_ASSERT(b->widths.narrow > 0);
    if (a->widths.narrow != b->widths.narrow || a->widths.wide != b->widths.wide) return false;
    if (a->widths.control != b->widths.control) return false;
    if (a->widths.tab_size != b->widths.tab_size) return false;
    if (a->letter_widths != b->letter_widths || a->indent != b->indent) return false;
    if (a->row_width != b->row_width) return false;
    if (a->is_keeping_words != b->is_keeping_words) return false;
    if (a->is_cutting_escaped != b->is_cutting_escaped) return false;
    return letters_are_same(&a->letters, &b->letters);
}

// Measuring again is only for other rules: another height of the screen does not need it.
static void rules_take(api_view *self, const bk_line_rules *rules) {
    BK_ASSERT(self->projection.document != NULL);
    if (rules_are_same(&self->projection.rules, rules)) return;
    bk_projection_rules_set(&self->projection, rules);
    bk_scroll_widest_set(&self->scroll, 0);
    self->shown.widest = 0;
    BK_ASSERT(self->scroll.widest == 0);
}

static bk_scroll_options scroll_options_of(const blk_view_settings *settings) {
    BK_ASSERT(settings->units > 0);
    const uint64_t after = (uint64_t)settings->columns_after * settings->narrow;
    const uint64_t pixels = bk_divide(after, settings->units).whole;
    BK_ASSERT(settings->width <= BK_HEIGHT_MAX);
    return (bk_scroll_options){.width = settings->width,
        .height = settings->height,
        .space_top = settings->space_top,
        .space_bottom = settings->space_bottom,
        .bar_width = settings->bar_width,
        .bar_height = settings->bar_height,
        .space_right = pixels < BK_HEIGHT_MAX ? (uint32_t)pixels : BK_HEIGHT_MAX,
        .rows_around = settings->rows_around,
        .is_around_always = has_flag(settings, BLK_VIEW_ROWS_AROUND_ALWAYS),
        .is_past_end = has_flag(settings, BLK_VIEW_PAST_LAST_LINE),
        .is_cut_at_width = wrap_of(settings).is_at_width};
}

static bk_frame_options frame_options_of(const api_view *self, const blk_view_settings *settings) {
    BK_ASSERT(self->row_bytes_max > 0);
    BK_ASSERT(settings->row_bytes_max <= self->row_bytes_max);
    uint32_t without = 0;
    if (has_flag(settings, BLK_VIEW_HIDES_PROBLEMS)) without |= BK_DECORATION_IS_PROBLEM;
    if (has_flag(settings, BLK_VIEW_HIDES_FONTS)) without |= BK_DECORATION_IS_FONT;
    const uint32_t row_bytes = settings->row_bytes_max;
    return (bk_frame_options){.filter = {.owner = settings->owner, .without = without},
        .row_bytes_max = row_bytes > 0 ? row_bytes : self->row_bytes_max,
        .colour_lines = settings->colour_lines,
        .blanks = (bk_blanks)settings->whitespace,
        .is_control_shown = has_flag(settings, BLK_VIEW_SHOWS_CONTROL)};
}

// `pageSize` of the layout of Monaco.
static uint32_t page_of(const blk_view_settings *settings) {
    BK_ASSERT(settings->row_height > 0);
    const uint32_t rows = settings->height / settings->row_height;
    BK_ASSERT(rows <= BK_HEIGHT_MAX);
    return rows > 3 ? rows - 2U : 1U;
}

// What the settings say, once they are good.
static void settings_take(api_view *self, const blk_view_settings *settings) {
    BK_ASSERT(settings->row_height > 0);
    // The flag stays while the letters are of the app, and one that keeps the usual ones has none.
    const bool keeps = has_flag(settings, BLK_VIEW_KEEPS_BREAKS);
    const bool are_given = settings->break_before.text != NULL ||
                           settings->break_after.text != NULL;
    const uint32_t before = keeps ? self->settings.flags : are_given ? BLK_VIEW_KEEPS_BREAKS : 0U;
    self->settings = *settings;
    self->settings.flags &= ~BLK_VIEW_KEEPS_BREAKS;
    self->settings.flags |= before & BLK_VIEW_KEEPS_BREAKS;
    self->settings.break_before = (blk_piece){.text = NULL};
    self->settings.break_after = (blk_piece){.text = NULL};
    self->wrap = wrap_of(settings);
    self->page_size = page_of(settings);
    bk_vertical_row_height_set(&self->projection, settings->row_height);
    bk_api_editor_view_set(self->owner, (blk_view *)self, self->page_size);
    BK_ASSERT(self->page_size > 0);
}

blk_result blk_view_settings_set(blk_view *view, const blk_view_settings *settings) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(settings != NULL);
    blk_view_settings own;
    blk_result known = bk_app_view_settings_read(&own, settings);
    if (known != BLK_OK) return known;
    known = view_settings_check(&own, self->row_bytes_max);
    if (known != BLK_OK) return known;
    if (own.direction != BLK_DIRECTION_FROM_LEFT && self->order.bytes_max == 0) return BLK_INVALID;
    BK_ASSERT(own.row_height > 0);
    bk_line_rules rules;
    const bk_result result = break_letters_set(
        &rules.letters, &own, &self->projection.rules.letters);
    if (result != BK_OK) return bk_api_result(result);
    rules_fill(self, &own, &rules);
    rules_take(self, &rules);
    settings_take(self, &own);
    const bk_scroll_options seen = scroll_options_of(&own);
    bk_scroll_options_set(&self->scroll, &seen);
    const bk_frame_options painted = frame_options_of(self, &own);
    bk_frames_options_set(&self->frames, &painted);
    (void)bk_api_view_order(self);
    BK_ASSERT(self->projection.row_height == own.row_height);
    return BLK_OK;
}

blk_result blk_view_settings_get(const blk_view *view, blk_view_settings *settings) {
    const api_view *self = bk_api_view_const(view);
    BK_ASSERT(settings != NULL);
    const blk_result known = bk_app_view_settings_fits(settings);
    if (known != BLK_OK) return known;
    BK_ASSERT(view_settings_check(&self->settings, self->row_bytes_max) == BLK_OK);
    bk_app_view_settings_write(settings, &self->settings);
    return BLK_OK;
}

void bk_api_view_refresh(blk_view *view) {
    api_view *self = bk_api_view(view);
    bk_line_rules rules = self->projection.rules;
    rules.widths.tab_size = self->editor->settings.tab_size;
    BK_ASSERT(rules.widths.tab_size > 0);
    rules_take(self, &rules);
    BK_ASSERT(self->projection.rules.widths.tab_size == rules.widths.tab_size);
}

// The object -------------------------------------------------------------------------------------

typedef struct view_limits {
    bk_projection_limits projection;
    bk_frame_limits frames;
    uint32_t letters_max;
    uint32_t cursors_max;
    uint32_t row_bytes_max;
    uint32_t guides_max;
    uint32_t bidi_bytes_max; // Zero is none.
} view_limits;

static uint32_t view_limit_or(uint32_t limit, uint32_t usual) {
    BK_ASSERT(usual > 0);
    BK_ASSERT(usual <= VIEW_LIMIT_MAX);
    return limit == 0 ? usual : limit;
}

static view_limits limits_of(const blk_view_options *options, const bk_editor *editor) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(editor->cursors.count_max > 0);
    const uint32_t pieces = view_limit_or(options->pieces_max, PIECES_USUAL);
    const uint32_t decorations = view_limit_or(options->decorations_max, DECORATIONS_USUAL);
    return (view_limits){
        .projection = {.spans_max = view_limit_or(options->spans_max, SPANS_USUAL),
            .zones_max = view_limit_or(options->zones_max, ZONES_USUAL),
            .tall_max = view_limit_or(options->tall_max, TALL_USUAL),
            .hints_max = view_limit_or(options->hints_max, HINTS_USUAL),
            .hint_text_max = view_limit_or(options->hint_bytes_max, HINT_BYTES_USUAL),
            // ADR 0003 measured these.
            .long_lines = {.parts_max = 4096,
                .part_bytes = 4096,
                .line_bytes = 8192,
                .exact_bytes = 65536,
                .step_rows = 128}},
        .frames = {.pieces = {.items_max = pieces, .looks_max = pieces, .marks_max = pieces},
            .rows_max = view_limit_or(options->rows_max, ROWS_USUAL),
            .text_max = view_limit_or(options->text_bytes_max, TEXT_USUAL),
            .decorations_max = decorations,
            .zones_max = view_limit_or(options->zones_max, ZONES_USUAL),
            .selections_max = view_limit_or(options->selections_max, SELECTIONS_SEEN_USUAL),
            .tokens_max = view_limit_or(options->tokens_max, TOKENS_USUAL)},
        .letters_max = view_limit_or(options->letters_max, LETTERS_USUAL),
        .cursors_max = editor->cursors.count_max,
        .row_bytes_max = view_limit_or(options->row_bytes_max, ROW_BYTES_USUAL),
        .guides_max = view_limit_or(options->guides_max, GUIDES_USUAL),
        .bidi_bytes_max = options->bidi_bytes_max};
}

static bool view_limits_are_good(const view_limits *limits, const bk_document *document) {
    BK_ASSERT(limits->cursors_max > 0);
    BK_ASSERT(document != NULL);
    const bk_projection_limits *projection = &limits->projection;
    const bk_frame_limits *frames = &limits->frames;
    const uint32_t all[] = {projection->spans_max, projection->tall_max, projection->hints_max,
        projection->hint_text_max, frames->pieces.items_max, frames->rows_max, frames->text_max,
        frames->decorations_max, frames->selections_max, frames->tokens_max, limits->row_bytes_max,
        limits->guides_max, limits->bidi_bytes_max};
    for (uint32_t at = 0; at < sizeof(all) / sizeof(all[0]); at += 1) {
        if (all[at] > VIEW_LIMIT_MAX) return false;
    }
    // It orders whole rows.
    const uint32_t bidi = limits->bidi_bytes_max;
    if (bidi > 0 && bidi < limits->row_bytes_max) return false;
    if (projection->zones_max > BK_ZONES_MAX || limits->letters_max > BK_WIDTHS_MAX) return false;
    // The spans of the longest text that there may be, and the ones that are kept for the zones.
    const uint64_t bytes = document->limits.text_bytes_max;
    const uint64_t lines = bytes < UINT32_MAX ? bytes : UINT32_MAX;
    const uint64_t kept = bk_divide(lines, BK_SPAN_LINES_MAX).whole + 2U;
    return projection->spans_max >= kept + (4U * ((uint64_t)projection->zones_max + 1U));
}

static blk_result view_options_check(const blk_view_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(VIEW_LIMIT_MAX <= BK_SPANS_MAX);
    if (options->editor == NULL || options->settings == NULL) return BLK_INVALID;
    if (options->reserved != 0 || options->reserved_more != 0) return BLK_UNSUPPORTED;
    const uint32_t row_bytes_max = view_limit_or(options->row_bytes_max, ROW_BYTES_USUAL);
    const blk_result known = view_settings_check(options->settings, row_bytes_max);
    if (known != BLK_OK) return known;
    if (has_flag(options->settings, BLK_VIEW_KEEPS_BREAKS)) return BLK_INVALID; // It has none yet.
    const bool is_turned = options->settings->direction != BLK_DIRECTION_FROM_LEFT;
    if (is_turned && options->bidi_bytes_max == 0) return BLK_INVALID;
    const bk_editor *editor = bk_api_editor(options->editor);
    const view_limits limits = limits_of(options, editor);
    return view_limits_are_good(&limits, editor->document) ? BLK_OK : BLK_INVALID;
}

// Its settings have a version of their own. `own` has the ones of `settings`.
static blk_result view_options_read(
    blk_view_options *own, blk_view_settings *settings, const blk_view_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(own != options);
    blk_result known = bk_app_view_options_read(own, options);
    if (known != BLK_OK) return known;
    if (own->settings == NULL) return BLK_INVALID;
    known = bk_app_view_settings_read(settings, own->settings);
    if (known != BLK_OK) return known;
    own->settings = settings;
    return view_options_check(own);
}

static api_view *view_layout(bk_arena *arena, const view_limits *limits) {
    BK_ASSERT(limits->cursors_max > 0);
    BK_ASSERT(limits->row_bytes_max > 0);
    api_view *self = bk_arena_take(arena, sizeof(api_view), alignof(api_view));
    const uint64_t cursors = limits->cursors_max;
    bk_selection *selections = bk_arena_take(
        arena, sizeof(bk_selection) * cursors, alignof(bk_selection));
    uint32_t *asides = bk_arena_take(arena, sizeof(uint32_t) * cursors, alignof(uint32_t));
    uint8_t *row_text = bk_arena_take(arena, limits->row_bytes_max, 1);
    const uint64_t guides = limits->guides_max;
    bk_bracket_pair *pairs = bk_arena_take(
        arena, sizeof(bk_bracket_pair) * guides, alignof(bk_bracket_pair));
    bk_bracket_guide *pair_guides = bk_arena_take(
        arena, sizeof(bk_bracket_guide) * guides, alignof(bk_bracket_guide));
    uint16_t *levels = bk_arena_take(
        arena, sizeof(uint16_t) * limits->frames.rows_max, alignof(uint16_t));
    const bk_projection projection = bk_projection_create(arena, &limits->projection);
    const bk_scroll scroll = bk_scroll_create(arena);
    const bk_frames frames = bk_frames_create(arena, &limits->frames);
    const bk_widths widths = bk_widths_create(arena, limits->letters_max);
    const bk_row_order order = bk_row_order_create(arena, limits->bidi_bytes_max);
    if (bk_arena_is_measuring(arena)) return NULL;
    self->projection = projection;
    self->scroll = scroll;
    self->frames = frames;
    self->widths = widths;
    self->order = order;
    self->decorations = NULL;
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) self->given[layer] = NULL;
    self->finding = NULL;
    for (uint32_t place = 0; place < API_ECHO_PLACES; place += 1) self->echoes[place] = NULL;
    self->bracket_looks = (blk_bracket_looks){.shows = BLK_BRACKETS_SHOW_NEVER};
    self->wanted = (api_wanted){.what = BK_REVEAL_NOTHING};
    self->selections = selections;
    self->asides = asides;
    self->row_text = row_text;
    self->guides_room = (bk_row_guides_room){.pairs = {.pairs = pairs, .max = limits->guides_max},
        .brackets = {.guides = pair_guides, .max = limits->guides_max},
        .levels = levels,
        .levels_max = limits->frames.rows_max,
        .text = row_text,
        .text_bytes_max = limits->row_bytes_max};
    self->cursors_max = limits->cursors_max;
    self->forgets = 0;
    self->row_bytes_max = limits->row_bytes_max;
    bk_users_open(&self->users);
    for (uint32_t what = 0; what < VIEW_USES_COUNT; what += 1) self->used[what] = NULL;
    return self;
}

// Starts to follow the document of its editor. If it does not end well, it follows nothing.
static bk_result view_attach(
    api_view *self, const blk_view_settings *settings, const bk_line_rules *rules) {
    bk_document *document = self->editor->document;
    BK_ASSERT(document != NULL);
    BK_ASSERT(self->projection.document == NULL);
    const bk_result result = bk_projection_attach(&self->projection, document, rules);
    if (result != BK_OK) return result;
    bk_vertical_row_height_set(&self->projection, settings->row_height);
    const bk_scroll_options seen = scroll_options_of(settings);
    bk_scroll_attach(&self->scroll, &self->projection, &seen);
    const bk_frame_options painted = frame_options_of(self, settings);
    bk_frames_attach_over(&self->frames, &self->projection, &painted);
    return BK_OK;
}

blk_result blk_view_create(const blk_view_options *options, blk_view **view) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(view != NULL);
    blk_view_options own;
    blk_view_settings settings;
    const blk_result known = view_options_read(&own, &settings, options);
    if (known != BLK_OK) return known;
    if (bk_api_editor_view(own.editor) != NULL) return BLK_BUSY;
    bk_editor *editor = bk_api_editor(own.editor);
    const view_limits limits = limits_of(&own, editor);
    bk_line_rules rules;
    bk_result result = break_letters_set(&rules.letters, &settings, NULL);
    if (result != BK_OK) return bk_api_result(result);
    bk_arena arena = bk_arena_measure();
    (void)view_layout(&arena, &limits);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_view *self = view_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    self->owner = own.editor;
    self->editor = editor;
    self->shown = (api_shown){.wanted = {.what = BK_REVEAL_NOTHING}};
    rules_fill(self, &settings, &rules);
    result = view_attach(self, &settings, &rules);
    if (result != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    settings_take(self, &settings);
    bk_cursor_rows_open(&self->rows, &self->projection, &self->scroll);
    self->rows.order = bk_api_view_order(self);
    bk_editor_rows_set(editor, &self->rows.rows);
    blk_folds *folds = bk_api_editor_folds(self->owner);
    if (folds != NULL) {
        result = bk_api_folds_view_set(folds, (blk_view *)self);
        if (result != BK_OK) {
            blk_view_destroy((blk_view *)self);
            return bk_api_result(result);
        }
    }
    *view = (blk_view *)self;
    return BLK_OK;
}

void blk_view_destroy(blk_view *view) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(!bk_users_has_any(&self->users)); // The sticky lines go first, and a window of Vim.
    for (uint32_t what = 0; what < VIEW_USES_COUNT; what += 1) {
        bk_users_use(&self->used[what], NULL);
    }
    bk_editor_rows_set(self->editor, NULL);
    blk_folds *folds = bk_api_editor_folds(self->owner);
    if (folds != NULL) {
        const bk_result result = bk_api_folds_view_set(folds, NULL);
        BK_ASSERT(result == BK_OK);
    }
    bk_api_editor_view_set(self->owner, NULL, 0);
    bk_frames_detach(&self->frames);
    bk_scroll_detach(&self->scroll);
    bk_projection_detach(&self->projection);
    BK_ASSERT(self->projection.document == NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

void blk_view_finding_set(blk_view *view, blk_finding *finding) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->editor != NULL);
    self->finding = finding;
    bk_users_use(
        &self->used[VIEW_USES_FINDING], finding == NULL ? NULL : bk_api_finding_users(finding));
    BK_ASSERT(self->projection.document != NULL);
}

blk_result blk_view_echoes_set(blk_view *view, uint32_t place, blk_echoes *echoes) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->editor != NULL);
    if (place >= API_ECHO_PLACES) return BLK_UNSUPPORTED;
    self->echoes[place] = echoes;
    bk_users_use(
        &self->used[VIEW_USES_ECHOES + place], echoes == NULL ? NULL : bk_api_echoes_users(echoes));
    BK_ASSERT(self->projection.document != NULL);
    return BLK_OK;
}

// The ones that go over the others are after them.
bk_layers bk_api_view_layers(api_view *self) {
    bk_layers layers = {.decorations = self->decorations, .filter = self->frames.options.filter};
    BK_ASSERT(self->editor != NULL);
    bk_editor_follow(self->editor); // The marks beside the cursor. The ruler comes with no frame.
    for (uint32_t place = 0; place < API_ECHO_PLACES; place += 1) {
        blk_echoes *echoes = self->echoes[place];
        if (echoes == NULL) continue;
        layers.count += bk_api_echo_layers(echoes, self->editor, &layers.layers[layers.count]);
    }
    if (self->finding != NULL) {
        layers.count += bk_api_finding_layers(
            self->finding, self->editor, &layers.layers[layers.count]);
    }
    layers.count += bk_api_view_bracket_layers(self, &layers.layers[layers.count]);
    BK_ASSERT(layers.count <= BK_LAYERS_MAX);
    return layers;
}

blk_editor *blk_view_editor(const blk_view *view) {
    const api_view *self = bk_api_view_const(view);
    BK_ASSERT(self->owner != NULL);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    return self->owner;
}

void blk_view_use_start(blk_view *view) {
    bk_users *users = bk_api_view_users(view);
    bk_users *used = NULL;
    bk_users_use(&used, users);
    BK_ASSERT(used == users);
    BK_ASSERT(bk_users_has_any(users));
}

void blk_view_use_end(blk_view *view) {
    bk_users *used = bk_api_view_users(view);
    BK_ASSERT(bk_users_has_any(used));
    bk_users_use(&used, NULL);
    BK_ASSERT(used == NULL);
}

blk_result blk_view_decorations_set(blk_view *view, blk_decorations *decorations) {
    api_view *self = bk_api_view(view);
    const bk_decorations *inside = NULL;
    if (decorations != NULL) {
        inside = bk_api_decorations(decorations, self->projection.document);
        if (inside == NULL) return BLK_INVALID;
    }
    self->decorations = inside;
    (void)bk_api_view_order(self); // The commands ask it for the direction of a line.
    bk_users_use(&self->used[VIEW_USES_DECORATIONS],
        decorations == NULL ? NULL : bk_api_decorations_users(decorations));
    BK_ASSERT((self->decorations == NULL) == (decorations == NULL));
    return BLK_OK;
}

blk_result blk_view_given_set(blk_view *view, uint32_t layer, const blk_given *given) {
    api_view *self = bk_api_view(view);
    if (layer >= BK_GIVEN_LAYERS) return BLK_UNSUPPORTED;
    const bk_given *inside = NULL;
    if (given != NULL) {
        inside = bk_api_given(given, self->projection.document);
        if (inside == NULL) return BLK_INVALID;
    }
    // Another one may be at the address of one that does not exist any more.
    if (self->given[layer] != inside) bk_api_view_forget(view);
    self->given[layer] = inside;
    bk_users_use(
        &self->used[VIEW_USES_GIVEN + layer], given == NULL ? NULL : bk_api_given_users(given));
    BK_ASSERT(self->projection.document != NULL);
    BK_ASSERT((self->given[layer] == NULL) == (given == NULL));
    return BLK_OK;
}

// What is on the screen --------------------------------------------------------------------------

bk_row_room bk_api_view_room(api_view *self) {
    BK_ASSERT(self->row_text != NULL);
    BK_ASSERT(self->settings.units > 0);
    return (bk_row_room){.text = self->row_text,
        .bytes_max = self->row_bytes_max,
        .units = self->settings.units,
        .order = bk_api_view_order(self)};
}

uint32_t bk_api_view_selections(api_view *self) {
    const uint32_t count = bk_editor_selections(self->editor, self->selections, self->cursors_max);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= self->cursors_max);
    for (uint32_t index = 0; index < count; index += 1) {
        self->asides[index] = self->editor->cursors.cursors[index].aside;
    }
    return count;
}

// Which selection has the cursor that is above the others, or below them.
static uint32_t cursor_at_end(const api_view *self, uint32_t count, bool is_top) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= self->cursors_max);
    uint32_t best = 0;
    for (uint32_t index = 1; index < count; index += 1) {
        const int32_t order = bk_spot_compare(
            self->selections[index].place, self->selections[best].place);
        if (is_top ? order < 0 : order > 0) best = index;
    }
    return best;
}

// Shows what is wanted. The answer is false if some width is missing.
static bool wanted_show(api_view *self) {
    const api_wanted *wanted = &self->wanted;
    BK_ASSERT(wanted->what != BK_REVEAL_NOTHING);
    const uint32_t count = bk_api_view_selections(self);
    bk_showing showing = {.count = 1,
        .kind = wanted->kind,
        .space_left = self->settings.reveal_left,
        .space_right = self->settings.reveal_right,
        .is_minimal = wanted->is_minimal,
        .is_mouse = wanted->is_mouse,
        .is_vertical = wanted->is_vertical};
    bk_selection one;
    if (wanted->what == BK_REVEAL_CURSORS && count > 1) {
        // As they go in the text, so that each line is read once.
        bk_cursors *cursors = &self->editor->cursors;
        BK_ASSERT(count == cursors->count);
        bk_cursors_order(cursors);
        for (uint32_t at = 0; at < count; at += 1) {
            self->selections[at] = bk_cursor_selection(&cursors->cursors[cursors->order[at]]);
        }
        showing.selections = self->selections;
        showing.count = count;
        showing.is_cursors = true;
    } else if (wanted->what == BK_REVEAL_SELECTION) {
        showing.selections = self->selections; // The first one is the main one.
        showing.is_cursors = true;
    } else if (wanted->what == BK_REVEAL_RANGE) {
        // The text may have changed since then.
        one = (bk_selection){.anchor = bk_editor_spot_valid(self->editor, wanted->range.anchor),
            .place = bk_editor_spot_valid(self->editor, wanted->range.place)};
        showing.selections = &one;
    } else {
        const bool is_top = wanted->what == BK_REVEAL_TOP;
        const bool is_end = is_top || wanted->what == BK_REVEAL_BOTTOM;
        const uint32_t which = is_end ? cursor_at_end(self, count, is_top) : 0;
        const bk_spot place = self->selections[which].place;
        one = (bk_selection){.anchor = place, .place = place};
        showing.selections = &one;
        showing.aside = self->asides[which];
    }
    const bk_row_room room = bk_api_view_room(self);
    bool is_rough = false;
    bk_showing_do(&self->scroll, &showing, &room, &is_rough);
    BK_ASSERT(showing.count > 0);
    return !is_rough && !bk_projection_is_rough(&self->projection);
}

bool bk_api_view_settle(api_view *self) {
    BK_ASSERT(self->editor->document == self->projection.document);
    bk_editor_follow(self->editor);
    if (self->editor->is_restored) {
        self->wanted = (api_wanted){.what = BK_REVEAL_CURSORS};
        self->editor->is_restored = false;
    }
    if (bk_projection_is_rough(&self->projection)) return false;
    const bk_scroll_state before = bk_scroll_state_get(&self->scroll);
    const bool is_shown = self->wanted.what == BK_REVEAL_NOTHING || wanted_show(self);
    // As a frame does. Or else what is on the screen would be a guess until somebody makes one.
    if (is_shown) bk_scroll_measure(&self->scroll);
    if (!is_shown || bk_projection_is_rough(&self->projection)) {
        bk_scroll_state_set(&self->scroll, &before);
        return false;
    }
    if (self->wanted.what == BK_REVEAL_NOTHING) return true;
    self->shown.wanted = self->wanted;
    self->shown.widest = before.widest;
    self->shown.is_framed = false;
    self->wanted = (api_wanted){.what = BK_REVEAL_NOTHING};
    return true;
}

bk_scroll_state bk_api_view_before(blk_view *view) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->scroll.projection == &self->projection);
    BK_ASSERT(self->editor->document == self->projection.document);
    return bk_scroll_state_get(&self->scroll);
}

void bk_api_view_after(blk_view *view, const bk_scroll_state *before, const bk_done *done) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(before != NULL);
    BK_ASSERT(done != NULL);
    if (done->result == BK_NEEDS_WIDTHS) {
        bk_scroll_state_set(&self->scroll, before);
        return;
    }
    const bk_reveal *reveal = &done->reveal;
    if (reveal->what == BK_REVEAL_NOTHING) return;
    // Only the last one counts, also if the one before still waits for some width.
    self->wanted = (api_wanted){.what = reveal->what,
        .range = reveal->range,
        .kind = reveal->is_centered ? BK_SCROLL_CENTER_OUTSIDE : BK_SCROLL_NEAREST,
        .is_minimal = reveal->is_minimal,
        .is_mouse = reveal->is_minimal,
        .is_vertical = reveal->is_vertical};
    (void)bk_api_view_settle(self); // Or else, the next frame shows it.
}

bk_projection *bk_api_view_projection(blk_view *view) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->projection.document != NULL);
    BK_ASSERT(self->projection.document == self->editor->document);
    return &self->projection;
}

void bk_api_view_reveal_main(blk_view *view) {
    api_view *self = bk_api_view(view);
    const uint32_t count = bk_editor_selections(self->editor, self->selections, self->cursors_max);
    BK_ASSERT(count > 0);
    const bk_selection *one = &self->selections[0];
    const bool is_forward = one->anchor.line.at < one->place.line.at ||
                            (one->anchor.line.at == one->place.line.at &&
                                one->anchor.column <= one->place.column);
    const bk_spot start = is_forward ? one->anchor : one->place;
    self->wanted = (api_wanted){.what = BK_REVEAL_RANGE,
        .range = {.anchor = start, .place = start},
        .kind = BK_SCROLL_CENTER_OUTSIDE};
    (void)bk_api_view_settle(self); // Or else, the next frame shows it.
    BK_ASSERT(self->editor->document == self->projection.document);
}

blk_result blk_view_reveal(
    blk_view *view, uint64_t start, uint64_t end, uint32_t kind, uint32_t flags) {
    api_view *self = bk_api_view(view);
    const uint32_t flags_all = 2U * BLK_REVEAL_IS_VERTICAL - 1U;
    BK_ASSERT(self->editor->document == self->projection.document);
    if (kind > BLK_REVEAL_NEAR_TOP_OUTSIDE || flags > flags_all) return BLK_UNSUPPORTED;
    if (!bk_api_range_is_good(self->projection.document, start, end)) return BLK_INVALID;
    const bk_reader reader = bk_document_reader(self->projection.document);
    self->wanted = (api_wanted){.what = BK_REVEAL_RANGE,
        .range = {.anchor = bk_spot_at(&reader, start), .place = bk_spot_at(&reader, end)},
        .kind = (bk_scroll_kind)kind,
        .is_minimal = (flags & BLK_REVEAL_IS_MINIMAL) != 0,
        .is_mouse = (flags & BLK_REVEAL_IS_MOUSE) != 0,
        .is_vertical = (flags & BLK_REVEAL_IS_VERTICAL) != 0};
    BK_ASSERT(self->wanted.kind <= BK_SCROLL_NEAR_TOP_OUTSIDE);
    return bk_api_view_settle(self) ? BLK_OK : BLK_NEEDS_WIDTHS;
}

blk_result blk_view_scroll_set(blk_view *view, uint64_t top, uint64_t left) {
    api_view *self = bk_api_view(view);
    // A person that moves the screen does not want what a command was going to show.
    self->wanted = (api_wanted){.what = BK_REVEAL_NOTHING};
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    const bk_scroll_state before = bk_scroll_state_get(&self->scroll);
    const uint64_t top_before = bk_scroll_top(&self->scroll);
    const uint32_t left_before = bk_scroll_left(&self->scroll);
    bk_scroll_top_set(&self->scroll, top);
    bk_scroll_left_set(&self->scroll, left);
    BK_ASSERT(self->wanted.what == BK_REVEAL_NOTHING);
    if (bk_projection_is_rough(&self->projection)) {
        bk_scroll_state_set(&self->scroll, &before);
        return BLK_NEEDS_WIDTHS;
    }
    // An app with a bar of its own says the same place again, and nobody moved anything.
    const bool is_same = top == top_before && left == left_before;
    if (!is_same) self->shown.wanted = (api_wanted){.what = BK_REVEAL_NOTHING};
    return BLK_OK;
}

void blk_view_widest_add(blk_view *view, uint32_t width) {
    api_view *self = bk_api_view(view);
    const uint32_t widest = width < UINT32_MAX / 2U ? width : UINT32_MAX / 2U;
    BK_ASSERT(widest <= width);
    if (widest > self->scroll.widest) bk_scroll_widest_set(&self->scroll, widest);
    BK_ASSERT(self->scroll.widest >= widest);
}

uint32_t blk_view_step(blk_view *view) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->projection.document != NULL);
    return bk_projection_step(&self->projection) ? 0U : 1U;
}

// Widths -----------------------------------------------------------------------------------------

uint32_t blk_view_widths_missing(
    const blk_view *view, blk_letter_width *letters, uint32_t letters_max) {
    const api_view *self = bk_api_view_const(view);
    BK_ASSERT(letters != NULL || letters_max == 0);
    // Nobody asks for them while the app does not measure.
    if (self->projection.rules.letter_widths == NULL) return 0;
    const bk_letter_width *next = NULL;
    for (uint32_t count = 0; count < letters_max; count += 1) {
        next = bk_widths_missing(&self->widths, next);
        if (next == NULL) break;
        letters[count] = (blk_letter_width){.text_bytes = next->bytes, .font = next->font};
        BK_ASSERT(next->bytes <= sizeof(letters[count].text));
        bk_memory_copy(letters[count].text, next->text, next->bytes);
    }
    return self->widths.missing_count;
}

static blk_result letter_check(const blk_letter_width *letter) {
    if (letter->text_bytes > sizeof(letter->text) || letter->font >= BK_FONTS) return BLK_INVALID;
    if (letter->reserved != 0) return BLK_UNSUPPORTED;
    BK_ASSERT(letter->text_bytes <= BK_WIDTH_TEXT_BYTES);
    BK_ASSERT(letter->font < BK_FONTS);
    return bk_widths_is_good(letter->text, letter->text_bytes, letter->width) ? BLK_OK
                                                                              : BLK_INVALID;
}

// Whether all of them have a place in the list. If not, it is as it was.
static bool letters_have_room(
    bk_widths *widths, const blk_letter_width *letters, uint32_t letters_count) {
    const uint32_t count = widths->letters_count;
    BK_ASSERT(letters != NULL || letters_count == 0);
    for (uint32_t at = 0; at < letters_count; at += 1) {
        const blk_letter_width *letter = &letters[at];
        if (bk_widths_add(widths, (bk_font)letter->font, letter->text, letter->text_bytes)) {
            continue;
        }
        bk_widths_drop(widths, count);
        BK_ASSERT(widths->letters_count == count);
        return false;
    }
    return true;
}

blk_result blk_view_widths_set(
    blk_view *view, const blk_letter_width *letters, uint32_t letters_count) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(letters != NULL || letters_count == 0);
    if (self->projection.rules.letter_widths == NULL) return BLK_UNSUPPORTED;
    BK_ASSERT(self->projection.rules.letter_widths == &self->widths);
    for (uint32_t at = 0; at < letters_count; at += 1) {
        const blk_result known = letter_check(&letters[at]);
        if (known != BLK_OK) return known;
    }
    if (!letters_have_room(&self->widths, letters, letters_count)) return BLK_LIMIT_REACHED;
    bk_letter_width some[32];
    const uint32_t some_max = sizeof(some) / sizeof(some[0]);
    for (uint32_t at = 0; at < letters_count;) {
        uint32_t count = 0;
        for (; count < some_max && at < letters_count; at += 1) {
            const blk_letter_width *letter = &letters[at];
            some[count] = (bk_letter_width){.width = letter->width,
                .bytes = (uint8_t)letter->text_bytes,
                .font = (uint8_t)letter->font};
            bk_memory_copy(some[count].text, letter->text, letter->text_bytes);
            count += 1;
        }
        const bk_result result = bk_projection_widths_set(&self->projection, some, count);
        BK_ASSERT(result == BK_OK);
    }
    return BLK_OK;
}

void blk_view_widths_clear(blk_view *view) {
    api_view *self = bk_api_view(view);
    bk_widths_clear(&self->widths);
    BK_ASSERT(self->widths.letters_count == 0);
    const bk_line_rules rules = self->projection.rules;
    bk_projection_rules_set(&self->projection, &rules);
    // To have room for others, and not for another font.
    const bool is_same_font = self->shown.has_left_out;
    bk_scroll_widest_set(&self->scroll, is_same_font ? self->shown.widest : 0);
    if (is_same_font && self->wanted.what == BK_REVEAL_NOTHING) {
        self->wanted = self->shown.wanted;
        if (self->wanted.what != BK_REVEAL_NOTHING) BK_SEEN(SHOWN_AGAIN);
    }
    self->shown.has_left_out = false;
    BK_ASSERT(!bk_projection_is_rough(&self->projection));
}
