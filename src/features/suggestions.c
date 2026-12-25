#include "features/suggestions.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/letter_case.h"
#include "base/memory.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/spots.h"
#include "features/ghost_text.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// One suggestion ---------------------------------------------------------------------------------

// How many bytes at the end of an edit are the same in the text, in whole letters.
static uint32_t suffix_of(const bk_reader *reader, const bk_suggestion_edit *edit) {
    bk_letters there = bk_letters_open(reader, edit->end);
    uint32_t same = 0;
    BK_ASSERT(edit->start.at <= edit->end.at);
    BK_ASSERT(edit->text.text != NULL || edit->text.size == 0);
    while (there.place.at > edit->start.at && same < edit->text.size) {
        uint32_t point = 0;
        const bool is_there = bk_letters_back(&there, &point);
        BK_ASSERT(is_there);
        uint32_t at = edit->text.size - same - 1U;
        while (at > 0 && bk_utf8_is_tail(edit->text.text[at])) at -= 1;
        if (bk_utf8_point(&edit->text.text[at]) != point) break;
        same = edit->text.size - at;
    }
    return same;
}

bk_suggestion_edit bk_suggestion_trim(const bk_reader *reader, const bk_suggestion_edit *edit) {
    const uint32_t prefix = bk_ghost_prefix(
        reader, edit->start, edit->end, edit->text.text, edit->text.size);
    BK_ASSERT(prefix <= edit->text.size);
    bk_suggestion_edit trimmed = {.start = {edit->start.at + prefix},
        .end = edit->end,
        .text = {.text = edit->text.text, .size = edit->text.size - prefix}};
    if (prefix > 0) trimmed.text.text = &edit->text.text[prefix];
    const uint32_t suffix = suffix_of(reader, &trimmed);
    BK_ASSERT(suffix <= trimmed.text.size);
    trimmed.end.at -= suffix;
    trimmed.text.size -= suffix;
    return trimmed;
}

static bool texts_are_same(
    const bk_reader *reader, bk_byte first, bk_byte second, uint32_t size_bytes) {
    BK_ASSERT(first.at + size_bytes <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    BK_ASSERT(second.at + size_bytes <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    for (uint32_t same = 0; same < size_bytes;) {
        const bk_chunk one = bk_reader_chunk_after(reader, (bk_byte){first.at + same});
        const bk_chunk two = bk_reader_chunk_after(reader, (bk_byte){second.at + same});
        uint32_t size = one.size_bytes < two.size_bytes ? one.size_bytes : two.size_bytes;
        if (size > size_bytes - same) size = size_bytes - same;
        if (!bk_memory_is_equal(one.text, two.text, size)) return false;
        same += size;
    }
    return true;
}

bool bk_suggestion_repeat(const bk_reader *reader, const bk_suggestion_edit *edit, bk_byte first,
    bk_byte other, bk_suggestion_edit *repeated) {
    const bk_suggestion_edit small = bk_suggestion_trim(reader, edit);
    const uint32_t start = small.start.at < first.at ? small.start.at : first.at;
    const uint32_t end = small.end.at > first.at ? small.end.at : first.at;
    const uint32_t before = first.at - start;
    const uint32_t after = end - first.at;
    BK_ASSERT(start <= small.start.at);
    BK_ASSERT(small.end.at <= end);
    if (other.at < before) return false;
    if (after > bk_reader_end(reader).of[BK_SUM_BYTES] - other.at) return false;
    const uint32_t there = other.at - before;
    if (!texts_are_same(reader, (bk_byte){start}, (bk_byte){there}, end - start)) return false;
    *repeated = (bk_suggestion_edit){.start = {there + (small.start.at - start)},
        .end = {there + (small.end.at - start)},
        .text = small.text};
    return true;
}

// Letters of what is suggested, from its start.
typedef struct wanted_letters {
    bk_name text;
    uint32_t at;
} wanted_letters;

static bool wanted_next(wanted_letters *self, uint32_t *point) {
    BK_ASSERT(self->at <= self->text.size);
    if (self->at == self->text.size) return false;
    const uint8_t *letter = &self->text.text[self->at];
    *point = bk_utf8_point(letter);
    self->at += bk_utf8_letter_bytes(letter, self->text.size - self->at);
    BK_ASSERT(self->at <= self->text.size);
    return true;
}

static uint32_t units_of(uint32_t point) {
    BK_ASSERT(point < 0x110000U);
    const uint32_t units = point < 0x10000U ? 1U : 2U;
    BK_ASSERT(units > 0);
    return units;
}

static void wanted_skip_blanks(wanted_letters *self) {
    wanted_letters next = *self;
    uint32_t point = 0;
    BK_ASSERT(self->at <= self->text.size);
    while (wanted_next(&next, &point) && bk_letter_is_space(point)) *self = next;
    BK_ASSERT(self->at <= self->text.size);
}

static void there_skip_blanks(bk_letters *there, uint32_t end) {
    bk_letters next = *there;
    uint32_t point = 0;
    BK_ASSERT(there->place.at <= end);
    while (next.place.at < end && bk_letters_next(&next, &point) && bk_letter_is_space(point)) {
        *there = next;
    }
    BK_ASSERT(there->place.at <= end);
}

// `toLowerCase` of one letter, the first one that it becomes.
static uint32_t lower_of(uint32_t point) {
    uint32_t letters[BK_LETTER_CASE_MAX];
    const uint32_t count = bk_letter_lower(point, letters);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    return letters[0];
}

// `matchesSubString`: the letters of the document are in the wanted ones, in order.
static bool there_is_inside(bk_letters *there, uint32_t end, wanted_letters *wanted) {
    BK_ASSERT(there->place.at <= end);
    BK_ASSERT(wanted->at <= wanted->text.size);
    while (there->place.at < end) {
        uint32_t point = 0;
        const bool is_there = bk_letters_next(there, &point);
        BK_ASSERT(is_there);
        const uint32_t letter = lower_of(point);
        bool is_found = false;
        while (!is_found && wanted_next(wanted, &point)) is_found = lower_of(point) == letter;
        if (!is_found) return false;
    }
    return true;
}

// The end of the indentation of a line.
static uint32_t suggestion_indent(const bk_reader *reader, bk_line_bytes line) {
    bk_letters letters = bk_letters_open(reader, (bk_byte){line.start});
    uint32_t end = line.start;
    uint32_t point = 0;
    BK_ASSERT(line.start <= line.end);
    while (end < line.end && bk_letters_next(&letters, &point)) {
        if (point != ' ' && point != '\t') break;
        end = letters.place.at;
    }
    BK_ASSERT(end <= line.end);
    return end;
}

bool bk_suggestion_agrees(const bk_reader *reader, const bk_suggestion_edit *edit, bk_byte cursor) {
    const uint32_t same = bk_ghost_prefix(
        reader, edit->start, edit->end, edit->text.text, edit->text.size);
    const uint32_t start = edit->start.at + same;
    const uint32_t line = bk_reader_place(reader, (bk_byte){start}).of[BK_SUM_BREAKS];
    BK_ASSERT(start <= edit->end.at);
    BK_ASSERT(cursor.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (bk_reader_place(reader, cursor).of[BK_SUM_BREAKS] != line) return false;
    if (start == edit->end.at && same == edit->text.size) return false;
    // Both are cut where the cursor is: as many units of UTF-16 from the start.
    wanted_letters wanted = {.text = edit->text, .at = same};
    bk_letters there = bk_letters_open(reader, (bk_byte){start});
    uint32_t cut = same;
    uint32_t units = 0;
    uint32_t point = 0;
    while (there.place.at < cursor.at && bk_letters_next(&there, &point)) units += units_of(point);
    for (uint32_t left = units; left > 0 && wanted_next(&wanted, &point);) {
        left = left > units_of(point) ? left - units_of(point) : 0;
        cut = wanted.at;
    }
    uint32_t middle = cursor.at > start ? cursor.at : start;
    if (middle > edit->end.at) middle = edit->end.at;
    there = bk_letters_open(reader, (bk_byte){start});
    wanted = (wanted_letters){.text = {.text = edit->text.text, .size = cut}, .at = same};
    const bool is_indentation = start <=
                                suggestion_indent(reader, bk_reader_line(reader, (bk_line){line}));
    if (is_indentation) {
        there_skip_blanks(&there, middle);
        wanted_skip_blanks(&wanted);
    }
    const bool has_before = there.place.at < middle;
    const bool has_wanted_before = wanted.at < cut;
    while (there.place.at < middle) {
        uint32_t letter = 0;
        const bool is_there = bk_letters_next(&there, &point);
        BK_ASSERT(is_there);
        if (!wanted_next(&wanted, &letter) || letter != point) return false;
    }
    wanted = (wanted_letters){.text = edit->text, .at = cut};
    if (is_indentation && !has_before) there_skip_blanks(&there, edit->end.at);
    if (is_indentation && !has_wanted_before) wanted_skip_blanks(&wanted);
    return there_is_inside(&there, edit->end.at, &wanted);
}

// The list ---------------------------------------------------------------------------------------

bk_suggestions bk_suggestions_create(bk_arena *arena, const bk_suggestions_limits *limits) {
    BK_ASSERT(limits->count > 0);
    BK_ASSERT(limits->text_bytes > 0);
    const bk_suggestions self = {
        .limits = *limits,
        .items = bk_arena_take(
            arena, (uint64_t)limits->count * sizeof(bk_suggestion), _Alignof(bk_suggestion)),
        .text = bk_arena_take(arena, limits->text_bytes, 1),
        .selected = BK_INDEX_NONE,
    };
    return self;
}

// How far it is from one place to another one: `TextLength.ofRange`.
static bk_spot length_of(const bk_reader *reader, bk_byte start, bk_byte end) {
    const bk_tree_sums first = bk_reader_place(reader, start);
    const bk_tree_sums last = bk_reader_place(reader, end);
    const uint32_t line = last.of[BK_SUM_BREAKS];
    const uint32_t lines = line - first.of[BK_SUM_BREAKS];
    BK_ASSERT(start.at <= end.at);
    BK_ASSERT(line >= first.of[BK_SUM_BREAKS]);
    const uint32_t from = lines == 0 ? start.at : bk_reader_line(reader, (bk_line){line}).start;
    return (bk_spot){.line = {lines}, .column = end.at - from};
}

void bk_suggestions_follow(bk_suggestions *self, const bk_reader *reader, const bk_change *change) {
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BK_SUM_BYTES];
    BK_ASSERT(start <= end_old);
    BK_ASSERT(end_new <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (self->count == 0) return;
    self->turn += 1;
    // `applyEditsToRanges`: what is written at an end of it, or over it, is part of it.
    for (uint32_t index = 0; index < self->count; index += 1) {
        bk_suggestion *item = &self->items[index];
        if (item->end.at < start) continue;
        if (item->start.at > end_old) {
            item->start.at = item->start.at - end_old + end_new;
            item->end.at = item->end.at - end_old + end_new;
            continue;
        }
        if (item->start.at > start) item->start.at = start;
        item->end.at = item->end.at > end_old ? item->end.at - end_old + end_new : end_new;
    }
}

void bk_suggestions_clear(bk_suggestions *self) {
    BK_ASSERT(self->count <= self->limits.count);
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes);
    if (self->count > 0) self->turn += 1;
    self->count = 0;
    self->text_bytes = 0;
    self->selected = BK_INDEX_NONE;
    self->has_kept = false;
}

bk_suggestion_edit bk_suggestions_edit(const bk_suggestions *self, uint32_t at) {
    BK_ASSERT(at < self->count);
    const bk_suggestion *item = &self->items[at];
    BK_ASSERT(item->text_start + item->text_bytes <= self->text_bytes);
    return (bk_suggestion_edit){.start = item->start,
        .end = item->end,
        .text = {.text = &self->text[item->text_start], .size = item->text_bytes}};
}

bool bk_suggestions_is_visible(
    const bk_suggestions *self, const bk_reader *reader, uint32_t at, bk_byte cursor) {
    const bk_suggestion_edit edit = bk_suggestions_edit(self, at);
    BK_ASSERT(edit.end.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    BK_ASSERT(edit.start.at <= edit.end.at);
    if (!bk_spot_is_same(bk_spot_at(reader, edit.start.at), self->items[at].first)) return false;
    return bk_suggestion_agrees(reader, &edit, cursor);
}

bk_suggestions_seen bk_suggestions_look(
    bk_suggestions *self, const bk_reader *reader, bk_byte cursor) {
    bk_suggestions_seen seen = {.at = BK_INDEX_NONE};
    uint32_t first = BK_INDEX_NONE;
    BK_ASSERT(self->count <= self->limits.count);
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (!bk_suggestions_is_visible(self, reader, index, cursor)) continue;
        if (first == BK_INDEX_NONE) first = index;
        if (self->items[index].id == self->selected) {
            seen.at = index;
            seen.index = seen.count;
        }
        seen.count += 1;
    }
    BK_ASSERT(seen.count <= self->count);
    if (seen.at != BK_INDEX_NONE) return seen;
    // It does not come back when it can be seen again.
    self->selected = BK_INDEX_NONE;
    seen.at = first;
    return seen;
}

void bk_suggestions_select(
    bk_suggestions *self, const bk_reader *reader, bk_byte cursor, bool is_next) {
    const bk_suggestions_seen seen = bk_suggestions_look(self, reader, cursor);
    if (seen.count == 0) return;
    BK_ASSERT(seen.index < seen.count);
    BK_ASSERT(seen.at < self->count);
    const uint32_t step = is_next ? 1U : seen.count - 1U;
    uint32_t left = (seen.index + step) % seen.count;
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (!bk_suggestions_is_visible(self, reader, index, cursor)) continue;
        if (left == 0) {
            self->selected = self->items[index].id;
            self->turn += 1;
            return;
        }
        left -= 1;
    }
}

// `canBeReused`: the cursor is in it, and it did not get shorter.
static bool suggestion_is_good(
    const bk_suggestions *self, const bk_reader *reader, uint32_t at, bk_byte cursor) {
    const bk_suggestion *item = &self->items[at];
    BK_ASSERT(at < self->count);
    BK_ASSERT(item->start.at <= item->end.at);
    if (cursor.at < item->start.at || cursor.at > item->end.at) return false;
    if (!bk_suggestions_is_visible(self, reader, at, cursor)) return false;
    const bk_spot length = length_of(reader, item->start, item->end);
    return bk_spot_compare(length, (bk_spot){.line = {item->lines}, .column = item->column}) >= 0;
}

void bk_suggestions_start(
    bk_suggestions *self, const bk_reader *reader, bk_byte cursor, bool is_kept) {
    const bk_suggestions_seen seen = bk_suggestions_look(self, reader, cursor);
    const bool stays = is_kept && seen.at != BK_INDEX_NONE &&
                       suggestion_is_good(self, reader, seen.at, cursor);
    self->count = 0;
    self->turn += 1;
    self->has_kept = false;
    self->selected = BK_INDEX_NONE;
    if (!stays) {
        self->text_bytes = 0;
        return;
    }
    // Its text goes to the start, and it is the first one until the new list has it too.
    bk_suggestion item = self->items[seen.at];
    bk_memory_move(self->text, &self->text[item.text_start], item.text_bytes);
    item.text_start = 0;
    self->text_bytes = item.text_bytes;
    self->items[0] = item;
    self->count = 1;
    self->has_kept = true;
    BK_ASSERT(self->count <= self->limits.count);
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes);
}

static bool edits_are_same(
    const bk_reader *reader, const bk_suggestion_edit *first, const bk_suggestion_edit *second) {
    const bk_suggestion_edit one = bk_suggestion_trim(reader, first);
    const bk_suggestion_edit two = bk_suggestion_trim(reader, second);
    BK_ASSERT(one.text.size <= first->text.size);
    BK_ASSERT(two.text.size <= second->text.size);
    if (one.start.at != two.start.at || one.end.at != two.end.at) return false;
    if (one.text.size != two.text.size) return false;
    return one.text.size == 0 || bk_memory_is_equal(one.text.text, two.text.text, one.text.size);
}

// `reshapeMultiLineInsertion`: whole lines written at the start of a line go after the one before.
static bool edit_is_of_lines(const bk_reader *reader, const bk_suggestion_edit *edit) {
    const bk_name text = edit->text;
    BK_ASSERT(edit->start.at <= edit->end.at);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (edit->start.at != edit->end.at || edit->start.at == 0 || text.size == 0) return false;
    if (text.text[text.size - 1U] != '\n' || text.text[0] == '\n') return false;
    return bk_spot_at(reader, edit->start.at).column == 0;
}

// The same, of one that is given and that has no text here yet. `is_of_lines` if it will go after
// the line before: nothing of that is in the text, so all of it stays when it is trimmed.
static bool edit_is_given(const bk_reader *reader, const bk_suggestion_edit *other,
    const bk_suggestion_edit *given, bool is_of_lines) {
    if (!is_of_lines) return edits_are_same(reader, other, given);
    const bk_suggestion_edit one = bk_suggestion_trim(reader, other);
    const uint32_t size = given->text.size;
    BK_ASSERT(given->start.at == given->end.at);
    BK_ASSERT(given->start.at > 0);
    BK_ASSERT(size > 0);
    if (one.start.at != given->start.at - 1U || one.end.at != one.start.at) return false;
    if (one.text.size != size || one.text.text[0] != '\n') return false;
    return bk_memory_is_equal(&one.text.text[1], given->text.text, size - 1U);
}

// The room of the first one is for the others. It has another text after this.
static void suggestions_first_leave(bk_suggestions *self) {
    const uint32_t bytes = self->items[0].text_bytes;
    BK_ASSERT(self->has_kept);
    BK_ASSERT(self->items[0].text_start == 0);
    bk_memory_move(self->text, &self->text[bytes], self->text_bytes - bytes);
    for (uint32_t index = 1; index < self->count; index += 1) {
        self->items[index].text_start -= bytes;
    }
    self->text_bytes -= bytes;
    self->has_kept = false;
}

bool bk_suggestions_add(
    bk_suggestions *self, const bk_reader *reader, const bk_suggestion_edit *edit, uint32_t id) {
    BK_ASSERT(id != BK_INDEX_NONE);
    BK_ASSERT(edit->end.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const bool is_of_lines = edit_is_of_lines(reader, edit);
    uint32_t at = self->count;
    for (uint32_t index = 0; index < self->count && at == self->count; index += 1) {
        const bk_suggestion_edit other = bk_suggestions_edit(self, index);
        if (edit_is_given(reader, &other, edit, is_of_lines)) at = index;
    }
    const bool takes_place = at == 0 && self->count > 0 && self->has_kept;
    if (at < self->count && !takes_place) return true;
    if (at == self->limits.count) return false;
    const uint32_t left = takes_place ? self->items[0].text_bytes : 0;
    if (edit->text.size > self->limits.text_bytes - (self->text_bytes - left)) return false;
    if (takes_place) suggestions_first_leave(self);
    bk_suggestion_edit placed = *edit;
    uint8_t *text = &self->text[self->text_bytes];
    if (is_of_lines) {
        text[0] = '\n';
        bk_memory_copy(&text[1], edit->text.text, edit->text.size - 1U);
        placed.start.at -= 1U;
        placed.end.at -= 1U;
    } else if (edit->text.size > 0) {
        bk_memory_copy(text, edit->text.text, edit->text.size);
    }
    const bk_spot length = length_of(reader, placed.start, placed.end);
    self->items[at] = (bk_suggestion){.start = placed.start,
        .end = placed.end,
        .first = bk_spot_at(reader, placed.start.at),
        .lines = length.line.at,
        .column = length.column,
        .text_start = self->text_bytes,
        .text_bytes = edit->text.size,
        .id = id};
    if (at == self->count) self->count += 1;
    self->text_bytes += edit->text.size;
    return true;
}

// Behind a list ----------------------------------------------------------------------------------

bk_suggestion_edit bk_suggestion_unprefix(
    const bk_reader *reader, const bk_suggestion_edit *edit, bk_byte end) {
    BK_ASSERT(edit->start.at <= edit->end.at);
    BK_ASSERT(end.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (edit->start.at > end.at || edit->text.size == 0) return *edit;
    const bk_byte until = edit->end.at < end.at ? edit->end : end;
    const uint32_t cut = bk_ghost_prefix(
        reader, edit->start, until, edit->text.text, edit->text.size);
    BK_ASSERT(cut <= edit->text.size);
    return (bk_suggestion_edit){.start = {edit->start.at + cut},
        .end = edit->end,
        .text = {.text = &edit->text.text[cut], .size = edit->text.size - cut}};
}

// `singleTextEditAugments`.
static bool edit_goes_on(const bk_suggestion_edit *edit, const bk_suggestion_edit *from) {
    BK_ASSERT(edit->start.at <= edit->end.at);
    BK_ASSERT(from->start.at <= from->end.at);
    if (edit->start.at != from->start.at || edit->end.at < from->end.at) return false;
    if (edit->text.size < from->text.size) return false;
    if (from->text.size == 0) return true;
    return bk_memory_is_equal(edit->text.text, from->text.text, from->text.size);
}

uint32_t bk_suggestions_behind(const bk_suggestions *self, const bk_reader *reader,
    const bk_suggestion_edit *proposal, bk_suggestion_edit *edit) {
    uint32_t found = BK_INDEX_NONE;
    BK_ASSERT(proposal->start.at <= proposal->end.at);
    BK_ASSERT(self->count <= self->limits.count);
    for (uint32_t index = 0; index < self->count; index += 1) {
        const bk_suggestion_edit whole = bk_suggestions_edit(self, index);
        const bk_suggestion_edit left = bk_suggestion_unprefix(reader, &whole, proposal->end);
        if (!edit_goes_on(&left, proposal)) continue;
        // The one that the person chose is before the others.
        const bool is_chosen = self->items[index].id == self->selected;
        if (found != BK_INDEX_NONE && !is_chosen) continue;
        found = index;
        *edit = left;
    }
    return found;
}
