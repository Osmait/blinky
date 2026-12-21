#include "edit/cases.h"

#include "base/assert.h"
#include "base/letter_case.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/lines.h"
#include "edit/moves.h"
#include "edit/words.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CASE_BMP_LAST 0xFFFFU

// Where the letters go. While `to` is NULL they are only counted.
typedef struct case_out {
    uint8_t *to;
    uint32_t size;
} case_out;

// Reading and writing letters -------------------------------------------------------------------

static void case_put(case_out *out, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    uint8_t bytes[BK_UTF8_LETTER_BYTES_MAX];
    uint32_t count = 0;
    if (point < 0x80U) {
        bytes[count++] = (uint8_t)point;
    } else if (point < 0x800U) {
        bytes[count++] = (uint8_t)(0xC0U | (point >> 6U));
        bytes[count++] = (uint8_t)(0x80U | (point & 0x3FU));
    } else if (point < 0x10000U) {
        bytes[count++] = (uint8_t)(0xE0U | (point >> 12U));
        bytes[count++] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
        bytes[count++] = (uint8_t)(0x80U | (point & 0x3FU));
    } else {
        bytes[count++] = (uint8_t)(0xF0U | (point >> 18U));
        bytes[count++] = (uint8_t)(0x80U | ((point >> 12U) & 0x3FU));
        bytes[count++] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
        bytes[count++] = (uint8_t)(0x80U | (point & 0x3FU));
    }
    BK_ASSERT(count <= BK_UTF8_LETTER_BYTES_MAX);
    if (out->to != NULL) {
        for (uint32_t at = 0; at < count; at += 1) out->to[out->size + at] = bytes[at];
    }
    out->size += count;
}

static void case_put_all(case_out *out, const uint32_t *letters, uint32_t count) {
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    BK_ASSERT(letters != NULL);
    for (uint32_t at = 0; at < count; at += 1) case_put(out, letters[at]);
}

// The letter at `at`, and how many bytes it has. The text of a document is valid.
static uint32_t case_point(bk_name text, uint32_t at, uint32_t *bytes) {
    BK_ASSERT(at < text.size);
    *bytes = bk_utf8_letter_bytes(&text.text[at], text.size - at);
    BK_ASSERT(*bytes > 0);
    return bk_utf8_point(&text.text[at]);
}

// Where the letter before `at` starts.
static uint32_t case_before(bk_name text, uint32_t at) {
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= text.size);
    at -= 1U;
    while (at > 0 && bk_utf8_is_tail(text.text[at])) at -= 1U;
    return at;
}

static bool case_is(uint32_t point, uint32_t bits) {
    BK_ASSERT(bits != 0);
    BK_ASSERT(point <= 0x10FFFFU);
    return (bk_letter_class(point) & bits) != 0;
}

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
    return case_is_line_end(case_point(text, case_before(text, at), &bytes));
}

// The final sigma ------------------------------------------------------------------------------

// `isFollowedByCasedLetter` of ICU, which V8 uses: what can be skipped is skipped, even a letter
// that has a case too.
static bool case_is_cased_next(uint32_t point, bool *is_skipped) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(is_skipped != NULL);
    const uint32_t found = bk_letter_class(point);
    *is_skipped = (found & BK_LETTER_CASE_IGNORABLE) != 0;
    return !*is_skipped && (found & BK_LETTER_CASED) != 0;
}

static bool case_is_cased_after(bk_name text, uint32_t at, uint32_t end) {
    BK_ASSERT(at <= end);
    BK_ASSERT(end <= text.size);
    while (at < end) {
        uint32_t bytes = 0;
        bool is_skipped = false;
        const bool is_cased = case_is_cased_next(case_point(text, at, &bytes), &is_skipped);
        if (!is_skipped) return is_cased;
        at += bytes;
    }
    return false;
}

// The letters `before` come before `start` in the string that JavaScript lowers.
static bool case_is_cased_before(
    bk_name text, uint32_t at, uint32_t start, const uint32_t *before, uint32_t before_count) {
    BK_ASSERT(start <= at);
    BK_ASSERT(before != NULL || before_count == 0);
    bool is_skipped = false;
    while (at > start) {
        at = case_before(text, at);
        uint32_t bytes = 0;
        const bool is_cased = case_is_cased_next(case_point(text, at, &bytes), &is_skipped);
        if (!is_skipped) return is_cased;
    }
    for (uint32_t left = before_count; left > 0; left -= 1U) {
        const bool is_cased = case_is_cased_next(before[left - 1U], &is_skipped);
        if (!is_skipped) return is_cased;
    }
    return false;
}

// `toLowerCase` of the letters from `start` to `end`, after the letters `before`.
static void case_lower(case_out *out, bk_name text, uint32_t start, uint32_t end,
    const uint32_t *before, uint32_t before_count) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text.size);
    for (uint32_t at = start; at < end;) {
        uint32_t bytes = 0;
        const uint32_t point = case_point(text, at, &bytes);
        const bool is_final = point == BK_LETTER_SIGMA &&
                              case_is_cased_before(text, at, start, before, before_count) &&
                              !case_is_cased_after(text, at + bytes, end);
        if (is_final) {
            case_put(out, BK_LETTER_FINAL_SIGMA);
        } else {
            uint32_t letters[BK_LETTER_CASE_MAX];
            case_put_all(out, letters, bk_letter_lower(point, letters));
        }
        at += bytes;
    }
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
        const uint32_t read = case_point(self->text, self->at, &bytes);
        const bool is_final = read == BK_LETTER_SIGMA &&
                              case_is_cased_before(self->text, self->at, 0, NULL, 0) &&
                              !case_is_cased_after(self->text, self->at + bytes, self->text.size);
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

static void case_upper(case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text.size);
    for (uint32_t at = start; at < end;) {
        uint32_t bytes = 0;
        uint32_t letters[BK_LETTER_CASE_MAX];
        case_put_all(out, letters, bk_letter_upper(case_point(text, at, &bytes), letters));
        at += bytes;
    }
}

static void case_copy(case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text.size);
    if (out->to != NULL) {
        for (uint32_t at = start; at < end; at += 1)
            out->to[out->size + at - start] = text.text[at];
    }
    out->size += end - start;
}

// Title case -------------------------------------------------------------------------------------

// `(^|[^\p{L}\p{N}']|((^|\P{L})'))\p{L}` at `at`: where the match ends, or `at` for none.
static uint32_t case_title_end(bk_name text, uint32_t at) {
    BK_ASSERT(at < text.size);
    const bool is_start = case_is_line_start(text, at);
    uint32_t first_bytes = 0;
    const uint32_t first = case_point(text, at, &first_bytes);
    const bool is_letter = case_is(first, BK_LETTER_LETTER);
    if (is_start && is_letter) return at + first_bytes;
    const uint32_t second_at = at + first_bytes;
    if (second_at == text.size) return at;
    uint32_t second_bytes = 0;
    const uint32_t second = case_point(text, second_at, &second_bytes);
    const bool is_second_letter = case_is(second, BK_LETTER_LETTER);
    const bool is_other = !is_letter && !case_is(first, BK_LETTER_NUMBER) && first != '\'';
    if (is_other && is_second_letter) return second_at + second_bytes;
    if (is_start && first == '\'' && is_second_letter) return second_at + second_bytes;
    const uint32_t third_at = second_at + second_bytes;
    if (is_letter || second != '\'' || third_at == text.size) return at;
    uint32_t third_bytes = 0;
    const bool is_third_letter = case_is(
        case_point(text, third_at, &third_bytes), BK_LETTER_LETTER);
    BK_ASSERT(third_bytes > 0);
    return is_third_letter ? third_at + third_bytes : at;
}

// `replace(titleBoundary, (b) => b.toLocaleUpperCase())`, after the text was lowered.
static void case_title(case_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(out != NULL);
    for (uint32_t at = 0; at < text.size;) {
        const uint32_t end = case_title_end(text, at);
        if (end > at) {
            case_upper(out, text, at, end);
            at = end;
            continue;
        }
        uint32_t bytes = 0;
        (void)case_point(text, at, &bytes);
        case_copy(out, text, at, at + bytes);
        at += bytes;
    }
}

// Snake and kebab case ---------------------------------------------------------------------------

// `replace(/(\p{Ll})(\p{Lu})/gmu, '$1' + mark + '$2')`.
static void case_pairs(case_out *out, bk_name text, uint32_t mark) {
    BK_ASSERT(mark == '_' || mark == '-');
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes = 0;
        const uint32_t point = case_point(text, at, &bytes);
        case_copy(out, text, at, at + bytes);
        at += bytes;
        if (!case_is(point, BK_LETTER_LOWER) || at == text.size) continue;
        uint32_t next_bytes = 0;
        if (!case_is(case_point(text, at, &next_bytes), BK_LETTER_UPPER)) continue;
        case_put(out, mark);
        case_copy(out, text, at, at + next_bytes);
        at += next_bytes;
    }
}

// `replace(/(\p{Lu}|\p{N})(\p{Lu})(\p{Ll})/gmu, '$1' + mark + '$2$3')`, which is the same as the
// one of kebab case with two groups.
static void case_capitals(case_out *out, bk_name text, uint32_t mark) {
    BK_ASSERT(mark == '_' || mark == '-');
    BK_ASSERT(text.text != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes[3] = {0, 0, 0};
        uint32_t points[3] = {0, 0, 0};
        uint32_t count = 0;
        for (uint32_t next = at; count < 3U && next < text.size; count += 1) {
            points[count] = case_point(text, next, &bytes[count]);
            next += bytes[count];
        }
        const bool is_match = count == 3U &&
                              case_is(points[0], BK_LETTER_UPPER | BK_LETTER_NUMBER) &&
                              case_is(points[1], BK_LETTER_UPPER) &&
                              case_is(points[2], BK_LETTER_LOWER);
        case_copy(out, text, at, at + bytes[0]);
        at += bytes[0];
        if (!is_match) continue;
        case_put(out, mark);
        case_copy(out, text, at, at + bytes[1] + bytes[2]);
        at += bytes[1] + bytes[2];
    }
}

// `replace(/(\S)(_)(\S)/gm, '$1-$3')`.
static void case_underscores(case_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(out != NULL);
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes = 0;
        const uint32_t point = case_point(text, at, &bytes);
        case_copy(out, text, at, at + bytes);
        at += bytes;
        const bool has_two = at < text.size && text.text[at] == '_' && at + 1U < text.size;
        if (bk_indent_is_space(point) || !has_two) continue;
        uint32_t third_bytes = 0;
        if (bk_indent_is_space(case_point(text, at + 1U, &third_bytes))) continue;
        case_put(out, '-');
        case_copy(out, text, at + 1U, at + 1U + third_bytes);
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
static void case_camel_first(case_out *out, bk_name text, uint32_t end) {
    BK_ASSERT(end <= text.size);
    BK_ASSERT(out != NULL);
    const bk_name word = {.text = text.text, .size = end};
    for (uint32_t at = 0; at < end;) {
        uint32_t bytes = 0;
        const uint32_t point = case_point(word, at, &bytes);
        uint32_t next_bytes = 0;
        const bool is_match = case_is_line_start(word, at) && case_is(point, BK_LETTER_UPPER) &&
                              at + bytes < end &&
                              !case_is(case_point(word, at + bytes, &next_bytes), BK_LETTER_UPPER);
        const uint32_t taken = is_match ? bytes + next_bytes : bytes;
        if (is_match) {
            case_lower(out, word, at, at + taken, NULL, 0);
        } else {
            case_copy(out, word, at, at + taken);
        }
        at += taken;
    }
}

// `word.substring(0, 1).toLocaleUpperCase() + word.substring(1)`: half of a letter outside the
// BMP has no case, so that letter stays.
static void case_capital_first(case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(end <= text.size);
    uint32_t bytes = 0;
    const uint32_t point = case_point(text, start, &bytes);
    if (point <= CASE_BMP_LAST) {
        case_upper(out, text, start, start + bytes);
    } else {
        case_copy(out, text, start, start + bytes);
    }
    case_copy(out, text, start + bytes, end);
}

static void case_camel(case_out *out, bk_name text) {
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
        while (end < text.size && !case_is_camel_mark(case_point(text, end, &bytes), is_lines)) {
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
        while (end < text.size && case_is_camel_mark(case_point(text, end, &bytes), is_lines)) {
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
            point = case_point(text, at, &bytes);
            at += bytes;
        }
        if (case_is_line_end(point)) {
            if (length > 0 && is_all) return true;
            length = 0;
            is_all = true;
            continue;
        }
        length += 1;
        is_all = is_all && case_is(point, BK_LETTER_UPPER);
    }
    return length > 0 && is_all;
}

// One word: its first unit of UTF-16 in upper case, and the rest in lower case if a line of it is
// all capitals.
static void case_pascal_word(case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(end <= text.size);
    uint32_t bytes = 0;
    const uint32_t point = case_point(text, start, &bytes);
    uint32_t upper[BK_LETTER_CASE_MAX] = {point, 0, 0};
    const uint32_t count = point <= CASE_BMP_LAST ? bk_letter_upper(point, upper) : 1U;
    const uint32_t rest = start + bytes;
    // `normalizedWord.length > 1`, in units of UTF-16.
    const bool is_long = count > 1U || point > CASE_BMP_LAST || rest < end;
    if (!is_long || !case_has_capital_line(upper, count, text, rest, end)) {
        case_put_all(out, upper, count);
        case_copy(out, text, rest, end);
        return;
    }
    case_put(out, upper[0]);
    for (uint32_t index = 1; index < count; index += 1) {
        BK_ASSERT(upper[index] != BK_LETTER_SIGMA);
        uint32_t letters[BK_LETTER_CASE_MAX];
        case_put_all(out, letters, bk_letter_lower(upper[index], letters));
    }
    case_lower(out, text, rest, end, &upper[1], count - 1U);
}

// Words end at `_`, a blank, a tab or `-`, which go, and after `.`, which stays.
static void case_pascal(case_out *out, bk_name text) {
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
    case_out out = {.to = to, .size = 0};
    const bool is_last = step + 1U == bk_case_steps(way);
    const uint32_t mark = way == BK_CASE_SNAKE ? '_' : '-';
    if (way == BK_CASE_UPPER) {
        case_upper(&out, text, 0, text.size);
    } else if (way == BK_CASE_CAMEL) {
        case_camel(&out, text);
    } else if (way == BK_CASE_PASCAL) {
        case_pascal(&out, text);
    } else if (way == BK_CASE_TITLE && is_last) {
        case_title(&out, text);
    } else if (way == BK_CASE_LOWER || way == BK_CASE_TITLE || is_last) {
        case_lower(&out, text, 0, text.size, NULL, 0);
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
    const uint64_t start = bk_executor_byte(reader, range.anchor);
    const uint64_t end = bk_executor_byte(reader, range.place);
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
    const bk_word_classes words = bk_words_of(&moves, editor->settings.word_separators);
    bk_lines_edits_start(editor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_selection range = {
            .anchor = bk_selection_first(&selection), .place = bk_selection_last(&selection)};
        if (bk_selection_is_empty(&selection) && !bk_words_at(&words, selection.place, &range)) {
            continue;
        }
        case_one(editor, &reader, range, command->case_way);
    }
    return bk_lines_edits_end(editor, false);
}
