// What a module does with a wrong text and with a struct of another version, in every place of its
// header where an app gives one. The tables are of the test of each module, and what the header has
// and a table does not makes it fail.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include <stdint.h>

typedef enum header_kind {
    HEADER_LETTERS, // It is refused without its letters, and if they are not UTF-8.
    HEADER_ANSWER,  // The library writes it.
} header_kind;

typedef struct header_piece {
    const char *owner; // The struct or the function.
    const char *name;  // The field or the parameter.
    const char *good;  // What is taken in its place.
    blk_result (*give)(blk_piece piece);
    header_kind kind;
} header_piece;

typedef struct header_struct {
    const char *owner;
    const char *name;
    const char *type;
    uint32_t now_bytes;
    blk_result (*give)(void *made);
} header_struct;

/// The world of the module, new for each row.
typedef struct header_world {
    const char *header; // As `blinky_vim.h`.
    void (*open)(void);
    void (*close)(void);
} header_world;

void header_pieces_check(const header_world *world, const header_piece *rows, uint32_t count);
void header_structs_check(const header_world *world, const header_struct *rows, uint32_t count);

/// A call that says nothing but whether it found something: a wrong text is not found.
blk_result header_found(uint32_t found);
