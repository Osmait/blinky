#include "language/guides.h"

#include "base/assert.h"
#include "base/units.h"
#include "language/indents.h"
#include "rules/grammar.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NOT_A_LINE UINT32_MAX

// What one call needs. The lines of a blank run are as deep as each other, so the last run is kept.
typedef struct guides_reading {
    bk_indents *indents;
    bk_reader reader;
    uint32_t lines;
    uint32_t indent_size;
    bool is_off_side;
    bool is_complete;
    uint32_t reads; // How many lines were read that nobody knew.
    bk_heads heads; // The last ones that were looked at.
    uint32_t run_first;
    uint32_t run_end;
    uint32_t run_level;
} guides_reading;

static guides_reading reading_open(bk_indents *indents, uint32_t indent_size) {
    BK_ASSERT(indents->document != NULL);
    BK_ASSERT(indent_size > 0);
    const bk_language *language = bk_indents_language(indents);
    const bk_reader reader = bk_document_reader(indents->document);
    return (guides_reading){.indents = indents,
        .reader = reader,
        .lines = bk_line_count(&reader),
        .indent_size = indent_size,
        .is_off_side = language != NULL && (language->own.flags & BK_OWN_OFF_SIDE) != 0,
        .is_complete = true};
}

static bk_head reading_head(guides_reading *reading, uint32_t line) {
    BK_ASSERT(line < reading->lines);
    if (line >= reading->indents->known) {
        return bk_indents_at(reading->indents, &reading->reader, (bk_line){line});
    }
    const bk_heads *heads = &reading->heads;
    if (heads->lines == 0 || line < heads->line || line - heads->line >= heads->lines) {
        reading->heads = bk_indents_around(reading->indents, line);
    }
    BK_ASSERT(line - heads->line < heads->lines);
    return bk_head_of(heads->of[line - heads->line]);
}

// Whether one more line may be read, if it is not known.
static bool reading_may_read(guides_reading *reading, uint32_t line) {
    BK_ASSERT(line < reading->lines);
    BK_ASSERT(reading->reads <= BK_GUIDES_READS_MAX);
    if (line < reading->indents->known) return true;
    if (reading->reads == BK_GUIDES_READS_MAX) {
        reading->is_complete = false;
        return false;
    }
    reading->reads += 1;
    return true;
}

// The closest line with text before a blank one.
static uint32_t reading_above(guides_reading *reading, uint32_t line) {
    BK_ASSERT(line < reading->lines);
    const uint32_t known = reading->indents->known;
    uint32_t at = line;
    while (at > known) {
        at -= 1;
        if (!reading_may_read(reading, at)) return NOT_A_LINE;
        if (reading_head(reading, at).kind != BK_HEAD_BLANK) return at;
    }
    if (at == 0) return NOT_A_LINE;
    BK_ASSERT(at <= known);
    if (at < known) return bk_indents_text_before(reading->indents, at);
    if (reading_head(reading, at - 1U).kind != BK_HEAD_BLANK) return at - 1U;
    return bk_indents_text_before(reading->indents, at - 1U);
}

static uint32_t reading_below(guides_reading *reading, uint32_t line) {
    BK_ASSERT(line < reading->lines);
    const uint32_t known = reading->indents->known;
    uint32_t at = line + 1U;
    if (line < known) {
        const uint32_t below = bk_indents_text_after(reading->indents, line);
        if (below != NOT_A_LINE) return below;
        at = known;
    }
    BK_ASSERT(at > line);
    for (; at < reading->lines; at += 1) {
        if (!reading_may_read(reading, at)) return NOT_A_LINE;
        if (reading_head(reading, at).kind != BK_HEAD_BLANK) return at;
    }
    return NOT_A_LINE;
}

// How many guides something so deep has, with the one that it is at.
static uint32_t level_of(const guides_reading *reading, uint32_t depth) {
    BK_ASSERT(depth <= BK_HEAD_DEPTH_MAX);
    BK_ASSERT(reading->indent_size > 0);
    return (depth / reading->indent_size) + (depth % reading->indent_size == 0 ? 0U : 1U);
}

// `_getIndentLevelForWhitespaceLine`.
static uint32_t level_between(guides_reading *reading, uint32_t above, uint32_t below) {
    BK_ASSERT(above != below || above == NOT_A_LINE);
    if (above == NOT_A_LINE || below == NOT_A_LINE) return 0;
    const uint32_t depth_above = reading_head(reading, above).depth;
    const uint32_t depth_below = reading_head(reading, below).depth;
    BK_ASSERT(above < below);
    if (depth_above < depth_below) return 1U + (depth_above / reading->indent_size);
    // They are inside of what ends below, but in a language as Python nothing says that it ends.
    const bool is_same = depth_above == depth_below || reading->is_off_side;
    return is_same ? level_of(reading, depth_below) : 1U + (depth_below / reading->indent_size);
}

static uint32_t reading_level(guides_reading *reading, uint32_t line) {
    BK_ASSERT(line < reading->lines);
    if (line >= reading->run_first && line < reading->run_end) return reading->run_level;
    const bk_head head = reading_head(reading, line);
    if (head.kind != BK_HEAD_BLANK) return level_of(reading, head.depth);
    const uint32_t above = reading_above(reading, line);
    const uint32_t below = reading_below(reading, line);
    // Without a line with text, the run goes to the end of the text, if it was seen.
    const bool is_seen = reading->is_complete;
    reading->run_first = is_seen ? 0 : line;
    reading->run_end = is_seen ? reading->lines : line + 1U;
    if (above != NOT_A_LINE) reading->run_first = above + 1U;
    if (below != NOT_A_LINE) reading->run_end = below;
    reading->run_level = level_between(reading, above, below);
    BK_ASSERT(line >= reading->run_first);
    BK_ASSERT(line < reading->run_end);
    return reading->run_level;
}

bool bk_guides_of_lines(
    bk_indents *indents, uint32_t indent_size, uint32_t first, uint32_t count, uint16_t *levels) {
    guides_reading reading = reading_open(indents, indent_size);
    BK_ASSERT(first < reading.lines);
    BK_ASSERT(count <= reading.lines - first);
    for (uint32_t at = 0; at < count; at += 1) {
        levels[at] = (uint16_t)reading_level(&reading, first + at);
    }
    return reading.is_complete;
}

// Goes on from one end of the guide while the lines are as deep. `*end` is the last one that is.
static void guide_grow(guides_reading *reading, const bk_guides_around *around, uint32_t level,
    bool goes_down, uint32_t *end) {
    BK_ASSERT(level > 0);
    BK_ASSERT(*end < reading->lines);
    const uint32_t edge = goes_down ? reading->lines - 1U : 0;
    while (*end != edge) {
        const uint32_t next = goes_down ? *end + 1U : *end - 1U;
        const uint32_t away = goes_down ? next - around->line : around->line - next;
        const bool is_out = goes_down ? next > around->last_line : next < around->first_line;
        if (away > 1 && (is_out || away > BK_GUIDES_AWAY_MAX)) return;
        if (!reading_may_read(reading, next)) return;
        if (reading_level(reading, next) < level) return;
        *end = next;
    }
}

bk_guide_active bk_guides_active(
    bk_indents *indents, uint32_t indent_size, const bk_guides_around *around) {
    guides_reading reading = reading_open(indents, indent_size);
    const uint32_t line = around->line;
    BK_ASSERT(line < reading.lines);
    const bool has_next = line + 1U < reading.lines;
    const uint32_t level = reading_level(&reading, line);
    bk_guide_active active = {.start_line = line, .end_line = line, .level = level};
    // Where something starts or ends, the guide is the one of what is inside of it.
    if (has_next && reading_level(&reading, line + 1U) == level + 1U) {
        active = (bk_guide_active){line + 1U, line + 1U, level + 1U, true};
        guide_grow(&reading, around, active.level, true, &active.end_line);
    } else if (line > 0 && reading_level(&reading, line - 1U) == level + 1U) {
        active = (bk_guide_active){line - 1U, line - 1U, level + 1U, true};
        guide_grow(&reading, around, active.level, false, &active.start_line);
    } else if (level > 0) {
        guide_grow(&reading, around, level, false, &active.start_line);
        guide_grow(&reading, around, level, true, &active.end_line);
    }
    active.is_complete = reading.is_complete;
    BK_ASSERT(active.start_line <= active.end_line);
    return active;
}
