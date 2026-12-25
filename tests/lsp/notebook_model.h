// A server that keeps its own list of cells, with their texts, from what the client tells it, and
// an app with a notebook that does anything with it. Both lists are always the same.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "lsp/server.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CELLS_MAX 24U
#define TEXT_MAX 4096U
#define NAME_MAX 2080U // The longest address, and more.

// What the server has.
typedef struct their_cell {
    char name[NAME_MAX];
    uint8_t text[TEXT_MAX];
    uint32_t bytes;
    uint32_t kind;
    int64_t version;
    bool is_open;
} their_cell;

typedef struct their_book {
    their_cell texts[CELLS_MAX * 2U]; // In any order.
    uint32_t places[CELLS_MAX];       // Of each cell, which text.
    uint32_t count;
    int64_t version;
    bool is_open;
    uint32_t messages; // How many it got.
    uint32_t alone;    // Of `textDocument`.
    uint32_t small;    // Changes with their place.
} their_book;

typedef struct our_cell {
    blk_document *document;
    char name[NAME_MAX];
    const char *language;
    uint32_t kind;
    uint32_t number;
} our_cell;

/// Where the numbers of a step come from: some bytes, or a seed once there are none.
typedef struct notebook_source {
    const uint8_t *data;
    size_t left;
    uint64_t state; // Zero ends with the bytes: the numbers are zero then.
} notebook_source;

extern server world;
extern their_book theirs;
extern our_cell ours[CELLS_MAX];
extern uint32_t ours_count;
extern uint32_t late_count; // Steps that had no room.

uint32_t notebook_below(notebook_source *self, uint32_t limit);

/// Reads everything that the client said. Of the notebook, the last method.
const char *their_read(void);

/// The list of the server has the cells of ours with a language, or all of them, in their order.
void check_same(const char *language);

/// With no notebooks, each cell is a document.
void check_alone(void);

our_cell cell_new(const char *language, const char *text);
blk_document *document_new(const char *text);
void edit(blk_document *document, uint64_t start, uint64_t end, const char *text);

/// With NULL, a server that did not start.
void begin(const char *capabilities);
void end(uint32_t book);

uint32_t book_open(void);
void book_change(uint32_t book, uint32_t first, uint32_t removed, our_cell *fresh, uint32_t count);

/// Takes a cell out and puts it in again, with the same address and document, in two calls.
void book_move(uint32_t book, uint32_t from, uint32_t to);

/// One thing that a person does with a notebook.
void any_step(uint32_t book, notebook_source *source);
