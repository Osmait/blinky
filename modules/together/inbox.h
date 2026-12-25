// The messages that wait, for a turn or for others that come before them. They are in the order
// that they came, in one block of bytes. What leaves makes a hole, and the holes close when there
// is no room at the end.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_message {
    uint32_t start;
    uint32_t size;
    uint32_t at; // The first byte that is not done.
    uint32_t tag;
} bk_message;

typedef struct bk_inbox {
    uint8_t *bytes;
    bk_message *messages;
    uint32_t bytes_max;
    uint32_t bytes_used; // Of the ones that are here.
    uint32_t bytes_end;  // After the last one.
    uint32_t count;
    uint32_t count_max;
} bk_inbox;

bk_inbox bk_inbox_create(bk_arena *arena, uint32_t bytes_max, uint32_t count_max);
void bk_inbox_copy(bk_inbox *to, const bk_inbox *from);

/// Whether one more fits.
bool bk_inbox_has_room(const bk_inbox *inbox, uint32_t size);
void bk_inbox_add(bk_inbox *inbox, const uint8_t *bytes, uint32_t size, uint32_t tag);
void bk_inbox_remove(bk_inbox *inbox, uint32_t index);
