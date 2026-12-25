// An author for the tests: a list of places and texts, which is right only while nobody else writes
// before them.
#pragma once

#include "blinky.h"
#include "text/author.h"
#include "text/document.h"

#include <stdint.h>

#define KEEPER_CHANGES_MAX 20000U
#define KEEPER_TEXTS_MAX (1U << 22U)

typedef struct keeper_change {
    uint32_t count; // Of its first byte.
    uint32_t start;
    uint32_t removed_bytes;
    uint32_t written_bytes;
    uint32_t removed; // Where the texts are.
    uint32_t written; // Known since it was undone.
} keeper_change;

typedef struct keeper {
    bk_document *document;
    keeper_change changes[KEEPER_CHANGES_MAX];
    uint32_t changes_count;
    uint32_t count;
    uint8_t texts[KEEPER_TEXTS_MAX];
    uint32_t texts_bytes;
    blk_result refuses;
    uint32_t asked; // How many times it had to say if a command fits.
    uint32_t more_edits;
    uint64_t more_written;
    uint64_t more_deleted;
    uint32_t starts;
} keeper;

/// Sets it as the author of a document.
void keeper_open(keeper *self, bk_document *document);
