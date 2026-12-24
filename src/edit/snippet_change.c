#include "edit/snippet_change.h"

#include "base/assert.h"
#include "base/letter_case.h"
#include "base/result.h"
#include "base/utf8.h"
#include "edit/case_text.h"
#include "edit/snippet.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/pattern_set.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BMP_LAST 0xFFFFU

uint32_t bk_snippet_regex_flags(uint8_t flags) {
    uint32_t made = 0;
    BK_ASSERT((flags & BK_REGEX_SETS) == 0 || (flags & BK_REGEX_UNICODE) == 0);
    if ((flags & BK_REGEX_IGNORES_CASE) != 0) made |= BK_PATTERN_IGNORES_CASE;
    if ((flags & BK_REGEX_UNICODE) != 0) made |= BK_PATTERN_UNICODE;
    if ((flags & BK_REGEX_LINES) != 0) made |= BK_PATTERN_LINES;
    if ((flags & BK_REGEX_DOT_ALL) != 0) made |= BK_PATTERN_DOT_ALL;
    BK_ASSERT(made <= (BK_PATTERN_DOT_ALL << 1U) - 1U);
    return made;
}

// Words ------------------------------------------------------------------------------------------

static bool change_is_digit(uint32_t point) {
    BK_ASSERT(point <= BK_PATTERN_POINT_MAX);
    return point >= '0' && point <= '9';
}

// `[\p{L}0-9]`.
static bool change_is_word(uint32_t point) {
    BK_ASSERT(point <= BK_PATTERN_POINT_MAX);
    return change_is_digit(point) || bk_case_is(point, BK_LETTER_LETTER);
}

// `[\s_-]`.
static bool change_is_mark(uint32_t point) {
    BK_ASSERT(point <= BK_PATTERN_POINT_MAX);
    return point == '_' || point == '-' || bk_letter_is_space(point);
}

// Where the letters that are like the one at `at` end.
static uint32_t change_run(bk_name text, uint32_t at, bool (*is_like)(uint32_t point)) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(is_like != NULL);
    while (at < text.size) {
        uint32_t bytes = 0;
        if (!is_like(bk_case_point(text, at, &bytes))) break;
        at += bytes;
    }
    BK_ASSERT(at <= text.size);
    return at;
}

static bool change_is_upper(uint32_t point) {
    BK_ASSERT(point <= BK_PATTERN_POINT_MAX);
    return bk_case_is(point, BK_LETTER_UPPER);
}

static bool change_is_lower(uint32_t point) {
    BK_ASSERT(point <= BK_PATTERN_POINT_MAX);
    return bk_case_is(point, BK_LETTER_LOWER);
}

// The first letter in another case, and the others as they are. A letter that takes two units of
// UTF-16 stays, as Monaco changes only the first unit.
static void change_first(bk_case_out *out, bk_name text, uint32_t start, uint32_t end, bool is_up) {
    BK_ASSERT(start < end);
    BK_ASSERT(end <= text.size);
    uint32_t bytes = 0;
    const uint32_t point = bk_case_point(text, start, &bytes);
    uint32_t letters[BK_LETTER_CASE_MAX] = {point};
    uint32_t count = 1;
    if (point <= BMP_LAST) {
        count = is_up ? bk_letter_upper(point, letters) : bk_letter_lower(point, letters);
    }
    BK_ASSERT(count > 0);
    BK_ASSERT(start + bytes <= end);
    bk_case_put_all(out, letters, count);
    bk_case_copy(out, text, start + bytes, end);
}

// `_toPascalCase` and `_toCamelCase`: only the words, one after the other.
static void change_joined(bk_case_out *out, bk_name text, bool is_camel) {
    BK_ASSERT(text.size > 0);
    BK_ASSERT(out->size == 0);
    uint32_t words = 0;
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes = 0;
        if (change_is_word(bk_case_point(text, at, &bytes))) {
            const uint32_t end = change_run(text, at, change_is_word);
            change_first(out, text, at, end, !is_camel || words > 0);
            words += 1U;
            at = end;
        } else {
            at += bytes;
        }
    }
    if (words == 0) bk_case_copy(out, text, 0, text.size);
}

// Kebab case -------------------------------------------------------------------------------------

// Whether the letter at `at` is like that. False at the end.
static bool change_at(bk_name text, uint32_t at, bool (*is_like)(uint32_t point)) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(is_like != NULL);
    uint32_t bytes = 0;
    return at < text.size && is_like(bk_case_point(text, at, &bytes));
}

// Where the match that starts at `at` ends, or `at` for none, for
// `\p{Lu}{2,}(?=\p{Lu}\p{Ll}+[0-9]*|[\s_-]|$)|\p{Lu}?\p{Ll}+[0-9]*|\p{Lu}(?=\p{Lu}\p{Ll})|`
// `\p{Lu}(?=[\s_-]|$)|[0-9]+`.
static uint32_t change_part(bk_name text, uint32_t at) {
    BK_ASSERT(at < text.size);
    const uint32_t upper = change_run(text, at, change_is_upper);
    const bool is_marked = upper == text.size || change_at(text, upper, change_is_mark);
    if (upper == at) {
        const uint32_t lower = change_run(text, at, change_is_lower);
        return change_run(text, lower, change_is_digit);
    }
    // Capitals, up to a mark, or up to the one that starts a word.
    if (is_marked) return upper;
    const uint32_t last = bk_case_before(text, upper);
    BK_ASSERT(last >= at);
    if (!change_at(text, upper, change_is_lower)) return at;
    if (last > at) return last;
    return change_run(text, change_run(text, upper, change_is_lower), change_is_digit);
}

// `trim`, and without the `_` around.
static bk_name change_cleaned(bk_name text) {
    BK_ASSERT(text.text != NULL);
    uint32_t start = change_run(text, 0, bk_letter_is_space);
    uint32_t end = text.size;
    while (end > start) {
        uint32_t bytes = 0;
        const uint32_t before = bk_case_before(text, end);
        if (!bk_letter_is_space(bk_case_point(text, before, &bytes))) break;
        end = before;
    }
    while (start < end && text.text[start] == '_') start += 1U;
    while (end > start && text.text[end - 1U] == '_') end -= 1U;
    BK_ASSERT(start <= end);
    return (bk_name){.text = text.text + start, .size = end - start};
}

static void change_kebab_word(bk_case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(end <= text.size);
    if (out->size > 0) bk_case_put(out, '-');
    bk_case_lower(out, text, start, end, NULL, 0);
}

// `_toKebabCase`.
static void change_kebab(bk_case_out *out, bk_name text) {
    BK_ASSERT(text.size > 0);
    BK_ASSERT(out->size == 0);
    bool has_words = false;
    for (uint32_t at = 0; at < text.size && !has_words;) {
        uint32_t bytes = 0;
        has_words = change_is_word(bk_case_point(text, at, &bytes));
        at += bytes;
    }
    if (!has_words) {
        bk_case_copy(out, text, 0, text.size);
        return;
    }
    const bk_name cleaned = change_cleaned(text);
    for (uint32_t at = 0; at < cleaned.size;) {
        const uint32_t end = change_part(cleaned, at);
        if (end > at) {
            change_kebab_word(out, cleaned, at, end);
            at = end;
            continue;
        }
        // Capitals that are no word are none from the next one either.
        uint32_t bytes = 0;
        (void)bk_case_point(cleaned, at, &bytes);
        const uint32_t upper = change_run(cleaned, at, change_is_upper);
        at = upper > at ? upper : at + bytes;
    }
    if (out->size > 0) return;
    // Only letters without a case: what is between marks.
    for (uint32_t at = 0; at < cleaned.size;) {
        const uint32_t start = change_run(cleaned, at, change_is_mark);
        uint32_t end = start;
        while (end < cleaned.size && !change_at(cleaned, end, change_is_mark)) {
            uint32_t bytes = 0;
            (void)bk_case_point(cleaned, end, &bytes);
            end += bytes;
        }
        if (end > start) change_kebab_word(out, cleaned, start, end);
        at = end;
    }
}

// Names ------------------------------------------------------------------------------------------

// The first step of `_toSnakeCase`: a `_` between a small letter and a capital, and in the place of
// spaces and dashes.
static void change_snake(bk_case_out *out, bk_name text) {
    BK_ASSERT(text.size > 0);
    BK_ASSERT(out->size == 0);
    bool is_after_lower = false;
    bool is_after_mark = false;
    for (uint32_t at = 0; at < text.size;) {
        uint32_t bytes = 0;
        const uint32_t point = bk_case_point(text, at, &bytes);
        const bool is_mark = point == '-' || bk_letter_is_space(point);
        const bool is_edge = is_after_lower && change_is_upper(point);
        if (is_edge || (is_mark && !is_after_mark)) bk_case_put(out, '_');
        if (!is_mark) bk_case_put(out, point);
        is_after_mark = is_mark;
        is_after_lower = change_is_lower(point);
        at += bytes;
    }
}

typedef enum change_shape {
    CHANGE_NONE,
    CHANGE_UP,
    CHANGE_DOWN,
    CHANGE_CAPITALIZE,
    CHANGE_PASCAL,
    CHANGE_CAMEL,
    CHANGE_KEBAB,
    CHANGE_SNAKE,
} change_shape;

static bool change_is_named(bk_name name, const char *text) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    BK_ASSERT(text != NULL);
    for (uint32_t at = 0; at < name.size; at += 1) {
        if (text[at] == 0 || name.text[at] != (uint8_t)text[at]) return false;
    }
    return text[name.size] == 0;
}

static change_shape change_of(bk_name name) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    if (change_is_named(name, "upcase")) return CHANGE_UP;
    if (change_is_named(name, "downcase")) return CHANGE_DOWN;
    if (change_is_named(name, "capitalize")) return CHANGE_CAPITALIZE;
    if (change_is_named(name, "pascalcase")) return CHANGE_PASCAL;
    if (change_is_named(name, "camelcase")) return CHANGE_CAMEL;
    if (change_is_named(name, "kebabcase")) return CHANGE_KEBAB;
    if (change_is_named(name, "snakecase")) return CHANGE_SNAKE;
    return CHANGE_NONE;
}

static uint32_t change_write(change_shape shape, bk_name text, uint8_t *to) {
    BK_ASSERT(shape != CHANGE_NONE);
    BK_ASSERT(text.size > 0);
    bk_case_out out = {.to = to, .size = 0};
    if (shape == CHANGE_UP) bk_case_upper(&out, text, 0, text.size);
    if (shape == CHANGE_DOWN) bk_case_lower(&out, text, 0, text.size, NULL, 0);
    if (shape == CHANGE_CAPITALIZE) change_first(&out, text, 0, text.size, true);
    if (shape == CHANGE_PASCAL) change_joined(&out, text, false);
    if (shape == CHANGE_CAMEL) change_joined(&out, text, true);
    if (shape == CHANGE_KEBAB) change_kebab(&out, text);
    if (shape == CHANGE_SNAKE) change_snake(&out, text);
    return out.size;
}

static bk_slice change_put(bk_snippet_room *room, change_shape shape, bk_name text) {
    BK_ASSERT(shape != CHANGE_NONE);
    const uint32_t start = room->text_count;
    const uint32_t bytes = change_write(shape, text, NULL);
    uint8_t *to = bk_snippet_reserve(room, bytes);
    if (to == NULL) return (bk_slice){.start = 0, .bytes = 0};
    const uint32_t written = change_write(shape, text, to);
    BK_ASSERT(written == bytes);
    BK_ASSERT(start + bytes == room->text_count);
    return (bk_slice){.start = start, .bytes = bytes};
}

// The small letters of a text that is the last one of the room, in its place. It is a step of its
// own, as the marks that the one before wrote say which sigma is final.
static void change_lower_after(bk_snippet_room *room, bk_slice *made) {
    BK_ASSERT(made->bytes > 0);
    BK_ASSERT(made->start + made->bytes == room->text_count);
    const bk_slice low = change_put(room, CHANGE_DOWN, bk_slice_name(room, *made));
    if (room->result != BK_OK) return;
    for (uint32_t at = 0; at < low.bytes; at += 1) {
        room->text[made->start + at] = room->text[low.start + at];
    }
    BK_ASSERT(low.start == made->start + made->bytes);
    made->bytes = low.bytes;
    room->text_count = made->start + made->bytes;
}

bk_slice bk_snippet_shorthand(bk_snippet_room *room, bk_name name, bk_slice value) {
    BK_ASSERT(value.start + value.bytes <= room->text_count);
    const change_shape shape = change_of(name);
    if (shape != CHANGE_NONE && value.bytes > 0 && room->result == BK_OK) {
        value = change_put(room, shape, bk_slice_name(room, value));
        BK_ASSERT(value.start + value.bytes <= room->text_count);
        if (shape == CHANGE_SNAKE && value.bytes > 0) change_lower_after(room, &value);
    }
    return value;
}

// Transforms -------------------------------------------------------------------------------------

// The groups of a match, as ranges of the text of the room. None if nothing matched.
typedef struct change_groups {
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    uint32_t count;
    uint32_t start; // Of the text that was searched.
} change_groups;

static bk_slice change_group(const change_groups *groups, uint64_t index) {
    BK_ASSERT(groups->count <= BK_PATTERN_GROUPS_MAX);
    bk_slice group = {.start = 0, .bytes = 0};
    const uint32_t first = index < groups->count ? groups->places[2U * index] : BK_PLACE_NONE;
    if (first != BK_PLACE_NONE) {
        const uint32_t end = groups->places[(2U * index) + 1U];
        BK_ASSERT(first <= end);
        group = (bk_slice){.start = groups->start + first, .bytes = end - first};
    }
    return group;
}

// `FormatString.resolve`.
static bk_slice change_format(
    bk_snippet_room *room, const bk_marker *format, const change_groups *groups) {
    BK_ASSERT(format->kind == BK_MARKER_FORMAT);
    BK_ASSERT(format->shape <= BK_FORMAT_IF_ELSE);
    bk_slice value = change_group(groups, format->index);
    const bool has_if = format->shape == BK_FORMAT_IF || format->shape == BK_FORMAT_IF_ELSE;
    const bool has_else = format->shape == BK_FORMAT_ELSE || format->shape == BK_FORMAT_IF_ELSE;
    if (format->shape == BK_FORMAT_CASE) {
        value = bk_snippet_shorthand(room, bk_slice_name(room, format->text), value);
    } else if (value.bytes > 0) {
        if (has_if) value = format->text;
    } else if (has_else) {
        value = format->other;
    }
    return value;
}

// `_replace`: what the format writes for a match goes after `made`.
static void change_replace(
    bk_snippet_room *room, uint32_t transform, const change_groups *groups, bk_slice *made) {
    BK_ASSERT(room->markers[transform].kind == BK_MARKER_TRANSFORM);
    BK_ASSERT(made != NULL);
    uint32_t cell = room->markers[transform].first;
    while (cell != BK_MARKER_NONE && room->result == BK_OK) {
        const bk_marker *child = &room->markers[room->cells[cell].marker];
        const bool is_text = child->kind == BK_MARKER_TEXT;
        bk_slice_join(room, made, is_text ? child->text : change_format(room, child, groups));
        cell = room->cells[cell].next;
    }
}

static bool change_has_else(const bk_snippet_room *room, uint32_t transform) {
    BK_ASSERT(room->markers[transform].kind == BK_MARKER_TRANSFORM);
    uint32_t cell = room->markers[transform].first;
    while (cell != BK_MARKER_NONE) {
        BK_ASSERT(cell < room->cells_count);
        const bk_marker *child = &room->markers[room->cells[cell].marker];
        if (child->kind == BK_MARKER_FORMAT && child->other.bytes > 0) return true;
        cell = room->cells[cell].next;
    }
    return false;
}

// `value.replace(regexp, …)`. False if nothing matched.
static bool change_matches(bk_snippet_room *room, uint32_t transform, const bk_pattern *pattern,
    bk_slice value, bk_slice *made) {
    const uint8_t flags = room->markers[transform].shape;
    const bk_name text = bk_slice_name(room, value);
    BK_ASSERT(pattern->groups <= BK_PATTERN_GROUPS_MAX);
    BK_ASSERT(made->bytes == 0);
    change_groups groups = {.count = pattern->groups, .start = value.start};
    bk_pattern_text where = {
        .text = text.text, .size_bytes = text.size, .is_anchored = (flags & BK_REGEX_STICKY) != 0};
    uint32_t copied = 0; // Up to here it is in `made`.
    bool has_matched = false;
    bool has_more = true;
    while (has_more && room->result == BK_OK) {
        const bk_match_result found = bk_pattern_match(
            pattern, room->patterns, &where, groups.places);
        if (found == BK_MATCH_GAVE_UP) bk_snippet_fail(room, BK_LIMIT_REACHED);
        if (found != BK_MATCH_FOUND) break;
        const uint32_t start = groups.places[0];
        const uint32_t end = groups.places[1];
        BK_ASSERT(copied <= start);
        bk_slice_join(
            room, made, (bk_slice){.start = value.start + copied, .bytes = start - copied});
        change_replace(room, transform, &groups, made);
        has_matched = true;
        copied = end;
        // After an empty match, the next one is a letter later.
        const bool is_at_end = end == text.size;
        where.from = end;
        if (end == start && !is_at_end) {
            where.from += bk_utf8_letter_bytes(text.text + end, text.size - end);
        }
        has_more = (flags & BK_REGEX_GLOBAL) != 0 && !(end == start && is_at_end);
    }
    bk_slice_join(
        room, made, (bk_slice){.start = value.start + copied, .bytes = text.size - copied});
    return has_matched;
}

bk_slice bk_snippet_transform(bk_snippet_room *room, uint32_t transform, bk_slice value) {
    BK_ASSERT(room->markers[transform].kind == BK_MARKER_TRANSFORM || room->result != BK_OK);
    BK_ASSERT(room->patterns != NULL);
    bk_slice made = {.start = 0, .bytes = 0};
    if (room->result != BK_OK) return made;
    const bk_marker *self = &room->markers[transform];
    const bk_name source = bk_slice_name(room, self->text);
    bk_pattern pattern;
    const bk_pattern_error error = bk_pattern_compile(
        &room->shop, source.text, source.size, bk_snippet_regex_flags(self->shape), &pattern);
    if (error != BK_PATTERN_GOOD) {
        // It was good with all its flags, and a copy has lost some of them.
        const bool is_large = error == BK_PATTERN_TOO_LARGE;
        bk_snippet_fail(room, is_large ? BK_LIMIT_REACHED : BK_UNSUPPORTED);
        return made;
    }
    BK_ASSERT(pattern.groups > 0);
    BK_ASSERT(value.start + value.bytes <= room->text_count);
    BK_ASSERT(room->change_steps_left <= BK_SNIPPET_CHANGE_STEPS_MAX);
    room->patterns->steps_left = room->change_steps_left;
    const bool has_matched = change_matches(room, transform, &pattern, value, &made);
    room->change_steps_left = room->patterns->steps_left;
    if (!has_matched && change_has_else(room, transform)) {
        const change_groups none = {.count = 0};
        made = (bk_slice){.start = 0, .bytes = 0};
        change_replace(room, transform, &none, &made);
    }
    return made;
}
