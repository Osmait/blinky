// The text objects: `iw`, `a(`, `it` and the others, as `textobject.c` of Vim. In Visual mode they
// make the area larger.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// What an object is found from, and what it finds. The cursor and the other end of the area move
/// while it looks, as in Vim.
typedef struct bk_vim_object {
    const bk_vim_window *window;
    bk_vim_place cursor;
    bk_vim_place other; // The other end of the area, in Visual mode.
    bk_vim_place start; // For an operator. The cursor is the end.
    uint32_t count;
    bool is_around;
    bool is_visual;
    bool is_inclusive;
    bool is_lines;
    bk_vim_mode mode; // In Visual mode, the one that is left.
} bk_vim_object;

/// The object of a letter for an operator, or false. The cursor of the window may move then too.
bool bk_vim_object_find(
    bk_vim_window *window, uint32_t letter, bool is_around, uint32_t count, bk_vim_region *region);

/// The same in Visual mode, where it changes the area.
bool bk_vim_object_extend(bk_vim_window *window, uint32_t letter, bool is_around, uint32_t count);

// One for each kind.

bool bk_vim_object_word(bk_vim_object *object, bool is_big);
bool bk_vim_object_bracket(bk_vim_object *object, uint32_t opens, uint32_t closes);
bool bk_vim_object_quote(bk_vim_object *object, uint8_t quote);
bool bk_vim_object_paragraph(bk_vim_object *object);
bool bk_vim_object_sentence(bk_vim_object *object);
bool bk_vim_object_tag(bk_vim_object *object);
