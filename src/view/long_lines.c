#include "view/long_lines.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/units.h"
#include "text/graphemes.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The parts --------------------------------------------------------------------------------------

static bool part_is(const bk_long_line *own, uint32_t part, uint32_t flag) {
    BK_ASSERT(part < own->count);
    BK_ASSERT(flag != 0);
    return (own->flags[part] & flag) != 0;
}

static void part_rows_set(bk_long_line *own, uint32_t part, uint32_t rows) {
    BK_ASSERT(part < own->count);
    BK_ASSERT(own->rows >= own->rows_of[part]);
    own->rows = own->rows - own->rows_of[part] + rows;
    own->rows_of[part] = rows;
}

static void part_copy(bk_long_line *own, uint32_t to, uint32_t from) {
    BK_ASSERT(to != from);
    BK_ASSERT(own->flags != NULL);
    own->walks[to] = own->walks[from];
    own->widths[to] = own->widths[from];
    own->starts[to] = own->starts[from];
    own->texts[to] = own->texts[from];
    own->rows_of[to] = own->rows_of[from];
    own->flags[to] = own->flags[from];
}

// The parts from `first` up to `end` go away, and their rows too.
static void parts_remove(bk_long_line *own, uint32_t first, uint32_t end) {
    BK_ASSERT(first > 0);
    BK_ASSERT(end <= own->count);
    if (first >= end) return;
    for (uint32_t part = first; part < end; part += 1) own->rows -= own->rows_of[part];
    for (uint32_t part = end; part < own->count; part += 1) {
        part_copy(own, first + part - end, part);
    }
    own->count -= end - first;
    if (own->exact > first - 1U) own->exact = first - 1U;
}

// Something of a part changed: where it starts, its letters, or where the next one starts.
static void part_uncount(bk_long_line *own, uint32_t part) {
    BK_ASSERT(part < own->count);
    BK_ASSERT(own->exact <= own->count);
    own->flags[part] &= (uint8_t)~BK_LONG_PART_COUNTED;
    if (own->exact > part) own->exact = part;
    own->version += 1;
}

static void part_unlink(bk_long_line *own, uint32_t part) {
    BK_ASSERT(part > 0);
    if (part >= own->count) return;
    BK_ASSERT(own->exact <= own->count);
    own->flags[part] &= (uint8_t)~BK_LONG_PART_LINKED;
    if (own->exact > part - 1U) own->exact = part - 1U;
}

static void exact_move(bk_long_line *own) {
    BK_ASSERT(own->exact <= own->count);
    BK_ASSERT(part_is(own, 0, BK_LONG_PART_LINKED));
    while (own->exact < own->count && part_is(own, own->exact, BK_LONG_PART_COUNTED) &&
           (own->exact + 1U == own->count || part_is(own, own->exact + 1U, BK_LONG_PART_LINKED))) {
        own->exact += 1;
    }
}

static uint32_t rows_guess(const bk_line_source *source, uint32_t bytes) {
    const uint64_t rows_width = source->rules->row_width;
    BK_ASSERT(rows_width > 0);
    BK_ASSERT(source->rules->widths.narrow > 0);
    const uint32_t width = rows_width < UINT32_MAX ? (uint32_t)rows_width : UINT32_MAX;
    return (bytes / ((width / source->rules->widths.narrow) + 1U)) + 1U;
}

// Joins them two by two.
static void parts_halve(bk_long_line *own) {
    BK_ASSERT(own->count > 0);
    BK_ASSERT(own->part_bytes <= UINT32_MAX / 2U);
    uint32_t kept = 0;
    for (uint32_t part = 0; part < own->count; part += 2) {
        uint32_t flags = own->flags[part];
        uint32_t rows = own->rows_of[part];
        if (part + 1U < own->count) {
            const uint32_t next = own->flags[part + 1U];
            if ((next & BK_LONG_PART_LINKED) == 0) flags &= ~BK_LONG_PART_COUNTED;
            if ((next & BK_LONG_PART_COUNTED) == 0) flags &= ~BK_LONG_PART_COUNTED;
            flags |= next & (BK_LONG_PART_ROUGH | BK_LONG_PART_TABS);
            rows += own->rows_of[part + 1U];
        }
        if (kept != part) part_copy(own, kept, part);
        own->flags[kept] = (uint8_t)flags;
        own->rows_of[kept] = rows;
        kept += 1;
    }
    own->count = kept;
    own->part_bytes *= 2U;
    own->exact = 0;
    own->version += 1;
}

// Where a place of the text is in the line with its hints, before the ones that are there.
typedef struct joined_walk {
    uint32_t hint;
    uint32_t bytes;
} joined_walk;

static uint32_t joined_next(joined_walk *walk, const bk_line_source *source, uint32_t text) {
    BK_ASSERT(walk->hint <= source->places_count);
    BK_ASSERT(text <= source->end - source->start);
    while (
        walk->hint < source->places_count && source->places[walk->hint].at - source->start < text) {
        walk->bytes += bk_hints_entry(source->hints, source->places[walk->hint].index)->bytes;
        walk->hint += 1;
    }
    return text + walk->bytes;
}

// A byte of the text that is not after the start of its first row.
static uint32_t part_text_start(const bk_long_line *own, uint32_t part) {
    BK_ASSERT(part < own->count);
    if (part_is(own, part, BK_LONG_PART_GUESS)) return own->texts[part];
    const bk_line_walk *walk = &own->walks[part];
    BK_ASSERT(walk->at >= walk->wrapping.row_start);
    const uint32_t inside = walk->at - walk->wrapping.row_start;
    return own->texts[part] > inside ? own->texts[part] - inside : 0;
}

// How many guesses fit after a part, so that none is too close to the next one.
static uint32_t part_room(const bk_long_line *own, uint32_t part) {
    const bool has_next = part + 1U < own->count;
    BK_ASSERT(own->part_bytes > 0);
    BK_ASSERT(own->texts[part] <= own->text_bytes);
    // Where the next one starts is not after its letter. Almost always that is enough, and nobody
    // reads all the walks for a key.
    const uint32_t end = has_next ? own->texts[part + 1U] : own->text_bytes;
    if (end <= own->texts[part] || (end - own->texts[part]) / 3U < own->part_bytes) return 0;
    const uint32_t next = has_next ? part_text_start(own, part + 1U) : own->text_bytes;
    if (next <= own->texts[part]) return 0;
    const uint32_t fit = (next - own->texts[part]) / own->part_bytes;
    return fit < 3 ? 0 : fit - 1U;
}

static void part_split(
    bk_long_line *own, const bk_line_source *source, uint32_t part, uint32_t added) {
    BK_ASSERT(added > 0);
    BK_ASSERT(own->count + added <= own->count_max);
    for (uint32_t from = own->count; from > part + 1U; from -= 1) {
        part_copy(own, from - 1U + added, from - 1U);
    }
    own->count += added;
    const uint32_t rows = rows_guess(source, own->part_bytes);
    joined_walk walk = {.hint = 0};
    for (uint32_t index = 1; index <= added; index += 1) {
        const uint32_t text = own->texts[part] + (index * own->part_bytes);
        const uint32_t there = part + index;
        own->texts[there] = text;
        own->starts[there] = joined_next(&walk, source, text);
        own->widths[there] = 0;
        own->flags[there] = BK_LONG_PART_GUESS | BK_LONG_PART_LOOSE;
        own->rows_of[there] = rows;
        own->rows += rows;
    }
    part_uncount(own, part);
    part_unlink(own, part + added + 1U);
}

// Guesses in the parts that an edit made too long.
static void parts_fill(bk_long_line *own, const bk_line_source *source) {
    BK_ASSERT(own->text_bytes == source->end - source->start);
    BK_ASSERT(own->count <= own->count_max);
    uint32_t part = 0;
    while (part < own->count) {
        const uint32_t added = part_room(own, part);
        if (own->count + added > own->count_max) {
            // Longer ones need less room.
            parts_halve(own);
            part = 0;
            continue;
        }
        if (added > 0) part_split(own, source, part, added);
        part += added + 1U;
    }
}

// The object -------------------------------------------------------------------------------------

bk_long_lines bk_long_lines_create(bk_arena *arena, const bk_long_limits *limits) {
    BK_ASSERT(limits->parts_max == 0 || limits->parts_max >= 8);
    BK_ASSERT(limits->parts_max == 0 || limits->part_bytes > 0);
    BK_ASSERT(limits->parts_max == 0 || limits->step_rows > 0);
    bk_long_lines lines = {.limits = *limits};
    const uint64_t parts = limits->parts_max;
    for (uint32_t index = 0; parts > 0 && index < BK_LONG_LINES; index += 1) {
        bk_long_line *own = &lines.lines[index];
        own->walks = bk_arena_take(arena, sizeof(bk_line_walk) * parts, alignof(bk_line_walk));
        own->widths = bk_arena_take(arena, sizeof(uint64_t) * parts, alignof(uint64_t));
        own->starts = bk_arena_take(arena, sizeof(uint32_t) * parts, alignof(uint32_t));
        own->texts = bk_arena_take(arena, sizeof(uint32_t) * parts, alignof(uint32_t));
        own->rows_of = bk_arena_take(arena, sizeof(uint32_t) * parts, alignof(uint32_t));
        own->flags = bk_arena_take(arena, parts, alignof(uint8_t));
        own->count_max = limits->parts_max;
    }
    return lines;
}

bool bk_long_lines_has(const bk_long_lines *lines, const bk_line_source *source) {
    BK_ASSERT(source->rules->row_width > 0);
    BK_ASSERT(source->start <= source->end);
    if (lines->limits.parts_max == 0) return false;
    return source->end - source->start + source->hint_bytes >= lines->limits.line_bytes;
}

bk_long_line *bk_long_lines_find(bk_long_lines *lines, uint32_t line) {
    BK_ASSERT(lines != NULL);
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        bk_long_line *own = &lines->lines[index];
        if (own->used == 0 || own->line != line) continue;
        lines->clock += 1;
        own->used = lines->clock;
        BK_ASSERT(own->count > 0);
        return own;
    }
    return NULL;
}

// Whether it is always walked whole, or it is of nobody.
static bool line_is_short(const bk_long_lines *lines, const bk_long_line *own) {
    BK_ASSERT(own->text_bytes <= UINT32_MAX - own->hint_bytes);
    return own->used == 0 || own->text_bytes + own->hint_bytes <= lines->limits.exact_bytes;
}

bk_long_line *bk_long_lines_oldest(bk_long_lines *lines) {
    BK_ASSERT(lines->limits.parts_max > 0);
    bk_long_line *oldest = &lines->lines[0];
    for (uint32_t index = 1; index < BK_LONG_LINES; index += 1) {
        bk_long_line *own = &lines->lines[index];
        const bool is_short = line_is_short(lines, own);
        const bool is_older = own->used < oldest->used;
        if (is_short == line_is_short(lines, oldest) ? is_older : is_short) oldest = own;
    }
    BK_ASSERT(oldest->walks != NULL);
    return oldest;
}

void bk_long_lines_open(bk_long_lines *lines, bk_long_line *own, const bk_line_source *source,
    uint32_t line, uint32_t rows) {
    const uint32_t bytes = source->end - source->start;
    // Half of them are for what is added later.
    const uint32_t parts = lines->limits.parts_max / 2U;
    BK_ASSERT(parts > 0);
    BK_ASSERT(bk_long_lines_has(lines, source));
    lines->clock += 1;
    own->used = lines->clock;
    own->start_width = source->wrapping.start_width;
    own->is_cutting_escaped = source->wrapping.is_cutting_escaped;
    own->version += 1;
    own->line = line;
    own->text_bytes = bytes;
    own->hint_bytes = source->hint_bytes;
    own->is_edited = false;
    own->part_bytes = lines->limits.part_bytes;
    while (bytes / own->part_bytes >= parts) own->part_bytes *= 2U;
    // The last one has what is left.
    const uint32_t count = bytes / own->part_bytes;
    own->count = count > 0 ? count : 1U;
    own->exact = 0;
    own->rows = 0;
    const bool is_known = rows >= own->count;
    const uint32_t each = is_known ? rows / own->count : rows_guess(source, own->part_bytes);
    uint32_t rest = is_known ? rows % own->count : 0;
    joined_walk walk = {.hint = 0};
    for (uint32_t part = 0; part < own->count; part += 1) {
        const uint32_t text = part * own->part_bytes;
        own->texts[part] = text;
        own->starts[part] = part == 0 ? 0 : joined_next(&walk, source, text);
        own->widths[part] = 0;
        own->flags[part] = part == 0 ? BK_LONG_PART_LINKED
                                     : BK_LONG_PART_GUESS | BK_LONG_PART_LOOSE;
        own->rows_of[part] = each + (rest > 0 ? 1U : 0U);
        own->rows += own->rows_of[part];
        if (rest > 0) rest -= 1;
    }
    own->walks[0] = bk_line_walk_begin(source);
}

bool bk_long_line_is_of(const bk_long_line *own, const bk_line_source *source) {
    BK_ASSERT(own->used > 0);
    BK_ASSERT(own->text_bytes == source->end - source->start);
    return own->hint_bytes == source->hint_bytes &&
           own->start_width == source->wrapping.start_width &&
           own->is_cutting_escaped == source->wrapping.is_cutting_escaped;
}

bool bk_long_line_is_exact(const bk_long_line *own) {
    BK_ASSERT(own->used > 0);
    BK_ASSERT(own->exact <= own->count);
    return own->exact == own->count && !own->is_edited;
}

void bk_long_line_clear(bk_long_line *own) {
    BK_ASSERT(own != NULL);
    own->used = 0;
    own->count = 0;
    own->version += 1;
    BK_ASSERT(own->version > 0);
}

void bk_long_lines_clear(bk_long_lines *lines) {
    BK_ASSERT(lines != NULL);
    BK_ASSERT(BK_LONG_LINES > 0);
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        bk_long_line_clear(&lines->lines[index]);
    }
}

// Walking ----------------------------------------------------------------------------------------

uint32_t bk_long_line_rows_before(const bk_long_line *own, uint32_t part) {
    BK_ASSERT(part <= own->count);
    uint32_t rows = 0;
    for (uint32_t before = 0; before < part; before += 1) rows += own->rows_of[before];
    BK_ASSERT(rows <= own->rows);
    return rows;
}

bk_line_walk bk_long_line_walk(
    const bk_long_line *own, const bk_line_source *source, uint32_t part) {
    BK_ASSERT(!part_is(own, part, BK_LONG_PART_LOOSE));
    if (part_is(own, part, BK_LONG_PART_GUESS)) {
        return bk_line_walk_from(source, own->texts[part], own->widths[part]);
    }
    bk_line_walk walk = own->walks[part];
    const uint32_t moved = own->starts[part] - walk.wrapping.row_start;
    const uint64_t wider = own->widths[part] - walk.wrapping.row_visible;
    walk.text_at = own->texts[part];
    walk.at += moved;
    walk.wrapping.row_start += moved;
    walk.wrapping.visible += wider;
    walk.wrapping.row_visible += wider;
    if (walk.wrapping.good != 0) {
        walk.wrapping.good += moved;
        walk.wrapping.good_visible += wider;
    }
    walk.is_rough = false;
    walk.has_tabs = false;
    BK_ASSERT(walk.at >= walk.text_at);
    return walk;
}

// Whether what comes after two walks is cut in the same places. The visible widths are apart.
static bool walk_is_same(const bk_line_walk *a, const bk_line_walk *b) {
    const bk_wrapping *one = &a->wrapping;
    const bk_wrapping *other = &b->wrapping;
    if (a->at != b->at || a->text_at != b->text_at) return false;
    if (a->hint != b->hint || a->hint_at != b->hint_at) return false;
    if (one->row_start != other->row_start || one->good != other->good) return false;
    BK_ASSERT(one->row_start <= a->at);
    BK_ASSERT(other->row_start <= b->at);
    if (one->row_end - one->width != other->row_end - other->width) return false;
    if (one->visible - one->row_visible != other->visible - other->row_visible) return false;
    if (one->good != 0) {
        if (one->width - one->good_width != other->width - other->good_width) return false;
        if (one->visible - one->good_visible != other->visible - other->good_visible) return false;
    }
    if (one->last != other->last || one->last_class != other->last_class) return false;
    return one->escapes == other->escapes && one->is_escape_inside == other->is_escape_inside;
}

// Everything from a part on, up to the next one that nobody linked, is as wide as before when what
// is before it is so much wider. Then its walks are right after moving them.
static bool widths_move(
    bk_long_line *own, const bk_line_source *source, uint32_t part, uint64_t wider) {
    BK_ASSERT(part < own->count);
    if (wider == 0) return true;
    const bk_wrapping_widths *widths = &source->rules->widths;
    // A width of zero after the stop that is `wider` away, forwards or backwards.
    const uint64_t distance = wider > UINT64_MAX / 2U ? 0U - wider : wider;
    const uint32_t stop = widths->narrow * widths->tab_size;
    BK_ASSERT(stop > 0);
    const bool is_stop = bk_wrapping_letter_width(widths, '\t', distance) == stop;
    for (uint32_t at = part; !is_stop && at < own->count; at += 1) {
        if (at > part && !part_is(own, at, BK_LONG_PART_LINKED)) break;
        const bool is_plain = part_is(own, at, BK_LONG_PART_COUNTED) &&
                              !part_is(own, at, BK_LONG_PART_TABS);
        if (!is_plain) return false;
    }
    for (uint32_t at = part; at < own->count; at += 1) {
        if (at > part && !part_is(own, at, BK_LONG_PART_LINKED)) break;
        own->widths[at] += wider;
    }
    return true;
}

// The part after `part` starts where its walk ended, with so many rows in the middle.
static void part_link(bk_long_line *own, const bk_line_source *source, uint32_t part,
    const bk_line_walk *walk, uint32_t rows) {
    const uint32_t next = part + 1U;
    const uint32_t start = walk->wrapping.row_start;
    BK_ASSERT(next < own->count);
    BK_ASSERT(start > own->starts[part]);
    uint32_t end = next;
    while (end < own->count && own->starts[end] <= start) end += 1;
    // The last one of the ones that are behind is this one now.
    const bool is_there = end > next && own->starts[end - 1U] == start &&
                          !part_is(own, end - 1U, BK_LONG_PART_GUESS);
    if (end > next + 1U) parts_remove(own, next, end - 1U);
    // A letter may be longer than a part. The guesses in it are before the next letter of this
    // walk, and who looks for the part of an edit needs the texts in order.
    end = next + 1U;
    while (end < own->count && own->texts[end] < walk->text_at) end += 1;
    const bool has_inside = end > next + 1U;
    parts_remove(own, next + 1U, end);
    bool is_same = false;
    if (is_there && !has_inside) {
        const bk_line_walk before = bk_long_line_walk(own, source, next);
        const uint64_t wider = walk->wrapping.row_visible - before.wrapping.row_visible;
        is_same = walk_is_same(&before, walk) && widths_move(own, source, next, wider);
    }
    part_rows_set(own, part, rows);
    if (!is_same) {
        own->walks[next] = *walk;
        own->widths[next] = walk->wrapping.row_visible;
        own->starts[next] = start;
        own->texts[next] = walk->text_at;
        own->flags[next] = 0;
        part_uncount(own, next);
        part_unlink(own, next + 1U);
    }
    own->flags[next] |= BK_LONG_PART_LINKED;
}

static void part_counted(bk_long_line *own, uint32_t part, const bk_line_walk *walk) {
    BK_ASSERT(part < own->count);
    uint32_t flags = own->flags[part] & ~(uint32_t)(BK_LONG_PART_ROUGH | BK_LONG_PART_TABS);
    flags |= BK_LONG_PART_COUNTED;
    if (walk->is_rough) flags |= BK_LONG_PART_ROUGH;
    if (walk->has_tabs) flags |= BK_LONG_PART_TABS;
    own->flags[part] = (uint8_t)flags;
    own->version += 1;
    BK_ASSERT(own->rows_of[part] > 0);
}

// Counts a part whose start is right, and puts the next one where its walk ends: at the row that
// starts closest to where it was. Gives its rows.
static uint32_t part_follow(bk_long_line *own, const bk_line_source *source, uint32_t part) {
    const bool has_next = part + 1U < own->count;
    const uint32_t goal = has_next ? own->starts[part + 1U] : UINT32_MAX;
    BK_ASSERT(goal > own->starts[part]);
    bk_line_walk walk = bk_long_line_walk(own, source, part);
    bk_line_walk before = walk;
    uint32_t rows = 1;
    bk_wrapping_cut cut = {.at = 0};
    bool is_over = false;
    while (!is_over && cut.at < goal) {
        before = walk;
        is_over = !bk_line_walk_next(source, &walk, UINT32_MAX, &cut);
        if (!is_over) rows += 1;
    }
    BK_ASSERT(is_over || walk.wrapping.row_start >= goal);
    if (is_over) {
        // No row starts after it.
        parts_remove(own, part + 1U, own->count);
        part_rows_set(own, part, rows);
    } else {
        rows -= 1U;
        const uint32_t start = before.wrapping.row_start;
        if (start > own->starts[part] && goal - start < cut.at - goal) {
            before.is_rough = walk.is_rough;
            before.has_tabs = walk.has_tabs;
            walk = before;
            rows -= 1U;
        }
        part_link(own, source, part, &walk, rows);
    }
    part_counted(own, part, &walk);
    return rows;
}

void bk_long_line_step(bk_long_line *own, const bk_line_source *source, uint32_t rows_max) {
    BK_ASSERT(own->used > 0);
    BK_ASSERT(rows_max > 0);
    if (own->is_edited) parts_fill(own, source);
    own->is_edited = false;
    uint32_t rows = 0;
    exact_move(own);
    while (own->exact < own->count && rows < rows_max) {
        rows += part_follow(own, source, own->exact);
        exact_move(own);
    }
}

// Looking ----------------------------------------------------------------------------------------

// Moves a guess to the start of its letter, before anybody looks at it. It goes away if another
// part starts there.
static void part_settle(bk_long_line *own, const bk_line_source *source, uint32_t part) {
    BK_ASSERT(part > 0);
    BK_ASSERT(part_is(own, part, BK_LONG_PART_LOOSE));
    bk_byte place = {source->start + own->texts[part]};
    // It may be in the middle of a code point, which has four bytes at most.
    while (!bk_reader_is_place(source->reader, place.at)) place.at -= 1;
    BK_ASSERT(place.at >= source->start);
    const uint32_t text = bk_grapheme_start(source->reader, place).at - source->start;
    joined_walk walk = {.hint = 0};
    const uint32_t start = joined_next(&walk, source, text);
    if (start <= own->starts[part - 1U] || text <= own->texts[part - 1U]) {
        parts_remove(own, part, part + 1U);
        part_uncount(own, part - 1U);
        part_unlink(own, part);
        return;
    }
    own->texts[part] = text;
    own->starts[part] = start;
    own->widths[part] = (uint64_t)start * source->rules->widths.narrow;
    own->flags[part] &= (uint8_t)~BK_LONG_PART_LOOSE;
    own->version += 1;
}

// Counts the rows of a part up to where the next one starts, right or not.
static void part_count(bk_long_line *own, const bk_line_source *source, uint32_t part) {
    const uint32_t goal = part + 1U < own->count ? own->starts[part + 1U] : UINT32_MAX;
    BK_ASSERT(!part_is(own, part, BK_LONG_PART_COUNTED));
    BK_ASSERT(goal > own->starts[part]);
    bk_line_walk walk = bk_long_line_walk(own, source, part);
    uint32_t rows = 0;
    bk_wrapping_cut cut = {.at = 0};
    bool is_over = false;
    while (!is_over && cut.at < goal) {
        is_over = !bk_line_walk_next(source, &walk, UINT32_MAX, &cut);
        rows += 1;
    }
    if (!is_over && cut.at == goal) {
        part_link(own, source, part, &walk, rows);
    } else {
        part_rows_set(own, part, rows);
    }
    part_counted(own, part, &walk);
    exact_move(own);
}

static uint32_t part_find(const bk_long_line *own, const bk_long_goal *goal) {
    BK_ASSERT(own->count > 0);
    BK_ASSERT(own->starts[0] == 0);
    if (goal->is_row) {
        uint32_t before = 0;
        for (uint32_t part = 0; part < own->count; part += 1) {
            before += own->rows_of[part];
            if (goal->row < before) return part;
        }
        return own->count - 1U;
    }
    const uint32_t joined = goal->is_left && goal->joined > 0 ? goal->joined - 1U : goal->joined;
    uint32_t low = 0;
    uint32_t high = own->count - 1U;
    while (low < high) {
        const uint32_t middle = low + ((high - low + 1U) / 2U);
        if (own->starts[middle] <= joined) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    return low;
}

uint32_t bk_long_line_part(
    bk_long_line *own, const bk_line_source *source, const bk_long_goal *goal) {
    BK_ASSERT(own->used > 0);
    BK_ASSERT(!own->is_edited);
    // Each turn but the last one settles a part, or counts one.
    while (true) {
        const uint32_t part = part_find(own, goal);
        const uint32_t next = part + 1U;
        if (part_is(own, part, BK_LONG_PART_LOOSE)) {
            part_settle(own, source, part);
        } else if (next < own->count && part_is(own, next, BK_LONG_PART_LOOSE)) {
            part_settle(own, source, next);
        } else if (!part_is(own, part, BK_LONG_PART_COUNTED)) {
            part_count(own, source, part);
        } else {
            return part;
        }
    }
}

// Changes ----------------------------------------------------------------------------------------

static void line_edit(bk_long_line *own, const bk_long_change *change) {
    BK_ASSERT(change->start <= change->end_old);
    BK_ASSERT(change->hint_bytes >= 0 || own->hint_bytes >= 0U - (uint32_t)change->hint_bytes);
    BK_ASSERT(change->end_old <= own->text_bytes);
    // The letter after a walk is read to know where the one before ends.
    uint32_t low = 0;
    uint32_t high = own->count - 1U;
    while (low < high) {
        const uint32_t middle = low + ((high - low + 1U) / 2U);
        if (own->texts[middle] < change->start) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    uint32_t end = low + 1U;
    while (end < own->count && part_text_start(own, end) <= change->end_old) end += 1;
    const uint32_t rows = own->rows;
    parts_remove(own, low + 1U, end);
    // What they had is a better guess than nothing.
    part_rows_set(own, low, own->rows_of[low] + rows - own->rows);
    const uint32_t moved = change->end_new - change->end_old;
    for (uint32_t part = low + 1U; part < own->count; part += 1) {
        own->starts[part] += moved + (uint32_t)change->hint_bytes;
        own->texts[part] += moved;
        // They start after it. A guess counts the hints when somebody looks at it.
        if (part_is(own, part, BK_LONG_PART_GUESS)) continue;
        BK_ASSERT(change->hints >= 0 || own->walks[part].hint > 0);
        own->walks[part].hint += (uint32_t)change->hints;
    }
    own->text_bytes += moved;
    own->hint_bytes += (uint32_t)change->hint_bytes;
    own->is_edited = true;
    part_uncount(own, low);
    part_unlink(own, low + 1U);
}

bool bk_long_lines_has_in(const bk_long_lines *lines, uint32_t first, uint32_t last) {
    BK_ASSERT(lines != NULL);
    BK_ASSERT(first <= last);
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        const bk_long_line *own = &lines->lines[index];
        if (own->used > 0 && own->line >= first && own->line <= last) return true;
    }
    return false;
}

void bk_long_lines_change(bk_long_lines *lines, const bk_long_change *change) {
    BK_ASSERT(change->start <= change->end_old);
    BK_ASSERT(change->start <= change->end_new);
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        bk_long_line *own = &lines->lines[index];
        if (own->used == 0 || own->line < change->line) continue;
        if (own->line > change->line + change->lines_removed) {
            own->line = own->line - change->lines_removed + change->lines_added;
        } else if (change->lines_removed > 0 || change->lines_added > 0) {
            bk_long_line_clear(own);
        } else {
            line_edit(own, change);
        }
    }
}

bool bk_long_line_is_rough(const bk_long_line *own) {
    BK_ASSERT(own->used > 0);
    BK_ASSERT(own->count > 0);
    for (uint32_t part = 0; part < own->count; part += 1) {
        if (part_is(own, part, BK_LONG_PART_ROUGH)) return true;
    }
    return false;
}

void bk_long_line_rough_forget(bk_long_line *own) {
    BK_ASSERT(own->used > 0);
    BK_ASSERT(own->count > 0);
    for (uint32_t part = 0; part < own->count; part += 1) {
        if (!part_is(own, part, BK_LONG_PART_ROUGH)) continue;
        own->flags[part] &= (uint8_t)~BK_LONG_PART_ROUGH;
        part_uncount(own, part);
        part_unlink(own, part + 1U);
    }
}
