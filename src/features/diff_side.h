// What all the parts of the difference of two texts share: a side, which is a list of lines or of
// letters, the changes between two sides, and how much work is left.
//
// The same steps run twice: first with lines, and then with the letters of the lines that changed.
// A letter here is a unit of UTF-16, because Monaco counts them and its limits depend on it.
// `diff_words.h` takes care that no change ends in the middle of what a person sees as one letter.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_DIFF_ORIGINAL 0U
#define BK_DIFF_MODIFIED 1U
#define BK_DIFF_SIDES 2U

/// Places of a side: lines, or letters of a slice.
typedef struct bk_diff_range {
    uint32_t start;
    uint32_t end;
} bk_diff_range;

/// A change: the range of each side. What is between two of them is the same in both.
typedef struct bk_diff_pair {
    bk_diff_range of[BK_DIFF_SIDES];
} bk_diff_pair;

/// In order. The memory belongs to whoever made it.
typedef struct bk_diff_list {
    bk_diff_pair *items;
    uint32_t count;
    uint32_t max;
} bk_diff_list;

/// What is known of a line without reading it again. Two texts are the same one if they have the
/// same number, in any of the two files.
typedef struct bk_diff_line {
    uint32_t text;        // Without the blanks at its ends.
    uint32_t whole;       // With them.
    uint32_t start_bytes; // Where it is in the file.
    uint32_t units;
    uint32_t text_start_bytes; // After the first blanks, from the start of the line.
    uint32_t text_units;
    uint32_t indentation; // Spaces and tabs at the start.
    uint32_t marks;       // Letters that are not blanks, up to `BK_DIFF_LINE_MARKS_MAX`.
} bk_diff_line;

#define BK_DIFF_LINE_MARKS_MAX 5U // Nobody asks for more than whether there are more than four.

/// Either lines or letters: the other one is NULL.
typedef struct bk_diff_side {
    const bk_diff_line *lines;
    const uint16_t *letters;
    uint32_t count;
} bk_diff_side;

/// Monaco stops by the clock. There is none here, so what is counted is the work.
typedef struct bk_diff_steps {
    uint64_t left;
    uint64_t waiting; // Work that was done and that the next `bk_diff_steps_take` counts.
    bool is_over;     // From then on, for ever.
} bk_diff_steps;

/// Takes some steps and the ones that wait. False if there were not so many.
bool bk_diff_steps_take(bk_diff_steps *steps, uint64_t count);

/// Takes work out of the part that a call may do. False when there is none left.
bool bk_diff_work_take(uint32_t *work, uint32_t count);

/// Whether a part of a whole is less than the part of another whole. A whole is of all the letters
/// of two texts at most.
bool bk_diff_part_is_less(uint64_t part, uint64_t whole, uint64_t other, uint64_t other_whole);

uint32_t bk_diff_range_count(bk_diff_range range);
bool bk_diff_range_is_empty(bk_diff_range range);
/// The smallest one with both.
bk_diff_range bk_diff_range_join(bk_diff_range first, bk_diff_range second);
/// Moves it, to the left if `distance` is negative.
bk_diff_range bk_diff_range_move(bk_diff_range range, int32_t distance);

bk_diff_pair bk_diff_pair_join(const bk_diff_pair *first, const bk_diff_pair *second);
bk_diff_pair bk_diff_pair_move(const bk_diff_pair *pair, int32_t distance);
/// Everything in both sides: what is said when there is no time to look for more.
bk_diff_pair bk_diff_pair_whole(const bk_diff_side *sides);

/// False, and nothing changes, if it is full.
bool bk_diff_list_add(bk_diff_list *list, const bk_diff_pair *pair);
void bk_diff_list_reverse(bk_diff_list *list);

/// Whether an item of one side is the same as one of the other. Lines do not look at the blanks at
/// their ends.
bool bk_diff_is_same(
    const bk_diff_side *first, uint32_t at_first, const bk_diff_side *second, uint32_t at_second);

/// Whether two items of one side are equal, with all their blanks.
bool bk_diff_side_is_equal(const bk_diff_side *side, uint32_t first, uint32_t second);

/// How good a place is to cut there. The higher, the better.
int64_t bk_diff_side_score(const bk_diff_side *side, uint32_t place);

/// What `trim` of JavaScript takes for a blank.
bool bk_diff_letter_is_blank(uint32_t letter);
bool bk_diff_letter_is_of_word(uint32_t letter);
bool bk_diff_letter_is_capital(uint32_t letter);
