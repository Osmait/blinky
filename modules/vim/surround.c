#define BLK_UNSTABLE
#include "vim/surround.h"

#include "base/assert.h"

#include "vim/edits.h"
#include "vim/folds.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/near.h"
#include "vim/normal.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// What the letter that waits is for, in `letter_for`.
#define SURROUND_ADDS 'a'
#define SURROUND_CHANGES 'c'

/// The letter that opens has spaces inside, and the one that closes and the short names do not.
static bool surround_pair(const struct blk_vim *vim, uint32_t letter, bk_vim_pair *pair) {
    static const struct {
        uint8_t letter;
        bk_vim_pair pair;
    } pairs[] = {{'(', {'(', ')', true}}, {')', {'(', ')', false}}, {'b', {'(', ')', false}},
        {'[', {'[', ']', true}}, {']', {'[', ']', false}}, {'r', {'[', ']', false}},
        {'{', {'{', '}', true}}, {'}', {'{', '}', false}}, {'B', {'{', '}', false}},
        {'<', {'<', '>', true}}, {'>', {'<', '>', false}}, {'a', {'<', '>', false}},
        {'"', {'"', '"', false}}, {'\'', {'\'', '\'', false}}, {'`', {'`', '`', false}}};
    BK_ASSERT(pair != NULL);
    for (uint32_t index = 0; index < sizeof(pairs) / sizeof(pairs[0]); index += 1) {
        if (pairs[index].letter != letter) continue;
        *pair = pairs[index].pair;
        return true;
    }
    // In `surround.vim` any other sign is a pair with itself.
    if (vim != NULL && !vim->options.surround_vim) return false;
    if (letter <= ' ' || letter >= 0x7FU) return false;
    if (bk_vim_is_alpha(letter) || bk_vim_is_digit(letter)) return false;
    *pair = (bk_vim_pair){.opens = (uint8_t)letter, .closes = (uint8_t)letter};
    BK_ASSERT(!pair->has_spaces);
    return true;
}

static bk_vim_text surround_side(bk_vim_window *window, const bk_vim_pair *pair, bool closes) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(pair->opens != 0);
    BK_ASSERT(pair->closes != 0);
    if (closes && pair->has_spaces) bk_vim_build_letter(&build, ' ');
    bk_vim_build_letter(&build, closes ? pair->closes : pair->opens);
    if (!closes && pair->has_spaces) bk_vim_build_letter(&build, ' ');
    return bk_vim_build_text(&build);
}

static void surround_await(bk_vim_window *window, bk_vim_await await, uint32_t purpose) {
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
    BK_ASSERT(await != BK_VIM_AWAIT_NONE);
    window->pending.await = await;
    window->pending.letter_for = purpose;
}

static bool surround_is_blank(const bk_vim_window *window, uint32_t place) {
    const uint32_t letter = bk_vim_letter_at(window, bk_vim_place_of(window, place));
    BK_ASSERT(place < bk_vim_size(window));
    BK_ASSERT(letter != '\n');
    return letter == ' ' || letter == '\t';
}

bool bk_vim_surround_region(bk_vim_window *window, const bk_vim_region *region, bool is_special) {
    bk_vim_surround *kept = &window->surround;
    const uint32_t first = region->start.row;
    const uint32_t last = region->end.row;
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= bk_vim_row_last(window));
    *kept = (bk_vim_surround){.kind = region->kind,
        .left = region->left,
        .right = region->right,
        .is_special = is_special};
    if (region->kind == BK_VIM_CHARS) {
        bk_vim_region_bytes(window, region, &kept->start, &kept->end);
        // For the plugin, the blanks at the end of a motion are outside.
        if (window->vim->options.surround_vim && !region->is_visual) {
            while (kept->end > kept->start && surround_is_blank(window, kept->end - 1U)) {
                kept->end -= 1U;
            }
        }
    } else {
        kept->start = bk_vim_line_start(window, first);
        kept->end = bk_vim_line_end(window, last);
    }
    kept->has_text = kept->end > kept->start;
    bk_vim_text *line = &window->pending.line;
    if (line->bytes !=
        NULL) { // Of `ys/x`: it was of the last key, and `.` needs it after the next.
        const bool is_set = bk_vim_kept_set(&window->line.text, *line);
        BK_ASSERT(is_set); // It comes from there.
        *line = bk_vim_kept_text(&window->line.text);
    }
    surround_await(window, BK_VIM_AWAIT_SURROUND_NEW, SURROUND_ADDS);
    return true;
}

bool bk_vim_surround_lines(bk_vim_window *window) {
    const uint32_t count = bk_vim_count(window);
    bk_vim_fold lines = {0};
    BK_ASSERT(count > 0);
    (void)bk_vim_fold_lines(window, count, &lines);
    const uint32_t row = lines.first;
    const uint32_t last = lines.last;
    bk_vim_near line = bk_vim_near_open(window, last);
    uint32_t size = line.size;
    if (window->vim->options.surround_vim) {
        while (size > 0 && bk_vim_near_is_blank(&line, size - 1U)) size -= 1;
    }
    const uint32_t start = bk_vim_line_start(window, row) + bk_vim_first_letter(window, row);
    const uint32_t end = bk_vim_line_start(window, last) + size;
    window->surround = (bk_vim_surround){.start = start,
        .end = end < start ? start : end,
        .kind = BK_VIM_CHARS,
        .has_text = end > start};
    window->pending.op = BK_VIM_OP_NONE;
    surround_await(window, BK_VIM_AWAIT_SURROUND_NEW, SURROUND_ADDS);
    BK_ASSERT(window->surround.start <= window->surround.end);
    return true;
}

static bool surround_add_block(
    bk_vim_window *window, const bk_vim_surround *kept, bk_vim_text opens, bk_vim_text closes) {
    bk_vim_edits edits = bk_vim_edits_open(window);
    const uint32_t row_first = bk_vim_place_of(window, kept->start).row;
    const uint32_t row_last = bk_vim_place_of(window, kept->end).row;
    BK_ASSERT(kept->kind == BK_VIM_BLOCK);
    BK_ASSERT(row_first <= row_last);
    for (uint32_t row = row_first; row <= row_last; row += 1) {
        const bk_vim_letters letters = bk_vim_block_letters(window, row, kept->left, kept->right);
        if (letters.is_short) continue;
        const uint32_t start = bk_vim_line_start(window, row);
        bk_vim_edits_add(&edits, start + letters.start, start + letters.start, opens);
        bk_vim_edits_add(&edits, start + letters.end, start + letters.end, closes);
    }
    const uint32_t cursor = bk_vim_line_start(window, row_first) +
                            bk_vim_block_letters(window, row_first, kept->left, kept->right).start;
    if (!bk_vim_edits_apply(window, &edits)) return false;
    window->cursor = cursor;
    return true;
}

static bool surround_add(bk_vim_window *window, const bk_vim_pair *pair) {
    bk_vim_surround kept = window->surround;
    if (kept.end <= kept.start) {
        if (kept.has_text) return false;
        kept.end = kept.start; // Somebody else wrote where there was nothing.
    }
    const bk_vim_text opens = surround_side(window, pair, false);
    const bk_vim_text closes = surround_side(window, pair, true);
    BK_ASSERT(kept.end <= bk_vim_size(window));
    BK_ASSERT(kept.start <= kept.end);
    if (kept.kind == BK_VIM_BLOCK) return surround_add_block(window, &kept, opens, closes);
    bk_vim_edits edits = bk_vim_edits_open(window);
    if (kept.kind == BK_VIM_LINES && window->vim->options.surround_vim) {
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_add(&build, bk_vim_copy(window, kept.start, kept.end));
        bk_vim_build_letter(&build, '\n');
        const bk_vim_text wrapped = bk_vim_surround_wrap(
            window, bk_vim_build_text(&build), pair, true, kept.is_special);
        const bool has_break = wrapped.size > 0 && wrapped.bytes[wrapped.size - 1U] == '\n';
        const uint32_t size = wrapped.size - (has_break ? 1U : 0U);
        bk_vim_edits_add(&edits, kept.start, kept.end, bk_vim_text_part(wrapped, 0, size));
    } else {
        bk_vim_edits_add(&edits, kept.start, kept.start, opens);
        bk_vim_edits_add(&edits, kept.end, kept.end, closes);
    }
    if (!bk_vim_edits_apply(window, &edits)) return false;
    window->cursor = kept.start;
    return true;
}

/// Quotes are of the line of the cursor, by pairs from its start: the one around the cursor, or the
/// next one.
static bool surround_find_quotes(
    const bk_vim_window *window, uint8_t quote, uint32_t *opens, uint32_t *closes) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const bk_vim_text line = bk_vim_line(window, at.row);
    const uint32_t start = bk_vim_line_start(window, at.row);
    uint32_t first = BK_VIM_NOWHERE;
    if (line.is_cut) return false;
    BK_ASSERT(at.column <= line.size);
    for (uint32_t index = 0; index < line.size; index += 1) {
        if (line.bytes[index] == '\\') {
            index += 1; // Neither it nor the one after it.
            continue;
        }
        if (line.bytes[index] != quote) continue;
        if (first == BK_VIM_NOWHERE) {
            first = index;
            continue;
        }
        if (index >= at.column) {
            *opens = start + first;
            *closes = start + index;
            BK_ASSERT(*opens < *closes);
            return true;
        }
        first = BK_VIM_NOWHERE;
    }
    return false;
}

/// A letter that opens is inside of its pair, and one that closes is not.
static bool surround_find(
    const bk_vim_window *window, uint32_t letter, uint32_t *opens, uint32_t *closes) {
    bk_vim_pair pair = {0};
    if (!surround_pair(NULL, letter, &pair)) return false;
    if (pair.opens == pair.closes) {
        return surround_find_quotes(window, pair.opens, opens, closes);
    }
    bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t here = bk_vim_letter_at(window, at);
    if (here != pair.opens) { // As `di(`, also from a string that is inside of the brackets.
        if (!bk_vim_find_bracket_plain(window, &at, pair.closes, pair.opens, false)) return false;
        if (here == pair.closes &&
            !bk_vim_find_bracket_plain(window, &at, pair.closes, pair.opens, false)) {
            return false;
        }
    }
    *opens = bk_vim_byte_of(window, at);
    if (!bk_vim_find_bracket(window, &at, pair.opens, pair.closes, true)) return false;
    *closes = bk_vim_byte_of(window, at);
    BK_ASSERT(*opens < *closes);
    BK_ASSERT(*closes < bk_vim_size(window));
    return true;
}

/// Without a pair, it only takes the old one away. Nothing happens if there is none.
static bool surround_change(bk_vim_window *window, uint32_t letter, const bk_vim_pair *pair) {
    uint32_t opens = 0;
    uint32_t closes = 0;
    BK_ASSERT(letter != 0);
    if (!surround_find(window, letter, &opens, &closes)) return true;
    BK_ASSERT(opens < closes);
    bk_vim_edits edits = bk_vim_edits_open(window);
    const bk_vim_text none = {0};
    bk_vim_edits_add(
        &edits, opens, opens + 1U, pair == NULL ? none : surround_side(window, pair, false));
    bk_vim_edits_add(
        &edits, closes, closes + 1U, pair == NULL ? none : surround_side(window, pair, true));
    if (!bk_vim_edits_apply(window, &edits)) return false;
    window->cursor = opens;
    return true;
}

/// With all its letters.
static bool surround_do(bk_vim_window *window, uint32_t letter, bool is_old) {
    const uint32_t purpose = window->pending.letter_for;
    const uint32_t old = is_old ? letter : window->pending.surround_old;
    const uint32_t count = bk_vim_count(window);
    bk_vim_pair pair = {0};
    BK_ASSERT(count > 0);
    if (!is_old && !surround_pair(window->vim, letter, &pair)) return bk_vim_ended(window, true);
    const bool adds = purpose == SURROUND_ADDS;
    if (!adds && window->vim->options.surround_vim) {
        bk_vim_pending_clear(window);
        return bk_vim_surround_again(window, old, is_old ? NULL : &pair, count);
    }
    bk_vim_change_begin(window);
    const bool is_done = adds ? surround_add(window, &pair)
                              : surround_change(window, old, is_old ? NULL : &pair);
    bk_vim_change_end(window);
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return bk_vim_changed(window, is_done);
}

bool bk_vim_surround_letter(bk_vim_window *window, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    const bool is_old = pending->await == BK_VIM_AWAIT_SURROUND_OLD;
    BK_ASSERT(is_old || pending->await == BK_VIM_AWAIT_SURROUND_NEW);
    BK_ASSERT(pending->letter_for != 0);
    pending->await = BK_VIM_AWAIT_NONE;
    if (!bk_vim_key_is_letter(key)) return bk_vim_ended(window, true);
    if (!bk_vim_pending_add(window, key, true)) return false;
    if (is_old && pending->letter_for == SURROUND_CHANGES) {
        pending->surround_old = key;
        surround_await(window, BK_VIM_AWAIT_SURROUND_NEW, SURROUND_CHANGES);
        return true;
    }
    return surround_do(window, key, is_old);
}
