#include "rules/language.h"

#include "base/assert.h"
#include "base/bytes.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_set.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Of one answer. Monaco stops after some time, and here the answer is always the same.
#define STEPS_MAX 1000000U
// Monaco looks for words from a few letters before the place, and then from further away.
#define WORD_STEP_UNITS 15U
#define WORD_LINE_UNITS_MAX 1000U
#define FILE_NAME_BYTES_MAX 256U

bool bk_language_matches(
    const bk_language *language, bk_pattern_room *room, uint32_t pattern, bk_name text) {
    BK_ASSERT(pattern > 0);
    BK_ASSERT(pattern <= language->own_patterns_count);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text where = {.text = text.text, .size_bytes = text.size};
    room->steps_left = STEPS_MAX;
    return bk_pattern_match(&language->patterns_own[pattern - 1U], room, &where, places) ==
           BK_MATCH_FOUND;
}

// Words ------------------------------------------------------------------------------------------

// So many letters of UTF-16 before a place, or the start. An emoji is two, and it is never cut.
static uint32_t units_before(bk_name text, uint32_t at, uint32_t units) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(units > 0);
    while (at > 0 && units > 0) {
        at -= 1;
        while (at > 0 && bk_utf8_is_tail(text.text[at])) at -= 1;
        const uint32_t size = text.text[at] >= 0xF0U ? 2U : 1U;
        units -= size < units ? size : units;
    }
    return at;
}

static uint32_t units_after(bk_name text, uint32_t at, uint32_t units) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(units > 0);
    while (at < text.size && units > 0) {
        const uint32_t size = text.text[at] >= 0xF0U ? 2U : 1U;
        if (size > units) break;
        units -= size;
        at += bk_utf8_letter_bytes(&text.text[at], text.size - at);
    }
    return at;
}

// `[^separators\s]`, with the usual separators: every mark of ASCII but `_`.
static bool word_has(uint32_t point) {
    BK_ASSERT(point <= BK_PATTERN_POINT_MAX);
    if (bk_letter_is_space(point)) return false;
    const bool is_mark = point > ' ' && point < 0x7FU;
    BK_ASSERT(!is_mark || point <= UINT8_MAX);
    return !is_mark || bk_byte_is_word((uint8_t)point);
}

static bool word_is_digit(bk_name line, uint32_t at) {
    BK_ASSERT(line.text != NULL || line.size == 0);
    BK_ASSERT(at <= line.size);
    return at < line.size && line.text[at] >= '0' && line.text[at] <= '9';
}

// Where `-?\d*\.\d\w*` ends, or `at` if it is not there.
static uint32_t word_number_end(bk_name line, uint32_t at) {
    BK_ASSERT(at < line.size);
    uint32_t end = at;
    if (line.text[end] == '-') end += 1U;
    while (word_is_digit(line, end)) end += 1U;
    if (end == line.size || line.text[end] != '.' || !word_is_digit(line, end + 1U)) return at;
    end += 1U;
    while (end < line.size && bk_byte_is_word(line.text[end])) end += 1U;
    BK_ASSERT(end > at);
    return end;
}

// The first word from a place on as `DEFAULT_WORD_REGEXP` finds it: a number, or letters that are
// not separators.
static bool word_plain(bk_name line, uint32_t from, uint32_t *places) {
    BK_ASSERT(from <= line.size);
    BK_ASSERT(places != NULL);
    for (uint32_t at = from; at < line.size;) {
        uint32_t end = word_number_end(line, at);
        const bool is_number = end > at;
        while (!is_number && end < line.size && word_has(bk_utf8_point(&line.text[end]))) {
            end += bk_utf8_letter_bytes(&line.text[end], line.size - end);
        }
        places[0] = at;
        places[1] = end;
        BK_ASSERT(end <= line.size);
        if (end > at) return true;
        at += bk_utf8_letter_bytes(&line.text[at], line.size - at);
    }
    return false;
}

// A place of a line where a word is wanted.
typedef struct word_search {
    const bk_pattern *pattern; // NULL for the usual words.
    bk_name line;
    uint32_t at;
    uint32_t stop; // From here on it was done before, if it is not 0.
} word_search;

// The first word from a place on that has `at` inside or at one of its ends.
static bool word_around(
    const word_search *search, bk_pattern_room *room, uint32_t from, bk_word *word) {
    const bk_name line = search->line;
    const uint32_t at = search->at;
    BK_ASSERT(from <= at);
    BK_ASSERT(at <= line.size);
    while (from <= line.size) {
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        const bk_pattern_text where = {.text = line.text, .size_bytes = line.size, .from = from};
        const bool is_found = search->pattern == NULL ? word_plain(line, from, places)
                                                      : bk_pattern_match(search->pattern, room,
                                                            &where, places) == BK_MATCH_FOUND;
        if (!is_found) return false;
        if (places[0] <= at && places[1] >= at) {
            *word = (bk_word){.start = places[0], .end = places[1]};
            return true;
        }
        // All the words that are left are after the place.
        if (places[0] > at || (search->stop > 0 && places[0] > search->stop)) return false;
        from = places[1];
        if (places[0] < places[1]) continue;
        if (from == line.size) return false;
        from += bk_utf8_letter_bytes(&line.text[from], line.size - from);
    }
    return false;
}

bool bk_language_word(
    const bk_language *language, bk_pattern_room *room, bk_name line, uint32_t at, bk_word *word) {
    BK_ASSERT(at <= line.size);
    BK_ASSERT(language == NULL || language->own.word > 0);
    uint32_t cut = 0;
    // A unit is three bytes at most, so only a short line has to be counted.
    if (line.size > 3U * WORD_LINE_UNITS_MAX ||
        (line.size > WORD_LINE_UNITS_MAX &&
            bk_utf8_count(line.text, line.size).units > WORD_LINE_UNITS_MAX)) {
        const uint32_t half = WORD_LINE_UNITS_MAX / 2U;
        cut = units_before(line, at, half - 1U);
        line.size = units_after(line, at, half + 1U) - cut;
        line.text = &line.text[cut];
        at -= cut;
    }
    word_search search = {.pattern = NULL, .line = line, .at = at};
    if (language != NULL) search.pattern = &language->patterns_own[language->own.word - 1U];
    bool has_word = false;
    uint32_t units = 0;
    uint32_t from = 0;
    room->steps_left = STEPS_MAX;
    do {
        units += WORD_STEP_UNITS;
        from = units_before(line, at, units);
        bk_word found;
        const bool has_found = word_around(&search, room, from, &found);
        if (!has_found && has_word) break;
        has_word = has_found;
        if (has_found) *word = found;
        search.stop = from;
    } while (from > 0);
    if (!has_word) return false;
    BK_ASSERT(word->start <= word->end);
    word->start += cut;
    word->end += cut;
    return true;
}

bool bk_language_word_next(const bk_language *language, bk_pattern_room *room, bk_name line,
    uint32_t from, bk_word *word) {
    BK_ASSERT(from <= line.size);
    BK_ASSERT(language == NULL || language->own.word > 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX] = {0};
    bool is_found = false;
    if (language == NULL) {
        is_found = word_plain(line, from, places);
    } else {
        const bk_pattern_text where = {.text = line.text, .size_bytes = line.size, .from = from};
        room->steps_left = STEPS_MAX;
        is_found = bk_pattern_match(&language->patterns_own[language->own.word - 1U], room, &where,
                       places) == BK_MATCH_FOUND;
    }
    *word = (bk_word){.start = places[0], .end = places[1]};
    return is_found && places[1] > places[0];
}

uint32_t bk_language_first_word(const bk_language *language, bk_pattern_room *room, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(language == NULL || language->own.word > 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX] = {0};
    if (language == NULL) return word_plain(text, 0, places) ? places[1] - places[0] : 0;
    const bk_pattern_text where = {.text = text.text, .size_bytes = text.size, .from = 0};
    room->steps_left = STEPS_MAX;
    const bk_match_result found = bk_pattern_match(
        &language->patterns_own[language->own.word - 1U], room, &where, places);
    return found == BK_MATCH_FOUND ? places[1] - places[0] : 0;
}

// Indentation ------------------------------------------------------------------------------------

bool bk_language_indents(
    const bk_language *language, bk_pattern_room *room, bk_name line, uint32_t which) {
    const bk_own_rules *own = &language->own;
    BK_ASSERT(line.text != NULL || line.size == 0);
    BK_ASSERT(which == BK_LINE_INDENTS_MORE || which == BK_LINE_INDENTS_LESS ||
              which == BK_LINE_INDENTS_NEXT || which == BK_LINE_INDENTS_NEVER);
    uint32_t pattern = own->indent_never;
    if (which == BK_LINE_INDENTS_MORE) pattern = own->indent_more;
    if (which == BK_LINE_INDENTS_LESS) pattern = own->indent_less;
    if (which == BK_LINE_INDENTS_NEXT) pattern = own->indent_next;
    return pattern != 0 && bk_language_matches(language, room, pattern, line);
}

uint32_t bk_language_indent(const bk_language *language, bk_pattern_room *room, bk_name line) {
    uint32_t answer = 0;
    BK_ASSERT(line.text != NULL || line.size == 0);
    for (uint32_t which = BK_LINE_INDENTS_MORE; which <= BK_LINE_INDENTS_NEVER; which *= 2U) {
        if (bk_language_indents(language, room, line, which)) answer |= which;
    }
    BK_ASSERT(answer < 2U * BK_LINE_INDENTS_NEVER);
    return answer;
}

// Whether the last thing of a text, without its spaces, is a bracket. If the bracket is a word, as
// `begin`, nothing can be glued to it.
static bool text_ends_with(bk_name text, bk_name bracket) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(bracket.text != NULL || bracket.size == 0);
    uint32_t size = text.size;
    while (size > 0) {
        uint32_t last = size - 1U;
        while (last > 0 && bk_utf8_is_tail(text.text[last])) last -= 1;
        if (!bk_letter_is_space(bk_utf8_point(&text.text[last]))) break;
        size = last;
    }
    if (bracket.size == 0 || bracket.size > size) return false;
    const uint32_t start = size - bracket.size;
    if (!bk_memory_is_equal(&text.text[start], bracket.text, bracket.size)) return false;
    return start == 0 || !bk_byte_is_word(bracket.text[0]) ||
           !bk_byte_is_word(text.text[start - 1U]);
}

static bool text_starts_with(bk_name text, bk_name bracket) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(bracket.text != NULL || bracket.size == 0);
    uint32_t start = 0;
    while (start < text.size && bk_letter_is_space(bk_utf8_point(&text.text[start]))) {
        start += bk_utf8_letter_bytes(&text.text[start], text.size - start);
    }
    if (bracket.size == 0 || bracket.size > text.size - start) return false;
    if (!bk_memory_is_equal(&text.text[start], bracket.text, bracket.size)) return false;
    const uint32_t end = start + bracket.size;
    const uint8_t last = bracket.text[bracket.size - 1U];
    return end == text.size || !bk_byte_is_word(last) || !bk_byte_is_word(text.text[end]);
}

static bool enter_rule_matches(const bk_language *language, bk_pattern_room *room,
    const bk_enter_rule *rule, const bk_enter_text *text) {
    const uint32_t patterns[] = {rule->before, rule->after, rule->previous};
    const bk_name texts[] = {text->before, text->after, text->previous};
    BK_ASSERT(rule->action <= BK_INDENT_LESS);
    BK_ASSERT(language->enters != NULL);
    for (uint32_t index = 0; index < 3; index += 1) {
        if (patterns[index] == 0) continue;
        if (!bk_language_matches(language, room, patterns[index], texts[index])) return false;
    }
    return true;
}

bool bk_language_enter(const bk_languages *languages, uint32_t language, bk_pattern_room *room,
    const bk_enter_text *text, bk_indent_level level, bk_enter *enter) {
    BK_ASSERT(language < languages->count);
    const bk_language *about = &languages->languages[language];
    const uint32_t nothing = bk_names_find(&languages->names, (bk_name){.text = NULL, .size = 0});
    BK_ASSERT(nothing != BK_NAME_NONE);
    const uint32_t rules = level >= BK_LEVEL_ADVANCED ? about->enters_count : 0;
    for (uint32_t index = 0; index < rules; index += 1) {
        const bk_enter_rule *rule = &about->enters[index];
        if (!enter_rule_matches(about, room, rule, text)) continue;
        *enter = (bk_enter){.action = (bk_indent_action)rule->action,
            .append = rule->append,
            .remove = rule->remove};
        return true;
    }
    const uint32_t pairs = level >= BK_LEVEL_BRACKETS ? about->pairs_count : 0;
    bool is_open = false;
    for (uint32_t index = 0; index < pairs; index += 1) {
        const bk_pair *pair = &about->pairs[index];
        if (pair->kind != BK_PAIR_ENTER) continue;
        if (!text_ends_with(text->before, bk_names_at(&languages->names, pair->open))) continue;
        is_open = true;
        if (!text_starts_with(text->after, bk_names_at(&languages->names, pair->close))) continue;
        *enter = (bk_enter){.action = BK_INDENT_BLOCK, .append = nothing};
        return true;
    }
    *enter = (bk_enter){.action = BK_INDENT_MORE, .append = nothing};
    return is_open;
}

// Files ------------------------------------------------------------------------------------------

static bool byte_is_slash(uint8_t byte) {
    return byte == '/' || byte == '\\';
}

// The name without its folders and without capitals.
static bk_name file_name(bk_name path, uint8_t small[FILE_NAME_BYTES_MAX]) {
    BK_ASSERT(small != NULL);
    while (path.size > 0 && byte_is_slash(path.text[path.size - 1U])) path.size -= 1;
    uint32_t start = path.size;
    while (start > 0 && !byte_is_slash(path.text[start - 1U])) start -= 1;
    // Only the end matters, if not all of it fits.
    if (path.size - start > FILE_NAME_BYTES_MAX) start = path.size - FILE_NAME_BYTES_MAX;
    const uint32_t size = path.size - start;
    BK_ASSERT(size <= FILE_NAME_BYTES_MAX);
    for (uint32_t index = 0; index < size; index += 1) {
        const uint8_t byte = path.text[start + index];
        small[index] = bk_byte_lower(byte);
    }
    return (bk_name){.text = small, .size = size};
}

// The best one for a name of a file. The whole name is better than an ending, and a long ending is
// better than a short one.
static uint32_t find_by_name(const bk_languages *languages, bk_name name) {
    uint32_t best = BK_INDEX_NONE;
    uint32_t best_size = 0;
    BK_ASSERT(languages->count > 0);
    BK_ASSERT(name.size <= FILE_NAME_BYTES_MAX);
    for (uint32_t left = languages->count; left > 0; left -= 1) {
        const bk_language *language = &languages->languages[left - 1U];
        BK_ASSERT(language->files != NULL);
        for (uint32_t index = 0; index < language->files_count; index += 1) {
            const bk_name text = bk_names_at(&languages->names, language->files[index].text);
            if (text.size > name.size) continue;
            const uint8_t *end = &name.text[name.size - text.size];
            if (!bk_memory_is_equal(end, text.text, text.size)) continue;
            const bool is_name = language->files[index].kind == BK_FILE_NAME;
            if (is_name && text.size == name.size) return left - 1U;
            if (is_name || text.size <= best_size) continue;
            best = left - 1U;
            best_size = text.size;
        }
    }
    return best;
}

uint32_t bk_languages_of_file(
    const bk_languages *languages, bk_pattern_room *room, bk_name path, bk_name first_line) {
    uint8_t small[FILE_NAME_BYTES_MAX];
    BK_ASSERT(path.text != NULL || path.size == 0);
    BK_ASSERT(languages->count > 0);
    const uint32_t named = path.size > 0 ? find_by_name(languages, file_name(path, small))
                                         : BK_INDEX_NONE;
    if (named != BK_INDEX_NONE || first_line.size == 0) return named;
    for (uint32_t left = languages->count; left > 0; left -= 1) {
        const bk_language *language = &languages->languages[left - 1U];
        if (language->own.first_line == 0) continue;
        if (bk_language_matches(language, room, language->own.first_line, first_line)) {
            return left - 1U;
        }
    }
    return BK_INDEX_NONE;
}

// Colours ----------------------------------------------------------------------------------------

bk_code_kind bk_code_kind_of(bk_name type) {
    static const struct {
        char text[8];
        uint32_t size;
        bk_code_kind kind;
    } known[] = {{"comment", 7, BK_CODE_COMMENT}, {"string", 6, BK_CODE_STRING},
        {"regex", 5, BK_CODE_REGEX}, {"regexp", 6, BK_CODE_REGEX}};
    BK_ASSERT(type.text != NULL || type.size == 0);
    uint32_t start = 0;
    while (start < type.size) {
        uint32_t end = start;
        while (end < type.size && bk_byte_is_word(type.text[end])) end += 1;
        for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
            if (known[index].size != end - start) continue;
            if (bk_memory_is_equal(&type.text[start], known[index].text, end - start)) {
                return known[index].kind;
            }
        }
        BK_ASSERT(end >= start);
        start = end + 1U;
    }
    return BK_CODE_PLAIN;
}
