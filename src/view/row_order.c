#include "view/row_order.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/bidi.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "language/given_tokens.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/decorations.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_pieces.h"
#include "view/row_text.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SEEN_FIRST 64U // Bytes of a line.
#define NO_LINE UINT32_MAX
// A letter without direction that is no blank, no bracket and no mark: a hint with its own width is
// one box, whatever is written in it.
#define BOX_LETTER '|'

bk_row_order bk_row_order_create(bk_arena *arena, uint32_t bytes_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(bytes_max < UINT32_MAX / 4U);
    bk_row_order own = {
        .side = {.line = NO_LINE}, .bidi = bk_bidi_create(arena, bytes_max), .line = NO_LINE};
    if (bytes_max == 0) return own;
    own.bytes_max = bytes_max;
    own.text = bk_arena_take(arena, bytes_max, 1);
    // Each letter may be a run, and a row without letters is one.
    own.runs = bk_arena_take(
        arena, ((uint64_t)bytes_max + 1U) * sizeof(bk_row_order_run), alignof(bk_row_order_run));
    return own;
}

static bk_row_order_versions versions_of(
    const bk_projection *projection, const bk_row_order_rules *rules) {
    BK_ASSERT(projection->document != NULL);
    bk_row_order_versions now = {.document = projection->document,
        .text = projection->document->version,
        .hints = projection->version,
        .rows = bk_projection_seen_version(projection)};
    if (rules->decorations != NULL) now.decorations = rules->decorations->version;
    if (rules->colours != NULL) now.colours = rules->colours->epoch;
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        if (rules->given[layer] != NULL) now.given[layer] = rules->given[layer]->version;
    }
    BK_ASSERT(now.document == projection->document);
    return now;
}

static bool versions_are_same(
    const bk_row_order_versions *one, const bk_row_order_versions *other) {
    BK_ASSERT(one != other);
    BK_ASSERT(one->document != NULL);
    if (one->document != other->document || one->text != other->text) return false;
    if (one->hints != other->hints || one->rows != other->rows) return false;
    if (one->decorations != other->decorations || one->colours != other->colours) return false;
    bool is_same = true;
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        is_same = is_same && one->given[layer] == other->given[layer];
    }
    return is_same;
}

static bool order_rules_are_same(const bk_row_order_rules *one, const bk_row_order_rules *other) {
    BK_ASSERT(one != other);
    BK_ASSERT(one->direction <= BK_ROW_BY_TEXT);
    bool is_same = one->decorations == other->decorations && one->colours == other->colours;
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        is_same = is_same && one->given[layer] == other->given[layer];
    }
    if (!is_same || one->filter.owner != other->filter.owner) return false;
    if (one->filter.paint != other->filter.paint) return false;
    if (one->filter.without != other->filter.without) return false;
    return one->direction == other->direction && one->row_bytes_max == other->row_bytes_max &&
           one->is_control_shown == other->is_control_shown;
}

// The tokens of a line are always the same with the same state before it.
static bool line_state_is_same(const bk_row_order *own) {
    BK_ASSERT(own->line != NO_LINE);
    if (own->rules.colours == NULL || (own->is_whole && own->is_plain)) return true;
    uint32_t state = 0;
    const bk_colours_sure sure = bk_colours_state(own->rules.colours, own->line, &state);
    BK_ASSERT(sure <= BK_COLOURS_RIGHT);
    if (sure == BK_COLOURS_UNKNOWN) return !own->has_state;
    return own->has_state && own->state == state;
}

// Whether the decorations of a line would say the same. Their version is looked at later.
static bool decorations_are_same_ones(
    const bk_row_order_rules *one, const bk_row_order_rules *other) {
    BK_ASSERT(one != other);
    BK_ASSERT((other->filter.paint & ~BK_PAINT_ALL) == 0);
    return one->decorations == other->decorations && one->filter.owner == other->filter.owner &&
           one->filter.paint == other->filter.paint && one->filter.without == other->filter.without;
}

void bk_row_order_start(
    bk_row_order *own, const bk_projection *projection, const bk_row_order_rules *rules) {
    BK_ASSERT(projection != NULL);
    BK_ASSERT(own->bytes_max == 0 || rules->row_bytes_max <= own->bytes_max);
    const bk_row_order_versions now = versions_of(projection, rules);
    // An app asks for the rows of a line one by one, and for each box of a row, and to order it
    // takes time if it is long.
    const bool is_same = own->line != NO_LINE && own->projection == projection &&
                         versions_are_same(&own->versions, &now) &&
                         order_rules_are_same(&own->rules, rules) && line_state_is_same(own);
    const bool has_side = own->projection == projection && own->versions.document == now.document &&
                          decorations_are_same_ones(&own->rules, rules);
    if (!has_side) own->side.line = NO_LINE;
    // A row from right to left is against the right side of the screen.
    const bool has_row = is_same && own->has_row && own->rules.width == rules->width;
    BK_ASSERT(!has_row || !own->is_text);
    own->projection = projection;
    own->rules = *rules;
    own->versions = now;
    if (!is_same) own->line = NO_LINE;
    if (has_row) return;
    own->has_row = false;
    own->is_ordered = false;
}

// What is in the room of the text, and not the direction of the line.
static void text_forget(bk_row_order *own) {
    BK_ASSERT(own->bytes_max > 0 || own->runs == NULL);
    BK_ASSERT(own->runs_count <= own->bytes_max + 1U);
    own->line = NO_LINE;
    own->has_row = false;
    own->is_ordered = false;
    own->is_text = false;
}

void bk_row_order_forget(bk_row_order *own) {
    text_forget(own);
    own->side.line = NO_LINE;
    BK_ASSERT(own->line == NO_LINE);
    BK_ASSERT(!own->has_row);
}

// The line ----------------------------------------------------------------------------------------

int32_t bk_row_order_asked(bk_row_order *own) {
    const bk_projection_line *line = &own->projection->line;
    const bk_decorations *decorations = own->rules.decorations;
    const uint64_t text = own->projection->document->version;
    const uint64_t version = decorations == NULL ? 0 : decorations->version;
    bk_row_order_side *side = &own->side;
    BK_ASSERT(line->is_valid);
    BK_ASSERT(line->start <= line->end);
    if (side->line == line->line && side->text == text && side->decorations == version) {
        return side->asked;
    }
    *side = (bk_row_order_side){.line = line->line, .text = text, .decorations = version};
    if (decorations == NULL) return 0;
    const bk_mark_range range = {.start = line->start, .end = line->end};
    side->asked = bk_decorations_direction(decorations, range, &own->rules.filter);
    return side->asked;
}

// Whether the first strong letter of the line goes from right to left (P2 and P3). It uses the room
// of the text.
static bool line_text_is_from_right(bk_row_order *own) {
    const bk_projection_line *line = &own->projection->line;
    const uint32_t all = line->end - line->start;
    const uint32_t most = all < own->bytes_max ? all : own->bytes_max;
    const bk_reader reader = bk_document_reader(own->projection->document);
    bk_bidi_seek seek = {.isolates = 0};
    uint32_t at = 0;
    uint32_t bytes = 0;
    // Almost always one of the first letters says it, so the others are only read after them.
    while (!seek.is_found && bytes < most) {
        const uint32_t more = bytes == 0 && most > SEEN_FIRST ? SEEN_FIRST : most - bytes;
        const bk_byte from = {line->start + bytes};
        const uint64_t copied = bk_reader_copy(&reader, from, &own->text[bytes], more);
        BK_ASSERT(copied == more);
        bytes += more;
        while (at < bytes && !seek.is_found) {
            const uint32_t letter = bk_utf8_letter_bytes(&own->text[at], bytes - at);
            if (letter == 0) break; // It is cut.
            bk_bidi_seek_add(&seek, bk_utf8_point(&own->text[at]));
            at += letter;
        }
    }
    BK_ASSERT(at <= bytes);
    return seek.is_found && seek.is_from_right;
}

static uint32_t line_base(bk_row_order *own) {
    const int32_t asked = bk_row_order_asked(own); // From here on, `side` is of this line.
    BK_ASSERT(own->rules.direction <= BK_ROW_BY_TEXT);
    BK_ASSERT(own->bytes_max > 0);
    if (asked != 0) return asked > 0 ? 1U : 0U;
    if (own->rules.direction != BK_ROW_BY_TEXT) return (uint32_t)own->rules.direction;
    if (!own->side.has_text) own->side.is_from_right = line_text_is_from_right(own);
    own->side.has_text = true;
    return own->side.is_from_right ? 1U : 0U;
}

bool bk_row_order_line_is_from_right(bk_row_order *own) {
    BK_ASSERT(own->projection != NULL);
    BK_ASSERT(own->projection->line.is_valid);
    if (own->bytes_max == 0) return false;
    text_forget(own); // It reads the text over the one that was there.
    return line_base(own) == 1U;
}

// The bytes of the text and of its hints.
static uint64_t line_bytes(const bk_projection_line *line) {
    BK_ASSERT(line->start <= line->end);
    const uint64_t text = line->end - line->start;
    if (line->rows.hints_count == 0) return text;
    const bk_row_hint *last = &line->rows.hints[line->rows.hints_count - 1U];
    BK_ASSERT(last->at <= text);
    return text + last->before + last->bytes;
}

// A part starts at a byte of the line with its hints.
static void line_cut(bk_row_order *own, uint32_t joined) {
    BK_ASSERT(own->text_bytes <= own->bytes_max);
    BK_ASSERT(own->bidi.text == own->text);
    if (joined <= own->text_start || joined - own->text_start >= own->text_bytes) return;
    const uint32_t at = joined - own->text_start;
    if (!bk_utf8_is_tail(own->text[at])) bk_bidi_cut(&own->bidi, at);
}

// From a byte of the line to the one with its hints, after the ones that are there.
static uint32_t joined_of(const bk_line_rows *rows, uint32_t at) {
    BK_ASSERT(rows->hints != NULL || rows->hints_count == 0);
    uint32_t low = 0;
    uint32_t high = rows->hints_count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (rows->hints[middle].at <= at) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    if (low == 0) return at;
    const bk_row_hint *last = &rows->hints[low - 1U];
    BK_ASSERT(at <= UINT32_MAX - last->before - last->bytes);
    return at + last->before + last->bytes;
}

// Only what is known: this does not colour other lines. `range` is what the text at hand has of the
// line: with thousands of tokens and of rows, each row only looks at its own.
static void line_tokens_cut(bk_row_order *own, bk_row_range range) {
    const bk_projection_line *line = &own->projection->line;
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    uint32_t lines = 0;
    BK_ASSERT(line->is_valid);
    if (own->rules.colours == NULL) return;
    if (!bk_colours_show(own->rules.colours, line->line, &lines, &tokens, &count)) return;
    own->has_state = bk_colours_state(own->rules.colours, line->line, &own->state) !=
                     BK_COLOURS_UNKNOWN;
    BK_ASSERT(count > 0);
    uint32_t low = 1;
    uint32_t high = count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (tokens[middle].start <= range.start) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    for (uint32_t index = low; index < count && tokens[index].start < range.end; index += 1) {
        line_cut(own, joined_of(&line->rows, tokens[index].start));
    }
}

static void line_given_cut(bk_row_order *own, const bk_given *given, bk_row_range part) {
    const bk_projection_line *line = &own->projection->line;
    BK_ASSERT(given->document == own->projection->document);
    BK_ASSERT(line->is_valid);
    const bk_mark_range range = {.start = line->start + part.start, .end = line->start + part.end};
    bk_given_walk found = bk_given_search(given, range);
    bk_given_token token;
    while (bk_given_next(given, &found, &token)) {
        if (token.start > range.start) {
            line_cut(own, joined_of(&line->rows, token.start - line->start));
        }
        if (token.end < range.end) line_cut(own, joined_of(&line->rows, token.end - line->start));
    }
}

// The first hint with letters in the text at hand, or after it.
static uint32_t row_hint_first(const bk_row_order *own) {
    const bk_line_rows *rows = &own->projection->line.rows;
    BK_ASSERT(rows->hints != NULL || rows->hints_count == 0);
    BK_ASSERT(own->text_bytes <= own->bytes_max);
    uint32_t low = 0;
    uint32_t high = rows->hints_count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const bk_row_hint *hint = &rows->hints[middle];
        if (hint->at + hint->before + hint->bytes <= own->text_start) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

static void line_hints_cut(bk_row_order *own) {
    const bk_line_rows *rows = &own->projection->line.rows;
    BK_ASSERT(own->bidi.bytes == own->text_bytes);
    BK_ASSERT(rows->hints != NULL || rows->hints_count == 0);
    const uint32_t text_end = own->text_start + own->text_bytes;
    for (uint32_t index = row_hint_first(own); index < rows->hints_count; index += 1) {
        const bk_row_hint *hint = &rows->hints[index];
        if (hint->at + hint->before >= text_end) break;
        if (hint->bytes == 0) continue;
        line_cut(own, hint->at + hint->before);
        line_cut(own, hint->at + hint->before + hint->bytes);
    }
}

// The hints that have a width of their own are not read as letters.
static void line_hints_box(bk_row_order *own) {
    const bk_projection *projection = own->projection;
    const bk_line_rows *rows = &projection->line.rows;
    const uint64_t text_end = (uint64_t)own->text_start + own->text_bytes;
    BK_ASSERT(text_end <= UINT32_MAX);
    for (uint32_t index = row_hint_first(own); index < rows->hints_count; index += 1) {
        const bk_row_hint *hint = &rows->hints[index];
        const uint32_t first = hint->at + hint->before;
        if (first >= text_end) break;
        if (bk_hints_entry(&projection->hints, hint->index)->width == 0) continue;
        const uint32_t start = first > own->text_start ? first : own->text_start;
        const uint32_t end = first + hint->bytes < text_end ? first + hint->bytes
                                                            : (uint32_t)text_end;
        for (uint32_t at = start; at < end; at += 1) own->text[at - own->text_start] = BOX_LETTER;
    }
    BK_ASSERT(own->text_bytes <= own->bytes_max);
}

// Orders some letters of the line at hand, all of them or the ones of a row.
static void order_of_text(bk_row_order *own, const bk_view_row *what) {
    BK_ASSERT(what->bytes <= own->bytes_max);
    BK_ASSERT(what->line == own->line);
    own->text_start = what->joined;
    own->text_bytes = bk_row_text_copy(own->projection, what, own->text, own->bytes_max);
    line_hints_box(own);
    own->is_plain = own->base == 0 && !bk_bidi_is_needed(own->text, own->text_bytes);
    if (own->is_plain) return;
    bk_bidi_open(&own->bidi, own->text, own->text_bytes, own->rules.is_control_shown);
    own->has_state = false;
    const bk_row_range range = bk_row_text_range(own->projection, what, own->text_bytes);
    line_tokens_cut(own, range);
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        if (own->rules.given[layer] != NULL) line_given_cut(own, own->rules.given[layer], range);
    }
    line_hints_cut(own);
    bk_bidi_resolve(&own->bidi, own->base);
    BK_ASSERT(own->text_bytes == what->bytes);
}

static void line_open(bk_row_order *own) {
    const bk_projection_line *line = &own->projection->line;
    const uint64_t bytes = line_bytes(line);
    BK_ASSERT(line->is_valid);
    BK_ASSERT(own->bytes_max > 0);
    own->line = line->line;
    own->base = line_base(own);
    own->is_whole = bytes <= own->bytes_max;
    if (!own->is_whole) return;
    const bk_view_row whole = {.line = line->line, .bytes = (uint32_t)bytes};
    order_of_text(own, &whole);
}

// The row -----------------------------------------------------------------------------------------

// Its first byte in the text at hand.
static uint32_t row_start(const bk_row_order *own) {
    BK_ASSERT(own->row.joined >= own->text_start);
    const uint32_t start = own->row.joined - own->text_start;
    BK_ASSERT(start + own->bytes <= own->text_bytes);
    return start;
}

static bk_row_letters letters_of_row(const bk_row_order *own) {
    BK_ASSERT(own->has_row);
    BK_ASSERT(own->bytes <= own->row.bytes);
    return (bk_row_letters){.projection = own->projection,
        .row = &own->row,
        .text = &own->text[row_start(own)],
        .bytes = own->bytes};
}

// As `bk_row_width_near`, for a text that is not in the document.
static uint64_t text_width_near(
    const bk_row_order *own, uint32_t at, bk_row_near *near, bool *is_rough) {
    const uint8_t *text = &own->text[row_start(own)];
    BK_ASSERT(own->is_text);
    BK_ASSERT(at <= own->bytes);
    if (!near->is_there || near->at > at) {
        *near = (bk_row_near){.width = own->row.start_width, .is_there = true};
    }
    while (near->at < at) {
        const uint32_t bytes = bk_line_letter_bytes(&text[near->at], own->bytes - near->at);
        BK_ASSERT(bytes > 0);
        if (near->at + bytes > at) break; // It is inside of a letter.
        near->width += bk_line_letter_width(
            &own->projection->rules, &text[near->at], bytes, near->width, is_rough);
        near->at += bytes;
    }
    return near->width;
}

static uint64_t width_near(
    const bk_row_order *own, uint32_t at, bk_row_near *near, bool *is_rough) {
    BK_ASSERT(own->has_row);
    BK_ASSERT(near != NULL);
    if (own->is_text) return text_width_near(own, at, near, is_rough);
    const bk_row_letters letters = letters_of_row(own);
    return bk_row_width_near(&letters, at, near, is_rough);
}

static uint32_t run_level(const bk_row_order *own, uint32_t run) {
    BK_ASSERT(run < own->runs_count);
    BK_ASSERT(own->runs[run].start <= own->bytes);
    if (own->bytes == 0) return own->base;
    return bk_bidi_level(&own->bidi, row_start(own) + own->runs[run].start);
}

static uint32_t run_end(const bk_row_order *own, uint32_t run) {
    BK_ASSERT(run < own->runs_count);
    const uint32_t end = run + 1U < own->runs_count ? own->runs[run + 1U].start : own->bytes;
    BK_ASSERT(own->runs[run].start <= end);
    return end;
}

// How far its end is in the text.
static uint64_t run_after(const bk_row_order *own, uint32_t run) {
    BK_ASSERT(run < own->runs_count);
    const uint64_t after = run + 1U < own->runs_count ? own->runs[run + 1U].before : own->end;
    BK_ASSERT(own->runs[run].before <= after);
    return after;
}

static uint64_t run_right(const bk_row_order *own, uint32_t run) {
    const uint64_t width = run_after(own, run) - own->runs[run].before;
    BK_ASSERT(width <= own->right - own->left);
    BK_ASSERT(own->runs[run].left >= own->left);
    return own->runs[run].left + width;
}

// Finds the runs and how far each one is. A hint without letters goes with what is after it, or
// with the last one.
static void row_runs_find(bk_row_order *own, bool *is_rough) {
    const uint8_t *levels = &own->bidi.levels[row_start(own)];
    bk_row_near near = {.is_there = false};
    uint32_t last = UINT32_MAX;
    own->runs_count = 0;
    for (uint32_t at = 0; at < own->bytes; at += 1) {
        const uint32_t level = levels[at];
        if (level == last) continue;
        const uint64_t before = width_near(own, at, &near, is_rough);
        // What is joined to a letter is painted with it, whatever its level is.
        if (near.at < at) continue;
        own->runs[own->runs_count] = (bk_row_order_run){
            .start = at, .seen = own->runs_count, .before = before};
        own->runs_count += 1;
        last = level;
    }
    if (own->bytes == 0) {
        own->runs[0] = (bk_row_order_run){.before = own->row.start_width};
        own->runs_count = 1;
    }
    if (own->is_text) {
        own->end = text_width_near(own, own->bytes, &near, is_rough);
    } else {
        const bk_row_letters letters = letters_of_row(own);
        own->end = bk_row_width_rest(&letters, &near, is_rough);
    }
    BK_ASSERT(own->runs[0].before <= own->end);
}

static void runs_reverse(bk_row_order_run *runs, uint32_t start, uint32_t end) {
    BK_ASSERT(runs != NULL);
    BK_ASSERT(start <= end);
    const uint32_t swaps = (end - start) / 2U;
    for (uint32_t index = 0; index < swaps; index += 1) {
        bk_row_order_run *low = &runs[start + index];
        bk_row_order_run *high = &runs[end - 1U - index];
        const uint32_t kept = low->seen;
        low->seen = high->seen;
        high->seen = kept;
    }
}

// L2: from the deepest level to the first one from right to left, what is not under it is turned
// around. False if nothing is.
static bool row_runs_turn(bk_row_order *own) {
    uint32_t deepest = 0;
    uint32_t odd = UINT32_MAX;
    BK_ASSERT(own->runs_count > 0);
    BK_ASSERT(own->runs_count <= own->bytes_max + 1U);
    for (uint32_t run = 0; run < own->runs_count; run += 1) {
        const uint32_t level = run_level(own, run);
        if (level > deepest) deepest = level;
        if (level % 2U == 1U && level < odd) odd = level;
    }
    for (uint32_t level = deepest; level >= odd; level -= 1) {
        uint32_t start = 0;
        while (start < own->runs_count) {
            uint32_t end = start;
            while (end < own->runs_count && run_level(own, own->runs[end].seen) >= level) end += 1;
            runs_reverse(own->runs, start, end);
            start = end + 1U;
        }
    }
    return odd != UINT32_MAX;
}

// Puts the runs on the screen. The blanks that a row starts with are at the side where its line
// starts. One from right to left ends at the right side of the screen, or starts at the left if it
// has no room, so that all of it can be seen.
static void row_runs_place(bk_row_order *own) {
    const uint64_t blanks = own->row.start_width;
    BK_ASSERT(own->end >= blanks);
    own->left = blanks;
    if (own->base == 1U) own->left = own->rules.width > own->end ? own->rules.width - own->end : 0;
    if (own->is_text) own->left = 0;
    own->right = own->left + (own->end - blanks);
    uint64_t left = own->left;
    for (uint32_t index = 0; index < own->runs_count; index += 1) {
        const uint32_t run = own->runs[index].seen;
        own->runs[run].left = left;
        left += run_after(own, run) - own->runs[run].before;
    }
    BK_ASSERT(left == own->right);
}

static bool row_is_there(const bk_row_order *own, const bk_view_row *row) {
    const bk_view_row *last = &own->row;
    BK_ASSERT(row->bytes < UINT32_MAX);
    if (!own->has_row || own->is_rough) return false;
    BK_ASSERT(last->line == own->line);
    return last->line == row->line && last->row_in_line == row->row_in_line &&
           last->joined == row->joined && last->bytes == row->bytes &&
           last->start_width == row->start_width && last->width_before == row->width_before &&
           last->is_last == row->is_last;
}

bool bk_row_order_is_plain(const bk_row_order *own, const bk_view_row *row, const uint8_t *text) {
    const bk_projection_line *line = &own->projection->line;
    BK_ASSERT(own->bytes_max > 0);
    BK_ASSERT(line->line == row->line);
    if (own->rules.direction == BK_ROW_FROM_RIGHT) return false;
    if (own->rules.decorations != NULL && own->rules.decorations->directed_count > 0) return false;
    const bool is_line = row->joined == 0 && row->is_last;
    // The other rows may be inside of something that starts before them, unless each one is ordered
    // by its own letters.
    const bool is_known = own->line == row->line && !own->is_whole && own->base == 0;
    const bool is_cut = line_bytes(line) > own->bytes_max;
    const bool is_part = is_known || (is_cut && own->rules.direction == BK_ROW_FROM_LEFT);
    return (is_line || is_part) && !bk_bidi_is_needed(text, row->bytes);
}

bool bk_row_order_open(bk_row_order *own, const bk_view_row *row, bool *is_rough) {
    BK_ASSERT(is_rough != NULL);
    if (own->bytes_max == 0) return false;
    BK_ASSERT(own->projection->line.line == row->line);
    // Whoever ordered the line before a frame may have done it without its colours, and the frame,
    // which paints them, knows them since.
    const bool is_same = own->line == row->line && line_state_is_same(own);
    own->was_there = is_same && !own->is_text && row_is_there(own, row);
    if (own->was_there) return own->is_ordered;
    own->is_text = false;
    if (!is_same) line_open(own);
    own->has_row = false;
    own->is_ordered = false;
    if (own->is_whole && own->is_plain) return false;
    own->bytes = bk_row_text_fit(own->projection, row, own->rules.row_bytes_max);
    if (!own->is_whole) {
        bk_view_row part = *row;
        part.bytes = own->bytes;
        order_of_text(own, &part);
        if (own->is_plain) return false;
    }
    own->row = *row;
    own->has_row = true;
    own->near = (bk_row_near){.is_there = false};
    const uint32_t start = row_start(own);
    bk_bidi_row_end(&own->bidi, start, start + own->bytes);
    own->is_rough = false;
    row_runs_find(own, &own->is_rough);
    if (own->is_rough) *is_rough = true;
    const bool is_turned = row_runs_turn(own);
    row_runs_place(own);
    own->is_ordered = is_turned || own->base == 1U;
    return own->is_ordered;
}

bool bk_row_order_text_is_from_right(const bk_row_order *own, const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    BK_ASSERT(own->rules.direction <= BK_ROW_BY_TEXT);
    if (own->rules.direction != BK_ROW_BY_TEXT) return own->rules.direction == BK_ROW_FROM_RIGHT;
    bk_bidi_seek seek = {.isolates = 0};
    for (uint32_t at = 0; at < bytes && !seek.is_found; at += 1) {
        if (!bk_utf8_is_tail(text[at])) bk_bidi_seek_add(&seek, bk_utf8_point(&text[at]));
    }
    return seek.is_found && seek.is_from_right;
}

void bk_row_order_open_text(bk_row_order *own, const bk_row_order_text *text, bool *is_rough) {
    BK_ASSERT(text->bytes <= own->bytes_max);
    BK_ASSERT(text->skip <= text->bytes);
    text_forget(own);
    for (uint32_t at = 0; at < text->bytes; at += 1) own->text[at] = text->text[at];
    own->text_start = 0;
    own->text_bytes = text->bytes;
    own->base = text->is_from_right ? 1U : 0U;
    bk_bidi_open(&own->bidi, own->text, own->text_bytes, own->rules.is_control_shown);
    for (uint32_t index = 0; index < text->colours_count; index += 1) {
        const uint32_t end = text->colours[index].end;
        if (end > text->origin) line_cut(own, end - text->origin);
    }
    bk_bidi_resolve(&own->bidi, own->base);
    bk_bidi_row_end(&own->bidi, text->skip, text->bytes);
    own->bytes = text->bytes - text->skip;
    own->row = (bk_view_row){.line = NO_LINE,
        .joined = text->skip,
        .bytes = own->bytes,
        .start_width = text->skip_width,
        .is_last = true};
    own->is_text = true;
    own->has_row = true;
    own->near = (bk_row_near){.is_there = false};
    row_runs_find(own, is_rough);
    (void)row_runs_turn(own);
    row_runs_place(own);
    own->is_ordered = true;
}

bool bk_row_order_is_from_right(const bk_row_order *own) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(own->base <= 1U);
    return own->base == 1U;
}

// Questions ---------------------------------------------------------------------------------------

// The run that has a byte. The end of the row is in the last one.
static uint32_t run_at(const bk_row_order *own, uint32_t at) {
    BK_ASSERT(own->is_ordered);
    uint32_t low = 0;
    uint32_t high = own->runs_count;
    while (high - low > 1U) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (own->runs[middle].start <= at) {
            low = middle;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(own->runs[low].start <= at);
    return low;
}

// From how far it is in the text to where it is on the screen, in one run.
static uint64_t run_x(const bk_row_order *own, uint32_t run, uint64_t width) {
    const uint64_t before = own->runs[run].before;
    BK_ASSERT(width >= before);
    BK_ASSERT(width <= run_after(own, run));
    const bool is_from_right = run_level(own, run) % 2U == 1U;
    return is_from_right ? run_right(own, run) - (width - before)
                         : own->runs[run].left + (width - before);
}

uint64_t bk_row_order_x(const bk_row_order *own, uint32_t at, bool *is_rough) {
    bk_row_near near = {.is_there = false};
    BK_ASSERT(own->is_ordered);
    const uint64_t x = bk_row_order_x_near(own, at, &near, is_rough);
    BK_ASSERT(near.is_there);
    return x;
}

uint64_t bk_row_order_x_near(
    const bk_row_order *own, uint32_t at, bk_row_near *near, bool *is_rough) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(is_rough != NULL);
    if (at > own->bytes) at = own->bytes;
    const uint32_t run = run_at(own, at);
    const uint64_t after = run_x(own, run, width_near(own, at, near, is_rough));
    const bool is_start = at == own->runs[run].start && run > 0;
    if (!is_start || bk_bidi_is_cut(&own->bidi, row_start(own) + at)) return after;
    const uint64_t before = run_x(own, run - 1U, run_after(own, run - 1U));
    return before < after ? before : after;
}

bk_row_order_gap bk_row_order_gap_at(const bk_row_order *own, uint32_t at, bool *is_rough) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(!own->is_text);
    if (at > own->bytes) at = own->bytes;
    const bk_line_rows *rows = &own->projection->line.rows;
    uint64_t width = 0;
    for (uint32_t index = 0; index < rows->hints_count; index += 1) {
        const bk_row_hint *hint = &rows->hints[index];
        if (hint->bytes > 0 || hint->at + hint->before != own->row.joined + at) continue;
        width += bk_hints_entry(&own->projection->hints, hint->index)->width;
    }
    const uint32_t run = run_at(own, at);
    bk_row_near near = {.is_there = false};
    const uint64_t x = run_x(own, run, width_near(own, at, &near, is_rough));
    if (run_level(own, run) % 2U == 0) return (bk_row_order_gap){.left = x, .right = x + width};
    BK_ASSERT(x >= width);
    return (bk_row_order_gap){.left = x - width, .right = x, .is_from_right = true};
}

bool bk_row_order_letter_is_from_right(const bk_row_order *own, uint32_t at) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(own->runs_count > 0);
    return run_level(own, run_at(own, at < own->bytes ? at : own->bytes)) % 2U == 1U;
}

// The run under a place of the screen, or the closest one.
static uint32_t run_under(const bk_row_order *own, uint64_t x) {
    uint32_t low = 0;
    uint32_t high = own->runs_count;
    BK_ASSERT(high > 0);
    while (high - low > 1U) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (own->runs[own->runs[middle].seen].left <= x) {
            low = middle;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low < own->runs_count);
    return own->runs[low].seen;
}

// How far a place at a side of the letters is in the text.
static uint64_t width_outside(const bk_row_order *own, uint64_t x) {
    BK_ASSERT(x < own->left || x > own->right);
    BK_ASSERT(own->is_ordered);
    if (own->base == 0) return x;
    if (x < own->left) return own->end + (own->left - x);
    const uint64_t blanks = own->row.start_width;
    return x - own->right < blanks ? blanks - (x - own->right) : 0;
}

bk_row_order_hit bk_row_order_at(const bk_row_order *own, uint64_t x, bool *is_rough) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(!own->is_text);
    BK_ASSERT(is_rough != NULL);
    const bool is_out = x < own->left || x > own->right;
    if (is_out) {
        const bool is_before = (x < own->left) == (own->base == 0);
        return (bk_row_order_hit){.at = is_before ? 0 : own->bytes,
            .width = width_outside(own, x),
            .is_past = !is_before};
    }
    const uint32_t run = run_under(own, x);
    const uint64_t left = own->runs[run].left;
    const uint64_t right = run_right(own, run);
    const uint64_t inside = x < right ? x : right;
    const bool is_from_right = run_level(own, run) % 2U == 1U;
    const uint64_t width = own->runs[run].before + (is_from_right ? right - inside : inside - left);
    const bk_row_letters letters = letters_of_row(own);
    uint32_t at = bk_row_at_width(&letters, width, is_rough);
    // What has no width is at the ends of two runs.
    if (at < own->runs[run].start) at = own->runs[run].start;
    if (at > run_end(own, run)) at = run_end(own, run);
    return (bk_row_order_hit){.at = at, .width = width};
}

// The first place of the screen with a run that starts at `left`, or after it.
static uint32_t seen_from(const bk_row_order *own, uint64_t left) {
    uint32_t low = 0;
    uint32_t high = own->runs_count;
    BK_ASSERT(high > 0);
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (own->runs[own->runs[middle].seen].left < left) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= own->runs_count);
    return low;
}

// The places of the screen that have the runs from `first` to `last`: a row may have thousands, and
// a mark is in one or two.
static void boxes_places(const bk_row_order *own, bk_row_order_boxes *walk) {
    BK_ASSERT(walk->first <= walk->last);
    BK_ASSERT(walk->last < own->runs_count);
    uint64_t left = own->right;
    uint64_t right = own->left;
    for (uint32_t run = walk->first; run <= walk->last; run += 1) {
        const uint64_t run_left = own->runs[run].left;
        if (run_left < left) left = run_left;
        if (run_right(own, run) > right) right = run_right(own, run);
    }
    walk->seen = seen_from(own, left);
    walk->seen_end = right > left ? seen_from(own, right) : walk->seen;
}

bk_row_order_boxes bk_row_order_boxes_near(
    const bk_row_order *own, bk_row_range range, bk_row_near *near, bool *is_rough) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(range.start <= range.end);
    const uint32_t end = range.end < own->bytes ? range.end : own->bytes;
    if (range.start >= end) return (bk_row_order_boxes){.seen = 0};
    bk_row_order_boxes walk = {.first = run_at(own, range.start), .last = run_at(own, end - 1U)};
    walk.start = width_near(own, range.start, near, is_rough);
    // The next question may start before this one ends, so what is near stays at the start. And a
    // run knows where it ends.
    bk_row_near ahead = *near;
    walk.end = end == run_end(own, walk.last) ? run_after(own, walk.last)
                                              : width_near(own, end, &ahead, is_rough);
    boxes_places(own, &walk);
    return walk;
}

bk_row_order_boxes bk_row_order_boxes_of(
    const bk_row_order *own, uint32_t start, uint32_t end, bool *is_rough) {
    bk_row_near near = {.is_there = false};
    BK_ASSERT(start <= end);
    BK_ASSERT(is_rough != NULL);
    return bk_row_order_boxes_near(
        own, (bk_row_range){.start = start, .end = end}, &near, is_rough);
}

// The part of a run that some letters have. False if it is none, or has no width.
static bool run_box(
    const bk_row_order *own, const bk_row_order_boxes *walk, uint32_t run, bk_row_order_box *box) {
    BK_ASSERT(walk->first <= walk->last);
    BK_ASSERT(run < own->runs_count);
    if (run < walk->first || run > walk->last) return false;
    const uint64_t before = own->runs[run].before;
    const uint64_t after = run_after(own, run);
    const uint64_t start = walk->start > before ? walk->start : before;
    const uint64_t end = walk->end < after ? walk->end : after;
    if (start >= end) return false;
    const uint64_t first = run_x(own, run, start);
    const uint64_t last = run_x(own, run, end);
    *box = (bk_row_order_box){
        .left = first < last ? first : last, .right = first < last ? last : first};
    return true;
}

bool bk_row_order_boxes_next(
    const bk_row_order *own, bk_row_order_boxes *walk, bk_row_order_box *box) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(walk->seen_end <= own->runs_count);
    bool has_box = false;
    for (; walk->seen < walk->seen_end; walk->seen += 1) {
        bk_row_order_box part;
        if (!run_box(own, walk, own->runs[walk->seen].seen, &part)) continue;
        if (has_box && part.left > box->right) break;
        if (has_box) part.left = box->left;
        *box = part;
        has_box = true;
    }
    return has_box;
}

bk_row_order_box bk_row_order_around(
    const bk_row_order *own, uint32_t start, uint32_t end, bool *is_rough) {
    BK_ASSERT(start <= end);
    BK_ASSERT(own->is_ordered);
    bk_row_order_boxes walk = bk_row_order_boxes_of(own, start, end, is_rough);
    bk_row_order_box box = {.left = 0};
    if (!bk_row_order_boxes_next(own, &walk, &box)) {
        const uint64_t x = bk_row_order_x(own, start, is_rough);
        return (bk_row_order_box){.left = x, .right = x};
    }
    const uint64_t left = box.left;
    while (bk_row_order_boxes_next(own, &walk, &box)) BK_ASSERT(box.left > left);
    return (bk_row_order_box){.left = left, .right = box.right};
}

bk_row_order_seen bk_row_order_run_seen(const bk_row_order *own, uint32_t index) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(index < own->runs_count);
    const uint32_t run = own->runs[index].seen;
    return (bk_row_order_seen){.range = {.start = own->runs[run].start, .end = run_end(own, run)},
        .left = own->runs[run].left,
        .right = run_right(own, run),
        .level = run_level(own, run)};
}

void bk_row_order_letters(const bk_row_order *own, bk_row_letter *letters, uint32_t count) {
    BK_ASSERT(letters != NULL || count == 0);
    if (count == 0) return;
    uint32_t run = run_at(own, letters[0].range.start);
    for (uint32_t index = 0; index < count; index += 1) {
        bk_row_letter *letter = &letters[index];
        while (run + 1U < own->runs_count && own->runs[run + 1U].start <= letter->range.start) {
            run += 1;
        }
        BK_ASSERT(own->runs[run].start <= letter->range.start);
        const uint64_t first = run_x(own, run, letter->left);
        const uint64_t last = run_x(own, run, letter->right);
        letter->left = first < last ? first : last;
        letter->right = first < last ? last : first;
    }
}

uint64_t bk_row_order_number(const bk_row_order *own) {
    BK_ASSERT(own->is_ordered);
    BK_ASSERT(own->runs_count > 0);
    // FNV-1a, by numbers.
    uint64_t number = 14695981039346656037ULL ^ own->base;
    for (uint32_t index = 0; index < own->runs_count; index += 1) {
        const uint64_t part = ((uint64_t)run_level(own, index) << 32U) | own->runs[index].start;
        number = (number ^ part) * 1099511628211ULL;
    }
    return number == 0 ? 1U : number;
}
