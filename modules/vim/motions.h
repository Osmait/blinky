// The motions that look at the text around: letters of a line, paragraphs, sentences, brackets.
// Each one answers where it goes, or false if it could not, and changes nothing.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// `f`, `t`, `F` and `T`. `is_again` is for `;`, which does not stay before the same letter.
typedef struct bk_vim_find {
    const bk_vim_letter *letter;
    uint32_t count;
    bool is_forward;
    bool is_till;
    bool is_again;
} bk_vim_find;

bool bk_vim_find_letter(const bk_vim_window *window, bk_vim_place *place, const bk_vim_find *find);

/// Whether a line starts a paragraph, or a section with `section` as `{` or `}`.
bool bk_vim_starts_paragraph(
    const bk_vim_window *window, uint32_t row, uint8_t section, bool with_ends);

/// `{` and `}`, and with a section `[[` and the others. `is_inclusive` is for the last letter.
typedef struct bk_vim_paragraph {
    uint32_t count;
    uint8_t section;
    bool is_forward;
    bool with_ends;
    bool is_inclusive;
} bk_vim_paragraph;

bool bk_vim_find_paragraph(
    const bk_vim_window *window, bk_vim_place *place, bk_vim_paragraph *paragraph);

/// `(` and `)`.
bool bk_vim_find_sentence(
    const bk_vim_window *window, bk_vim_place *place, bool is_forward, uint32_t count);

/// The bracket that closes, from a place that is not looked at. Others inside are skipped.
bool bk_vim_find_bracket(const bk_vim_window *window, bk_vim_place *place, uint32_t opens,
    uint32_t closes, bool is_forward);

/// The same, but a quote is a letter as any other: for a place that may be in a string whose
/// brackets are not the ones that are looked for.
bool bk_vim_find_bracket_plain(const bk_vim_window *window, bk_vim_place *place, uint32_t opens,
    uint32_t closes, bool is_forward);

/// The one that opened a pair, before a place, if it is not thousands of lines away.
bool bk_vim_find_bracket_near(
    const bk_vim_window *window, bk_vim_place *place, uint32_t opens, uint32_t closes);

/// `%`. `is_condition` is that it went from an `#if`, an `#else` or an `#endif` to another one.
bool bk_vim_find_match(const bk_vim_window *window, bk_vim_place *place, bool *is_condition);

/// What goes to a place `count` times. If it only gets to some of them, it stays in the last one.
typedef enum bk_vim_jump {
    BK_VIM_JUMP_ROUND,      // `[(` and `])`
    BK_VIM_JUMP_CURLY,      // `[{` and `]}`
    BK_VIM_JUMP_METHOD,     // `[m` and `]m`
    BK_VIM_JUMP_METHOD_END, // `[M` and `]M`
    BK_VIM_JUMP_COMMENT,    // `[*` and `]*`
    BK_VIM_JUMP_CONDITION,  // `[#` and `]#`
} bk_vim_jump;

bool bk_vim_find_jump(const bk_vim_window *window, bk_vim_place *place, bk_vim_jump jump,
    bool is_forward, uint32_t count);
