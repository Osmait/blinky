#include "features/edit_look.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/indent.h"
#include "features/edit_lines.h"
#include "features/edit_piece.h"
#include "features/suggestions.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WORD_UNITS_MAX 100U // `InlineEditsWordReplacementView.MAX_LENGTH`.

// The last line of a text.
static bk_name last_line(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    uint32_t start = text.size;
    while (start > 0 && text.text[start - 1U] != '\n') start -= 1U;
    BK_ASSERT(start <= text.size);
    if (start == text.size) return (bk_name){.text = text.text};
    return (bk_name){.text = &text.text[start], .size = text.size - start};
}

static bool has_break(bk_name text) {
    const uint32_t size = last_line(text).size;
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(size <= text.size);
    return size < text.size;
}

static bool is_blank(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size;) {
        if (!bk_indent_is_space(bk_utf8_point(&text.text[at]))) return false;
        at += bk_utf8_letter_bytes(&text.text[at], text.size - at);
        BK_ASSERT(at <= text.size);
    }
    return true;
}

static uint32_t look_units(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    const uint32_t units = text.size == 0 ? 0 : bk_name_units(text);
    BK_ASSERT(units <= text.size);
    return units;
}

// What a piece takes out.
typedef struct look_out {
    uint32_t units; // Of its last line, which is what Monaco calls its columns.
    uint32_t units_all;
    bool is_blank;
    bool has_tab;
} look_out;

static look_out out_of(const bk_reader *reader, const bk_suggestion_edit *edit) {
    look_out out = {.is_blank = true};
    BK_ASSERT(edit->start.at <= edit->end.at);
    bk_letters letters = bk_letters_open(reader, edit->start);
    uint32_t point = 0;
    while (letters.place.at < edit->end.at && bk_letters_next(&letters, &point)) {
        const uint32_t units = point > 0xFFFFU ? 2U : 1U;
        out.units = point == '\n' ? 0 : out.units + units;
        out.units_all += units;
        out.has_tab = out.has_tab || point == '\t';
        out.is_blank = out.is_blank && bk_indent_is_space(point);
    }
    BK_ASSERT(letters.place.at == edit->end.at);
    return out;
}

// `isDeletion`.
static bool only_takes_out(const bk_edit_look_question *question) {
    BK_ASSERT(question->count > 0);
    BK_ASSERT(question->pieces != NULL);
    for (uint32_t index = 0; index < question->count; index += 1) {
        const bk_suggestion_edit *edit = &question->pieces[index].edit;
        if (edit->start.at == edit->end.at || !is_blank(edit->text)) return false;
        const look_out out = out_of(question->reader, edit);
        if (out.is_blank && out.units_all <= look_units(edit->text)) return false;
    }
    return true;
}

static bool has_tab(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size; at += 1) {
        if (text.text[at] == '\t') return true;
    }
    return false;
}

// Whether the only piece changes a word, and is not too long. Letters that go in before a blank
// change none.
static bool is_word(const bk_edit_look_question *question) {
    const bk_suggestion_edit *edit = &question->pieces[0].edit;
    BK_ASSERT(question->count == 1);
    BK_ASSERT(edit->start.at <= edit->end.at);
    if (question->lines->old_count != 1 || question->lines->new_count != 1) return false;
    const look_out out = out_of(question->reader, edit);
    if (out.units >= WORD_UNITS_MAX) return false;
    if (look_units(last_line(edit->text)) >= WORD_UNITS_MAX) return false;
    if (out.has_tab || has_tab(edit->text)) return false;
    if (edit->start.at < edit->end.at) return true;
    bk_letters letters = bk_letters_open(question->reader, edit->start);
    uint32_t point = 0;
    return bk_letters_next(&letters, &point) && !bk_indent_is_space(point);
}

bk_edit_look bk_edit_look_of(const bk_edit_look_question *question) {
    const bk_edit_lines *lines = question->lines;
    const bk_suggestion_edit *edit = &question->pieces[0].edit;
    BK_ASSERT(question->count > 0);
    BK_ASSERT(lines->old_count > 0 || lines->new_count > 0);
    if (question->is_rename) return BK_EDIT_LOOK_WORDS;
    const bool is_alone = question->count == 1;
    const bool goes_in = is_alone && edit->start.at == edit->end.at;
    const bool has_lines = has_break(edit->text);
    if (goes_in && !has_lines && question->shift != BK_EDIT_SHIFT_NEVER) {
        // Before the cursor in its line, it would move the cursor.
        const bk_tree_sums cursor = bk_reader_place(question->reader, question->cursor);
        const bk_tree_sums place = bk_reader_place(question->reader, edit->start);
        const bool is_above = place.of[BK_SUM_BREAKS] < cursor.of[BK_SUM_BREAKS];
        const bool is_after = question->cursor.at <= edit->start.at;
        return is_above || is_after ? BK_EDIT_LOOK_INSERTION : BK_EDIT_LOOK_LINES;
    }
    if (only_takes_out(question)) return BK_EDIT_LOOK_DELETION;
    if (goes_in && has_lines && question->shift == BK_EDIT_SHIFT_ALWAYS) return BK_EDIT_LOOK_ROWS;
    if (is_alone && is_word(question)) return BK_EDIT_LOOK_WORDS;
    if (lines->old_count == 0 || lines->new_count == 0) return BK_EDIT_LOOK_BESIDE;
    if (lines->old_count == 1 && lines->new_count == 1) return BK_EDIT_LOOK_LINES;
    return question->goes_beside ? BK_EDIT_LOOK_BESIDE : BK_EDIT_LOOK_LINES;
}

bool bk_edit_look_holds(bk_edit_look look, const bk_edit_look_question *question) {
    const bk_edit_lines *lines = question->lines;
    const bk_suggestion_edit *edit = &question->pieces[0].edit;
    BK_ASSERT(question->count > 0);
    BK_ASSERT(look <= BK_EDIT_LOOK_BESIDE);
    const bool goes_in = question->count == 1 && edit->start.at == edit->end.at;
    const bool has_both = lines->old_count > 0 && lines->new_count > 0;
    if (look == BK_EDIT_LOOK_INSERTION) return goes_in && !has_break(edit->text);
    if (look == BK_EDIT_LOOK_ROWS) return goes_in && has_break(edit->text);
    if (look == BK_EDIT_LOOK_DELETION) return only_takes_out(question);
    if (look == BK_EDIT_LOOK_WORDS) {
        return question->is_rename || (lines->old_count == 1 && lines->new_count == 1);
    }
    return look == BK_EDIT_LOOK_BESIDE || has_both;
}

bk_edit_span bk_edit_look_covers(bk_edit_look look, const bk_edit_lines *lines) {
    const uint32_t first = lines->first;
    const uint32_t end = first + lines->old_count;
    BK_ASSERT(first <= end);
    BK_ASSERT(lines->old_count > 0 || lines->new_count > 0);
    if (look == BK_EDIT_LOOK_WORDS) return (bk_edit_span){first + 1U, first + 2U};
    if (look != BK_EDIT_LOOK_LINES) return (bk_edit_span){0, 0};
    // Monaco counts them twice.
    const uint32_t covered = first + (2U * lines->new_count);
    return (bk_edit_span){end, covered > end ? covered : end};
}

// Whether a letter is of the word, or of what is between two blanks.
static bool is_inside(uint32_t point, bool up_to_blanks) {
    if (up_to_blanks) return !bk_indent_is_space(point);
    BK_ASSERT(point <= 0x10FFFFU);
    return (point >= 'a' && point <= 'z') || (point >= 'A' && point <= 'Z');
}

static uint32_t column_of(const bk_reader *reader, bk_byte at) {
    const bk_tree_sums place = bk_reader_place(reader, at);
    const bk_line line = {place.of[BK_SUM_BREAKS]};
    const bk_tree_sums start = bk_reader_place(
        reader, (bk_byte){bk_reader_line(reader, line).start});
    BK_ASSERT(start.of[BK_SUM_BREAKS] == line.at);
    BK_ASSERT(start.of[BK_SUM_UNITS] <= place.of[BK_SUM_UNITS]);
    return place.of[BK_SUM_UNITS] - start.of[BK_SUM_UNITS];
}

// `_growEdits` with one piece. It stops at the pieces before and after it, which join it then.
static bk_edit_word word_grow(
    const bk_edit_look_question *question, uint32_t index, bool up_to_blanks) {
    const bk_suggestion_edit *edit = &question->pieces[index].edit;
    bk_edit_word word = {
        .start = edit->start, .end = edit->end, .text = question->lines->changes[index]};
    const uint32_t from = index == 0 ? 0 : question->pieces[index - 1U].edit.end.at;
    const uint32_t to = index + 1U == question->count ? UINT32_MAX
                                                      : question->pieces[index + 1U].edit.start.at;
    BK_ASSERT(from <= edit->start.at);
    BK_ASSERT(edit->end.at <= to);
    uint32_t point = 0;
    bk_letters start = bk_letters_open(question->reader, edit->start);
    if (bk_letters_next(&start, &point) && is_inside(point, up_to_blanks)) {
        bk_letters letters = bk_letters_open(question->reader, edit->start);
        while (word.start.at > from && bk_letters_back(&letters, &point) &&
               is_inside(point, up_to_blanks)) {
            word.start = letters.place;
        }
    }
    // Monaco takes it for an empty one also when it goes to another line, and ends there before the
    // column where it starts.
    bk_letters end = bk_letters_open(question->reader, edit->end);
    const bool is_empty = column_of(question->reader, edit->end) <=
                          column_of(question->reader, word.start);
    if (is_empty || (bk_letters_back(&end, &point) && is_inside(point, up_to_blanks))) {
        bk_letters letters = bk_letters_open(question->reader, edit->end);
        while (word.end.at < to && bk_letters_next(&letters, &point) &&
               is_inside(point, up_to_blanks)) {
            word.end = letters.place;
        }
    }
    BK_ASSERT(edit->start.at - word.start.at <= word.text.start);
    word.text.start -= edit->start.at - word.start.at;
    word.text.end += word.end.at - edit->end.at;
    return word;
}

static uint32_t words_grow(
    const bk_edit_look_question *question, bk_edit_word *words, bool up_to_blanks) {
    uint32_t count = 0;
    BK_ASSERT(question->count > 0);
    BK_ASSERT(question->count <= question->lines->limits.pieces);
    for (uint32_t index = 0; index < question->count; index += 1) {
        const bk_edit_word word = word_grow(question, index, up_to_blanks);
        BK_ASSERT(word.text.end <= question->lines->text_bytes);
        if (count > 0 && word.start.at <= words[count - 1U].end.at) {
            words[count - 1U].end = word.end;
            words[count - 1U].text.end = word.text.end;
            continue;
        }
        words[count] = word;
        count += 1U;
    }
    BK_ASSERT(count > 0);
    return count;
}

uint32_t bk_edit_look_words(const bk_edit_look_question *question, bk_edit_word *words) {
    const uint32_t count = words_grow(question, words, false);
    BK_ASSERT(words != NULL);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        if (words[index].start.at == words[index].end.at) return words_grow(question, words, true);
    }
    return count;
}
