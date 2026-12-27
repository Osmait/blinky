#include "edit/cases.h"

#include "base/assert.h"
#include "base/letter_case.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/case_text.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/lines.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "edit/words.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CASE_BMP_LAST 0xFFFFU

// What ends a line for `^` and `$` with the flag `m`.
static bool case_is_line_end(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    return point == '\n' || point == '\r' || point == 0x2028U || point == 0x2029U;
}

// Whether `^` with the flag `m` matches at `at`.
static bool case_is_line_start(bk_name text, uint32_t at) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (at == 0) return true;
    uint32_t bytes = 0;
    return case_is_line_end(bk_case_point(text, bk_case_before(text, at), &bytes));
}

// The letters of `toLowerCase` of a whole text, one at a time.
typedef struct case_lowered {
    bk_name text;
    uint32_t at;
    uint32_t letters[BK_LETTER_CASE_MAX];
    uint32_t count;
    uint32_t next;
} case_lowered;

// The next letter, or false at the end.
static bool case_lowered_next(case_lowered *self, uint32_t *point) {
    BK_ASSERT(self->next <= self->count);
    BK_ASSERT(self->at <= self->text.size);
    if (self->next == self->count) {
        if (self->at == self->text.size) return false;
        uint32_t bytes = 0;
        const uint32_t read = bk_case_point(self->text, self->at, &bytes);
        const bool is_final = read == BK_LETTER_SIGMA &&
                              bk_case_is_cased_before(self->text, self->at, 0, NULL, 0) &&
                              !bk_case_is_cased_after(
                                  self->text, self->at + bytes, self->text.size);
        self->letters[0] = BK_LETTER_FINAL_SIGMA;
        self->count = is_final ? 1U : bk_letter_lower(read, self->letters);
        self->next = 0;
        self->at += bytes;
    }
    BK_ASSERT(self->count > 0);
    BK_ASSERT(self->count <= BK_LETTER_CASE_MAX);
    BK_ASSERT(self->next < self->count);
    *point = self->letters[self->next];
    self->next += 1U;
    return true;
}

bool bk_case_is_same_lower(bk_name first, bk_name second) {
    BK_ASSERT(first.text != NULL || first.size == 0);
    BK_ASSERT(second.text != NULL || second.size == 0);
    case_lowered one = {.text = first};
    case_lowered other = {.text = second};
    // Each letter of a text gives at most `BK_LETTER_CASE_MAX`, and each step takes one.
    const uint64_t steps = (uint64_t)first.size * BK_LETTER_CASE_MAX + 1U;
    for (uint64_t step = 0; step < steps; step += 1) {
        uint32_t letter = 0;
        uint32_t other_letter = 0;
        const bool has = case_lowered_next(&one, &letter);
        if (has != case_lowered_next(&other, &other_letter)) return false;
        if (!has) return true;
        if (letter != other_letter) return false;
    }
    BK_ASSERT(false);
    return false;
}

// Title case -------------------------------------------------------------------------------------

// `(^|[^\p{L}\p{N}']|((^|\P{L})'))\p{L}` at `at`: where the match ends, or `at` for none.
static uint32_t case_title_end(bk_name text, uint32_t at) {
    BK_ASSERT(at < text.size);
    const bool is_start = case_is_line_start(text, at);
    uint32_t first_bytes = 0;
    const uint32_t first = bk_case_point(text, at, &first_bytes);
    const bool is_letter = bk_case_is(first, BK_LETTER_LETTER);
    if (is_start && is_letter) return at + first_bytes;
    const uint32_t second_at = at + first_bytes;
    if (second_at == text.size) return at;
    uint32_t second_bytes = 0;
    const uint32_t second = bk_case_point(text, second_at, &second_bytes);
    const bool is_second_letter = bk_case_is(second, BK_LETTER_LETTER);
    const bool is_other = !is_letter && !bk_case_is(first, BK_LETTER_NUMBER) && first != '\'';
    if (is_other && is_second_letter) return second_at + second_bytes;
    if (is_start && first == '\'' && is_second_letter) return second_at + second_bytes;
    const uint32_t third_at = second_at + second_bytes;
    if (is_letter || second != '\'' || third_at == text.size) return at;
    uint32_t third_bytes = 0;
    const bool is_third_letter = bk_case_is(
        bk_case_point(text, third_at, &third_bytes), BK_LETTER_LETTER);
    BK_ASSERT(third_bytes > 0);
    return is_third_letter ? third_at + third_bytes : at;
}

// `replace(titleBoundary, (b) => b.toLocaleUpperCase())`, after the text was lowered.
static void case_title(bk_case_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(out != NULL);
    for (uint32_t at = 0; at < text.size;) {
        const uint32_t end = case_title_end(text, at);
        if (end > at) {
            bk_case_upper(out, text, at, end);
            at = end;
            continue;
        }
        uint32_t bytes = 0;
        (void)bk_case_point(text, at, &bytes);
        bk_case_copy(out, text, at, at + bytes);
        at += bytes;
    }
}

// Snake and kebab case ---------------------------------------------------------------------------

// `replace(/(\p{Ll})(\p{Lu})/gmu, '$1' + mark + '$2')`.
static void case_pairs(bk_case_out *out, bk_name text, uint32_t mark) {
    BK_ASSERT(mark == '_' || mark == '-');
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes = 0;
        const uint32_t point = bk_case_point(text, at, &bytes);
        bk_case_copy(out, text, at, at + bytes);
        at += bytes;
        if (!bk_case_is(point, BK_LETTER_LOWER) || at == text.size) continue;
        uint32_t next_bytes = 0;
        if (!bk_case_is(bk_case_point(text, at, &next_bytes), BK_LETTER_UPPER)) continue;
        bk_case_put(out, mark);
        bk_case_copy(out, text, at, at + next_bytes);
        at += next_bytes;
    }
}

// `replace(/(\p{Lu}|\p{N})(\p{Lu})(\p{Ll})/gmu, '$1' + mark + '$2$3')`, which is the same as the
// one of kebab case with two groups.
static void case_capitals(bk_case_out *out, bk_name text, uint32_t mark) {
    BK_ASSERT(mark == '_' || mark == '-');
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes[3] = {0, 0, 0};
        uint32_t points[3] = {0, 0, 0};
        uint32_t count = 0;
        for (uint32_t next = at; count < 3U && next < text.size; count += 1) {
            points[count] = bk_case_point(text, next, &bytes[count]);
            next += bytes[count];
        }
        const bool is_match = count == 3U &&
                              bk_case_is(points[0], BK_LETTER_UPPER | BK_LETTER_NUMBER) &&
                              bk_case_is(points[1], BK_LETTER_UPPER) &&
                              bk_case_is(points[2], BK_LETTER_LOWER);
        bk_case_copy(out, text, at, at + bytes[0]);
        at += bytes[0];
        if (!is_match) continue;
        bk_case_put(out, mark);
        bk_case_copy(out, text, at, at + bytes[1] + bytes[2]);
        at += bytes[1] + bytes[2];
    }
}

// `replace(/(\S)(_)(\S)/gm, '$1-$3')`.
static void case_underscores(bk_case_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(out != NULL);
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes = 0;
        const uint32_t point = bk_case_point(text, at, &bytes);
        bk_case_copy(out, text, at, at + bytes);
        at += bytes;
        const bool has_two = at < text.size && text.text[at] == '_' && at + 1U < text.size;
        if (bk_indent_is_space(point) || !has_two) continue;
        uint32_t third_bytes = 0;
        if (bk_indent_is_space(bk_case_point(text, at + 1U, &third_bytes))) continue;
        bk_case_put(out, '-');
        bk_case_copy(out, text, at + 1U, at + 1U + third_bytes);
        at += 1U + third_bytes;
    }
}

// Camel case -------------------------------------------------------------------------------------

static bool case_is_camel_mark(uint32_t point, bool is_lines) {
    BK_ASSERT(point <= 0x10FFFFU);
    if (point == '_' || point == '-') return true;
    return !is_lines && bk_indent_is_space(point);
}

// The first word, with `replace(/^(\p{Lu}[^\p{Lu}])/gmu, (start) => start.toLocaleLowerCase())`.
static void case_camel_first(bk_case_out *out, bk_name text, uint32_t end) {
    BK_ASSERT(end <= text.size);
    BK_ASSERT(out != NULL);
    const bk_name word = {.text = text.text, .size = end};
    for (uint32_t at = 0; at < end;) {
        uint32_t bytes = 0;
        const uint32_t point = bk_case_point(word, at, &bytes);
        uint32_t next_bytes = 0;
        const bool is_match = case_is_line_start(word, at) && bk_case_is(point, BK_LETTER_UPPER) &&
                              at + bytes < end &&
                              !bk_case_is(
                                  bk_case_point(word, at + bytes, &next_bytes), BK_LETTER_UPPER);
        const uint32_t taken = is_match ? bytes + next_bytes : bytes;
        if (is_match) {
            bk_case_lower(out, word, at, at + taken, NULL, 0);
        } else {
            bk_case_copy(out, word, at, at + taken);
        }
        at += taken;
    }
}

// `word.substring(0, 1).toLocaleUpperCase() + word.substring(1)`: half of a letter outside the
// BMP has no case, so that letter stays.
static void case_capital_first(bk_case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(end <= text.size);
    uint32_t bytes = 0;
    const uint32_t point = bk_case_point(text, start, &bytes);
    if (point <= CASE_BMP_LAST) {
        bk_case_upper(out, text, start, start + bytes);
    } else {
        bk_case_copy(out, text, start, start + bytes);
    }
    bk_case_copy(out, text, start + bytes, end);
}

static void case_camel(bk_case_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    bool is_lines = false;
    for (uint32_t at = 0; at < text.size; at += 1) {
        is_lines = is_lines || text.text[at] == '\n' || text.text[at] == '\r';
    }
    uint32_t start = 0;
    bool is_first = true;
    while (start <= text.size) {
        uint32_t end = start;
        uint32_t bytes = 0;
        while (end < text.size && !case_is_camel_mark(bk_case_point(text, end, &bytes), is_lines)) {
            end += bytes;
        }
        if (is_first) {
            case_camel_first(out, text, end);
        } else if (end > start) {
            case_capital_first(out, text, start, end);
        }
        is_first = false;
        if (end == text.size) break;
        // `split` takes the whole run of marks.
        while (end < text.size && case_is_camel_mark(bk_case_point(text, end, &bytes), is_lines)) {
            end += bytes;
        }
        start = end;
    }
    BK_ASSERT(!is_first);
}

// Pascal case ------------------------------------------------------------------------------------

// Whether a line of the letters, `upper` and then those of the text, is all capitals, as
// `/^\p{Lu}+$/mu`.
static bool case_has_capital_line(
    const uint32_t *upper, uint32_t upper_count, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(upper_count <= BK_LETTER_CASE_MAX);
    BK_ASSERT(start <= end);
    uint32_t length = 0;
    bool is_all = true;
    for (uint32_t index = 0, at = start; index < upper_count || at < end;) {
        uint32_t point = 0;
        if (index < upper_count) {
            point = upper[index];
            index += 1;
        } else {
            uint32_t bytes = 0;
            point = bk_case_point(text, at, &bytes);
            at += bytes;
        }
        if (case_is_line_end(point)) {
            if (length > 0 && is_all) return true;
            length = 0;
            is_all = true;
            continue;
        }
        length += 1;
        is_all = is_all && bk_case_is(point, BK_LETTER_UPPER);
    }
    return length > 0 && is_all;
}

// One word: its first unit of UTF-16 in upper case, and the rest in lower case if a line of it is
// all capitals.
static void case_pascal_word(bk_case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(end <= text.size);
    uint32_t bytes = 0;
    const uint32_t point = bk_case_point(text, start, &bytes);
    uint32_t upper[BK_LETTER_CASE_MAX] = {point, 0, 0};
    const uint32_t count = point <= CASE_BMP_LAST ? bk_letter_upper(point, upper) : 1U;
    const uint32_t rest = start + bytes;
    // `normalizedWord.length > 1`, in units of UTF-16.
    const bool is_long = count > 1U || point > CASE_BMP_LAST || rest < end;
    if (!is_long || !case_has_capital_line(upper, count, text, rest, end)) {
        bk_case_put_all(out, upper, count);
        bk_case_copy(out, text, rest, end);
        return;
    }
    bk_case_put(out, upper[0]);
    for (uint32_t index = 1; index < count; index += 1) {
        BK_ASSERT(upper[index] != BK_LETTER_SIGMA);
        uint32_t letters[BK_LETTER_CASE_MAX];
        bk_case_put_all(out, letters, bk_letter_lower(upper[index], letters));
    }
    bk_case_lower(out, text, rest, end, &upper[1], count - 1U);
}

// Words end at `_`, a blank, a tab or `-`, which go, and after `.`, which stays.
static void case_pascal(bk_case_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(out != NULL);
    uint32_t start = 0;
    for (uint32_t at = 0; at < text.size; at += 1) {
        const uint8_t byte = text.text[at];
        const bool is_mark = byte == '_' || byte == ' ' || byte == '\t' || byte == '-';
        if (!is_mark && byte != '.') continue;
        const uint32_t end = is_mark ? at : at + 1U;
        if (end > start) case_pascal_word(out, text, start, end);
        start = at + 1U;
    }
    if (text.size > start) case_pascal_word(out, text, start, text.size);
}

// Steps ------------------------------------------------------------------------------------------

uint32_t bk_case_steps(bk_case_way way) {
    BK_ASSERT(way <= BK_CASE_KEBAB);
    uint32_t steps = 1;
    if (way == BK_CASE_TITLE) steps = 2;
    if (way == BK_CASE_SNAKE) steps = 3;
    if (way == BK_CASE_KEBAB) steps = 4;
    BK_ASSERT(steps <= 4U);
    return steps;
}

uint32_t bk_case_write(bk_case_way way, uint32_t step, bk_name text, uint8_t *to) {
    BK_ASSERT(step < bk_case_steps(way));
    BK_ASSERT(text.text != NULL || text.size == 0);
    bk_case_out out = {.to = to, .size = 0};
    const bool is_last = step + 1U == bk_case_steps(way);
    const uint32_t mark = way == BK_CASE_SNAKE ? '_' : '-';
    if (way == BK_CASE_UPPER) {
        bk_case_upper(&out, text, 0, text.size);
    } else if (way == BK_CASE_CAMEL) {
        case_camel(&out, text);
    } else if (way == BK_CASE_PASCAL) {
        case_pascal(&out, text);
    } else if (way == BK_CASE_TITLE && is_last) {
        case_title(&out, text);
    } else if (way == BK_CASE_LOWER || way == BK_CASE_TITLE || is_last) {
        bk_case_lower(&out, text, 0, text.size, NULL, 0);
    } else if (way == BK_CASE_KEBAB && step == 0) {
        case_underscores(&out, text);
    } else if (step + 2U == bk_case_steps(way)) {
        case_capitals(&out, text, mark);
    } else {
        case_pairs(&out, text, mark);
    }
    return out.size;
}

// The action -------------------------------------------------------------------------------------

// The steps of a way on the text of `range`, in room of the executor, and that text as one edit.
// The room of the steps before the last goes back.
static void case_one(
    bk_editor *editor, const bk_reader *reader, bk_selection range, bk_case_way way) {
    BK_ASSERT(bk_spot_compare(range.anchor, range.place) <= 0);
    BK_ASSERT(way <= BK_CASE_KEBAB);
    const uint64_t start = bk_spot_byte(reader, range.anchor);
    const uint64_t end = bk_spot_byte(reader, range.place);
    BK_ASSERT(end - start <= UINT32_MAX);
    uint8_t *first = bk_executor_text(&editor->executor, (uint32_t)(end - start));
    if (first == NULL) return;
    const uint64_t copied = bk_reader_copy(reader, (bk_byte){(uint32_t)start}, first, end - start);
    BK_ASSERT(copied == end - start);
    bk_name text = {.text = first, .size = (uint32_t)(end - start)};
    uint64_t taken = text.size;
    for (uint32_t step = 0; step < bk_case_steps(way); step += 1) {
        const uint32_t bytes = bk_case_write(way, step, text, NULL);
        uint8_t *to = bk_executor_text(&editor->executor, bytes);
        if (to == NULL) return;
        const uint32_t written = bk_case_write(way, step, text, to);
        BK_ASSERT(written == bytes);
        text = (bk_name){.text = to, .size = bytes};
        taken += bytes;
    }
    // The last text goes where the first one was, before them, and the rest of the room back.
    for (uint32_t at = 0; at < text.size; at += 1) first[at] = text.text[at];
    BK_ASSERT(taken >= text.size);
    bk_executor_text_less(&editor->executor, (uint32_t)(taken - text.size));
    bk_executor_add(
        &editor->executor, reader, range, text.size == 0 ? NULL : first, text.size, false);
}

bk_done bk_cases_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_CASE);
    BK_ASSERT(command->case_way <= BK_CASE_KEBAB);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    bk_word_classes words = bk_words_of(&moves, editor->settings.word_separators);
    bk_word_seen seen = {.next = {0}};
    words.seen = &seen;
    bk_selection last = {.anchor = {.column = 0}}; // Empty, as none of the ranges is.
    bk_lines_edits_start(editor);
    bk_cursors_order(&editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t index = editor->cursors.order[at];
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_selection range = {
            .anchor = bk_selection_first(&selection), .place = bk_selection_last(&selection)};
        if (bk_selection_is_empty(&selection) && !bk_words_at(&words, selection.place, &range)) {
            continue;
        }
        // Two cursors in one word. `bk_lines_edits_end` would say the same, because one edit is
        // over the other, after writing the word for each one of them.
        const bool is_same = bk_spot_is_same(range.anchor, last.anchor) &&
                             bk_spot_is_same(range.place, last.place);
        if (is_same) return (bk_done){.result = BK_INVALID};
        last = range;
        case_one(editor, &reader, range, command->case_way);
    }
    return bk_lines_edits_end(editor, false);
}
