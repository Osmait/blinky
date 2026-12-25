// What several changes did to a text, when each one has the places of its own moment: the pieces
// that are different, in order and apart, with their places in the text of before and in the one of
// now.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_piece {
    uint32_t start_old;
    uint32_t end_old;
    uint32_t start_new;
    uint32_t end_new;
} bk_piece;

typedef struct bk_pieces {
    bk_piece *list; // Of whoever creates it.
    uint32_t list_max;
    uint32_t count;
} bk_pieces;

/// One change more: the bytes from `start` to `end_old` are now the ones up to `end_new`. Pieces
/// that touch become one. False if it does not fit, and then they are of no use.
bool bk_pieces_add(bk_pieces *self, uint32_t start, uint32_t end_old, uint32_t end_new);
