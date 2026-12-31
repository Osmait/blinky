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
#include "vim/patterns.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/targets.h"
#include "vim/walk.h"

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

/// The pattern is the one of the last `/` too.
static bool search_keep_slash(bk_vim_search *search) {
    BK_ASSERT(search->slash.room == search->pattern.room);
    const bool is_kept = bk_vim_kept_set(&search->slash, bk_vim_kept_text(&search->pattern));
    BK_ASSERT(is_kept); // It has the same room.
    return is_kept;
}

bool bk_vim_search_keep(bk_vim_window *window, bk_vim_text pattern, bool is_forward) {
    if (!bk_vim_search_keep_sub(window, pattern, is_forward)) return false;
    return search_keep_slash(&window->vim->search);
}

/// What `n` looks for from now on.
static bool search_set(struct blk_vim *vim, bk_vim_text own, bool is_forward) {
    if (vim->scratch.is_full) return false; // It may be only a part of the pattern.
    BK_ASSERT(own.bytes != NULL || own.size == 0);
    bk_vim_room_keep_pattern(vim);
    if (!bk_vim_kept_set(&vim->search.pattern, own)) return false;
    vim->search.is_forward = is_forward;
    BK_ASSERT(vim->search.pattern.size == own.size);
    return true;
}

bool bk_vim_search_keep_sub(bk_vim_window *window, bk_vim_text pattern, bool is_forward) {
    struct blk_vim *vim = window->vim;
    // It may be the one that is there.
    const bk_vim_text own = bk_vim_text_keep(&vim->scratch, pattern);
    BK_ASSERT(pattern.bytes != NULL || pattern.size == 0);
    if (own.size < pattern.size || !search_set(vim, own, is_forward)) return false;
    bk_vim_history_add(&vim->searches_done, own, 0, vim->options.history);
    return true;
}

/// One that is not for the history: nobody typed it, or all of its line is there already.
static bool search_keep_only(bk_vim_window *window, bk_vim_text pattern, bool is_forward) {
    struct blk_vim *vim = window->vim;
    const bk_vim_text own = bk_vim_text_keep(&vim->scratch, pattern);
    BK_ASSERT(pattern.bytes != NULL || pattern.size == 0);
    if (own.size < pattern.size || !search_set(vim, own, is_forward)) return false;
    return search_keep_slash(&vim->search);
}

bool bk_vim_search_let(bk_vim_window *window, bk_vim_text pattern) {
    BK_ASSERT(window->vim != NULL);
    if (!search_keep_only(window, pattern, true)) return false;
    window->vim->search.offset = (bk_vim_search_offset){0};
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

bool bk_vim_search_missed(
    bk_vim_window *window, bk_vim_found found, bk_vim_text pattern, bool is_forward) {
    BK_ASSERT(found != BK_VIM_FOUND_ONE);
    if (found == BK_VIM_FOUND_SLOW) return bk_vim_match_slow(window);
    const bool wraps = window->vim->options.wraps_scan;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(pattern.bytes != NULL || pattern.size == 0);
    bk_vim_fail(window,
        wraps        ? BK_VIM_TEXT("E486: Pattern not found: ")
        : is_forward ? BK_VIM_TEXT("E385: Search hit BOTTOM without match for: ")
                     : BK_VIM_TEXT("E384: Search hit TOP without match for: "),
        pattern);
    return false;
}

/// The pattern that is ready, some times, each one from the last.
static bk_vim_found search_from(bk_vim_window *window, const bk_vim_seek *first_seek,
    uint32_t count, bk_vim_match *match, bool *has_wrapped) {
    bk_vim_seek seek = *first_seek;
    uint32_t first = BK_VIM_NOWHERE;
    *has_wrapped = false;
    BK_ASSERT(count > 0);
    seek.wraps = window->vim->options.wraps_scan;
    for (uint32_t left = count; left > 0; left -= 1) {
        const bk_vim_found found = bk_vim_seek_find(window, &seek, match, has_wrapped);
        if (found != BK_VIM_FOUND_ONE) return found;
        seek.from = bk_vim_search_ends_of(window, match, first_seek->by_end).place;
        seek.takes_start = false;
        if (seek.is_forward) seek.by_end = false; // As Vim: only for the first one.
        left = bk_vim_seek_left(count, left, match->start, &first);
    }
    if (*has_wrapped) {
        bk_vim_say(window, BK_VIM_WARNS,
            seek.is_forward ? BK_VIM_TEXT("search hit BOTTOM, continuing at TOP")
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

// `e+1` and the others ----------------------------------------------------------------------------

/// What comes after the pattern. Whatever makes no sense there does not count.
static bk_vim_search_offset search_offset_read(bk_vim_text text) {
    bk_vim_search_offset offset = {0};
    uint32_t at = 0;
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (text.size == 0) return offset;
    const uint8_t base = text.bytes[0];
    offset.is_line = base == '+' || base == '-' || bk_vim_is_digit(base);
    offset.is_end = base == 'e';
    if (offset.is_end || base == 's' || base == 'b') at = 1;
    if (at == text.size || (at == 0 && !offset.is_line)) return offset;
    const uint8_t sign = text.bytes[at];
    if (sign == '+' || sign == '-') at += 1;
    const uint32_t number = bk_vim_number_read(text, &at);
    const bool is_signed = sign == '+' || sign == '-';
    if (number == BK_VIM_NOWHERE && !is_signed) return offset;
    const uint32_t most = number == BK_VIM_NOWHERE ? 1U : number;
    const int32_t moved = most > INT32_MAX ? INT32_MAX : (int32_t)most;
    offset.moved = sign == '-' ? -moved : moved;
    BK_ASSERT(at <= text.size);
    return offset;
}

/// Goes some letters on or back, over the ends of the lines. False if the text ended before.
static bool search_offset_go(bk_vim_window *window, bk_vim_place *place, int32_t moved) {
    bk_vim_walk walk = bk_vim_walk_open(window, *place, false);
    bool is_there = true;
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    BK_ASSERT(moved > INT32_MIN);
    for (int32_t left = moved < 0 ? -moved : moved; left > 0 && is_there; left -= 1) {
        const bk_vim_step step = moved < 0 ? bk_vim_walk_back_letter(&walk)
                                           : bk_vim_walk_on_letter(&walk);
        is_there = step != BK_VIM_STEP_NONE;
    }
    *place = walk.at;
    return is_there;
}

/// Where a search with an offset starts: a place, moved the other way round. So `n` does not
/// find the same match again, and `/x/e` finds the one where the cursor is.
static bk_vim_seek search_offset_seek(
    bk_vim_window *window, const bk_vim_search_offset *offset, bk_vim_place from, bool is_forward) {
    bk_vim_seek seek = {.from = from, .is_forward = is_forward, .by_end = offset->is_end};
    BK_ASSERT(from.row <= bk_vim_row_last(window));
    BK_ASSERT(offset->moved > INT32_MIN);
    if (offset->is_line || offset->moved == 0) return seek;
    if (search_offset_go(window, &seek.from, -offset->moved)) return seek;
    // It is out of the text: all of it is ahead, or all of it is behind.
    const uint32_t last = bk_vim_row_last(window);
    const bool is_before = offset->moved > 0;
    seek.from = is_before ? (bk_vim_place){0}
                          : (bk_vim_place){.row = last, .column = bk_vim_line_size(window, last)};
    seek.takes_start = is_before == is_forward;
    return seek;
}

/// Looks from the place of the target, and says where it goes from the match.
static bk_vim_found search_with_offset(bk_vim_window *window, bool is_forward, uint32_t count,
    bk_vim_target *target, bool *has_wrapped) {
    const bk_vim_search_offset offset = window->vim->search.offset;
    const bk_vim_seek seek = search_offset_seek(window, &offset, target->place, is_forward);
    bk_vim_match match = {0};
    const bk_vim_found found = search_from(window, &seek, count, &match, has_wrapped);
    if (found != BK_VIM_FOUND_ONE) return found;
    *target = search_target(window, &match);
    target->place = bk_vim_search_ends_of(window, &match, offset.is_end).place;
    if (offset.is_end) target->reach = BK_VIM_INCLUSIVE;
    if (offset.is_line) {
        const int64_t last = bk_vim_row_last(window);
        const int64_t row = (int64_t)target->place.row + offset.moved;
        target->place = (bk_vim_place){.row = (uint32_t)(row < 0 ? 0 : row > last ? last : row)};
        target->reach = BK_VIM_BY_LINES;
    } else if (offset.moved != 0) {
        (void)search_offset_go(window, &target->place, offset.moved);
    }
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
    search_on_letter(window, target);
    return found;
}

static bool search_next(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const bk_vim_search *search = &window->vim->search;
    const bool is_forward = search->is_forward == (move->motion == BK_VIM_MOTION_SEARCH);
    const uint32_t count = move->count == 0 ? 1U : move->count;
    BK_ASSERT(count > 0);
    if (!search_match_last(window)) return false;
    // The one of a `:s` is of a `\\/` too once it was looked for, as in Vim. `gn` does not do it.
    const bk_vim_text last = bk_vim_kept_text(&window->vim->search.pattern);
    const bool is_kept = bk_vim_kept_set(&window->vim->search.slash, last);
    BK_ASSERT(is_kept); // It has the same room.
    bool has_wrapped = false;
    target->place = bk_vim_place_of(window, window->cursor);
    bk_vim_found found = search_with_offset(window, is_forward, count, target, &has_wrapped);
    const bk_vim_search_offset *offset = &search->offset;
    const bool may_stay = !offset->is_line && (offset->is_end || offset->moved != 0);
    const bool is_stuck = found == BK_VIM_FOUND_ONE && may_stay && !has_wrapped &&
                          bk_vim_byte_of(window, target->place) == window->cursor;
    // The end of the text, or of a line, may leave it in the same place for ever.
    if (is_stuck && count < UINT32_MAX) {
        target->place = bk_vim_place_of(window, window->cursor);
        found = search_with_offset(window, is_forward, count + 1U, target, &has_wrapped);
    }
    if (found != BK_VIM_FOUND_ONE) {
        return bk_vim_search_missed(window, found, bk_vim_kept_text(&search->pattern), is_forward);
    }
    search_show(window);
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
    const bk_vim_window *window, bk_vim_text word, bool is_whole) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    const bool is_magic = window->vim->options.magic;
    const bk_vim_text signs = is_magic ? BK_VIM_TEXT("/.*~[^$\\") : BK_VIM_TEXT("/^$\\");
    BK_ASSERT(word.size > 0);
    if (is_whole) bk_vim_build_add(&build, BK_VIM_TEXT("\\<"));
    for (uint32_t at = 0; at < word.size; at += 1) {
        const uint8_t byte = word.bytes[at];
        if (bk_vim_text_find(signs, 0, byte) < signs.size) bk_vim_build_letter(&build, '\\');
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
    const bk_vim_text pattern = search_word_pattern(window, letters, word.is_word && !is_part);
    if (!bk_vim_search_keep(window, pattern, is_forward)) return false;
    window->vim->search.offset = (bk_vim_search_offset){0};
    if (!bk_vim_match_set(window, pattern, BK_VIM_CASE_STAR)) return false;
    // From the start of the word, so `#` does not find the same one.
    const bk_vim_place from = {.row = at.row, .column = word.start};
    bk_vim_match match = {0};
    BK_ASSERT(from.column <= line.size);
    const uint32_t count = move->count == 0 ? 1U : move->count;
    bool has_wrapped = false;
    const bk_vim_seek seek = {.from = from, .is_forward = is_forward};
    const bk_vim_found found = search_from(window, &seek, count, &match, &has_wrapped);
    if (found != BK_VIM_FOUND_ONE) return bk_vim_search_missed(window, found, pattern, is_forward);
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
static uint32_t search_pattern_end(const bk_vim_window *window, bk_vim_text line, bool is_forward) {
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    const uint32_t end = bk_vim_pattern_end(
        line, 0, is_forward ? '/' : '?', window->vim->options.magic);
    BK_ASSERT(end <= line.size);
    return end;
}

/// Where an offset ends: a letter, a sign and a number, and any of them may not be there.
static uint32_t search_offset_end(bk_vim_text line, uint32_t start) {
    uint32_t at = start;
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    if (at >= line.size) return line.size;
    if (line.bytes[at] == 'e' || line.bytes[at] == 's' || line.bytes[at] == 'b') at += 1;
    if (at < line.size && (line.bytes[at] == '+' || line.bytes[at] == '-')) at += 1;
    while (at < line.size && bk_vim_is_digit(line.bytes[at])) at += 1;
    BK_ASSERT(at <= line.size);
    return at;
}

/// One pattern and its offset, from the place of the target, which goes to where it ends.
static bool search_part(bk_vim_window *window, bk_vim_text line, bool is_forward, uint32_t count,
    bk_vim_target *target) {
    bk_vim_search *search = &window->vim->search;
    const uint32_t end = search_pattern_end(window, line, is_forward);
    // Only Enter takes the offset of the last time too. `//` has none.
    const bk_vim_search_offset offset = line.size == 0 ? search->offset
                                                       : search_offset_read(bk_vim_text_part(
                                                             line, end + 1U, line.size + 1U));
    bk_vim_text pattern = bk_vim_pattern_between(&window->vim->scratch,
        bk_vim_text_part(line, 0, end), is_forward ? '/' : '?', window->vim->options.magic);
    BK_ASSERT(count > 0);
    if (pattern.size == 0) pattern = bk_vim_kept_text(&search->pattern);
    if (pattern.size == 0) {
        bk_vim_fail(window, NONE_BEFORE, (bk_vim_text){0});
        return false;
    }
    if (!search_keep_only(window, pattern, is_forward)) return false;
    search->offset = offset;
    pattern = bk_vim_kept_text(&search->pattern);
    if (!bk_vim_match_set(window, pattern, BK_VIM_CASE_USUAL)) return false;
    bool has_wrapped = false;
    const bk_vim_found found = search_with_offset(window, is_forward, count, target, &has_wrapped);
    if (found != BK_VIM_FOUND_ONE) return bk_vim_search_missed(window, found, pattern, is_forward);
    search_show(window);
    BK_ASSERT(target->is_jump);
    return true;
}

bool bk_vim_search_run(bk_vim_window *window, bk_vim_text line, bool is_forward, uint32_t count) {
    bk_vim_text rest = line;
    bool goes_forward = is_forward;
    bool takes_last = false;
    bk_vim_target target = {.place = bk_vim_place_of(window, window->cursor)};
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    for (;;) {
        const uint32_t end = search_pattern_end(window, rest, goes_forward);
        const uint32_t after = search_offset_end(rest, end + 1U);
        // After a `;`, one more search from where this one goes.
        const bool goes_on = after < rest.size && rest.bytes[after] == ';';
        const bk_vim_text part = goes_on ? bk_vim_text_part(rest, 0, after) : rest;
        const bool is_found = search_part(window, part, goes_forward, count, &target);
        // An `e` counts for the ones after it too: `d/a/e;/b/` takes the `b`.
        takes_last = takes_last || target.reach == BK_VIM_INCLUSIVE;
        // `n` goes on as the command says, and not as its parts.
        window->vim->search.is_forward = is_forward;
        if (!is_found) {
            window->wants_again = true; // `j` measures its column again, as after a search.
            return false;
        }
        if (!goes_on) {
            if (takes_last && target.reach == BK_VIM_EXCLUSIVE) target.reach = BK_VIM_INCLUSIVE;
            return bk_vim_motion_done(window, &target);
        }
        const uint32_t next = after + 1U;
        if (next == rest.size || (rest.bytes[next] != '/' && rest.bytes[next] != '?')) {
            bk_vim_fail(
                window, BK_VIM_TEXT("E386: Expected '?' or '/' after ';'"), (bk_vim_text){0});
            return false;
        }
        BK_ASSERT(next < rest.size);
        goes_forward = rest.bytes[next] == '/';
        rest = bk_vim_text_part(rest, next + 1U, rest.size + 1U);
    }
}

void bk_vim_search_type(bk_vim_window *window, bk_vim_text line, bool is_forward) {
    bk_vim_search *search = &window->vim->search;
    const bk_vim_text pattern = bk_vim_pattern_between(&window->vim->scratch,
        bk_vim_text_part(line, 0, search_pattern_end(window, line, is_forward)),
        is_forward ? '/' : '?', window->vim->options.magic);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    const bool is_whole = !window->vim->scratch.is_full;
    search->is_typing = is_whole && pattern.size > 0 && bk_vim_kept_set(&search->typing, pattern);
    search->typing_start = BK_VIM_NOWHERE;
    search->typing_end = BK_VIM_NOWHERE;
    bool has_wrapped = false;
    bk_vim_match match = {0};
    const bk_vim_seek seek = {
        .from = bk_vim_place_of(window, window->line.origin), .is_forward = is_forward};
    if (search->is_typing && bk_vim_match_set(window, pattern, BK_VIM_CASE_USUAL) &&
        search_from(window, &seek, 1, &match, &has_wrapped) == BK_VIM_FOUND_ONE) {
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
    if (!bk_vim_match_try(window, pattern, BK_VIM_CASE_USUAL)) return 0;
    const uint32_t row = bk_vim_place_of(window, (uint32_t)asked->start).row;
    uint32_t from = bk_vim_looked_from(window, row, (uint32_t)asked->start);
    uint32_t before = from; // The matches up to here are not the ones that are asked.
    bk_vim_match match = {0};
    while (
        bk_vim_looked_next(window, from, &match) == BK_VIM_FOUND_ONE && match.start < asked->end) {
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
        if (from <= asked->start) before = from;
    }
    bk_vim_looked_keep(window, row, before);
    BK_ASSERT(match.start <= match.end || count == 0);
    return count;
}
