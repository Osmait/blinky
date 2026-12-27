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

bk_suggestion_line bk_suggestion_line_open(const bk_reader *reader, bk_byte cursor) {
    BK_ASSERT(cursor.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const uint32_t line = bk_reader_place(reader, cursor).of[BK_SUM_BREAKS];
    const bk_line_bytes bytes = bk_reader_line(reader, (bk_line){line});
    BK_ASSERT(bytes.start <= cursor.at);
    return (bk_suggestion_line){.cursor = cursor,
        .line = line,
        .start = bytes.start,
        .indent = BK_INDEX_NONE,
        .blanks = bytes.start};
}

static uint32_t line_indent(const bk_reader *reader, bk_suggestion_line *line) {
    if (line->indent != BK_INDEX_NONE) return line->indent;
    const uint32_t end = bk_reader_line(reader, (bk_line){line->line}).end;
    bk_letters letters = bk_letters_open(reader, (bk_byte){line->start});
    uint32_t point = 0;
    line->indent = line->start;
    BK_ASSERT(line->start <= end);
    while (line->indent < end && bk_letters_next(&letters, &point)) {
        if (point != ' ' && point != '\t') break;
        line->indent = letters.place.at;
    }
    BK_ASSERT(line->indent <= end);
    line->blanks = line->indent;
    return line->indent;
}

// Goes over the blanks of a place that has only blanks before it in its line.
static void there_skip_indentation(
    const bk_reader *reader, bk_suggestion_line *line, bk_letters *there, uint32_t end) {
    BK_ASSERT(there->place.at <= line->blanks);
    BK_ASSERT(there->place.at <= end);
    if (line->blanks < end && !line->is_known) {
        bk_letters next = bk_letters_open(reader, (bk_byte){line->blanks});
        uint32_t point = 0;
        while (line->blanks < end && bk_letters_next(&next, &point) && bk_letter_is_space(point)) {
            line->blanks = next.place.at;
        }
        line->is_known = line->blanks < end;
    }
    const uint32_t to = line->blanks < end ? line->blanks : end;
    if (to > there->place.at) *there = bk_letters_open(reader, (bk_byte){to});
}

// Both are cut where the cursor is: as many units of UTF-16 from the start. It is no more work than
// the text that is suggested, however far the cursor is.
static uint32_t wanted_cut(
    const bk_reader *reader, wanted_letters wanted, uint32_t start, uint32_t cursor) {
    bk_letters there = bk_letters_open(reader, (bk_byte){start});
    uint32_t units = 0; // Of the text, and of what is wanted.
    uint32_t units_wanted = 0;
    uint32_t point = 0;
    bool has_more = true;
    BK_ASSERT(wanted.at <= wanted.text.size);
    while (has_more && there.place.at < cursor && bk_letters_next(&there, &point)) {
        units += units_of(point);
        while (has_more && units_wanted < units) {
            has_more = wanted_next(&wanted, &point);
            if (has_more) units_wanted += units_of(point);
        }
    }
    BK_ASSERT(wanted.at <= wanted.text.size);
    return wanted.at;
}

bool bk_suggestion_agrees(
    const bk_reader *reader, const bk_suggestion_edit *edit, bk_suggestion_line *line) {
    const uint32_t cursor = line->cursor.at;
    const uint32_t same = bk_ghost_prefix(
        reader, edit->start, edit->end, edit->text.text, edit->text.size);
    const uint32_t start = edit->start.at + same;
    BK_ASSERT(start <= edit->end.at);
    BK_ASSERT(cursor <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (bk_reader_place(reader, (bk_byte){start}).of[BK_SUM_BREAKS] != line->line) return false;
    if (start == edit->end.at && same == edit->text.size) return false;
    wanted_letters wanted = {.text = edit->text, .at = same};
    const uint32_t cut = wanted_cut(reader, wanted, start, cursor);
    uint32_t middle = cursor > start ? cursor : start;
    if (middle > edit->end.at) middle = edit->end.at;
    bk_letters there = bk_letters_open(reader, (bk_byte){start});
    wanted.text.size = cut;
    const bool is_indentation = start <= line_indent(reader, line);
    if (is_indentation) {
        there_skip_indentation(reader, line, &there, middle);
        wanted_skip_blanks(&wanted);
    }
    const bool has_before = there.place.at < middle;
    const bool has_wanted_before = wanted.at < cut;
    while (there.place.at < middle) {
        uint32_t point = 0;
        uint32_t letter = 0;
        const bool is_there = bk_letters_next(&there, &point);
        BK_ASSERT(is_there);
        if (!wanted_next(&wanted, &letter) || letter != point) return false;
    }
    wanted = (wanted_letters){.text = edit->text, .at = cut};
    if (is_indentation && !has_before) {
        there_skip_indentation(reader, line, &there, edit->end.at);
    }
    if (is_indentation && !has_wanted_before) wanted_skip_blanks(&wanted);
    return there_is_inside(&there, edit->end.at, &wanted);
}

// The list ---------------------------------------------------------------------------------------

#define HEADS_MAX (1U << 31U)
#define HASH_START 2166136261U

bk_suggestions bk_suggestions_create(bk_arena *arena, const bk_suggestions_limits *limits) {
    BK_ASSERT(limits->count > 0);
    BK_ASSERT(limits->text_bytes > 0);
    BK_ASSERT(limits->count <= HEADS_MAX);
    uint32_t heads_count = 1;
    while (heads_count < limits->count) heads_count *= 2U;
    const uint64_t heads_bytes = (uint64_t)heads_count * sizeof(uint32_t);
    const bk_suggestions self = {
        .limits = *limits,
        .heads = bk_arena_take(arena, heads_bytes, _Alignof(uint32_t)),
        .heads_count = heads_count,
        .items = bk_arena_take(
            arena, (uint64_t)limits->count * sizeof(bk_suggestion), _Alignof(bk_suggestion)),
        .text = bk_arena_take(arena, limits->text_bytes, 1),
        .selected = BK_INDEX_NONE,
    };
    if (bk_arena_is_measuring(arena)) return self;
    for (uint32_t head = 0; head < heads_count; head += 1) self.heads[head] = BK_INDEX_NONE;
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

// Nobody is in a group any more. It takes as long as the list, and not as its limit.
static void suggestions_leave_groups(bk_suggestions *self) {
    BK_ASSERT(self->count <= self->limits.count);
    BK_ASSERT(self->heads_count > 0);
    for (uint32_t index = 0; index < self->count; index += 1) {
        self->heads[self->items[index].hash & (self->heads_count - 1U)] = BK_INDEX_NONE;
    }
    self->count = 0;
}

void bk_suggestions_clear(bk_suggestions *self) {
    BK_ASSERT(self->count <= self->limits.count);
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes);
    if (self->count > 0) self->turn += 1;
    suggestions_leave_groups(self);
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
    const bk_suggestions *self, const bk_reader *reader, uint32_t at, bk_suggestion_line *line) {
    const bk_suggestion_edit edit = bk_suggestions_edit(self, at);
    BK_ASSERT(edit.end.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    BK_ASSERT(edit.start.at <= edit.end.at);
    if (!bk_spot_is_same(bk_spot_at(reader, edit.start.at), self->items[at].first)) return false;
    return bk_suggestion_agrees(reader, &edit, line);
}

bk_suggestions_seen bk_suggestions_look(
    bk_suggestions *self, const bk_reader *reader, bk_suggestion_line *line) {
    bk_suggestions_seen seen = {.at = BK_INDEX_NONE};
    uint32_t first = BK_INDEX_NONE;
    BK_ASSERT(self->count <= self->limits.count);
    if (self->count == 0) {
        self->selected = BK_INDEX_NONE;
        return seen;
    }
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (!bk_suggestions_is_visible(self, reader, index, line)) continue;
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
    bk_suggestion_line line = bk_suggestion_line_open(reader, cursor);
    const bk_suggestions_seen seen = bk_suggestions_look(self, reader, &line);
    if (seen.count == 0) return;
    BK_ASSERT(seen.index < seen.count);
    BK_ASSERT(seen.at < self->count);
    const uint32_t step = is_next ? 1U : seen.count - 1U;
    uint32_t left = (seen.index + step) % seen.count;
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (!bk_suggestions_is_visible(self, reader, index, &line)) continue;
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
    bk_suggestion_line line = bk_suggestion_line_open(reader, cursor);
    if (!bk_suggestions_is_visible(self, reader, at, &line)) return false;
    const bk_spot length = length_of(reader, item->start, item->end);
    return bk_spot_compare(length, (bk_spot){.line = {item->lines}, .column = item->column}) >= 0;
}

// What an edit really writes. Two that write the same have the same.
typedef struct suggestion_written {
    bk_suggestion_edit edit; // Trimmed.
    uint32_t prefix;
    uint32_t suffix;
    uint32_t hash;
    bool is_of_lines; // A `\n` goes before its text, in the place of the one at its end.
} suggestion_written;

// `reshapeMultiLineInsertion`: whole lines written at the start of a line go after the one before.
static bool edit_is_of_lines(const bk_reader *reader, const bk_suggestion_edit *edit) {
    const bk_name text = edit->text;
    BK_ASSERT(edit->start.at <= edit->end.at);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (edit->start.at != edit->end.at || edit->start.at == 0 || text.size == 0) return false;
    if (text.text[text.size - 1U] != '\n' || text.text[0] == '\n') return false;
    return bk_spot_at(reader, edit->start.at).column == 0;
}

// FNV-1a, with a whole number at once.
static uint32_t hash_more(uint32_t hash, uint32_t more) {
    const uint32_t mixed = (hash ^ more) * 16777619U;
    BK_ASSERT(mixed != 0 || hash == more); // The number is odd, so nothing else is lost.
    BK_ASSERT(mixed == 0 || hash != more);
    return mixed ^ (mixed >> 15U);
}

// Of a text that is given, or of one of the list, which has its line breaks in their place already.
static suggestion_written written_by(
    const bk_reader *reader, const bk_suggestion_edit *edit, bool is_of_lines) {
    suggestion_written self = {.edit = *edit, .is_of_lines = is_of_lines};
    BK_ASSERT(edit->start.at <= edit->end.at);
    if (is_of_lines) {
        // Nothing of it is in the text, so all of it stays when it is trimmed.
        BK_ASSERT(edit->start.at > 0);
        self.edit.start.at -= 1U;
        self.edit.end.at -= 1U;
        self.edit.text.size -= 1U;
    } else {
        self.edit = bk_suggestion_trim(reader, edit);
        self.prefix = self.edit.start.at - edit->start.at;
        self.suffix = edit->end.at - self.edit.end.at;
    }
    const bk_name text = self.edit.text;
    self.hash = hash_more(HASH_START, self.edit.start.at);
    self.hash = hash_more(self.hash, self.edit.end.at);
    if (is_of_lines) self.hash = hash_more(self.hash, 0x0AU);
    for (uint32_t at = 0; at < text.size; at += 1) self.hash = hash_more(self.hash, text.text[at]);
    return self;
}

static bool suggestion_writes(
    const bk_suggestions *self, uint32_t at, const suggestion_written *written) {
    const bk_suggestion *item = &self->items[at];
    const bk_suggestion_edit *edit = &written->edit;
    BK_ASSERT(at < self->count);
    BK_ASSERT(item->prefix + item->suffix <= item->text_bytes);
    if (item->hash != written->hash) return false;
    if (item->start.at + item->prefix != edit->start.at) return false;
    if (item->end.at - item->suffix != edit->end.at) return false;
    const uint32_t more = written->is_of_lines ? 1U : 0U;
    const uint32_t size = item->text_bytes - item->prefix - item->suffix;
    if (size != edit->text.size + more) return false;
    const uint8_t *text = &self->text[item->text_start + item->prefix];
    if (written->is_of_lines && text[0] != '\n') return false;
    if (edit->text.size == 0) return true;
    return bk_memory_is_equal(&text[more], edit->text.text, edit->text.size);
}

// The one that writes the same, or BK_INDEX_NONE. There are never two.
static uint32_t suggestions_find(const bk_suggestions *self, const suggestion_written *written) {
    uint32_t at = self->heads[written->hash & (self->heads_count - 1U)];
    for (uint32_t steps = 0; at != BK_INDEX_NONE; steps += 1) {
        BK_ASSERT(at < self->count);
        BK_ASSERT(steps < self->count);
        if (suggestion_writes(self, at, written)) return at;
        at = self->items[at].next;
    }
    return at;
}

// Puts one in its group. It is the last one of the list.
static void suggestions_group(
    bk_suggestions *self, uint32_t at, const suggestion_written *written) {
    bk_suggestion *item = &self->items[at];
    uint32_t *head = &self->heads[written->hash & (self->heads_count - 1U)];
    BK_ASSERT(at + 1U == self->count);
    BK_ASSERT(*head == BK_INDEX_NONE || *head < at);
    item->prefix = written->prefix;
    item->suffix = written->suffix;
    item->hash = written->hash;
    item->next = *head;
    *head = at;
}

void bk_suggestions_start(
    bk_suggestions *self, const bk_reader *reader, bk_byte cursor, bool is_kept) {
    bk_suggestion_line line = bk_suggestion_line_open(reader, cursor);
    const bk_suggestions_seen seen = bk_suggestions_look(self, reader, &line);
    const bool stays = is_kept && seen.at != BK_INDEX_NONE &&
                       suggestion_is_good(self, reader, seen.at, cursor);
    suggestions_leave_groups(self);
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
    const bk_suggestion_edit edit = bk_suggestions_edit(self, 0);
    const suggestion_written written = written_by(reader, &edit, false);
    suggestions_group(self, 0, &written);
    BK_ASSERT(self->count <= self->limits.count);
    BK_ASSERT(self->text_bytes <= self->limits.text_bytes);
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

// Copies the text of one to the end of the list, and says where it goes.
static bk_suggestion suggestions_copy(bk_suggestions *self, const bk_reader *reader,
    const bk_suggestion_edit *edit, bool is_of_lines) {
    bk_suggestion_edit placed = *edit;
    uint8_t *text = &self->text[self->text_bytes];
    BK_ASSERT(edit->text.size <= self->limits.text_bytes - self->text_bytes);
    BK_ASSERT(!is_of_lines || edit->start.at > 0);
    if (is_of_lines) {
        text[0] = '\n';
        bk_memory_copy(&text[1], edit->text.text, edit->text.size - 1U);
        placed.start.at -= 1U;
        placed.end.at -= 1U;
    } else if (edit->text.size > 0) {
        bk_memory_copy(text, edit->text.text, edit->text.size);
    }
    const bk_spot length = length_of(reader, placed.start, placed.end);
    const bk_suggestion copied = {.start = placed.start,
        .end = placed.end,
        .first = bk_spot_at(reader, placed.start.at),
        .lines = length.line.at,
        .column = length.column,
        .text_start = self->text_bytes,
        .text_bytes = edit->text.size,
        .next = BK_INDEX_NONE};
    self->text_bytes += edit->text.size;
    return copied;
}

bool bk_suggestions_add(
    bk_suggestions *self, const bk_reader *reader, const bk_suggestion_edit *edit, uint32_t id) {
    BK_ASSERT(id != BK_INDEX_NONE);
    BK_ASSERT(edit->end.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const suggestion_written written = written_by(reader, edit, edit_is_of_lines(reader, edit));
    const uint32_t at = suggestions_find(self, &written);
    const bool takes_place = at == 0 && self->has_kept;
    if (at != BK_INDEX_NONE && !takes_place) return true;
    if (!takes_place && self->count == self->limits.count) return false;
    const uint32_t left = takes_place ? self->items[0].text_bytes : 0;
    if (edit->text.size > self->limits.text_bytes - (self->text_bytes - left)) return false;
    if (takes_place) suggestions_first_leave(self);
    bk_suggestion item = suggestions_copy(self, reader, edit, written.is_of_lines);
    item.id = id;
    if (takes_place) {
        // It writes the same, so it is in the same group.
        item.prefix = written.prefix;
        item.suffix = written.suffix;
        item.hash = written.hash;
        item.next = self->items[0].next;
        self->items[0] = item;
        return true;
    }
    self->items[self->count] = item;
    self->count += 1;
    suggestions_group(self, self->count - 1U, &written);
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
