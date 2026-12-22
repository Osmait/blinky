#include "view/line_walk.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/wrapping.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The line ---------------------------------------------------------------------------------------

typedef struct line_blanks {
    uint64_t width;
    bool has_ended;
    bool has_text; // Something that is not a blank.
} line_blanks;

// True until there is something that is not a blank.
static bool blanks_add(line_blanks *blanks, const bk_wrapping_widths *widths, const uint8_t *text,
    uint32_t text_bytes) {
    BK_ASSERT(!blanks->has_text);
    BK_ASSERT(text != NULL || text_bytes == 0);
    for (uint32_t at = 0; at < text_bytes; at += 1) {
        if (text[at] != ' ' && text[at] != '\t') {
            blanks->has_text = true;
            return false;
        }
        // After a hint that is never cut, they are not the first blanks.
        if (!blanks->has_ended) {
            blanks->width += bk_wrapping_letter_width(widths, text[at], blanks->width);
        }
    }
    return true;
}

static bool blanks_add_text(
    line_blanks *blanks, const bk_line_source *source, uint32_t from, uint32_t to) {
    BK_ASSERT(from <= to);
    BK_ASSERT(to <= source->end);
    uint32_t at = from;
    while (at < to) {
        const bk_chunk chunk = bk_reader_chunk_after(source->reader, (bk_byte){at});
        const uint32_t left = to - at;
        const uint32_t bytes = chunk.size_bytes < left ? chunk.size_bytes : left;
        if (!blanks_add(blanks, &source->rules->widths, chunk.text, bytes)) return false;
        at += bytes;
    }
    return true;
}

static line_blanks source_blanks(const bk_line_source *source) {
    line_blanks blanks = {.width = 0};
    uint32_t from = source->start;
    for (uint32_t index = 0; index < source->places_count; index += 1) {
        const bk_hint_place place = source->places[index];
        BK_ASSERT(place.at >= from);
        if (!blanks_add_text(&blanks, source, from, place.at)) return blanks;
        from = place.at;
        const bk_hint_entry *entry = bk_hints_entry(source->hints, place.index);
        if (entry->width > 0) blanks.has_ended = true;
        const uint8_t *text = bk_hints_text(source->hints, place.index);
        if (!blanks_add(&blanks, &source->rules->widths, text, entry->bytes)) return blanks;
    }
    BK_ASSERT(from <= source->end);
    (void)blanks_add_text(&blanks, source, from, source->end);
    return blanks;
}

// `wrapOnEscapedLineFeeds` only looks at the lines that have a quote and a `\n`.
static bool source_has_escapes(const bk_line_source *source) {
    BK_ASSERT(source->rules->is_cutting_escaped);
    BK_ASSERT(source->start <= source->end);
    bool has_quote = false;
    bool has_escape = false;
    uint8_t last = 0;
    uint32_t at = source->start;
    while (at < source->end && !(has_quote && has_escape)) {
        const bk_chunk chunk = bk_reader_chunk_after(source->reader, (bk_byte){at});
        for (uint32_t index = 0; index < chunk.size_bytes && at < source->end; index += 1) {
            const uint8_t byte = chunk.text[index];
            has_quote = has_quote || byte == '"';
            has_escape = has_escape || (byte == 'n' && last == '\\');
            last = byte;
            at += 1;
        }
    }
    return has_quote && has_escape;
}

bk_line_source bk_line_source_open(
    const bk_line_rules *rules, const bk_reader *reader, bk_hints *hints, bk_line line) {
    BK_ASSERT(rules->widths.narrow > 0);
    BK_ASSERT(hints != NULL);
    bk_line_source source = {
        .rules = rules,
        .reader = reader,
        .hints = hints,
        .start = bk_line_start(reader, line).of[BK_SUM_BYTES],
        .end = bk_line_end(reader, line).of[BK_SUM_BYTES],
        .wrapping = {.letters = &rules->letters,
            .row_width = rules->row_width,
            .is_keeping_words = rules->is_keeping_words},
    };
    if (hints->marks.count > 0) {
        const bk_mark_range range = {.start = source.start, .end = source.end};
        source.places_count = bk_hints_find(hints, range, &source.places);
        for (uint32_t index = 0; index < source.places_count; index += 1) {
            source.hint_bytes += bk_hints_entry(hints, source.places[index].index)->bytes;
        }
    }
    if (rules->row_width == 0) return source;
    if (rules->indent != BK_WRAPPING_INDENT_NONE) {
        const line_blanks blanks = source_blanks(&source);
        if (blanks.has_text) {
            source.wrapping.start_width = bk_wrapping_start_width(
                &rules->widths, rules->indent, blanks.width, rules->row_width);
        }
    }
    if (rules->is_cutting_escaped) {
        source.wrapping.is_cutting_escaped = source_has_escapes(&source);
    }
    return source;
}

bool bk_line_is_one_row(const bk_line_source *source) {
    const bk_line_rules *rules = source->rules;
    const uint32_t bytes = source->end - source->start;
    BK_ASSERT(source->start <= source->end);
    if (rules->row_width == 0) return true;
    if (source->places_count > 0 || source->wrapping.is_cutting_escaped) return false;
    // A letter that is wide has three bytes at least, and an emoji four. So a byte is never more
    // than a narrow letter, unless it is a tab or another control letter.
    const uint64_t narrow = rules->widths.narrow;
    if (rules->widths.wide > narrow * 3U || bytes * narrow > rules->row_width) return false;
    uint64_t width = bytes * narrow;
    const uint64_t tab = narrow * rules->widths.tab_size;
    const uint64_t control = tab > rules->widths.control ? tab : rules->widths.control;
    uint32_t at = source->start;
    while (at < source->end) {
        const bk_chunk chunk = bk_reader_chunk_after(source->reader, (bk_byte){at});
        const uint32_t left = source->end - at;
        const uint32_t part = chunk.size_bytes < left ? chunk.size_bytes : left;
        BK_ASSERT(part > 0);
        uint32_t controls = 0;
        for (uint32_t index = 0; index < part; index += 1) controls += chunk.text[index] < ' ';
        width += controls * control;
        at += part;
    }
    return width <= rules->row_width;
}

// The walk ---------------------------------------------------------------------------------------

bk_line_walk bk_line_walk_begin(const bk_line_source *source) {
    BK_ASSERT(source->rules->row_width > 0);
    BK_ASSERT(source->start <= source->end);
    return (bk_line_walk){.wrapping = bk_wrapping_begin(&source->wrapping)};
}

bool bk_line_walk_is_over(const bk_line_source *source, const bk_line_walk *walk) {
    BK_ASSERT(walk->hint <= source->places_count);
    BK_ASSERT(walk->text_at <= source->end - source->start);
    return walk->hint == source->places_count && walk->text_at == source->end - source->start;
}

// Letters in a row, as many as `*letters` at most. True if a row ends, and then it stops there.
static bool walk_letters(const bk_line_source *source, bk_line_walk *walk, bk_chunk chunk,
    uint32_t *letters, bk_wrapping_cut *cut) {
    BK_ASSERT(chunk.size_bytes > 0);
    BK_ASSERT(*letters > 0);
    uint32_t at = 0;
    bool has_cut = false;
    while (at < chunk.size_bytes && *letters > 0 && !has_cut) {
        const uint8_t *text = &chunk.text[at];
        const uint32_t point = bk_utf8_point(text);
        const uint32_t width = bk_wrapping_letter_width(
            &source->rules->widths, point, walk->wrapping.visible);
        const bk_wrapping_piece piece = {
            .at = walk->at, .point = point, .visible = width, .width = width};
        has_cut = bk_wrapping_add(&walk->wrapping, &source->wrapping, &piece, cut);
        const uint32_t bytes = bk_utf8_letter_bytes(text, chunk.size_bytes - at);
        at += bytes;
        walk->at += bytes;
        *letters -= 1;
    }
    return has_cut;
}

// A hint that is as wide as the app says is one piece.
static bool walk_fixed_hint(const bk_line_source *source, bk_line_walk *walk,
    const bk_hint_entry *entry, const uint8_t *text, bk_wrapping_cut *cut) {
    BK_ASSERT(entry->width > 0);
    BK_ASSERT(walk->hint_at == 0);
    walk->hint += 1;
    // Nothing comes after it, so there is nothing to cut.
    if (entry->bytes == 0 && bk_line_walk_is_over(source, walk)) return false;
    const uint64_t visible_before = walk->wrapping.visible;
    uint64_t visible = visible_before;
    uint32_t at = 0;
    while (at < entry->bytes) {
        visible += bk_wrapping_letter_width(
            &source->rules->widths, bk_utf8_point(&text[at]), visible);
        at += bk_utf8_letter_bytes(&text[at], entry->bytes - at);
    }
    const bk_wrapping_piece piece = {
        .at = walk->at, .visible = (uint32_t)(visible - visible_before), .width = entry->width};
    walk->at += entry->bytes;
    return bk_wrapping_add(&walk->wrapping, &source->wrapping, &piece, cut);
}

static bool walk_hint(
    const bk_line_source *source, bk_line_walk *walk, uint32_t *letters, bk_wrapping_cut *cut) {
    BK_ASSERT(walk->hint < source->places_count);
    const uint32_t index = source->places[walk->hint].index;
    const bk_hint_entry *entry = bk_hints_entry(source->hints, index);
    const uint8_t *text = bk_hints_text(source->hints, index);
    if (entry->width > 0) {
        *letters -= 1;
        return walk_fixed_hint(source, walk, entry, text, cut);
    }
    BK_ASSERT(walk->hint_at < entry->bytes);
    const bk_chunk chunk = {
        .text = &text[walk->hint_at], .size_bytes = entry->bytes - walk->hint_at};
    const uint32_t before = walk->at;
    const bool has_cut = walk_letters(source, walk, chunk, letters, cut);
    walk->hint_at += walk->at - before;
    if (walk->hint_at == entry->bytes) {
        walk->hint += 1;
        walk->hint_at = 0;
    }
    return has_cut;
}

bool bk_line_walk_next(
    const bk_line_source *source, bk_line_walk *walk, uint32_t letters_max, bk_wrapping_cut *cut) {
    BK_ASSERT(letters_max > 0);
    BK_ASSERT(cut != NULL);
    const uint32_t end = source->end - source->start;
    uint32_t letters = letters_max;
    bool has_cut = false;
    while (letters > 0 && !has_cut && !bk_line_walk_is_over(source, walk)) {
        uint32_t stop = end;
        if (walk->hint < source->places_count) stop = source->places[walk->hint].at - source->start;
        if (walk->text_at == stop) {
            has_cut = walk_hint(source, walk, &letters, cut);
            continue;
        }
        bk_chunk chunk = bk_reader_chunk_after(
            source->reader, (bk_byte){source->start + walk->text_at});
        const uint32_t left = stop - walk->text_at;
        if (chunk.size_bytes > left) chunk.size_bytes = left;
        const uint32_t before = walk->at;
        has_cut = walk_letters(source, walk, chunk, &letters, cut);
        walk->text_at += walk->at - before;
    }
    return has_cut;
}
