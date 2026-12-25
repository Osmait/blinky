#define BLK_UNSTABLE
#include "vim/search.h"

#include "base/assert.h"

#include "blinky_vim.h"
#include "vim/events.h"
#include "vim/histories.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/matches.h"
#include "vim/near.h"
#include "vim/normal.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NONE_BEFORE BK_VIM_TEXT("E35: No previous regular expression")

void bk_vim_search_tell(bk_vim_window *window) {
    const bk_vim_event event = {.kind = BLK_VIM_EVENT_SEARCH, .window = window->id, .count = 1};
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->id > 0);
    (void)bk_vim_event_add(window->vim, &event, (bk_vim_text){0}, (bk_vim_text){0});
}

static void search_show(bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(window->buffer != NULL);
    window->vim->search.is_shown = true;
    bk_vim_search_tell(window);
}

bool bk_vim_search_keep(bk_vim_window *window, bk_vim_text pattern, bool is_forward) {
    struct blk_vim *vim = window->vim;
    // It may be the one that is there.
    const bk_vim_text own = bk_vim_text_keep(&vim->scratch, pattern);
    BK_ASSERT(pattern.bytes != NULL || pattern.size == 0);
    if (own.size < pattern.size || !bk_vim_kept_set(&vim->search.pattern, own)) return false;
    vim->search.is_forward = is_forward;
    bk_vim_history_add(&vim->searches_done, own, vim->options.history);
    BK_ASSERT(vim->search.pattern.size == pattern.size);
    return true;
}

/// Makes the last pattern ready.
static bool search_match_last(bk_vim_window *window) {
    const bk_vim_kept *pattern = &window->vim->search.pattern;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(pattern->size <= pattern->room);
    if (pattern->size == 0) {
        bk_vim_fail(window, NONE_BEFORE, (bk_vim_text){0});
        return false;
    }
    return bk_vim_match_set(window, bk_vim_kept_text(pattern), BK_VIM_CASE_USUAL);
}

/// Says why a search has nothing. Always false.
static bool search_not_found(bk_vim_window *window, bk_vim_found found, bk_vim_text pattern) {
    BK_ASSERT(found != BK_VIM_FOUND_ONE);
    if (found == BK_VIM_FOUND_SLOW) return bk_vim_match_slow(window);
    const bool wraps = window->vim->options.wraps_scan;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(pattern.bytes != NULL || pattern.size == 0);
    bk_vim_fail(window,
        wraps ? BK_VIM_TEXT("E486: Pattern not found: ")
              : BK_VIM_TEXT("E385: Search hit BOTTOM without match for: "),
        pattern);
    return false;
}

/// The pattern that is ready, some times, each one from the last.
static bk_vim_found search_from(bk_vim_window *window, bk_vim_place from, bool is_forward,
    uint32_t count, bk_vim_match *match) {
    bk_vim_seek seek = {
        .from = from, .is_forward = is_forward, .wraps = window->vim->options.wraps_scan};
    bool has_wrapped = false;
    uint32_t first = BK_VIM_NOWHERE;
    BK_ASSERT(count > 0);
    for (uint32_t left = count; left > 0; left -= 1) {
        const bk_vim_found found = bk_vim_seek_find(window, &seek, match, &has_wrapped);
        if (found != BK_VIM_FOUND_ONE) return found;
        seek.from = bk_vim_place_of(window, match->start);
        left = bk_vim_seek_left(count, left, match->start, &first);
    }
    if (has_wrapped) {
        bk_vim_say(window, BK_VIM_WARNS,
            is_forward ? BK_VIM_TEXT("search hit BOTTOM, continuing at TOP")
                       : BK_VIM_TEXT("search hit TOP, continuing at BOTTOM"));
    }
    BK_ASSERT(match->start <= match->end);
    return BK_VIM_FOUND_ONE;
}

static bk_vim_target search_target(bk_vim_window *window, const bk_vim_match *match) {
    BK_ASSERT(match->start <= bk_vim_size(window));
    BK_ASSERT(match->start <= match->end);
    return (bk_vim_target){.place = bk_vim_place_of(window, match->start),
        .reach = BK_VIM_EXCLUSIVE,
        .is_jump = true,
        .is_big = true};
}

/// Vim goes to the last letter if the place is after it, even if an operator waits.
static void search_on_letter(const bk_vim_window *window, bk_vim_target *target) {
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
    if (!bk_vim_is_visual(window->mode)) target->place = bk_vim_on_letter(window, target->place);
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
}

static bool search_next(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const bk_vim_search *search = &window->vim->search;
    const bool is_forward = search->is_forward == (move->motion == BK_VIM_MOTION_SEARCH);
    const uint32_t count = move->count == 0 ? 1U : move->count;
    bk_vim_match match = {0};
    BK_ASSERT(count > 0);
    if (!search_match_last(window)) return false;
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    const bk_vim_found found = search_from(window, from, is_forward, count, &match);
    if (found != BK_VIM_FOUND_ONE) {
        return search_not_found(window, found, bk_vim_kept_text(&search->pattern));
    }
    search_show(window);
    *target = search_target(window, &match);
    search_on_letter(window, target);
    BK_ASSERT(target->is_jump);
    return true;
}

// `*` ---------------------------------------------------------------------------------------------

typedef struct search_word {
    uint32_t start;
    uint32_t end;
    bool is_word; // If not, it is some signs.
} search_word;

/// `find_ident_at_pos` of Vim, in one of its two turns: the word at a column or after it, or
/// whatever is there that is not blank.
static search_word search_word_at(
    const bk_vim_keywords *keywords, bk_vim_near *line, uint32_t column, bool is_word) {
    uint32_t at = column;
    uint32_t kind = 0;
    BK_ASSERT(column <= line->size);
    while (at < line->size) {
        kind = bk_vim_letter_kind(keywords, bk_vim_near_letter(line, at), false);
        if (kind >= 2 || (kind == 1 && !is_word)) break;
        at = bk_vim_near_after(line, at);
    }
    search_word word = {.start = at, .end = at, .is_word = is_word && kind >= 2};
    if (at >= line->size) return word;
    while (word.start > 0) {
        const uint32_t before = bk_vim_near_before(line, word.start);
        if (bk_vim_letter_kind(keywords, bk_vim_near_letter(line, before), false) != kind) break;
        word.start = before;
    }
    while (word.end < line->size) {
        const uint32_t here = bk_vim_letter_kind(
            keywords, bk_vim_near_letter(line, word.end), false);
        if (is_word ? here != kind : here == 0) break;
        word.end = bk_vim_near_after(line, word.end);
    }
    BK_ASSERT(word.start < word.end);
    return word;
}

/// The word of `*`, or some signs if there is no word.
static bool search_word_find(
    bk_vim_window *window, bk_vim_near *line, uint32_t column, bool is_big, search_word *word) {
    const bk_vim_keywords *keywords = &window->buffer->options.keywords;
    BK_ASSERT(column <= line->size);
    *word = search_word_at(keywords, line, column, !is_big);
    if (word->start == word->end) *word = search_word_at(keywords, line, column, false);
    BK_ASSERT(word->end <= line->size);
    if (word->start < word->end) return true;
    bk_vim_fail(window, BK_VIM_TEXT("E348: No string under cursor"), (bk_vim_text){0});
    return false;
}

bool bk_vim_search_under(bk_vim_window *window, bk_vim_place at, bool is_big, bk_vim_text *word) {
    bk_vim_near line = bk_vim_near_open(window, at.row);
    search_word found = {0};
    BK_ASSERT(at.column <= line.size);
    if (!search_word_find(window, &line, at.column, is_big, &found)) return false;
    while (is_big && found.start > 0 && !bk_vim_near_is_blank(&line, found.start - 1U)) {
        found.start -= 1;
    }
    *word = bk_vim_copy(window, line.start + found.start, line.start + found.end);
    BK_ASSERT(word->size > 0 || window->vim->scratch.is_full);
    return !window->vim->scratch.is_full;
}

/// The pattern that finds a word as it is.
static bk_vim_text search_word_pattern(
    const bk_vim_window *window, bk_vim_text word, bool is_whole, bool is_forward) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    const bool is_magic = window->vim->options.magic;
    const bk_vim_text signs = is_magic ? BK_VIM_TEXT("/.*~[^$\\") : BK_VIM_TEXT("/^$\\");
    BK_ASSERT(word.size > 0);
    if (is_whole) bk_vim_build_add(&build, BK_VIM_TEXT("\\<"));
    for (uint32_t at = 0; at < word.size; at += 1) {
        const uint8_t byte = word.bytes[at];
        const bool is_sign = bk_vim_text_find(signs, 0, byte) < signs.size ||
                             (byte == '?' && !is_forward);
        if (is_sign) bk_vim_build_letter(&build, '\\');
        bk_vim_build_fill(&build, byte, 1);
    }
    if (is_whole) bk_vim_build_add(&build, BK_VIM_TEXT("\\>"));
    BK_ASSERT(build.size >= word.size || window->vim->scratch.is_full);
    return bk_vim_build_text(&build);
}

static bool search_star(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const bool is_forward = move->motion == BK_VIM_MOTION_STAR ||
                            move->motion == BK_VIM_MOTION_PART_STAR;
    const bool is_part = move->motion == BK_VIM_MOTION_PART_STAR ||
                         move->motion == BK_VIM_MOTION_PART_HASH;
    search_word word = {0};
    if (!search_word_find(window, &line, at.column, false, &word)) return false;
    const bk_vim_text letters = bk_vim_copy(window, line.start + word.start, line.start + word.end);
    if (window->vim->scratch.is_full) return false;
    const bk_vim_text pattern = search_word_pattern(
        window, letters, word.is_word && !is_part, is_forward);
    if (!bk_vim_search_keep(window, pattern, is_forward)) return false;
    if (!bk_vim_match_set(window, pattern, BK_VIM_CASE_STAR)) return false;
    // From the start of the word, so `#` does not find the same one.
    const bk_vim_place from = {.row = at.row, .column = word.start};
    bk_vim_match match = {0};
    BK_ASSERT(from.column <= line.size);
    const uint32_t count = move->count == 0 ? 1U : move->count;
    const bk_vim_found found = search_from(window, from, is_forward, count, &match);
    if (found != BK_VIM_FOUND_ONE) return search_not_found(window, found, pattern);
    search_show(window);
    *target = search_target(window, &match);
    search_on_letter(window, target);
    return true;
}

bool bk_vim_search_find(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    BK_ASSERT(move->motion >= BK_VIM_MOTION_SEARCH);
    BK_ASSERT(move->motion <= BK_VIM_MOTION_PART_HASH);
    const bool is_next = move->motion <= BK_VIM_MOTION_SEARCH_BACK;
    return is_next ? search_next(window, move, target) : search_star(window, move, target);
}

// The line of `/` ---------------------------------------------------------------------------------

/// Where the pattern ends, and what comes after is where the cursor goes from the match.
static uint32_t search_pattern_end(bk_vim_text line, bool is_forward) {
    const uint8_t sign = is_forward ? '/' : '?';
    uint32_t at = 0;
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    while (at < line.size && line.bytes[at] != sign) {
        at += line.bytes[at] == '\\' && at + 1U < line.size ? 2U : 1U;
    }
    BK_ASSERT(at <= line.size);
    return at;
}

/// `e+1` and the others.
static void search_offset(
    bk_vim_window *window, bk_vim_text offset, const bk_vim_match *match, bk_vim_target *target) {
    if (offset.size == 0) return;
    const uint8_t base = offset.bytes[0];
    const bool is_end = base == 'e';
    const bool is_start = base == 's' || base == 'b';
    uint32_t at = is_end || is_start ? 1U : 0U;
    const uint8_t sign = at < offset.size ? offset.bytes[at] : '+';
    BK_ASSERT(match->start <= match->end);
    if (at < offset.size && (sign == '+' || sign == '-')) at += 1;
    uint32_t number = bk_vim_number_read(offset, &at);
    if (at < offset.size) return; // It makes no sense, so only the match counts.
    if (number == BK_VIM_NOWHERE) number = offset.size > 1U || (!is_end && !is_start) ? 1U : 0U;
    const int64_t moved = sign == '-' ? -(int64_t)number : (int64_t)number;
    if (!is_end && !is_start) {
        const int64_t last = bk_vim_row_last(window);
        int64_t row = (int64_t)target->place.row + moved;
        row = row < 0 ? 0 : row > last ? last : row;
        target->place.row = (uint32_t)row;
        target->place.column = bk_vim_first_column(window, (uint32_t)row);
        target->reach = BK_VIM_BY_LINES;
        return;
    }
    const int64_t size = bk_vim_size(window);
    int64_t byte = is_end ? (int64_t)match->end - 1 + moved : (int64_t)match->start + moved;
    byte = byte < 0 ? 0 : byte > size ? size : byte;
    target->place = bk_vim_place_of(window, (uint32_t)byte);
    if (is_end) target->reach = BK_VIM_INCLUSIVE;
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
}

bool bk_vim_search_run(bk_vim_window *window, bk_vim_text line, bool is_forward, uint32_t count) {
    bk_vim_search *search = &window->vim->search;
    const uint32_t end = search_pattern_end(line, is_forward);
    const bk_vim_text offset = bk_vim_text_part(line, end + 1U, line.size + 1U);
    bk_vim_text pattern = bk_vim_text_part(line, 0, end);
    BK_ASSERT(count > 0);
    if (pattern.size == 0) pattern = bk_vim_kept_text(&search->pattern);
    if (pattern.size == 0) {
        bk_vim_fail(window, NONE_BEFORE, (bk_vim_text){0});
        return false;
    }
    if (!bk_vim_search_keep(window, pattern, is_forward)) return false;
    pattern = bk_vim_kept_text(&search->pattern);
    (void)bk_vim_kept_set(&search->offset, offset);
    if (!bk_vim_match_set(window, pattern, BK_VIM_CASE_USUAL)) return false;
    bk_vim_match match = {0};
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    const bk_vim_found found = search_from(window, from, is_forward, count, &match);
    if (found != BK_VIM_FOUND_ONE) return search_not_found(window, found, pattern);
    search_show(window);
    bk_vim_target target = search_target(window, &match);
    search_offset(window, offset, &match, &target);
    search_on_letter(window, &target);
    BK_ASSERT(target.is_jump);
    return bk_vim_motion_done(window, &target);
}

void bk_vim_search_type(bk_vim_window *window, bk_vim_text line, bool is_forward) {
    bk_vim_search *search = &window->vim->search;
    const bk_vim_text pattern = bk_vim_text_part(line, 0, search_pattern_end(line, is_forward));
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    search->is_typing = pattern.size > 0 && bk_vim_kept_set(&search->typing, pattern);
    search->typing_start = BK_VIM_NOWHERE;
    search->typing_end = BK_VIM_NOWHERE;
    bk_vim_match match = {0};
    const bk_vim_place from = bk_vim_place_of(window, window->line.origin);
    if (search->is_typing && bk_vim_match_set(window, pattern, BK_VIM_CASE_USUAL) &&
        search_from(window, from, is_forward, 1, &match) == BK_VIM_FOUND_ONE) {
        search->typing_start = match.start;
        search->typing_end = match.end;
    }
    window->message.size = 0;
    window->message_stays = false;
    bk_vim_search_tell(window);
    BK_ASSERT(search->typing_start <= search->typing_end);
}

/// Whether the matches are shown, and which pattern has them.
static bool search_shown(const bk_vim_window *window, bk_vim_text *pattern) {
    const struct blk_vim *vim = window->vim;
    const bk_vim_search *search = &vim->search;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(pattern != NULL);
    if (!search->is_typing && !(vim->options.highlights && search->is_shown)) return false;
    *pattern = bk_vim_kept_text(search->is_typing ? &search->typing : &search->pattern);
    return pattern->size > 0;
}

uint32_t bk_vim_search_matches(bk_vim_window *window, const bk_vim_matches_asked *asked) {
    const bk_vim_search *search = &window->vim->search;
    const uint32_t size = bk_vim_size(window);
    bk_vim_text pattern = {0};
    uint32_t count = 0;
    BK_ASSERT(asked->start <= asked->end);
    if (asked->start > size || !search_shown(window, &pattern)) return 0;
    if (!bk_vim_match_set(window, pattern, BK_VIM_CASE_USUAL)) return 0;
    const uint32_t row = bk_vim_place_of(window, (uint32_t)asked->start).row;
    uint32_t from = bk_vim_line_start(window, row);
    bk_vim_match match = {0};
    while (
        bk_vim_match_next(window, from, &match) == BK_VIM_FOUND_ONE && match.start < asked->end) {
        const bool is_empty = match.start == match.end;
        if (match.end > asked->start || (is_empty && match.start >= asked->start)) {
            const uint32_t place = search->is_typing ? search->typing_start : window->cursor;
            const bool is_current = place >= match.start &&
                                    (place < match.end || place == match.start);
            if (count < asked->matches_max) {
                asked->matches[count] = (blk_vim_match){
                    .start = match.start, .end = match.end, .is_current = is_current ? 1U : 0U};
            }
            count += 1;
        }
        if (is_empty && match.start >= size) break;
        from = is_empty ? bk_vim_match_step(window, match.start) : match.end;
    }
    BK_ASSERT(match.start <= match.end || count == 0);
    return count;
}
