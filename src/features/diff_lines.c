#include "features/diff_lines.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "features/diff_side.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// FNV-1a, with a code point in each step.
#define HASH_START 0xCBF29CE484222325U
#define HASH_TIMES 0x100000001B3U

// Texts that somebody wants the number of: a line of a side, with its blanks or without them. Each
// one has a name, which is never zero, and the number is the name of the first one that is equal.
typedef struct lines_name {
    uint32_t side;
    uint32_t line;
    bool is_whole;
} lines_name;

static uint32_t name_pack(lines_name name) {
    BK_ASSERT(name.side < BK_DIFF_SIDES);
    BK_ASSERT(name.line < BK_DIFF_LINES_MAX);
    return ((name.line << 2U) | (name.side << 1U) | (name.is_whole ? 1U : 0U)) + 1U;
}

static lines_name name_unpack(uint32_t packed) {
    BK_ASSERT(packed > 0);
    const uint32_t bits = packed - 1U;
    const lines_name name = {
        .side = (bits >> 1U) & 1U, .line = bits >> 2U, .is_whole = (bits & 1U) != 0};
    BK_ASSERT(name.line < BK_DIFF_LINES_MAX);
    return name;
}

bk_diff_lines bk_diff_lines_create(bk_arena *arena, uint32_t lines_max) {
    BK_ASSERT(lines_max > 0);
    BK_ASSERT(lines_max <= BK_DIFF_LINES_MAX);
    bk_diff_lines lines = {.lines_max = lines_max, .side = BK_DIFF_SIDES};
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        lines.texts[side].lines = bk_arena_take(
            arena, (uint64_t)lines_max * sizeof(bk_diff_line), alignof(bk_diff_line));
    }
    return lines;
}

uint32_t bk_diff_lines_slots(uint32_t lines_max) {
    BK_ASSERT(lines_max > 0);
    BK_ASSERT(lines_max <= BK_DIFF_LINES_MAX);
    // Each line may bring two texts that nobody had, and there is always an empty place.
    const uint64_t names_max = (uint64_t)lines_max * BK_DIFF_SIDES * 2U;
    uint64_t slots = 8;
    for (uint32_t step = 0; step < 32U && slots * 4U < names_max * 5U; step += 1) slots *= 2U;
    BK_ASSERT(slots > names_max);
    BK_ASSERT(slots <= (uint64_t)1 << 31U);
    return (uint32_t)slots;
}

void bk_diff_lines_open(bk_diff_lines *lines, const bk_reader *original, const bk_reader *modified,
    bk_diff_slot *slots) {
    lines->texts[BK_DIFF_ORIGINAL].reader = *original;
    lines->texts[BK_DIFF_MODIFIED].reader = *modified;
    BK_ASSERT(bk_line_count(original) <= lines->lines_max);
    BK_ASSERT(bk_line_count(modified) <= lines->lines_max);
    lines->texts[BK_DIFF_ORIGINAL].count = 0;
    lines->texts[BK_DIFF_MODIFIED].count = 0;
    lines->slots = slots;
    lines->slots_max = bk_diff_lines_slots(lines->lines_max);
    bk_memory_zero(slots, (uint64_t)lines->slots_max * sizeof(bk_diff_slot));
    lines->side = BK_DIFF_ORIGINAL;
    lines->at = 0;
    lines->reading = (bk_diff_reading){.hash_whole = HASH_START, .hash_text = HASH_START};
}

uint32_t bk_diff_text_line_end(const bk_diff_text *text, uint32_t line) {
    BK_ASSERT(line < text->count);
    if (line + 1U < text->count) return text->lines[line + 1U].start_bytes - 1U;
    const uint32_t end = bk_reader_end(&text->reader).of[BK_SUM_BYTES];
    BK_ASSERT(end >= text->lines[line].start_bytes);
    return end;
}

bk_diff_side bk_diff_text_side(const bk_diff_text *text) {
    BK_ASSERT(text->lines != NULL);
    BK_ASSERT(text->count > 0);
    return (bk_diff_side){.lines = text->lines, .count = text->count};
}

// Equal lines
// ---------------------------------------------------------------------------------------

static bool text_is_equal(const bk_reader *first, uint32_t at_first, const bk_reader *second,
    uint32_t at_second, uint32_t size_bytes) {
    bk_chunk chunk = {.size_bytes = 0};
    bk_chunk other = {.size_bytes = 0};
    uint32_t done = 0;
    while (done < size_bytes) {
        if (chunk.size_bytes == 0) chunk = bk_reader_chunk_after(first, (bk_byte){at_first + done});
        if (other.size_bytes == 0)
            other = bk_reader_chunk_after(second, (bk_byte){at_second + done});
        BK_ASSERT(chunk.size_bytes > 0);
        // The text that is compared is not all there.
        if (other.size_bytes == 0) return false;
        uint32_t bytes = size_bytes - done;
        if (bytes > chunk.size_bytes) bytes = chunk.size_bytes;
        if (bytes > other.size_bytes) bytes = other.size_bytes;
        if (!bk_memory_is_equal(chunk.text, other.text, bytes)) return false;
        chunk = (bk_chunk){.text = &chunk.text[bytes], .size_bytes = chunk.size_bytes - bytes};
        other = (bk_chunk){.text = &other.text[bytes], .size_bytes = other.size_bytes - bytes};
        done += bytes;
    }
    BK_ASSERT(done == size_bytes);
    return true;
}

static uint32_t name_units(const bk_diff_lines *lines, lines_name name) {
    const bk_diff_line *line = &lines->texts[name.side].lines[name.line];
    BK_ASSERT(name.line < lines->lines_max);
    BK_ASSERT(line->text_units <= line->units);
    return name.is_whole ? line->units : line->text_units;
}

static uint32_t name_start(const bk_diff_lines *lines, lines_name name) {
    const bk_diff_line *line = &lines->texts[name.side].lines[name.line];
    BK_ASSERT(name.line < lines->lines_max);
    BK_ASSERT(name.side < BK_DIFF_SIDES);
    return line->start_bytes + (name.is_whole ? 0 : line->text_start_bytes);
}

// The number of a text: the name of the first one that is equal, which may be this one.
static uint32_t lines_number(
    bk_diff_lines *lines, lines_name name, uint64_t hash_long, uint32_t size_bytes) {
    const uint32_t hash = (uint32_t)(hash_long ^ (hash_long >> 32U));
    const uint32_t mask = lines->slots_max - 1U;
    const uint32_t units = name_units(lines, name);
    const uint32_t start = name_start(lines, name);
    BK_ASSERT((lines->slots_max & mask) == 0);
    for (uint32_t step = 0; step < lines->slots_max; step += 1) {
        bk_diff_slot *slot = &lines->slots[(hash + step) & mask];
        if (slot->name == 0) {
            *slot = (bk_diff_slot){.hash = hash, .name = name_pack(name)};
            return slot->name;
        }
        if (slot->hash != hash) continue;
        const lines_name other = name_unpack(slot->name);
        if (name_units(lines, other) != units) continue;
        const bool is_equal = text_is_equal(&lines->texts[name.side].reader, start,
            &lines->texts[other.side].reader, name_start(lines, other), size_bytes);
        if (is_equal) return slot->name;
    }
    BK_ASSERT(false);
    return 0;
}

// Reading
// -------------------------------------------------------------------------------------------

static void line_end(bk_diff_lines *lines) {
    bk_diff_text *text = &lines->texts[lines->side];
    const bk_diff_reading *reading = &lines->reading;
    BK_ASSERT(text->count < lines->lines_max);
    const uint32_t line = text->count;
    const uint32_t size_bytes = lines->at - reading->line.start_bytes;
    bk_diff_line *made = &text->lines[line];
    *made = reading->line;
    if (reading->has_text) {
        made->text_units = reading->text_end_units - reading->text_start_units;
    } else {
        made->text_units = 0;
        made->text_start_bytes = size_bytes;
    }
    const uint32_t text_bytes = reading->has_text ? reading->text_end_bytes - made->text_start_bytes
                                                  : 0;
    BK_ASSERT(text_bytes <= size_bytes);
    const lines_name name = {.side = lines->side, .line = line};
    made->text = lines_number(
        lines, name, reading->has_text ? reading->hash_text_end : HASH_START, text_bytes);
    made->whole = made->text;
    if (made->text_units != made->units) {
        const lines_name whole = {.side = lines->side, .line = line, .is_whole = true};
        made->whole = lines_number(lines, whole, reading->hash_whole, size_bytes);
    }
    text->count += 1;
}

static void reading_start(bk_diff_lines *lines) {
    BK_ASSERT(lines->side < BK_DIFF_SIDES);
    BK_ASSERT(lines->at <= bk_reader_end(&lines->texts[lines->side].reader).of[BK_SUM_BYTES]);
    lines->reading = (bk_diff_reading){
        .hash_whole = HASH_START, .hash_text = HASH_START, .line = {.start_bytes = lines->at}};
}

static void reading_add(bk_diff_reading *reading, uint32_t letter, uint32_t end_bytes) {
    const uint32_t units = letter > UINT16_MAX ? 2U : 1U;
    bk_diff_line *line = &reading->line;
    BK_ASSERT(letter != '\n');
    BK_ASSERT(end_bytes > 0);
    reading->hash_whole = (reading->hash_whole ^ letter) * HASH_TIMES;
    const bool is_blank = bk_diff_letter_is_blank(letter);
    if (!reading->has_text && !is_blank) {
        reading->has_text = true;
        reading->text_start_units = line->units;
    }
    if (!reading->has_text) {
        const bool is_indentation = letter == ' ' || letter == '\t';
        if (is_indentation && line->indentation == line->units) line->indentation += 1;
        line->text_start_bytes = end_bytes;
    } else {
        reading->hash_text = (reading->hash_text ^ letter) * HASH_TIMES;
    }
    line->units += units;
    if (is_blank) return;
    reading->hash_text_end = reading->hash_text;
    reading->text_end_units = line->units;
    reading->text_end_bytes = end_bytes;
    if (line->marks < BK_DIFF_LINE_MARKS_MAX) line->marks += units;
}

// One piece of the text that is being read, or a part of it.
static void lines_read(bk_diff_lines *lines, bk_chunk chunk) {
    uint32_t at = 0;
    BK_ASSERT(chunk.size_bytes > 0);
    while (at < chunk.size_bytes) {
        const uint8_t byte = chunk.text[at];
        if (byte == '\n') {
            line_end(lines);
            at += 1;
            lines->at += 1;
            reading_start(lines);
            continue;
        }
        const uint32_t bytes = byte < 0x80U
                                   ? 1U
                                   : bk_utf8_letter_bytes(&chunk.text[at], chunk.size_bytes - at);
        BK_ASSERT(bytes > 0);
        const uint32_t letter = byte < 0x80U ? byte : bk_utf8_point(&chunk.text[at]);
        at += bytes;
        lines->at += bytes;
        reading_add(&lines->reading, letter, lines->at - lines->reading.line.start_bytes);
    }
}

bool bk_diff_lines_run(bk_diff_lines *lines, uint32_t *work) {
    BK_ASSERT(lines->slots != NULL);
    BK_ASSERT(lines->side <= BK_DIFF_SIDES);
    while (lines->side < BK_DIFF_SIDES) {
        bk_diff_text *text = &lines->texts[lines->side];
        bk_chunk chunk = bk_reader_chunk_after(&text->reader, (bk_byte){lines->at});
        if (chunk.size_bytes == 0) {
            line_end(lines);
            BK_ASSERT(text->count == bk_line_count(&text->reader));
            lines->side += 1;
            lines->at = 0;
            if (lines->side < BK_DIFF_SIDES) reading_start(lines);
            continue;
        }
        if (*work == 0) return false;
        if (chunk.size_bytes > *work) {
            // A part of it, up to the end of a letter.
            uint32_t bytes = *work;
            while (bytes < chunk.size_bytes && bk_utf8_is_tail(chunk.text[bytes])) bytes += 1;
            chunk.size_bytes = bytes;
        }
        lines_read(lines, chunk);
        (void)bk_diff_work_take(work, chunk.size_bytes);
    }
    return true;
}
