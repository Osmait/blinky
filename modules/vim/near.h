// A line that is read by pieces, where it is needed, and never as a whole. It takes no room of the
// key, so it works in a line of any size.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_VIM_NEAR_BYTES 256U

/// It is valid until the next edit. The places are bytes from the start of the line.
typedef struct bk_vim_near {
    const bk_vim_window *window;
    uint32_t start; // Of the line, in the text.
    uint32_t size;
    uint32_t first; // The bytes of the line that are here.
    uint32_t count;
    uint32_t edge; // Where `bk_vim_near_before` was the last time: a letter starts there for sure.
    uint8_t bytes[BK_VIM_NEAR_BYTES];
} bk_vim_near;

bk_vim_near bk_vim_near_open(const bk_vim_window *window, uint32_t row);

/// As `bk_vim_step_after` and the others of `lines.h`, which have the whole line.
uint32_t bk_vim_near_after(bk_vim_near *near, uint32_t at);
uint32_t bk_vim_near_before(bk_vim_near *near, uint32_t at);
uint32_t bk_vim_near_letter(bk_vim_near *near, uint32_t at);
/// Whether the letter of a place is one, or starts as it: `👍` is also the start of `👍🏽`.
bool bk_vim_near_has(bk_vim_near *near, uint32_t at, const bk_vim_letter *letter);
bool bk_vim_near_is_blank(bk_vim_near *near, uint32_t at);
/// The same, for where a line may be broken: not at a blank with a mark over it, as U+0301.
bool bk_vim_near_is_gap(bk_vim_near *near, uint32_t at);
uint32_t bk_vim_near_blanks(bk_vim_near *near);
uint8_t bk_vim_near_byte(bk_vim_near *near, uint32_t at);

/// Where the letter that has a byte starts, and what a person sees as one letter.
uint32_t bk_vim_near_start(bk_vim_near *near, uint32_t at);
uint32_t bk_vim_near_grapheme(bk_vim_near *near, uint32_t at);

/// How many columns the letter of a place takes, if it starts at `column`.
uint32_t bk_vim_near_width(bk_vim_near *near, uint32_t at, uint32_t column, uint32_t tab_size);

/// How many letters in a row, from a place on, take one byte and one column each. At most `most`,
/// and it may be fewer than there are.
uint32_t bk_vim_near_plain(bk_vim_near *near, uint32_t at, uint32_t most);

/// Forward or back, over letters of ASCII that are none of three signs, and never past the first or
/// the last letter of the line. It may stop before: it answers the same place if it is on a sign.
uint32_t bk_vim_near_pass(bk_vim_near *near, uint32_t at, const uint8_t signs[3], bool is_forward);
uint32_t bk_vim_near_columns(bk_vim_near *near, uint32_t at, uint32_t tab_size);
uint32_t bk_vim_near_at_column(
    bk_vim_near *near, uint32_t column, uint32_t tab_size, bool past_end);
