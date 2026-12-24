// A document, an editor and the engine, as an app has them.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define WORLD_DOCUMENT_BYTES (1U << 17U)

typedef struct vim_world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_view *view; // NULL if it has no size.
    blk_vim *vim;
    uint32_t window;
    uint64_t time;
} vim_world;

/// `columns` and `rows` are of the window, or zero for one without a view.
typedef struct vim_world_size {
    uint32_t columns;
    uint32_t rows;
} vim_world_size;

void vim_world_open(vim_world *self, blk_piece text, uint64_t cursor, vim_world_size size);
void vim_world_close(vim_world *self);

/// Types keys as Vim writes them, and says what the engine answered.
blk_result vim_world_keys(vim_world *self, const char *keys);

/// A line of `:`.
blk_result vim_world_command(vim_world *self, const char *line);

blk_vim_state vim_world_state(vim_world *self);

/// The text goes in `bytes`, with a zero at the end. Ends the test if it does not fit.
uint32_t vim_world_text(vim_world *self, char *bytes, uint32_t bytes_max);

blk_piece vim_piece(const char *text);

/// Ends the test if the text is another one, or the cursor is not at a byte.
void vim_world_check(vim_world *self, const char *text, uint64_t cursor);
