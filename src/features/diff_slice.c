#include "features/diff_slice.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/grapheme.h"
#include "base/memory.h"
#include "base/units.h"
#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "text/graphemes.h"
#include "text/letters.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Below this one, no letter joins the one before it.
#define LETTER_JOINING_MIN 0x300U
#define PAIR_FIRST 0xD800U
#define PAIR_SECOND 0xDC00U
#define PAIR_END 0xE000U

bk_diff_slice bk_diff_slice_create(bk_arena *arena, uint32_t units_max, uint32_t lines_max) {
    BK_ASSERT(units_max > 0);
    BK_ASSERT(lines_max > 0);
    BK_ASSERT(units_max < UINT32_MAX / 4U);
    return (bk_diff_slice){
        .letters = bk_arena_take(arena, (uint64_t)units_max * sizeof(uint16_t), alignof(uint16_t)),
        // One more: the start of the line after the last one, and the end of the one before.
        .starts = bk_arena_take(
            arena, ((uint64_t)lines_max + 1U) * sizeof(uint32_t), alignof(uint32_t)),
        .cuts = bk_arena_take(arena, ((uint64_t)units_max / 8U) + 1U, 1),
        .units_max = units_max,
        .lines_max = lines_max + 1U,
    };
}

bk_diff_slice_kind bk_diff_slice_kind_of(
    const bk_diff_text *original, const bk_diff_text *modified, const bk_diff_pair *lines) {
    const bk_diff_range first = lines->of[BK_DIFF_ORIGINAL];
    const bk_diff_range second = lines->of[BK_DIFF_MODIFIED];
    BK_ASSERT(first.end <= original->count);
    BK_ASSERT(second.end <= modified->count);
    if (first.end < original->count && second.end < modified->count) return BK_DIFF_SLICE_TO_NEXT;
    if (first.start < first.end && second.start < second.end) return BK_DIFF_SLICE_TO_END;
    // A text has a line at least, so one that lost all of them up to its end keeps some before.
    BK_ASSERT(first.start > 0);
    BK_ASSERT(second.start > 0);
    return BK_DIFF_SLICE_FROM_BEFORE;
}

bk_diff_side bk_diff_slice_side(const bk_diff_slice *slice) {
    BK_ASSERT(slice->letters != NULL);
    BK_ASSERT(slice->count <= slice->units_max);
    return (bk_diff_side){.letters = slice->letters, .count = slice->count};
}

// Reading
// -------------------------------------------------------------------------------------------

static uint32_t slice_line_units(const bk_diff_slice *slice, uint32_t line) {
    BK_ASSERT(line < slice->text->count);
    BK_ASSERT(slice->text->lines[line].text_units <= slice->text->lines[line].units);
    return slice->is_trimmed ? slice->text->lines[line].text_units : slice->text->lines[line].units;
}

static void slice_add_letter(bk_diff_slice *slice, uint32_t point) {
    BK_ASSERT(slice->count < slice->units_max);
    BK_ASSERT(point <= 0x10FFFFU);
    if (point >= LETTER_JOINING_MIN) slice->is_plain = false;
    if (point <= UINT16_MAX) {
        slice->letters[slice->count] = (uint16_t)point;
        slice->count += 1;
        return;
    }
    BK_ASSERT(slice->count + 1U < slice->units_max);
    const uint32_t rest = point - 0x10000U;
    slice->letters[slice->count] = (uint16_t)(PAIR_FIRST + (rest >> 10U));
    slice->letters[slice->count + 1U] = (uint16_t)(PAIR_SECOND + (rest & 0x3FFU));
    slice->count += 2;
}

static void slice_add_line(bk_diff_slice *slice, uint32_t line) {
    const bk_diff_line *of = &slice->text->lines[line];
    const uint32_t end = slice->count + slice_line_units(slice, line);
    const uint32_t start = of->start_bytes + (slice->is_trimmed ? of->text_start_bytes : 0);
    BK_ASSERT(end <= slice->units_max);
    if (end == slice->count) return;
    bk_letters letters = bk_letters_open(&slice->text->reader, (bk_byte){start});
    while (slice->count < end) {
        uint32_t point = 0;
        const bool has_letter = bk_letters_next(&letters, &point);
        BK_ASSERT(has_letter);
        slice_add_letter(slice, point);
    }
    BK_ASSERT(slice->count == end);
}

// The code point that starts at a unit, and how many units it has.
static uint32_t slice_point(const bk_diff_slice *slice, uint32_t unit, uint32_t *units) {
    const uint32_t first = slice->letters[unit];
    BK_ASSERT(unit < slice->count);
    *units = 1;
    if (first < PAIR_FIRST || first >= PAIR_END) return first;
    BK_ASSERT(first < PAIR_SECOND);
    BK_ASSERT(unit + 1U < slice->count);
    *units = 2;
    return 0x10000U + ((first - PAIR_FIRST) << 10U) + (slice->letters[unit + 1U] - PAIR_SECOND);
}

static void slice_find_cuts(bk_diff_slice *slice) {
    BK_ASSERT(!slice->is_plain);
    BK_ASSERT(slice->count <= slice->units_max);
    bk_memory_zero(slice->cuts, (slice->count / 8U) + 1U);
    bk_grapheme state = {.has_last = false};
    uint32_t units = 0;
    for (uint32_t unit = 0; unit < slice->count; unit += units) {
        const bool is_cut = bk_grapheme_next(&state, slice_point(slice, unit, &units));
        if (is_cut) slice->cuts[unit / 8U] |= (uint8_t)(1U << (unit % 8U));
    }
}

bool bk_diff_slice_open(bk_diff_slice *slice, const bk_diff_text *text, bk_diff_slice_kind kind,
    bk_diff_range lines, bool is_trimmed) {
    BK_ASSERT(lines.start <= lines.end);
    BK_ASSERT(lines.end <= text->count);
    slice->text = text;
    slice->is_trimmed = is_trimmed;
    slice->is_from_end = kind == BK_DIFF_SLICE_FROM_BEFORE;
    slice->is_plain = true;
    slice->count = 0;
    slice->lines_count = 0;
    BK_ASSERT(!slice->is_from_end || lines.start > 0);
    slice->line_first = slice->is_from_end ? lines.start - 1U : lines.start;
    const bool ends_open = kind != BK_DIFF_SLICE_TO_NEXT; // Without a line break.
    if (lines.end - lines.start + 1U > slice->lines_max) return false;
    uint64_t units = 0;
    for (uint32_t line = lines.start; line < lines.end; line += 1) {
        units += (uint64_t)slice_line_units(slice, line) + 1U;
    }
    if (units > slice->units_max) return false;
    if (slice->is_from_end) {
        slice->starts[0] = 0;
        slice->lines_count = 1;
        if (lines.start < lines.end) slice_add_letter(slice, '\n');
    }
    for (uint32_t line = lines.start; line < lines.end; line += 1) {
        slice->starts[slice->lines_count] = slice->count;
        slice->lines_count += 1;
        slice_add_line(slice, line);
        if (line + 1U < lines.end || !ends_open) slice_add_letter(slice, '\n');
    }
    if (!ends_open) {
        slice->starts[slice->lines_count] = slice->count;
        slice->lines_count += 1;
    }
    if (!slice->is_plain) slice_find_cuts(slice);
    bk_diff_slice_rewind(slice);
    return true;
}

// Lines and words
// -----------------------------------------------------------------------------------

uint32_t bk_diff_slice_line(const bk_diff_slice *slice, uint32_t unit) {
    BK_ASSERT(slice->lines_count > 0);
    BK_ASSERT(unit <= slice->count);
    uint32_t low = 0;
    uint32_t high = slice->lines_count;
    for (uint32_t step = 0; step < 32U && high - low > 1U; step += 1) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (slice->starts[middle] <= unit) {
            low = middle;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(slice->starts[low] <= unit);
    return low;
}

uint32_t bk_diff_slice_line_start(const bk_diff_slice *slice, uint32_t unit) {
    const uint32_t start = slice->starts[bk_diff_slice_line(slice, unit)];
    BK_ASSERT(start <= unit);
    BK_ASSERT(start == 0 || slice->letters[start - 1U] == '\n');
    return start;
}

uint32_t bk_diff_slice_line_after(const bk_diff_slice *slice, uint32_t unit) {
    const uint32_t line = bk_diff_slice_line(slice, unit);
    BK_ASSERT(line < slice->lines_count);
    BK_ASSERT(unit <= slice->count);
    if (slice->starts[line] == unit) return unit;
    return line + 1U < slice->lines_count ? slice->starts[line + 1U] : slice->count;
}

bool bk_diff_slice_is_cut(const bk_diff_slice *slice, uint32_t unit) {
    BK_ASSERT(unit <= slice->count);
    BK_ASSERT(slice->count <= slice->units_max);
    if (slice->is_plain || unit == 0 || unit == slice->count) return true;
    return (slice->cuts[unit / 8U] & (1U << (unit % 8U))) != 0;
}

bool bk_diff_slice_word(
    const bk_diff_slice *slice, uint32_t unit, bool is_part, bk_diff_range *word) {
    const uint16_t *letters = slice->letters;
    BK_ASSERT(word != NULL);
    BK_ASSERT(slice->count <= slice->units_max);
    if (unit >= slice->count || !bk_diff_letter_is_of_word(letters[unit])) return false;
    uint32_t start = unit;
    while (start > 0 && bk_diff_letter_is_of_word(letters[start - 1U])) {
        if (is_part && bk_diff_letter_is_capital(letters[start])) break;
        start -= 1;
    }
    uint32_t end = unit;
    while (end < slice->count && bk_diff_letter_is_of_word(letters[end])) {
        if (is_part && bk_diff_letter_is_capital(letters[end])) break;
        end += 1;
    }
    *word = (bk_diff_range){.start = start, .end = end};
    return true;
}

// Places
// --------------------------------------------------------------------------------------------

void bk_diff_slice_rewind(bk_diff_slice *slice) {
    BK_ASSERT(slice->text != NULL);
    BK_ASSERT(slice->lines_count > 0);
    slice->place_line = 0;
    slice->place_unit = 0;
    slice->place_bytes = 0;
}

static uint32_t slice_unit_bytes(uint32_t letter) {
    BK_ASSERT(letter <= UINT16_MAX);
    BK_ASSERT(letter != '\n');
    if (letter < 0x80U) return 1;
    // Each half of a pair counts two of its four.
    if (letter < 0x800U || (letter >= PAIR_FIRST && letter < PAIR_END)) return 2;
    return 3;
}

// Without blanks, a line may start in the middle of what a person sees as one letter: a blank with
// an accent over it.
static uint32_t slice_place_whole(const bk_diff_slice *slice, uint32_t byte, bool is_end) {
    BK_ASSERT(slice->is_trimmed);
    BK_ASSERT(!slice->is_plain);
    const bk_byte start = bk_grapheme_start(&slice->text->reader, (bk_byte){byte});
    if (start.at == byte || !is_end) return start.at;
    return bk_grapheme_after(&slice->text->reader, start).at;
}

bk_diff_place bk_diff_slice_place(bk_diff_slice *slice, uint32_t unit, bool is_end) {
    BK_ASSERT(unit >= slice->place_unit);
    BK_ASSERT(unit <= slice->count);
    while (slice->place_line + 1U < slice->lines_count &&
           slice->starts[slice->place_line + 1U] <= unit) {
        slice->place_line += 1;
        slice->place_unit = slice->starts[slice->place_line];
        slice->place_bytes = 0;
    }
    for (; slice->place_unit < unit; slice->place_unit += 1) {
        slice->place_bytes += slice_unit_bytes(slice->letters[slice->place_unit]);
    }
    const uint32_t line = slice->line_first + slice->place_line;
    const bk_diff_line *of = &slice->text->lines[line];
    const uint32_t line_end = bk_diff_text_line_end(slice->text, line);
    uint32_t byte = line_end;
    if (!slice->is_from_end || slice->place_line > 0) {
        const bool is_first = unit == slice->starts[slice->place_line];
        const bool has_blanks = slice->is_trimmed && !(is_first && is_end);
        byte = of->start_bytes + (has_blanks ? of->text_start_bytes : 0) + slice->place_bytes;
        if (slice->is_trimmed && !slice->is_plain) byte = slice_place_whole(slice, byte, is_end);
    }
    BK_ASSERT(byte <= line_end);
    return (bk_diff_place){.line = line,
        .byte = byte,
        .is_line_start = byte == of->start_bytes,
        .is_line_end = byte == line_end};
}
