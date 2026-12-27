#define BLK_UNSTABLE
#include "vim/motions.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/lines.h"
#include "vim/near.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stdint.h>

bool bk_vim_find_letter(const bk_vim_window *window, bk_vim_place *place, const bk_vim_find *find) {
    BK_ASSERT(find->count > 0);
    bk_vim_near line = bk_vim_near_open(window, place->row);
    uint32_t at = place->column;
    bool can_stop = !(find->is_again && find->count == 1 && find->is_till);
    uint32_t left = find->count;
    while (left > 0) {
        if (find->is_forward) {
            at = bk_vim_near_after(&line, at);
            if (at >= line.size) return false;
        } else {
            if (at == 0) return false;
            at = bk_vim_near_before(&line, at);
        }
        if (at < line.size && bk_vim_near_letter(&line, at) == find->letter && can_stop) left -= 1;
        can_stop = true;
    }
    if (find->is_till) {
        at = find->is_forward ? bk_vim_near_before(&line, at) : bk_vim_near_after(&line, at);
    }
    BK_ASSERT(at <= line.size);
    place->column = at;
    return true;
}

// `'paragraphs'` and `'sections'`, as they are by default.
static const char motions_paragraphs[][3] = {
    "IP", "LP", "PP", "QP", "P ", "TP", "HP", "LI", "Pp", "Lp", "It", "it"};
static const char motions_sections[][3] = {"SH", "NH", "H ", "HU", "nh", "sh"};

#define MACRO_LINE_BYTES 3U // The dot and two letters.

static bool motions_has_macro(bk_vim_text line, const char (*macros)[3], uint32_t count) {
    BK_ASSERT(line.size > 0);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        if (line.size >= 3 && bk_memory_is_equal(line.bytes + 1, macros[index], 2)) return true;
        if (macros[index][1] == ' ' && line.size == 2 &&
            line.bytes[1] == (uint8_t)macros[index][0]) {
            return true;
        }
    }
    return false;
}

bool bk_vim_starts_paragraph(
    const bk_vim_window *window, uint32_t row, uint8_t section, bool with_ends) {
    // Three bytes say it, whatever the size of the line is.
    uint8_t bytes[MACRO_LINE_BYTES] = {0};
    const bk_vim_text line = {
        .bytes = bytes, .size = bk_vim_line_top(window, row, bytes, MACRO_LINE_BYTES)};
    BK_ASSERT(section == 0 || section == '{' || section == '}');
    if (line.size == 0) return section == 0;
    const uint8_t first = line.bytes[0];
    BK_ASSERT(first != '\n');
    if ((section != 0 && first == section) || first == '\f' || (with_ends && first == '}')) {
        return true;
    }
    if (first != '.') return false;
    if (motions_has_macro(line, motions_sections, 6)) return true;
    return section == 0 && motions_has_macro(line, motions_paragraphs, 12);
}

/// One paragraph on. False if the text ended before.
static bool motions_paragraph_step(
    const bk_vim_window *window, uint32_t *row, const bk_vim_paragraph *paragraph) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(*row <= last);
    bool has_skipped = false;
    for (bool is_first = true;; is_first = false) {
        if (bk_vim_line_size(window, *row) > 0) has_skipped = true;
        if (!is_first && has_skipped &&
            bk_vim_starts_paragraph(window, *row, paragraph->section, paragraph->with_ends)) {
            break;
        }
        if (*row == (paragraph->is_forward ? last : 0U)) return false;
        *row = paragraph->is_forward ? *row + 1U : *row - 1U;
    }
    BK_ASSERT(*row <= last);
    return true;
}

bool bk_vim_find_paragraph(
    const bk_vim_window *window, bk_vim_place *place, bk_vim_paragraph *paragraph) {
    BK_ASSERT(paragraph->count > 0);
    const uint32_t last = bk_vim_row_last(window);
    uint32_t row = place->row;
    for (uint32_t left = paragraph->count; left > 0; left -= 1) {
        if (!motions_paragraph_step(window, &row, paragraph) && left > 1) return false;
    }
    if (paragraph->with_ends && row < last &&
        bk_vim_letter_at(window, (bk_vim_place){.row = row}) == '}') {
        row += 1;
    }
    paragraph->is_inclusive = false;
    *place = (bk_vim_place){.row = row};
    if (row == last && paragraph->section != '}' && paragraph->is_forward &&
        bk_vim_line_size(window, row) > 0) {
        place->column = bk_vim_last_column(window, row);
        paragraph->is_inclusive = true;
    }
    BK_ASSERT(place->row <= last);
    return true;
}

static const uint8_t motions_sentence_signs[3] = {'.', '!', '?'};

static bool motions_ends_sentence(uint32_t letter) {
    const uint8_t *signs = motions_sentence_signs;
    return letter == signs[0] || letter == signs[1] || letter == signs[2];
}

static bool motions_closes_sentence(uint32_t letter) {
    return letter == ')' || letter == ']' || letter == '"' || letter == '\'';
}

/// Back over the blanks and the ends of the sentence before.
static void motions_sentence_back(bk_vim_walk *walk, bool is_forward) {
    BK_ASSERT(walk->window != NULL);
    bool has_end = false;
    for (;;) {
        const uint32_t letter = bk_vim_walk_letter(walk);
        const bool is_blank = letter == ' ' || letter == '\t';
        if (!is_blank && !motions_ends_sentence(letter) && !motions_closes_sentence(letter)) break;
        bk_vim_walk before = *walk;
        if (bk_vim_walk_back_letter(&before) == BK_VIM_STEP_NONE) break;
        if ((before.line.size == 0 && is_forward) || has_end) break;
        if (motions_ends_sentence(letter)) has_end = true;
        const uint32_t other = bk_vim_walk_letter(&before);
        if (motions_closes_sentence(letter) && !motions_ends_sentence(other) &&
            !motions_closes_sentence(other)) {
            break;
        }
        *walk = before;
    }
    BK_ASSERT(walk->at.column <= walk->line.size);
}

/// Whether a sentence ends at the letter where it is. Then it goes after its end.
static bool motions_sentence_ends(bk_vim_walk *walk) {
    BK_ASSERT(walk->window != NULL);
    if (!motions_ends_sentence(bk_vim_walk_letter(walk))) return false;
    bk_vim_walk after = *walk;
    uint32_t letter = BK_VIM_NOWHERE;
    do {
        if (bk_vim_walk_on(&after) == BK_VIM_STEP_NONE) {
            letter = BK_VIM_NOWHERE;
            break;
        }
        letter = bk_vim_walk_letter(&after);
    } while (letter != BK_VIM_NOWHERE && motions_closes_sentence(letter));
    if (letter != BK_VIM_NOWHERE && letter != ' ' && letter != '\t') return false;
    *walk = after;
    if (bk_vim_walk_letter(walk) == BK_VIM_NOWHERE) (void)bk_vim_walk_on(walk);
    BK_ASSERT(walk->at.column <= walk->line.size);
    return true;
}

typedef enum motions_sentence {
    SENTENCE_FOUND,
    SENTENCE_FOUND_AT_END, // The text ended, and the blanks there stay.
    SENTENCE_NONE,
} motions_sentence;

/// From inside of a sentence to its end, or back to the one before.
static motions_sentence motions_sentence_scan(bk_vim_walk *walk, bool is_forward, bool is_last) {
    const uint32_t row = walk->at.row;
    BK_ASSERT(row <= bk_vim_row_last(walk->window));
    for (;;) {
        const bool is_end = bk_vim_walk_letter(walk) == BK_VIM_NOWHERE;
        if (is_end || (walk->at.column == 0 &&
                          bk_vim_starts_paragraph(walk->window, walk->at.row, 0, false))) {
            if (!is_forward && walk->at.row != row) {
                bk_vim_walk_to(walk, (bk_vim_place){.row = walk->at.row + 1U});
            }
            return SENTENCE_FOUND;
        }
        if (motions_sentence_ends(walk)) return SENTENCE_FOUND;
        const uint32_t next = bk_vim_near_pass(
            &walk->line, walk->at.column, motions_sentence_signs, is_forward);
        if (next != walk->at.column) {
            walk->at.column = next;
            continue;
        }
        const bk_vim_step step = is_forward ? bk_vim_walk_on_letter(walk)
                                            : bk_vim_walk_back_letter(walk);
        if (step == BK_VIM_STEP_NONE) return is_last ? SENTENCE_FOUND_AT_END : SENTENCE_NONE;
        BK_ASSERT(walk->at.column <= walk->line.size);
    }
}

static motions_sentence motions_sentence_step(bk_vim_walk *walk, bool is_forward, bool is_last) {
    BK_ASSERT(walk->window != NULL);
    BK_ASSERT(walk->at.column <= walk->line.size);
    if (bk_vim_walk_letter(walk) == BK_VIM_NOWHERE) {
        bk_vim_step step = is_forward ? bk_vim_walk_on_letter(walk) : bk_vim_walk_back_letter(walk);
        // Where the text ends, only the last one of a count may stay.
        if (step == BK_VIM_STEP_NONE && !is_last) return SENTENCE_NONE;
        while (step != BK_VIM_STEP_NONE && bk_vim_walk_letter(walk) == BK_VIM_NOWHERE) {
            step = is_forward ? bk_vim_walk_on_letter(walk) : bk_vim_walk_back_letter(walk);
        }
        if (is_forward) return SENTENCE_FOUND;
    } else if (is_forward && walk->at.column == 0 &&
               bk_vim_starts_paragraph(walk->window, walk->at.row, 0, false)) {
        if (walk->at.row == bk_vim_row_last(walk->window)) return SENTENCE_NONE;
        bk_vim_walk_to(walk, (bk_vim_place){.row = walk->at.row + 1U});
        return SENTENCE_FOUND;
    } else if (!is_forward) {
        (void)bk_vim_walk_back_letter(walk);
    }
    motions_sentence_back(walk, is_forward);
    return motions_sentence_scan(walk, is_forward, is_last);
}

bool bk_vim_find_sentence(
    const bk_vim_window *window, bk_vim_place *place, bool is_forward, uint32_t count) {
    BK_ASSERT(count > 0);
    bk_vim_walk walk = bk_vim_walk_open(window, *place, false);
    for (uint32_t left = count; left > 0; left -= 1) {
        const bk_vim_place before = walk.at;
        const motions_sentence found = motions_sentence_step(&walk, is_forward, left == 1);
        if (found == SENTENCE_NONE) return false;
        while (found == SENTENCE_FOUND && bk_vim_walk_is_blank(&walk)) {
            if (bk_vim_walk_on_letter(&walk) == BK_VIM_STEP_NONE) break;
        }
        if (!bk_vim_place_is(before, walk.at)) continue;
        // The sign that closes something, at the start of a line, ends the sentence where it is. As
        // Vim, it looks again from the next letter.
        const bk_vim_step step = is_forward ? bk_vim_walk_on_letter(&walk)
                                            : bk_vim_walk_back_letter(&walk);
        if (step != BK_VIM_STEP_NONE) {
            left += 1;
        } else if (left > 1) { // At an end of the text one time is right, and more are a mistake.
            return false;
        }
    }
    *place = walk.at;
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    return true;
}
