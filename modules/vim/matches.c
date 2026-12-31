#define BLK_UNSTABLE
#include "vim/matches.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/patterns.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/values.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TOO_LARGE BK_VIM_TEXT("E363: Pattern uses too much memory: ")

/// A pattern of JavaScript as it is, for `'pcre'`.
static bk_vim_pattern matches_plain(bk_vim_text source, const bk_vim_pattern_how *how) {
    bk_vim_pattern plain = {.source = source,
        .ignores_case = bk_vim_pattern_folds(source, how->ignores_case, how->is_smart)};
    BK_ASSERT(how->keywords != NULL);
    for (uint32_t group = 1; group < 10U; group += 1) plain.groups.all[group] = (uint8_t)group;
    BK_ASSERT(plain.error.size == 0);
    return plain;
}

/// What a pattern means with the options of now. Another number is another meaning.
static uint32_t matches_flags(
    const struct blk_vim *vim, bk_vim_case letters, bk_vim_pattern_how *how) {
    const bk_vim_options *options = &vim->options;
    BK_ASSERT(letters <= BK_VIM_CASE_SAME);
    how->last = bk_vim_kept_text(&vim->search.sub_text);
    how->is_magic = options->magic;
    how->ignores_case = letters == BK_VIM_CASE_ANY ||
                        (options->ignores_case && letters != BK_VIM_CASE_SAME);
    how->is_smart = options->smart_case && letters == BK_VIM_CASE_USUAL;
    BK_ASSERT(how->last.bytes != NULL || how->last.size == 0);
    return (options->is_javascript ? 1U : 0U) | (how->is_magic ? 2U : 0U) |
           (how->ignores_case ? 4U : 0U) | (how->is_smart ? 8U : 0U);
}

/// Whether the one that is ready is this one.
static bool matches_is_ready(const bk_vim_search *search, bk_vim_text pattern, uint32_t flags,
    const bk_vim_keywords *keywords) {
    BK_ASSERT(search->compiled_size <= BK_VIM_LINE_BYTES);
    BK_ASSERT(keywords != NULL);
    const bk_vim_text ready = {.bytes = search->compiled_key, .size = search->compiled_size};
    if (!search->is_compiled || search->compiled_flags != flags) return false;
    for (uint32_t index = 0; index < 4; index += 1) {
        if (search->compiled_keywords.bits[index] != keywords->bits[index]) return false;
    }
    // A `~` is another text after each `:s`.
    return bk_vim_text_is(ready, pattern) && bk_vim_text_find(pattern, 0, '~') == pattern.size;
}

/// Makes a pattern ready. If not, `error` says why, or it is empty if there was no room.
static bool matches_prepare(bk_vim_window *window, bk_vim_text pattern, bk_vim_case letters,
    bool keeps_end, bk_vim_text *error) {
    struct blk_vim *vim = window->vim;
    bk_vim_search *search = &vim->search;
    bk_vim_pattern_how how = {
        .keywords = &window->buffer->options.keywords, .ends_with_break = keeps_end};
    const uint32_t flags = matches_flags(vim, letters, &how) | (keeps_end ? 16U : 0U);
    BK_ASSERT(search->compiled != NULL);
    *error = TOO_LARGE;
    if (pattern.size > BK_VIM_LINE_BYTES) return false;
    if (matches_is_ready(search, pattern, flags, how.keywords)) return true;
    const bk_vim_pattern read = vim->options.is_javascript
                                    ? matches_plain(pattern, &how)
                                    : bk_vim_pattern_read(&vim->scratch, pattern, &how);
    *error = read.error;
    if (vim->scratch.is_full || read.error.size > 0) return false;
    search->is_compiled = false;
    const uint32_t modes = BLK_PATTERN_LINES | (read.ignores_case ? BLK_PATTERN_IGNORES_CASE : 0U);
    blk_result set = blk_pattern_set(search->compiled, read.source.bytes, read.source.size,
        modes | BLK_PATTERN_UNICODE |
            (vim->options.is_javascript
                    ? 0U
                    : BLK_PATTERN_WHOLE_LETTERS | BLK_PATTERN_WORDS | BLK_PATTERN_LOOK_LIMITS));
    if (set == BLK_INVALID && vim->options.is_javascript) {
        set = blk_pattern_set(search->compiled, read.source.bytes, read.source.size, modes);
    }
    *error = set == BLK_LIMIT_REACHED ? TOO_LARGE : BK_VIM_TEXT("E383: Invalid search string: ");
    if (set != BLK_OK) return false;
    search->is_compiled = true;
    search->compiled_number += 1;
    if (search->compiled_number == 0) search->compiled_number = 1; // Zero is no one.
    search->compiled_flags = flags;
    search->compiled_keywords = *how.keywords;
    search->compiled_groups = read.groups;
    search->compiled_size = pattern.size;
    if (pattern.size > 0) bk_memory_copy(search->compiled_key, pattern.bytes, pattern.size);
    BK_ASSERT(search->compiled_size <= BK_VIM_LINE_BYTES);
    return true;
}

bool bk_vim_match_set(bk_vim_window *window, bk_vim_text pattern, bk_vim_case letters) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(letters <= BK_VIM_CASE_SAME);
    return bk_vim_match_set_range(window, pattern, letters, false);
}

bool bk_vim_match_set_range(
    bk_vim_window *window, bk_vim_text pattern, bk_vim_case letters, bool keeps_end) {
    bk_vim_text error = {0};
    BK_ASSERT(window->vim != NULL);
    if (matches_prepare(window, pattern, letters, keeps_end, &error)) return true;
    if (window->vim->scratch.is_full) return false;
    BK_ASSERT(error.size > 0);
    const bool wants_it = error.bytes[error.size - 1U] == ' ';
    bk_vim_fail(window, error, wants_it ? pattern : (bk_vim_text){0});
    return false;
}

bool bk_vim_match_try(bk_vim_window *window, bk_vim_text pattern, bk_vim_case letters) {
    bk_vim_text error = {0};
    BK_ASSERT(window->vim != NULL);
    return matches_prepare(window, pattern, letters, false, &error);
}

bool bk_vim_match_slow(bk_vim_window *window) {
    bk_vim_fail(window, BK_VIM_TEXT("E363: Pattern takes too long"), (bk_vim_text){0});
    BK_ASSERT(window->message_level == BK_VIM_FAILS);
    return false;
}

/// Where the last one of some cuts that took part is, or `place` if none did. Each alternative of a
/// pattern may have its own.
static uint64_t matches_cut(
    const blk_range *groups, uint32_t count, uint32_t cuts, uint64_t place) {
    uint64_t last = UINT64_MAX;
    BK_ASSERT(count <= BLK_PATTERN_GROUPS_MAX);
    BK_ASSERT((cuts & 1U) == 0); // The first one is the whole match.
    for (uint32_t group = 1; group < count; group += 1) {
        const uint64_t start = groups[group].start;
        if ((cuts >> group & 1U) == 0 || start == UINT64_MAX) continue;
        if (last == UINT64_MAX || start > last) last = start;
    }
    return last == UINT64_MAX ? place : last;
}

/// Whether a match has the end of the last line, though the text has no line break there.
static bool matches_has_end(const bk_vim_window *window, const bk_vim_match *match,
    const blk_range *groups, uint32_t count) {
    const bk_vim_pattern_groups *of = &window->vim->search.compiled_groups;
    BK_ASSERT(match->start <= match->end);
    BK_ASSERT(of->end_group < BLK_PATTERN_GROUPS_MAX);
    if (!of->takes_end || match->end != bk_vim_size(window)) return false;
    if (of->has_ends || of->has_breaks) return true; // They take as many as there are.
    if (of->end_group > 0) {
        return of->end_group < count && groups[of->end_group].start != UINT64_MAX;
    }
    uint32_t row = bk_vim_row_last(window);
    for (uint32_t breaks = 0; breaks < of->end_breaks; breaks += 1) {
        const uint32_t line = bk_vim_line_start(window, row);
        if (line < match->end - breaks || line <= match->start) return true;
        row -= 1;
    }
    return false;
}

/// The place of the document of one that counts from the start of `before`. One in it has none: it
/// is where the document goes on, and `behind` is how many bytes before that.
static uint32_t matches_place(const bk_vim_before *before, uint64_t place, uint16_t *behind) {
    const uint32_t size = before->text.size;
    BK_ASSERT(before->cut_bytes <= size);
    BK_ASSERT(size <= UINT16_MAX);
    *behind = 0;
    if (place >= size) return before->start + (uint32_t)(place - size);
    const uint32_t at = place < before->cut_bytes ? before->cut_bytes : (uint32_t)place;
    *behind = (uint16_t)(size - at);
    return before->start;
}

bk_vim_found bk_vim_match_next(bk_vim_window *window, uint32_t from, bk_vim_match *match) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(match != NULL);
    return bk_vim_match_next_after(window, NULL, from, match);
}

bk_vim_found bk_vim_match_next_after(
    bk_vim_window *window, const bk_vim_before *before, uint32_t from, bk_vim_match *match) {
    const bk_vim_before none = {0};
    const bk_vim_search *search = &window->vim->search;
    if (before == NULL) before = &none;
    blk_range groups[BLK_PATTERN_GROUPS_MAX];
    uint32_t count = 0;
    BK_ASSERT(search->is_compiled);
    BK_ASSERT(before->start <= from);
    const blk_pattern_before goes_before = {
        .text = {.text = before->text.bytes, .text_bytes = before->text.size},
        .start = before->start};
    const uint64_t first = (uint64_t)from - before->start + before->text.size;
    const blk_result found = blk_pattern_find_after(search->compiled,
        blk_document_text(window->buffer->document), &goes_before, first, groups, &count);
    BK_ASSERT(found != BLK_INVALID); // It is a place of the text.
    if (found == BLK_NOTHING_TO_DO) return BK_VIM_FOUND_NONE;
    if (found != BLK_OK) return BK_VIM_FOUND_SLOW;
    const bk_vim_pattern_groups *of = &search->compiled_groups;
    for (uint32_t group = 0; group < 10U; group += 1) {
        const uint32_t own = of->all[group];
        const bool has_part = (group == 0 || own > 0) && own < count &&
                              groups[own].start != UINT64_MAX;
        match->starts[group] = BK_VIM_NOWHERE;
        match->ends[group] = BK_VIM_NOWHERE;
        match->behind_starts[group] = 0;
        match->behind_ends[group] = 0;
        if (!has_part) continue;
        match->starts[group] = matches_place(
            before, groups[own].start, &match->behind_starts[group]);
        match->ends[group] = matches_place(before, groups[own].end, &match->behind_ends[group]);
    }
    uint16_t behind = 0;
    match->behind = before->text;
    match->start = matches_place(
        before, matches_cut(groups, count, of->starts, groups[0].start), &behind);
    match->end = matches_place(
        before, matches_cut(groups, count, of->ends, groups[0].end), &behind);
    if (match->end < match->start) match->end = match->start;
    match->takes_end = matches_has_end(window, match, groups, count);
    // So whoever goes on from its end, or a letter after an empty one, does go on.
    BK_ASSERT(match->start >= from);
    BK_ASSERT(match->end <= match->ends[0]);
    return BK_VIM_FOUND_ONE;
}

/// Whether what a window keeps is of the text and of the pattern of now.
static bool matches_looked_now(const bk_vim_window *window) {
    const bk_vim_looked *looked = &window->looked;
    BK_ASSERT(window->vim->search.is_compiled);
    BK_ASSERT(window->vim->search.compiled_number != 0);
    return looked->pattern == window->vim->search.compiled_number &&
           looked->version == bk_vim_version(window);
}

/// What a window keeps, empty if it was of another text or of another pattern.
static bk_vim_looked *matches_looked(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    if (!matches_looked_now(window)) {
        window->looked = (bk_vim_looked){.version = bk_vim_version(window),
            .pattern = window->vim->search.compiled_number,
            .slow = BK_VIM_NOWHERE};
    }
    BK_ASSERT(window->looked.line <= window->looked.from);
    return &window->looked;
}

uint32_t bk_vim_looked_from(const bk_vim_window *window, uint32_t row, uint32_t place) {
    const uint32_t line = bk_vim_line_start(window, row);
    const bk_vim_looked *looked = &window->looked;
    BK_ASSERT(line <= place);
    const bool is_of_line = matches_looked_now(window) && looked->line == line;
    if (!is_of_line || looked->from > place) return line;
    BK_ASSERT(looked->from >= line);
    return looked->from;
}

void bk_vim_looked_keep(bk_vim_window *window, uint32_t row, uint32_t from) {
    bk_vim_looked *looked = matches_looked(window);
    const uint32_t line = bk_vim_line_start(window, row);
    BK_ASSERT(from >= line);
    // After its end another row starts, which goes from its own start.
    if (from > line && from >= bk_vim_line_end(window, row)) return;
    looked->line = line;
    looked->from = from;
}

bk_vim_found bk_vim_looked_next(bk_vim_window *window, uint32_t from, bk_vim_match *match) {
    bk_vim_looked *looked = matches_looked(window);
    BK_ASSERT(from <= bk_vim_size(window));
    if (looked->slow == from) return BK_VIM_FOUND_SLOW;
    const bk_vim_found found = bk_vim_match_next(window, from, match);
    if (found == BK_VIM_FOUND_SLOW) looked->slow = from;
    BK_ASSERT(found == BK_VIM_FOUND_SLOW || looked->slow != from);
    return found;
}

uint32_t bk_vim_match_step(const bk_vim_window *window, uint32_t place) {
    const bk_vim_place at = bk_vim_place_of(window, place);
    BK_ASSERT(place <= bk_vim_size(window));
    if (at.column >= bk_vim_line_size(window, at.row)) return bk_vim_line_next(window, at.row);
    const uint32_t after = place - at.column + bk_vim_letter_after(window, at);
    BK_ASSERT(after > place);
    return after;
}

/// What goes in the place of a match, and the case that its next letters have.
typedef struct matches_build {
    bk_vim_build out;
    uint32_t mode; // `U` or `L`, or zero.
    uint32_t once; // `u` or `l`, for one letter.
    bool is_match; // What is added comes from the match, and not from the replacement.
} matches_build;

static void matches_add(matches_build *build, bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(build->out.scratch != NULL);
    if (build->mode == 0 && build->once == 0) {
        bk_vim_build_add(&build->out, text);
        return;
    }
    // By code points, as Vim does: a mark over a letter is one more, and `\u` is only for the
    // first.
    for (uint32_t at = 0; at < text.size;) {
        const uint32_t letter = bk_utf8_point(text.bytes + at);
        at += bk_utf8_point_bytes(letter);
        // In Vim a `\` of the match is not the letter of `\u`: `\one` is then `\One`.
        if (build->is_match && letter == '\\') {
            bk_vim_build_letter(&build->out, letter);
            continue;
        }
        const uint32_t as = build->once != 0 ? build->once : build->mode;
        build->once = 0;
        const bool is_upper = as == 'u' || as == 'U';
        const bool is_lower = as == 'l' || as == 'L';
        bk_vim_build_letter(&build->out, is_upper   ? bk_vim_upper(letter)
                                         : is_lower ? bk_vim_lower(letter)
                                                    : letter);
    }
}

bk_vim_text bk_vim_match_group(
    const bk_vim_window *window, const bk_vim_match *match, uint32_t group) {
    BK_ASSERT(group < 10U);
    const uint32_t start = group == 0 ? match->start : match->starts[group];
    const uint32_t end = group == 0 ? match->end : match->ends[group];
    if (start == BK_VIM_NOWHERE) return (bk_vim_text){0};
    BK_ASSERT(start <= end);
    if (group == 0 || match->behind_starts[group] == 0) return bk_vim_copy(window, start, end);
    const uint32_t size = match->behind.size;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, bk_vim_text_part(match->behind, size - match->behind_starts[group],
                                 size - match->behind_ends[group]));
    bk_vim_build_add(&build, bk_vim_copy(window, start, end));
    return bk_vim_build_text(&build);
}

static void matches_add_group(
    const bk_vim_window *window, matches_build *build, const bk_vim_match *match, uint32_t group) {
    BK_ASSERT(build->out.scratch != NULL);
    BK_ASSERT(!build->is_match);
    build->is_match = true;
    matches_add(build, bk_vim_match_group(window, match, group));
    build->is_match = false;
}

/// The letter after a backslash that changes the case. False if it is another one.
static bool matches_case(matches_build *build, uint32_t letter) {
    BK_ASSERT(build->mode == 0 || build->mode == 'U' || build->mode == 'L');
    BK_ASSERT(build->once == 0 || build->once == 'u' || build->once == 'l');
    if (letter == 'u' || letter == 'l') {
        build->once = letter;
        return true;
    }
    if (letter == 'U' || letter == 'L') {
        build->mode = letter;
        return true;
    }
    if (letter != 'e' && letter != 'E') return false;
    build->mode = 0;
    build->once = 0;
    return true;
}

static void matches_vim(const bk_vim_window *window, matches_build *build,
    const bk_vim_match *match, bk_vim_text replacement) {
    uint32_t at = 0;
    BK_ASSERT(match->start <= match->end);
    while (at < replacement.size) {
        const uint32_t first = at;
        const uint8_t byte = replacement.bytes[at];
        at = bk_vim_step_after(replacement, at);
        if (byte == '&') {
            matches_add_group(window, build, match, 0);
            continue;
        }
        if (byte == '\r') { // It is where a line ends, unless it has a backslash.
            matches_add(build, BK_VIM_TEXT("\n"));
            continue;
        }
        if (byte != '\\' || at >= replacement.size) {
            matches_add(build, bk_vim_text_part(replacement, first, at));
            continue;
        }
        const uint32_t letter = replacement.bytes[at];
        const uint32_t next = at;
        at = bk_vim_step_after(replacement, at);
        if (bk_vim_is_digit(letter)) {
            matches_add_group(window, build, match, letter - '0');
        } else if (letter == 'r') {
            matches_add(build, BK_VIM_TEXT("\n"));
        } else if (letter == 'n') {
            matches_add(build, (bk_vim_text){.bytes = (const uint8_t *)"", .size = 1});
        } else if (letter == 't') {
            matches_add(build, BK_VIM_TEXT("\t"));
        } else if (!matches_case(build, letter)) {
            matches_add(build, bk_vim_text_part(replacement, next, at));
        }
    }
    BK_ASSERT(at == replacement.size);
}

/// The group after a `$`, and how many bytes its name takes. BK_VIM_NOWHERE if it is none.
static uint32_t matches_dollar(bk_vim_text replacement, uint32_t at, uint32_t *after) {
    const uint32_t letter = at < replacement.size ? replacement.bytes[at] : 0U;
    BK_ASSERT(at <= replacement.size);
    *after = at + 1U;
    if (letter == '&') return 0;
    if (bk_vim_is_digit(letter)) return letter - '0';
    if (letter != '{') return BK_VIM_NOWHERE;
    uint32_t end = at + 1U;
    const uint32_t group = bk_vim_number_read(replacement, &end);
    BK_ASSERT(end <= replacement.size);
    const bool is_closed = end < replacement.size && replacement.bytes[end] == '}';
    if (group >= 10U || !is_closed) return BK_VIM_NOWHERE;
    *after = end + 1U;
    return group;
}

/// As `replace` of JavaScript has it, for `'pcre'`.
static void matches_javascript(const bk_vim_window *window, matches_build *build,
    const bk_vim_match *match, bk_vim_text replacement) {
    uint32_t at = 0;
    BK_ASSERT(match->start <= match->end);
    while (at < replacement.size) {
        const uint8_t byte = replacement.bytes[at];
        const uint32_t next = at + 1U < replacement.size ? replacement.bytes[at + 1U] : 0U;
        uint32_t after = bk_vim_step_after(replacement, at);
        const uint32_t group = byte == '$' ? matches_dollar(replacement, at + 1U, &after)
                                           : BK_VIM_NOWHERE;
        if (group != BK_VIM_NOWHERE) {
            matches_add_group(window, build, match, group);
        } else if (byte == '$' && next == '$') {
            matches_add(build, BK_VIM_TEXT("$"));
            after = at + 2U;
        } else if (byte == '\\' && (next == 'n' || next == 't' || next == '\\')) {
            matches_add(build, next == 'n'   ? BK_VIM_TEXT("\n")
                               : next == 't' ? BK_VIM_TEXT("\t")
                                             : BK_VIM_TEXT("\\"));
            after = at + 2U;
        } else if (byte == '\\' && next != 'e' && matches_case(build, next)) {
            after = at + 2U;
        } else {
            after = bk_vim_step_after(replacement, at);
            matches_add(build, bk_vim_text_part(replacement, at, after));
        }
        at = after;
    }
    BK_ASSERT(at >= replacement.size);
}

/// Whether every match has the same text, which is the replacement as it is written.
static bool matches_is_plain(bk_vim_text replacement) {
    BK_ASSERT(replacement.bytes != NULL || replacement.size == 0);
    const bk_vim_text special = BK_VIM_TEXT("\\&\r$");
    BK_ASSERT(special.size == 4);
    for (uint32_t at = 0; at < special.size; at += 1) {
        if (bk_vim_text_find(replacement, 0, special.bytes[at]) < replacement.size) return false;
    }
    return true;
}

bool bk_vim_match_expand(bk_vim_window *window, const bk_vim_match *match, bk_vim_text replacement,
    bk_vim_text *expanded) {
    const bool is_javascript = window->vim->options.is_javascript;
    BK_ASSERT(match->start <= match->end);
    BK_ASSERT(expanded != NULL);
    if (!is_javascript && bk_vim_text_starts(replacement, BK_VIM_TEXT("\\="))) {
        const bk_vim_text written = bk_vim_text_part(replacement, 2, replacement.size);
        return bk_vim_value_read(window, written, match, expanded);
    }
    // With thousands of matches there is one text for all, and only their places take room.
    if (matches_is_plain(replacement)) {
        *expanded = replacement;
        return true;
    }
    const uint32_t used = window->vim->scratch.used;
    matches_build build = {.out = bk_vim_build_open(&window->vim->scratch)};
    if (is_javascript) {
        matches_javascript(window, &build, match, replacement);
    } else {
        matches_vim(window, &build, match, replacement);
    }
    *expanded = bk_vim_build_close(&build.out, used);
    return true;
}
