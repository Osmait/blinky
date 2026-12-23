#include "view/line_walk.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/memory.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/widths.h"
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
    BK_ASSERT(reader != NULL);
    BK_ASSERT(line.at <= bk_reader_end(reader).of[BK_SUM_BREAKS]);
    return bk_line_source_at(rules, reader, hints, bk_reader_line(reader, line));
}

bk_line_source bk_line_source_at(
    const bk_line_rules *rules, const bk_reader *reader, bk_hints *hints, bk_line_bytes bytes) {
    BK_ASSERT(rules->widths.narrow > 0);
    BK_ASSERT(hints != NULL);
    BK_ASSERT(bytes.start <= bytes.end);
    bk_line_source source = {
        .rules = rules,
        .reader = reader,
        .hints = hints,
        .start = bytes.start,
        .end = bytes.end,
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

// The same with the widths of the app: only for a line of ASCII, when all of it is known.
static bool measured_is_one_row(const bk_line_source *source) {
    const bk_line_rules *rules = source->rules;
    const uint32_t widest = bk_widths_plain_widest(rules->letter_widths, BK_FONT_NORMAL);
    BK_ASSERT(source->start <= source->end);
    if (source->start == source->end) return true;
    if (widest == 0) return false;
    const uint64_t letter = widest > rules->widths.narrow ? widest : rules->widths.narrow;
    const uint64_t tab = (uint64_t)rules->widths.narrow * rules->widths.tab_size;
    const uint64_t control = tab > rules->widths.control ? tab : rules->widths.control;
    uint64_t width = (source->end - source->start) * letter;
    if (width > rules->row_width) return false;
    uint32_t at = source->start;
    while (at < source->end) {
        const bk_chunk chunk = bk_reader_chunk_after(source->reader, (bk_byte){at});
        const uint32_t left = source->end - at;
        const uint32_t part = chunk.size_bytes < left ? chunk.size_bytes : left;
        BK_ASSERT(part > 0);
        uint32_t controls = 0;
        uint32_t others = 0;
        for (uint32_t index = 0; index < part; index += 1) {
            controls += chunk.text[index] < ' ';
            others += chunk.text[index] >= 0x7FU;
        }
        if (others > 0) return false;
        width += controls * control;
        at += part;
    }
    return width <= rules->row_width;
}

bool bk_line_is_one_row(const bk_line_source *source) {
    const bk_line_rules *rules = source->rules;
    const uint32_t bytes = source->end - source->start;
    BK_ASSERT(source->start <= source->end);
    if (rules->row_width == 0) return true;
    if (source->places_count > 0 || source->wrapping.is_cutting_escaped) return false;
    if (rules->letter_widths != NULL) return measured_is_one_row(source);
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

bk_line_walk bk_line_walk_from(const bk_line_source *source, uint32_t text_at, uint64_t visible) {
    BK_ASSERT(text_at <= source->end - source->start);
    BK_ASSERT(source->rules->row_width > 0);
    bk_line_walk walk = {.text_at = text_at, .at = text_at};
    while (walk.hint < source->places_count &&
           source->places[walk.hint].at - source->start < text_at) {
        walk.at += bk_hints_entry(source->hints, source->places[walk.hint].index)->bytes;
        walk.hint += 1;
    }
    walk.wrapping = bk_wrapping_begin_at(&source->wrapping, walk.at, visible);
    return walk;
}

bool bk_line_walk_is_over(const bk_line_source *source, const bk_line_walk *walk) {
    BK_ASSERT(walk->hint <= source->places_count);
    BK_ASSERT(walk->text_at <= source->end - source->start);
    return walk->hint == source->places_count && walk->text_at == source->end - source->start;
}

// One letter as a person sees it, with the widths of the app.
typedef struct measured_letter {
    uint32_t point; // The first one.
    uint32_t bytes;
    uint32_t width;
} measured_letter;

uint32_t bk_line_letter_bytes(const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text_bytes > 0);
    // Nothing of ASCII joins with a letter that can be seen, and Han does not join with Han.
    if (text_bytes > 1 && text[0] >= ' ' && text[0] < 0x7FU && text[1] < 0x80U) return 1;
    const uint32_t han = BK_WIDTHS_HAN_BYTES;
    if (text_bytes >= 2U * han && bk_widths_is_han(text) && bk_widths_is_han(&text[han])) {
        return han;
    }
    bk_grapheme state = {.last = 0};
    uint32_t at = 0;
    while (at < text_bytes) {
        const bool is_other = bk_grapheme_next(&state, bk_utf8_point(&text[at]));
        if (at > 0 && is_other) break;
        at += bk_utf8_letter_bytes(&text[at], text_bytes - at);
    }
    BK_ASSERT(at <= text_bytes);
    return at;
}

// `text` has all of the letter, or as much as counts.
static uint32_t measured_width(const bk_line_rules *rules, const uint8_t *text, uint32_t text_bytes,
    uint64_t visible, bool *is_rough) {
    const uint32_t point = bk_utf8_point(text);
    BK_ASSERT(rules->letter_widths != NULL);
    BK_ASSERT(text_bytes > 0);
    const bool is_blank = point == ' ' && text_bytes == 1;
    if (point >= ' ' && !is_blank) {
        uint32_t width = 0;
        const bk_width_state state = bk_widths_find(
            rules->letter_widths, BK_FONT_NORMAL, text, text_bytes, &width);
        if (state == BK_WIDTH_KNOWN) return width;
        if (state == BK_WIDTH_MISSING) *is_rough = true;
    }
    return bk_wrapping_letter_width(&rules->widths, point, visible);
}

// The plain letters that a text starts with, all at once. Gives their bytes, or zero.
static uint32_t plain_width(
    const bk_line_rules *rules, const uint8_t *text, uint32_t text_bytes, uint64_t *width) {
    BK_ASSERT(text_bytes > 0);
    BK_ASSERT(width != NULL);
    const uint32_t narrow = rules->widths.narrow;
    if (rules->letter_widths == NULL) {
        const uint32_t bytes = bk_utf8_plain_bytes(text, text_bytes, ' ');
        *width += (uint64_t)bytes * narrow;
        return bytes;
    }
    if (text_bytes > 1 && bk_widths_is_han(text)) {
        uint32_t han = 0;
        const uint32_t letters = bk_widths_han_run(
            rules->letter_widths, text, text_bytes, UINT32_MAX, &han);
        *width += (uint64_t)letters * han;
        return letters * BK_WIDTHS_HAN_BYTES;
    }
    const uint32_t *widths = bk_widths_plain(rules->letter_widths, BK_FONT_NORMAL);
    uint32_t at = 0;
    // What comes after a letter may join with it.
    while (at + 1U < text_bytes && text[at + 1U] < 0x80U) {
        if (text[at] < ' ' || text[at] >= 0x7FU) break;
        const uint32_t own = text[at] == ' ' ? narrow : widths[text[at]];
        if (own == BK_WIDTH_UNKNOWN) break;
        *width += own;
        at += 1;
    }
    return at;
}

uint64_t bk_line_text_width(const bk_line_rules *rules, const uint8_t *text, uint32_t text_bytes,
    uint64_t visible, bool *is_rough) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    BK_ASSERT(rules->widths.narrow > 0);
    uint64_t width = visible;
    uint32_t at = 0;
    while (at < text_bytes) {
        const uint32_t taken = plain_width(rules, &text[at], text_bytes - at, &width);
        at += taken;
        if (taken > 0) continue;
        const uint8_t *letter = &text[at];
        const uint32_t left = text_bytes - at;
        if (rules->letter_widths == NULL) {
            width += bk_wrapping_letter_width(&rules->widths, bk_utf8_point(letter), width);
            at += bk_utf8_letter_bytes(letter, left);
        } else {
            const uint32_t bytes = bk_line_letter_bytes(letter, left);
            width += measured_width(rules, letter, bytes, width, is_rough);
            at += bytes;
        }
    }
    return width - visible;
}

// A letter of the text that is in several pieces. It ends before `stop` at the latest.
static measured_letter measured_read(
    const bk_line_source *source, uint32_t from, uint32_t stop, uint64_t visible, bool *is_rough) {
    uint8_t text[BK_WIDTH_TEXT_BYTES + 4U]; // The first ones, and one more code point.
    uint32_t kept = 0;
    bk_grapheme state = {.last = 0};
    uint32_t at = from;
    bool is_over = false;
    BK_ASSERT(from < stop);
    BK_ASSERT(stop <= source->end);
    while (at < stop && !is_over) {
        const bk_chunk chunk = bk_reader_chunk_after(source->reader, (bk_byte){at});
        uint32_t index = 0;
        while (index < chunk.size_bytes && at < stop && !is_over) {
            const uint8_t *letter = &chunk.text[index];
            is_over = bk_grapheme_next(&state, bk_utf8_point(letter)) && at > from;
            if (is_over) continue;
            const uint32_t bytes = bk_utf8_letter_bytes(letter, chunk.size_bytes - index);
            if (kept <= BK_WIDTH_TEXT_BYTES) {
                bk_memory_copy(&text[kept], letter, bytes);
                kept += bytes;
            }
            index += bytes;
            at += bytes;
        }
    }
    return (measured_letter){.point = bk_utf8_point(text),
        .bytes = at - from,
        .width = measured_width(source->rules, text, kept, visible, is_rough)};
}

// How many letters of Han may fit in what is left of the row.
static uint32_t han_room(const bk_widths *widths, const bk_wrapping *wrapping) {
    BK_ASSERT(widths->han_width <= BK_WRAPPING_WIDTH_MAX);
    BK_ASSERT(widths->has_han || widths->han_width == 0);
    if (widths->han_width == 0 || wrapping->width >= wrapping->row_end) return 0;
    const uint64_t room = wrapping->row_end - wrapping->width;
    // Without a division of 64 bits, that some machines do not have.
    return (room < UINT32_MAX ? (uint32_t)room : UINT32_MAX) / widths->han_width;
}

// The plain letters that a text starts with, all at once. Gives their bytes, or zero.
static uint32_t measured_run(const bk_line_source *source, bk_line_walk *walk, const uint8_t *text,
    uint32_t text_bytes, uint32_t *letters) {
    BK_ASSERT(text_bytes > 0);
    BK_ASSERT(*letters > 0);
    const bk_widths *widths = source->rules->letter_widths;
    uint32_t taken = 0;
    uint32_t size = 1;
    if (text_bytes > 1 && bk_widths_is_han(text)) {
        bk_wrapping_run run = {.text = text, .at = walk->at};
        // No more than the ones that fit, as this is asked again for each row.
        const uint32_t fit = han_room(widths, &walk->wrapping);
        run.count = bk_widths_han_run(
            widths, text, text_bytes, fit < *letters ? fit : *letters, &run.width);
        size = BK_WIDTHS_HAN_BYTES;
        // Without a width there is no end of the row to look for.
        if (run.count > 0 && run.width > 0) {
            taken = bk_wrapping_add_han(&walk->wrapping, &source->wrapping, &run);
        }
    } else {
        const bk_wrapping_plain run = {.text = text,
            .widths = bk_widths_plain(widths, BK_FONT_NORMAL),
            .space = source->rules->widths.narrow,
            .count = text_bytes < *letters ? text_bytes : *letters,
            .at = walk->at};
        taken = bk_wrapping_add_plain(&walk->wrapping, &source->wrapping, &run);
    }
    walk->at += taken * size;
    *letters -= taken;
    return taken * size;
}

// As `walk_letters`, with the widths of the app. `stop` is where the letters of the text end, or
// zero if the chunk has all of them.
static bool walk_measured(const bk_line_source *source, bk_line_walk *walk, bk_chunk chunk,
    uint32_t stop, uint32_t *letters, bk_wrapping_cut *cut) {
    BK_ASSERT(chunk.size_bytes > 0);
    BK_ASSERT(*letters > 0);
    uint32_t at = 0;
    bool has_cut = false;
    const uint32_t from = source->start + walk->text_at;
    while (at < chunk.size_bytes && *letters > 0 && !has_cut) {
        const uint8_t *text = &chunk.text[at];
        const uint32_t taken = measured_run(source, walk, text, chunk.size_bytes - at, letters);
        at += taken;
        if (taken > 0) continue;
        const uint64_t visible = walk->wrapping.visible;
        measured_letter letter = {.bytes = bk_line_letter_bytes(text, chunk.size_bytes - at)};
        if (at + letter.bytes == chunk.size_bytes && from + chunk.size_bytes < stop) {
            letter = measured_read(source, from + at, stop, visible, &walk->is_rough);
        } else {
            letter.point = bk_utf8_point(text);
            letter.width = measured_width(
                source->rules, text, letter.bytes, visible, &walk->is_rough);
        }
        const bk_wrapping_piece piece = {
            .at = walk->at, .point = letter.point, .visible = letter.width, .width = letter.width};
        has_cut = bk_wrapping_add(&walk->wrapping, &source->wrapping, &piece, cut);
        walk->has_tabs = walk->has_tabs || letter.point == '\t';
        at += letter.bytes;
        walk->at += letter.bytes;
        *letters -= 1;
    }
    return has_cut;
}

// The plain letters that a text starts with, all at once. Gives their bytes, or zero.
static uint32_t walk_run(const bk_line_source *source, bk_line_walk *walk, const uint8_t *text,
    uint32_t text_bytes, uint32_t *letters) {
    BK_ASSERT(text_bytes > 0);
    BK_ASSERT(*letters > 0);
    const bool is_han = text[0] >= 0xE4U && text[0] <= 0xE9U;
    if (text[0] >= 0x7FU && !is_han) return 0;
    const uint32_t size = is_han ? BK_WRAPPING_HAN_BYTES : 1U;
    const uint32_t count = text_bytes / size;
    const bk_wrapping_widths *widths = &source->rules->widths;
    const bk_wrapping_run run = {.text = text,
        .count = count < *letters ? count : *letters,
        .at = walk->at,
        .width = is_han ? widths->wide : widths->narrow};
    const uint32_t taken = is_han ? bk_wrapping_add_han(&walk->wrapping, &source->wrapping, &run)
                                  : bk_wrapping_add_run(&walk->wrapping, &source->wrapping, &run);
    *letters -= taken;
    walk->at += taken * size;
    return taken * size;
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
        const uint32_t left = chunk.size_bytes - at;
        const uint32_t taken = walk_run(source, walk, text, left, letters);
        if (taken > 0) {
            at += taken;
            continue;
        }
        const uint32_t point = bk_utf8_point(text);
        const uint32_t width = bk_wrapping_letter_width(
            &source->rules->widths, point, walk->wrapping.visible);
        walk->has_tabs = walk->has_tabs || point == '\t';
        const bk_wrapping_piece piece = {
            .at = walk->at, .point = point, .visible = width, .width = width};
        has_cut = bk_wrapping_add(&walk->wrapping, &source->wrapping, &piece, cut);
        const uint32_t bytes = bk_utf8_letter_bytes(text, left);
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
    walk->has_tabs = walk->has_tabs || entry->bytes > 0;
    // Nothing comes after it, so there is nothing to cut.
    if (entry->bytes == 0 && bk_line_walk_is_over(source, walk)) return false;
    const uint64_t visible = bk_line_text_width(
        source->rules, text, entry->bytes, walk->wrapping.visible, &walk->is_rough);
    const bk_wrapping_piece piece = {
        .at = walk->at, .visible = (uint32_t)visible, .width = entry->width};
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
    const bool has_cut = source->rules->letter_widths == NULL
                             ? walk_letters(source, walk, chunk, letters, cut)
                             : walk_measured(source, walk, chunk, 0, letters, cut);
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
        const bk_byte place = {source->start + walk->text_at};
        bk_chunk chunk = source->near == NULL
                             ? bk_reader_chunk_after(source->reader, place)
                             : bk_reader_chunk_near(source->reader, place, source->near);
        const uint32_t left = stop - walk->text_at;
        if (chunk.size_bytes > left) chunk.size_bytes = left;
        const uint32_t before = walk->at;
        has_cut = source->rules->letter_widths == NULL
                      ? walk_letters(source, walk, chunk, &letters, cut)
                      : walk_measured(source, walk, chunk, source->start + stop, &letters, cut);
        walk->text_at += walk->at - before;
    }
    return has_cut;
}
