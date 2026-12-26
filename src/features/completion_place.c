#include "features/completion_place.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "edit/word_at.h"
#include "features/completion_model.h"
#include "features/completion_text.h"
#include "rules/language.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PLACE_HASH 2166136261U // Of nothing (FNV-1a).

// The letters of a line before the cursor, one by one, however long the line is.
typedef struct place_walk {
    const bk_reader *reader;
    uint32_t at;
    uint32_t end;
    bk_chunk chunk;
    uint32_t used; // Of the chunk.
} place_walk;

static bool place_next(place_walk *walk, uint32_t *point, uint32_t *bytes) {
    BK_ASSERT(walk->at <= walk->end);
    BK_ASSERT(walk->used <= walk->chunk.size_bytes);
    if (walk->at == walk->end) return false;
    if (walk->used == walk->chunk.size_bytes) {
        walk->chunk = bk_reader_chunk_after(walk->reader, (bk_byte){walk->at});
        walk->used = 0;
    }
    // A piece never cuts a letter.
    const uint8_t *text = &walk->chunk.text[walk->used];
    *point = bk_utf8_point(text);
    *bytes = bk_utf8_letter_bytes(text, walk->chunk.size_bytes - walk->used);
    walk->used += *bytes;
    walk->at += *bytes;
    return true;
}

static uint32_t place_hash(uint32_t hash, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(hash != 0 || point != 0);
    return (hash ^ point) * 16777619U;
}

static bool place_is_blank(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point != '\n');
    return point == ' ' || point == '\t';
}

static place_walk place_walk_before(const bk_editor *editor, const bk_reader *reader) {
    const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[0]);
    const uint32_t cursor = (uint32_t)bk_spot_byte(reader, selection.place);
    BK_ASSERT(selection.place.column <= cursor);
    BK_ASSERT(bk_reader_is_place(reader, cursor));
    return (place_walk){.reader = reader, .at = cursor - selection.place.column, .end = cursor};
}

// The word of the place, from the line that `bk_word_at_spot` left in the room of the editor.
static void place_word(
    bk_completion_place *place, bk_editor *editor, uint32_t column, uint32_t text_from) {
    bk_word word = {.start = 0};
    BK_ASSERT(text_from <= column);
    BK_ASSERT(place->word.size == 0);
    if (bk_word_at_spot(editor, (bk_spot){.line = place->line, .column = column}, &word) != BK_OK) {
        return;
    }
    const bk_name whole = {.text = &editor->lines[word.start], .size = word.end - word.start};
    const bk_name before = {.text = whole.text, .size = column - word.start};
    BK_ASSERT(word.start <= column);
    BK_ASSERT(column <= word.end);
    place->word_start = place->column - bk_name_units(before);
    place->word_end = place->word_start + bk_name_units(whole);
    const bool is_there = word.end == column || place->word_start + 1U == place->column;
    place->is_automatic = is_there && !bk_completion_text_is_number(whole);
    if (word.start < text_from) return;
    place->word = (bk_name){.text = &place->text.text[word.start - text_from], .size = before.size};
}

bk_completion_place bk_completion_place_read(bk_editor *editor, uint8_t *room) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[0]);
    const bk_spot at = selection.place;
    const place_walk walk = place_walk_before(editor, &reader);
    BK_ASSERT(room != NULL);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_tree_sums start = bk_reader_place(&reader, (bk_byte){walk.at});
    const bk_tree_sums cursor = bk_reader_place(&reader, (bk_byte){walk.end});
    const bk_tree_sums end = bk_line_end(&reader, at.line);
    bk_completion_place place = {
        .line = at.line,
        .column = cursor.of[BK_SUM_UNITS] - start.of[BK_SUM_UNITS],
        .line_units = end.of[BK_SUM_UNITS] - start.of[BK_SUM_UNITS],
    };
    place.word_start = place.column;
    place.word_end = place.column;
    uint32_t from = 0;
    if (at.column > BK_COMPLETION_LINE_BYTES_MAX) from = at.column - BK_COMPLETION_LINE_BYTES_MAX;
    const uint32_t line_byte = walk.end - at.column;
    // The first letter may be cut, and then it is not in.
    while (from < at.column && !bk_reader_is_place(&reader, line_byte + from)) from += 1U;
    const uint32_t size = at.column - from;
    const uint64_t copied = bk_reader_copy(&reader, (bk_byte){line_byte + from}, room, size);
    BK_ASSERT(copied == size);
    place.text = (bk_name){.text = room, .size = size};
    place.word = (bk_name){.text = &room[size], .size = 0};
    place_word(&place, editor, at.column, from);
    return place;
}

void bk_completion_place_blanks(const bk_editor *editor, bk_completion_place *place) {
    const bk_reader reader = bk_document_reader(editor->document);
    place_walk walk = place_walk_before(editor, &reader);
    uint32_t point = 0;
    uint32_t bytes = 0;
    BK_ASSERT(bk_cursor_selection(&editor->cursors.cursors[0]).place.line.at == place->line.at);
    place->blanks_bytes = 0;
    place->blanks_hash = PLACE_HASH;
    while (place_next(&walk, &point, &bytes) && place_is_blank(point)) {
        place->blanks_hash = place_hash(place->blanks_hash, point);
        place->blanks_bytes += bytes;
    }
    BK_ASSERT(place->blanks_bytes <= walk.end);
}

uint32_t bk_completion_place_unit(const bk_editor *editor, bk_line line, uint32_t column) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_position position = {.line = line, .column = column};
    const bk_tree_sums place = bk_position_find(&reader, position, BK_ENCODING_UTF16);
    BK_ASSERT(line.at < bk_line_count(&reader));
    if (place.of[BK_SUM_BYTES] == bk_line_end(&reader, line).of[BK_SUM_BYTES]) return 0;
    const bk_chunk chunk = bk_reader_chunk_after(&reader, (bk_byte){place.of[BK_SUM_BYTES]});
    BK_ASSERT(chunk.size_bytes > 0);
    const uint32_t point = bk_utf8_point(chunk.text);
    if (point <= 0xFFFFU) return point;
    // Two units, and the place is the start of the letter for both of them.
    const uint32_t start = bk_line_start(&reader, line).of[BK_SUM_UNITS];
    BK_ASSERT(place.of[BK_SUM_UNITS] - start <= column);
    const bool is_second = place.of[BK_SUM_UNITS] - start < column;
    return is_second ? 0xDC00U + ((point - 0x10000U) & 0x3FFU)
                     : 0xD800U + ((point - 0x10000U) >> 10U);
}

bk_completion_prefix bk_completion_prefix_read(const bk_editor *editor) {
    const bk_reader reader = bk_document_reader(editor->document);
    place_walk walk = place_walk_before(editor, &reader);
    const uint32_t start = walk.at;
    bk_completion_prefix now = {.hash = PLACE_HASH};
    bk_completion_prefix prefix = now;
    bool is_after_blank = true;
    uint32_t point = 0;
    uint32_t bytes = 0;
    BK_ASSERT(walk.at <= walk.end);
    while (place_next(&walk, &point, &bytes)) {
        const bool is_blank = bk_letter_is_space(point);
        // The last place where a word starts.
        if (is_after_blank && !is_blank) prefix = now;
        is_after_blank = is_blank;
        now.hash = place_hash(now.hash, point);
        now.bytes += bytes;
    }
    BK_ASSERT(prefix.bytes <= walk.end - start);
    return prefix;
}

bool bk_completion_prefix_goes_on(const bk_editor *editor, const bk_completion_prefix *prefix) {
    const bk_reader reader = bk_document_reader(editor->document);
    place_walk walk = place_walk_before(editor, &reader);
    const uint32_t start = walk.at;
    uint32_t hash = PLACE_HASH;
    uint32_t point = 0;
    uint32_t bytes = 0;
    BK_ASSERT(walk.at <= walk.end);
    if (walk.end - walk.at <= prefix->bytes) return false;
    while (walk.at - start < prefix->bytes) {
        const bool has_letter = place_next(&walk, &point, &bytes);
        BK_ASSERT(has_letter);
        hash = place_hash(hash, point);
    }
    if (walk.at - start != prefix->bytes || hash != prefix->hash) return false;
    while (place_next(&walk, &point, &bytes)) {
        if (bk_letter_is_space(point)) return false;
    }
    return true;
}
