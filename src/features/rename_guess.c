#include "features/rename_guess.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/word_at.h"
#include "features/letter_diff.h"
#include "features/suggestions.h"
#include "rules/language.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define OLD 0U
#define NEW 1U
#define ROUNDS 256U
#define STEPS_MAX (1ULL << 24U)

bk_rename_guess bk_rename_guess_create(bk_arena *arena) {
    const bk_letter_diff_limits limits = {
        .letters_max = BK_RENAME_GUESS_BYTES_MAX, .rounds_max = ROUNDS};
    bk_rename_guess self = {.diff = bk_letter_diff_create(arena, &limits)};
    BK_ASSERT(self.diff.changes_max > 0);
    const uint64_t places = (uint64_t)BK_RENAME_GUESS_BYTES_MAX + 1U;
    for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
        self.texts[side] = bk_arena_take(arena, BK_RENAME_GUESS_BYTES_MAX, 1);
        self.places[side] = bk_arena_take(arena, places * sizeof(uint32_t), alignof(uint32_t));
    }
    self.parts = bk_arena_take(
        arena, (uint64_t)self.diff.changes_max * sizeof(bk_rename_part), alignof(bk_rename_part));
    BK_ASSERT(self.parts_count == 0);
    return self;
}

// The letters of both texts, for the diff.
static void letters_read(bk_rename_guess *self) {
    for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
        uint32_t count = 0;
        BK_ASSERT(self->bytes[side] <= BK_RENAME_GUESS_BYTES_MAX);
        for (uint32_t at = 0; at < self->bytes[side];) {
            const uint8_t *letter = &self->texts[side][at];
            self->diff.letters[side][count] = bk_utf8_point(letter);
            self->places[side][count] = at;
            at += bk_utf8_letter_bytes(letter, self->bytes[side] - at);
            count += 1U;
        }
        self->places[side][count] = self->bytes[side];
        self->diff.counts[side] = count;
        BK_ASSERT(count <= self->bytes[side]);
    }
}

// The whole lines of the edit, before and after it, so that a name of which only a part changes is
// seen. False if they are too long.
static bool guess_lines(bk_rename_guess *self, const bk_reader *reader,
    const bk_suggestion_edit *edit, bk_line_bytes *lines) {
    const bk_line first = {bk_reader_place(reader, edit->start).of[BK_SUM_BREAKS]};
    const bk_line last = {bk_reader_place(reader, edit->end).of[BK_SUM_BREAKS]};
    lines->start = bk_reader_line(reader, first).start;
    lines->end = bk_reader_line(reader, last).end;
    const uint32_t before = edit->start.at - lines->start;
    const uint32_t after = lines->end - edit->end.at;
    const uint64_t bytes = (uint64_t)before + edit->text.size + after;
    BK_ASSERT(lines->start <= edit->start.at);
    BK_ASSERT(edit->end.at <= lines->end);
    if (lines->end - lines->start > BK_RENAME_GUESS_BYTES_MAX) return false;
    if (bytes > BK_RENAME_GUESS_BYTES_MAX) return false;
    self->bytes[OLD] = lines->end - lines->start;
    self->bytes[NEW] = (uint32_t)bytes;
    uint8_t *text = self->texts[NEW];
    (void)bk_reader_copy(reader, (bk_byte){lines->start}, self->texts[OLD], self->bytes[OLD]);
    (void)bk_reader_copy(reader, (bk_byte){lines->start}, text, before);
    bk_memory_copy(&text[before], edit->text.text, edit->text.size);
    (void)bk_reader_copy(reader, edit->end, &text[before + edit->text.size], after);
    letters_read(self);
    return true;
}

static bk_name text_of(const bk_rename_guess *self, uint32_t side, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= self->bytes[side]);
    return (bk_name){.text = &self->texts[side][start], .size = end - start};
}

static bk_spot guess_spot(const bk_reader *reader, bk_byte place) {
    const bk_line line = {bk_reader_place(reader, place).of[BK_SUM_BREAKS]};
    const uint32_t start = bk_reader_line(reader, line).start;
    BK_ASSERT(start <= place.at);
    BK_ASSERT(place.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    return (bk_spot){.line = line, .column = place.at - start};
}

// Two changes in the same word are one: from `foo` to `abcfoobar`.
static void guess_join(
    bk_rename_guess *self, bk_editor *editor, const bk_reader *reader, uint32_t base) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < self->diff.changes_count; index += 1) {
        const bk_letter_change change = self->diff.changes[index];
        bk_letter_change *last = count == 0 ? NULL : &self->diff.changes[count - 1U];
        bool is_joined = false;
        if (last != NULL && change.start[OLD] > last->start[OLD] + last->count[OLD]) {
            const uint32_t from = self->places[OLD][last->start[OLD] + last->count[OLD]];
            const uint32_t gap = self->places[OLD][change.start[OLD]] - from;
            const bk_spot spot = guess_spot(reader, (bk_byte){base + from});
            bk_word word = {.start = 0, .end = 0};
            is_joined = bk_word_at_spot(editor, spot, &word) == BK_OK &&
                        word.start <= spot.column && spot.column + gap <= word.end;
        }
        if (!is_joined) {
            self->diff.changes[count] = change;
            count += 1U;
            continue;
        }
        for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
            last->count[side] = change.start[side] + change.count[side] - last->start[side];
        }
    }
    BK_ASSERT(count <= self->diff.changes_count);
    BK_ASSERT(count > 0 || self->diff.changes_count == 0);
    self->diff.changes_count = count;
}

static bool names_are_same(bk_name one, bk_name other) {
    BK_ASSERT(one.text != NULL);
    BK_ASSERT(other.text != NULL);
    return one.size == other.size && bk_memory_is_equal(one.text, other.text, one.size);
}

// Letters that may be a part of a name, or none.
static bool part_may_be_name(bk_editor *editor, bk_spot spot, bk_name text) {
    BK_ASSERT(text.text != NULL);
    BK_ASSERT(text.size <= BK_RENAME_GUESS_BYTES_MAX);
    for (uint32_t at = 0; at < text.size;) {
        if (bk_letter_is_space(bk_utf8_point(&text.text[at]))) return false;
        at += bk_utf8_letter_bytes(&text.text[at], text.size - at);
    }
    return text.size == 0 || bk_word_is_whole(editor, spot, text);
}

// One change, in bytes of both texts.
typedef struct name_change {
    uint32_t start[BK_LETTER_DIFF_SIDES];
    uint32_t end[BK_LETTER_DIFF_SIDES];
} name_change;

// The name that a change is a part of, in the line. False if it is in none, or if it is not code.
static bool guess_name(const bk_rename_guess *self, bk_editor *editor, bk_spot spot,
    const name_change *change, bk_word *name) {
    const bk_name out = text_of(self, OLD, change->start[OLD], change->end[OLD]);
    const bk_name in = text_of(self, NEW, change->start[NEW], change->end[NEW]);
    BK_ASSERT(out.size > 0 || in.size > 0);
    if (!part_may_be_name(editor, spot, out) || !part_may_be_name(editor, spot, in)) return false;
    if (bk_word_at_spot(editor, spot, name) != BK_OK) return false;
    BK_ASSERT(name->start < name->end);
    // What goes in at the end of a name is of that name, and not of what comes next.
    const bool is_after = out.size == 0 && spot.column == name->end;
    const bk_spot at = {.line = spot.line, .column = is_after ? name->start : spot.column};
    uint32_t kind = 0;
    const bk_word token = bk_token_at_spot(editor, at, &kind);
    return kind == BK_CODE_PLAIN && token.start == name->start && token.end == name->end;
}

// Whether a change writes a part of the new name. `moved` is how much longer the text before it is.
static bool change_is_name(bk_rename_guess *self, bk_editor *editor, const bk_reader *reader,
    uint32_t base, const name_change *change, bk_rename_part *part) {
    const bk_spot spot = guess_spot(reader, (bk_byte){base + change->start[OLD]});
    bk_word word = {.start = 0, .end = 0};
    if (!guess_name(self, editor, spot, change, &word)) return false;
    // Where the line of the change starts, in the old text.
    const uint32_t line = change->start[OLD] - spot.column;
    const uint32_t start = line + word.start;
    const uint32_t end = line + word.end;
    if (end < change->end[OLD]) return false;
    const bk_name old = text_of(self, OLD, start, end);
    if (self->name_old.size == 0) self->name_old = old;
    if (!names_are_same(self->name_old, old)) return false;
    // What is before and after the change inside of the name is the same in both texts.
    const uint32_t from = change->start[NEW] - (change->start[OLD] - start);
    const uint32_t to = change->end[NEW] + (end - change->end[OLD]);
    BK_ASSERT(from <= to);
    if (from == to) return false;
    const bk_name name = text_of(self, NEW, from, to);
    if (self->name_new.size == 0) {
        self->name_new = name;
        self->place = (bk_byte){base + start};
    }
    if (!names_are_same(self->name_new, name)) return false;
    part->edit = (bk_suggestion_edit){.start = {base + start}, .end = {base + end}, .text = name};
    BK_ASSERT(part->edit.start.at < part->edit.end.at);
    return true;
}

bool bk_rename_guess_run(bk_rename_guess *self, bk_editor *editor, const bk_suggestion_edit *edit) {
    const bk_reader reader = bk_document_reader(editor->document);
    BK_ASSERT(edit->start.at <= edit->end.at);
    BK_ASSERT(edit->end.at <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    self->parts_count = 0;
    self->name_old = (bk_name){.size = 0};
    self->name_new = (bk_name){.size = 0};
    bk_line_bytes lines = {.start = 0, .end = 0};
    if (!guess_lines(self, &reader, edit, &lines)) return false;
    if (!bk_letter_diff_run(&self->diff, true, STEPS_MAX)) return false;
    guess_join(self, editor, &reader, lines.start);
    for (uint32_t index = 0; index < self->diff.changes_count; index += 1) {
        const bk_letter_change *letters = &self->diff.changes[index];
        name_change change = {.start = {0}};
        for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
            change.start[side] = self->places[side][letters->start[side]];
            change.end[side] = self->places[side][letters->start[side] + letters->count[side]];
        }
        bk_rename_part part = {.edit = {.start = {lines.start + change.start[OLD]},
                                   .end = {lines.start + change.end[OLD]},
                                   .text = text_of(self, NEW, change.start[NEW], change.end[NEW])}};
        part.is_name = change_is_name(self, editor, &reader, lines.start, &change, &part);
        self->parts[self->parts_count] = part;
        self->parts_count += 1U;
    }
    if (self->name_old.size == 0 || self->name_new.size == 0) return false;
    if (names_are_same(self->name_old, self->name_new)) return false;
    const bk_spot spot = guess_spot(&reader, self->place);
    return part_may_be_name(editor, spot, self->name_old) &&
           part_may_be_name(editor, spot, self->name_new);
}
