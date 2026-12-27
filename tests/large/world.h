// An app with a file of some bytes, whose large file has pages and a window of some bytes too.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define WORLD_FILE_MAX 49152U
#define WORLD_TEXT_MAX 49152U // Three times as much.

typedef struct world {
    app_memory memory;
    blk_large *large;
    uint8_t file[WORLD_FILE_MAX];
    uint32_t file_bytes;
    uint32_t reads;
    uint32_t blocks;    // Of edited text. Zero is 512.
    uint32_t records;   // Of undo. Zero is 256.
    uint32_t undo_text; // Bytes. Zero is 2,048.
    uint32_t pages;     // At most. Zero is 4,096.
    uint32_t shown;     // Pages in the window, at most. Zero is the usual ones, which are the most.
    uint32_t more;      // Bytes of the document, besides the ones of the window. Zero is 1 MiB.
    uint32_t waits;     // The next so many reads answer that there is nothing yet.
    uint32_t waits_every; // And one of each so many too. Zero is none.
} world;

/// `page_bytes` may be anything from 16 on.
void world_open(world *self, uint32_t page_bytes, uint32_t window_bytes);
void world_close(world *self);

/// The text of some bytes, by the way of the core and not by the one of the module.
uint32_t world_text(const uint8_t *bytes, uint32_t count, uint8_t *text);

/// The text that the document has now.
uint32_t world_document(const world *self, uint8_t *text);

blk_large_info world_info(const world *self);
