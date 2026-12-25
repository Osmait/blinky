#include "together/inbox.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

bk_inbox bk_inbox_create(bk_arena *arena, uint32_t bytes_max, uint32_t count_max) {
    BK_ASSERT(bytes_max > 0);
    BK_ASSERT(count_max > 0);
    bk_inbox inbox = {.bytes_max = bytes_max, .count_max = count_max};
    inbox.bytes = bk_arena_take(arena, bytes_max, 1);
    inbox.messages = bk_arena_take(
        arena, sizeof(bk_message) * (uint64_t)count_max, alignof(bk_message));
    return inbox;
}

bool bk_inbox_has_room(const bk_inbox *inbox, uint32_t size) {
    BK_ASSERT(inbox->bytes_used <= inbox->bytes_end);
    BK_ASSERT(inbox->bytes_end <= inbox->bytes_max);
    return inbox->count < inbox->count_max && size <= inbox->bytes_max - inbox->bytes_used;
}

static void inbox_close_holes(bk_inbox *inbox) {
    uint32_t end = 0;
    for (uint32_t index = 0; index < inbox->count; index += 1) {
        bk_message *message = &inbox->messages[index];
        BK_ASSERT(end <= message->start);
        if (end < message->start) {
            bk_memory_move(&inbox->bytes[end], &inbox->bytes[message->start], message->size);
        }
        message->start = end;
        end += message->size;
    }
    BK_ASSERT(end == inbox->bytes_used);
    inbox->bytes_end = end;
}

void bk_inbox_add(bk_inbox *inbox, const uint8_t *bytes, uint32_t size, uint32_t tag) {
    BK_ASSERT(bk_inbox_has_room(inbox, size));
    BK_ASSERT(size > 0);
    if (size > inbox->bytes_max - inbox->bytes_end) inbox_close_holes(inbox);
    bk_memory_copy(&inbox->bytes[inbox->bytes_end], bytes, size);
    inbox->messages[inbox->count] = (bk_message){
        .start = inbox->bytes_end, .size = size, .tag = tag};
    inbox->count += 1;
    inbox->bytes_end += size;
    inbox->bytes_used += size;
}

void bk_inbox_remove(bk_inbox *inbox, uint32_t index) {
    BK_ASSERT(index < inbox->count);
    const uint32_t size = inbox->messages[index].size;
    BK_ASSERT(size <= inbox->bytes_used);
    inbox->bytes_used -= size;
    inbox->count -= 1;
    bk_memory_move(&inbox->messages[index], &inbox->messages[index + 1U],
        sizeof(bk_message) * (uint64_t)(inbox->count - index));
    if (inbox->count == 0) inbox->bytes_end = 0;
}

void bk_inbox_copy(bk_inbox *to, const bk_inbox *from) {
    BK_ASSERT(to->count == 0);
    BK_ASSERT(from->count <= to->count_max);
    for (uint32_t index = 0; index < from->count; index += 1) {
        const bk_message *message = &from->messages[index];
        bk_inbox_add(to, &from->bytes[message->start], message->size, message->tag);
        to->messages[index].at = message->at;
    }
}
