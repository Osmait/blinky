#include "features/replace.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/letter_case.h"
#include "base/memory.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/case_text.h"
#include "rules/names.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REPLACE_BMP_LAST 0xFFFFU
#define REPLACE_GROUPS 100U // `$99` is the last one that can be written.

bk_replacement bk_replacement_create(bk_arena *arena, uint32_t bytes_max) {
    BK_ASSERT(bytes_max > 0);
    BK_ASSERT(bytes_max < UINT32_MAX / sizeof(bk_replace_piece));
    const uint64_t pieces_bytes = (uint64_t)sizeof(bk_replace_piece) * bytes_max;
    return (bk_replacement){
        .pieces = bk_arena_take(arena, pieces_bytes, alignof(bk_replace_piece)),
        .text = bk_arena_take(arena, bytes_max, 1),
        .changes = bk_arena_take(arena, bytes_max, 1),
        .bytes_max = bytes_max,
    };
}

// Reading ----------------------------------------------------------------------------------------

static void replace_add_letter(bk_replacement *self, uint8_t letter) {
    BK_ASSERT(self->text_bytes < self->bytes_max);
    BK_ASSERT(self->pieces_count <= self->bytes_max);
    const bool is_text = self->pieces_count > 0 &&
                         self->pieces[self->pieces_count - 1U].group == BK_REPLACE_LETTERS;
    if (!is_text) {
        self->pieces[self->pieces_count] = (bk_replace_piece){
            .start = self->text_bytes, .group = BK_REPLACE_LETTERS};
        self->pieces_count += 1;
    }
    self->pieces[self->pieces_count - 1U].size += 1;
    self->text[self->text_bytes] = letter;
    self->text_bytes += 1;
}

// A group, with the changes of case from `changes_from` on, which were before it.
static void replace_add_group(bk_replacement *self, uint32_t group, uint32_t changes_from) {
    BK_ASSERT(group < REPLACE_GROUPS);
    BK_ASSERT(changes_from <= self->changes_count);
    BK_ASSERT(self->pieces_count < self->bytes_max);
    self->pieces[self->pieces_count] = (bk_replace_piece){
        .start = changes_from, .size = self->changes_count - changes_from, .group = group};
    self->pieces_count += 1;
}

static bool byte_is_digit(uint8_t byte) {
    return byte >= '0' && byte <= '9';
}

// After a backslash. What it does not know stays as it is, with the backslash.
static void replace_read_escape(bk_replacement *self, uint8_t letter) {
    BK_ASSERT(self->text_bytes < self->bytes_max);
    BK_ASSERT(self->changes_count < self->bytes_max);
    if (letter == 'n') {
        replace_add_letter(self, '\n');
    } else if (letter == 't') {
        replace_add_letter(self, '\t');
    } else if (letter == '\\') {
        replace_add_letter(self, '\\');
    } else if (letter == 'u' || letter == 'U' || letter == 'l' || letter == 'L') {
        self->changes[self->changes_count] = letter;
        self->changes_count += 1;
    } else {
        replace_add_letter(self, '\\');
        replace_add_letter(self, letter);
    }
}

void bk_replacement_set(bk_replacement *self, const uint8_t *source, uint32_t source_bytes,
    bool is_pattern, bool is_keeping_case) {
    BK_ASSERT(source_bytes <= self->bytes_max);
    BK_ASSERT(bk_utf8_is_valid(source, source_bytes));
    self->pieces_count = 0;
    self->text_bytes = 0;
    self->changes_count = 0;
    uint32_t changes_from = 0;
    for (uint32_t at = 0; at < source_bytes; at += 1) {
        const uint8_t byte = source[at];
        const uint32_t left = source_bytes - at - 1U;
        if (!is_pattern || left == 0 || (byte != '\\' && byte != '$')) {
            replace_add_letter(self, byte);
            continue;
        }
        at += 1;
        const uint8_t next = source[at];
        if (byte == '\\') {
            replace_read_escape(self, next);
        } else if (next == '$') {
            replace_add_letter(self, '$');
        } else if (next == '&' || byte_is_digit(next)) {
            uint32_t group = next == '&' ? 0 : (uint32_t)next - '0';
            // `$10` is the group 10, but `$01` is the whole match and a `1`.
            if (group > 0 && left > 1 && byte_is_digit(source[at + 1U])) {
                at += 1;
                group = (group * 10U) + (source[at] - '0');
            }
            replace_add_group(self, group, changes_from);
            changes_from = self->changes_count;
        } else {
            replace_add_letter(self, '$');
            replace_add_letter(self, next);
        }
    }
    const bool has_groups = self->pieces_count > 1 ||
                            (self->pieces_count == 1 &&
                                self->pieces[0].group != BK_REPLACE_LETTERS);
    self->is_keeping_case = is_keeping_case && !has_groups;
}

// Writing ----------------------------------------------------------------------------------------

typedef struct replace_out {
    bk_case_out out;
    uint32_t bytes_max;
    bool is_full;
} replace_out;

// Whether there is room for so many bytes. If not, nothing more is written.
static bool out_has_room(replace_out *self, uint64_t bytes) {
    BK_ASSERT(self->out.size <= self->bytes_max);
    BK_ASSERT(self->out.to != NULL || self->bytes_max == 0);
    if (bytes > self->bytes_max - self->out.size) self->is_full = true;
    return !self->is_full;
}

static void out_add(replace_out *self, const uint8_t *text, uint32_t size) {
    BK_ASSERT(text != NULL || size == 0);
    if (size == 0 || !out_has_room(self, size)) return;
    BK_ASSERT(self->out.to != NULL);
    bk_memory_copy(&self->out.to[self->out.size], text, size);
    self->out.size += size;
}

// So many letters, if there is room for the bytes that they have.
static void out_add_letters(replace_out *self, const uint32_t *letters, uint32_t count) {
    bk_case_out counted = {.to = NULL};
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    bk_case_put_all(&counted, letters, count);
    BK_ASSERT(counted.size <= count * BK_UTF8_LETTER_BYTES_MAX);
    if (out_has_room(self, counted.size)) bk_case_put_all(&self->out, letters, count);
}

// All the letters of a text in another case.
static void out_add_cased(replace_out *self, bk_name text, bool is_up) {
    bk_case_out counted = {.to = NULL, .size = text.size * BK_LETTER_CASE_MAX};
    BK_ASSERT(text.size <= UINT32_MAX / BK_LETTER_CASE_MAX);
    // No letter becomes larger than that. They are only counted if there may be no room (#629).
    if (counted.size > self->bytes_max - self->out.size) {
        counted.size = 0;
        if (is_up) bk_case_upper(&counted, text, 0, text.size);
        if (!is_up) bk_case_lower(&counted, text, 0, text.size, NULL, 0);
    }
    if (!out_has_room(self, counted.size)) return;
    if (is_up) bk_case_upper(&self->out, text, 0, text.size);
    if (!is_up) bk_case_lower(&self->out, text, 0, text.size, NULL, 0);
}

// A letter in another case, on its own. The ones that are two units of UTF-16 stay, because Monaco
// changes each unit.
static void out_add_changed(replace_out *self, uint32_t point, bool is_up) {
    uint32_t letters[BK_LETTER_CASE_MAX] = {point};
    uint32_t count = 1;
    BK_ASSERT(point <= 0x10FFFFU);
    if (point <= REPLACE_BMP_LAST) {
        count = is_up ? bk_letter_upper(point, letters) : bk_letter_lower(point, letters);
    }
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    out_add_letters(self, letters, count);
}

// The letters of a part of the text, one after the other.
typedef struct replace_letters {
    const bk_reader *reader;
    uint32_t at;
    uint32_t end;
    bk_chunk chunk; // From `at` on.
} replace_letters;

static replace_letters replace_letters_open(const bk_reader *reader, bk_match part) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(part.start.at <= part.end.at);
    return (replace_letters){.reader = reader, .at = part.start.at, .end = part.end.at};
}

// No letter is in two pieces of a text.
static bool letters_next(replace_letters *self, uint32_t *point) {
    BK_ASSERT(self->at <= self->end);
    if (self->at == self->end) return false;
    if (self->chunk.size_bytes == 0) {
        self->chunk = bk_reader_chunk_after(self->reader, (bk_byte){self->at});
    }
    const uint32_t size = bk_utf8_letter_bytes(self->chunk.text, self->chunk.size_bytes);
    BK_ASSERT(size > 0);
    BK_ASSERT(size <= self->end - self->at);
    *point = bk_utf8_point(self->chunk.text);
    self->chunk.text += size;
    self->chunk.size_bytes -= size;
    self->at += size;
    return true;
}

static bool letter_changes(uint32_t point, bool is_up) {
    uint32_t letters[BK_LETTER_CASE_MAX] = {point};
    const uint32_t count = is_up ? bk_letter_upper(point, letters)
                                 : bk_letter_lower(point, letters);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    return count != 1 || letters[0] != point;
}

// `buildReplaceStringWithCasePreserved` for a part of a match without separators.
static void write_as_match(replace_out *to, const bk_reader *reader, bk_match match, bk_name text) {
    bool is_upper = true;
    bool is_lower = true;
    bool has_first = false;
    uint32_t first = 0;
    uint32_t point = 0;
    if (text.size == 0) return;
    BK_ASSERT(text.text != NULL);
    BK_ASSERT(match.start.at <= match.end.at);
    replace_letters letters = replace_letters_open(reader, match);
    while ((is_upper || is_lower) && letters_next(&letters, &point)) {
        if (!has_first) first = point;
        has_first = true;
        is_upper = is_upper && !letter_changes(point, true);
        is_lower = is_lower && !letter_changes(point, false);
    }
    if (has_first && (is_upper || is_lower)) {
        out_add_cased(to, text, is_upper);
        return;
    }
    const bool is_plain = !has_first || first > REPLACE_BMP_LAST;
    const bool is_first_upper = !is_plain && letter_changes(first, false);
    if (is_plain || (!is_first_upper && !letter_changes(first, true))) {
        out_add(to, text.text, text.size);
        return;
    }
    uint32_t size = 0;
    out_add_changed(to, bk_case_point(text, 0, &size), is_first_upper);
    out_add(to, &text.text[size], text.size - size);
}

static uint32_t name_count(bk_name text, uint8_t byte) {
    BK_ASSERT(byte < 0x80U);
    BK_ASSERT(text.text != NULL || text.size == 0);
    uint32_t count = 0;
    for (uint32_t at = 0; at < text.size; at += 1) count += text.text[at] == byte ? 1U : 0U;
    return count;
}

// How many times a byte is in a part of the text, up to `count_max`. `end` gets the place of the
// last one that it counted, or the end of the part.
static uint32_t replace_part_count(
    const bk_reader *reader, bk_match part, uint8_t byte, uint32_t count_max, bk_byte *end) {
    BK_ASSERT(part.start.at <= part.end.at);
    BK_ASSERT(count_max > 0);
    uint32_t count = 0;
    for (uint32_t at = part.start.at; at < part.end.at;) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){at});
        const uint32_t left = part.end.at - at;
        const uint32_t size = chunk.size_bytes < left ? chunk.size_bytes : left;
        for (uint32_t index = 0; index < size; index += 1) {
            if (chunk.text[index] != byte) continue;
            count += 1;
            *end = (bk_byte){at + index};
            if (count == count_max) return count;
        }
        at += size;
    }
    if (count == 0 || count < count_max) *end = part.end;
    return count;
}

// What splits both the match and the text in as many parts: `-`, `_`, or zero if none of them does,
// or if both do.
static uint8_t separator_find(const bk_reader *reader, bk_match match, bk_name text) {
    static const uint8_t separators[] = {'-', '_'};
    BK_ASSERT(match.start.at <= match.end.at);
    BK_ASSERT(text.text != NULL || text.size == 0);
    uint8_t found = 0;
    for (uint32_t index = 0; index < sizeof(separators); index += 1) {
        const uint32_t count = name_count(text, separators[index]);
        bk_byte end = {0};
        if (count == 0) continue;
        if (replace_part_count(reader, match, separators[index], count + 1U, &end) != count)
            continue;
        if (found != 0) return 0;
        found = separators[index];
    }
    return found;
}

// Takes from the start of both the part before a separator, or all of it without one.
static bool replace_part_next(const bk_reader *reader, uint8_t separator, bk_match *match,
    bk_name *text, bk_match *match_part, bk_name *text_part) {
    BK_ASSERT(text->text != NULL || text->size == 0);
    BK_ASSERT(match->start.at <= match->end.at);
    *match_part = *match;
    *text_part = *text;
    if (separator == 0) return false;
    uint32_t size = 0;
    while (size < text->size && text->text[size] != separator) size += 1;
    if (size == text->size) return false;
    const uint32_t count = replace_part_count(reader, *match, separator, 1, &match_part->end);
    BK_ASSERT(count == 1);
    text_part->size = size;
    text->text += size + 1U;
    text->size -= size + 1U;
    match->start = (bk_byte){match_part->end.at + 1U};
    return true;
}

// `buildReplaceStringWithCasePreserved`. After one separator, each part may have the other one.
static void write_keeping_case(
    replace_out *to, const bk_reader *reader, bk_match match, bk_name text) {
    const uint8_t outer = separator_find(reader, match, text);
    BK_ASSERT(match.start.at <= match.end.at);
    bool has_more = true;
    while (has_more && !to->is_full) {
        bk_match part;
        bk_name part_text;
        has_more = replace_part_next(reader, outer, &match, &text, &part, &part_text);
        const uint8_t inner = outer == 0 ? 0 : separator_find(reader, part, part_text);
        BK_ASSERT(inner == 0 || inner != outer);
        bool has_inner = true;
        while (has_inner) {
            bk_match small;
            bk_name small_text;
            has_inner = replace_part_next(reader, inner, &part, &part_text, &small, &small_text);
            write_as_match(to, reader, small, small_text);
            if (has_inner) out_add(to, &inner, 1);
        }
        if (has_more) out_add(to, &outer, 1);
    }
}

// The changes of case that a group has, while its letters are written.
typedef struct replace_changes {
    const uint8_t *letters;
    uint32_t count;
    uint32_t at;
} replace_changes;

// A change of one letter counts each unit of UTF-16.
static void write_changed(replace_out *to, replace_changes *changes, uint32_t point) {
    const uint8_t change = changes->at < changes->count ? changes->letters[changes->at] : 0;
    BK_ASSERT(changes->at <= changes->count);
    BK_ASSERT(changes->letters != NULL);
    const uint32_t units = point > REPLACE_BMP_LAST ? 2U : 1U;
    for (uint32_t unit = 0; unit < units && changes->at < changes->count; unit += 1) {
        const uint8_t letter = changes->letters[changes->at];
        if (letter == 'u' || letter == 'l') changes->at += 1;
    }
    if (change == 0) {
        out_add_letters(to, &point, 1);
        return;
    }
    out_add_changed(to, point, change == 'u' || change == 'U');
}

static void replace_write_part(
    replace_out *to, const bk_reader *reader, bk_match part, replace_changes *changes) {
    BK_ASSERT(part.start.at <= part.end.at);
    if (changes->at < changes->count) {
        replace_letters letters = replace_letters_open(reader, part);
        uint32_t point = 0;
        while (!to->is_full && changes->at < changes->count && letters_next(&letters, &point)) {
            write_changed(to, changes, point);
        }
        part.start = (bk_byte){letters.at};
    }
    BK_ASSERT(part.start.at <= part.end.at);
    if (!out_has_room(to, part.end.at - part.start.at) || part.start.at == part.end.at) return;
    const uint32_t size = part.end.at - part.start.at;
    const uint64_t copied = bk_reader_copy(reader, part.start, &to->out.to[to->out.size], size);
    BK_ASSERT(copied == size);
    to->out.size += size;
}

// `_substitute`: a group that is not there may be another one and a digit, as `$12` with only one
// group. If not even that, it is what somebody wrote.
static void write_group(replace_out *to, const bk_reader *reader, const bk_replacement *self,
    const bk_replace_piece *piece, const bk_match *groups, uint32_t groups_count) {
    BK_ASSERT(piece->group < REPLACE_GROUPS);
    BK_ASSERT(groups_count > 0);
    replace_changes changes = {.letters = &self->changes[piece->start], .count = piece->size};
    uint8_t digits[2];
    uint32_t digits_count = 0;
    uint32_t group = piece->group;
    while (group >= groups_count) {
        BK_ASSERT(digits_count < sizeof(digits));
        digits[digits_count] = (uint8_t)('0' + (group % 10U));
        digits_count += 1;
        group /= 10U;
    }
    if (group == 0 && digits_count > 0) {
        write_changed(to, &changes, '$');
    } else if (groups[group].start.at <= groups[group].end.at) {
        replace_write_part(to, reader, groups[group], &changes);
    }
    while (digits_count > 0) {
        digits_count -= 1;
        write_changed(to, &changes, digits[digits_count]);
    }
}

uint32_t bk_replacement_write(const bk_replacement *self, const bk_reader *reader,
    const bk_match *groups, uint32_t groups_count, uint8_t *to, uint32_t to_bytes) {
    BK_ASSERT(groups_count > 0);
    BK_ASSERT(to != NULL || to_bytes == 0);
    replace_out out = {.out = {.to = to}, .bytes_max = to_bytes};
    if (self->is_keeping_case) {
        const bk_name text = {.text = self->text, .size = self->text_bytes};
        write_keeping_case(&out, reader, groups[0], text);
        return out.is_full ? BK_REPLACE_FULL : out.out.size;
    }
    for (uint32_t index = 0; index < self->pieces_count && !out.is_full; index += 1) {
        const bk_replace_piece *piece = &self->pieces[index];
        if (piece->group == BK_REPLACE_LETTERS) {
            out_add(&out, &self->text[piece->start], piece->size);
        } else {
            write_group(&out, reader, self, piece, groups, groups_count);
        }
    }
    return out.is_full ? BK_REPLACE_FULL : out.out.size;
}
