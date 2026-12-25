#include "large/parts.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/pages.h"
#include "large/places.h"
#include "large/source.h"
#include "large/structs.h"
#include "large/window.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_BYTES_MAX 4U
#define UNDO_STEPS 64U // Nobody undoes it, but the document wants some.

// Creation ----------------------------------------------------------------------------------------

// Each page that is there has a byte of text at least, so there are never more than this.
static uint32_t parts_max(void) {
    return LETTER_BYTES_MAX + 1U + BK_LARGE_MATCH_MAX + LETTER_BYTES_MAX;
}

static blk_large_find *parts_layout(bk_arena *arena) {
    blk_large_find *self = bk_arena_take(arena, sizeof(blk_large_find), alignof(blk_large_find));
    bk_large_shown *pages = bk_arena_take(
        arena, (uint64_t)parts_max() * sizeof(bk_large_shown), alignof(bk_large_shown));
    blk_edit *matches = bk_arena_take(
        arena, (uint64_t)BK_LARGE_MATCHES_MAX * sizeof(blk_edit), alignof(blk_edit));
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    *self = (blk_large_find){.pages = pages, .count_max = parts_max(), .matches = matches};
    return self;
}

// A page at each side and the one between them, and as much that went out and is still held.
static uint64_t parts_document_bytes(const blk_large *large) {
    return (6U * (uint64_t)bk_large_text_max(large->limits.page_bytes)) + (1U << 20U);
}

blk_result bk_large_parts_open(blk_large *large, blk_large_find **find) {
    BK_ASSERT(find != NULL);
    bk_arena arena = bk_arena_measure();
    (void)parts_layout(&arena);
    const bk_result taken = bk_app_memory_take(&large->allocator, &arena);
    if (taken != BK_OK) return taken == BK_INVALID ? BLK_INVALID : BLK_OUT_OF_MEMORY;
    blk_large_find *self = parts_layout(&arena);
    bk_arena_seal(&arena);
    self->large = large;
    self->allocator = large->allocator;
    self->size_bytes = arena.size_bytes;
    const blk_document_options options = {
        .size = sizeof(options),
        .flags = BLK_DOCUMENT_REFUSES_UNDO,
        .allocator = large->allocator,
        .text_bytes_max = parts_document_bytes(large),
        .undo_steps_max = UNDO_STEPS,
    };
    const blk_result result = blk_document_create(&options, &self->document);
    if (result != BLK_OK) {
        bk_app_memory_release(&large->allocator, self, arena.size_bytes);
        return result;
    }
    large->finds += 1U;
    *find = self;
    return BLK_OK;
}

blk_result bk_large_parts_close(blk_large_find *find) {
    const blk_result result = blk_document_destroy(find->document);
    if (result != BLK_OK) return result;
    BK_ASSERT(find->large->finds > 0);
    find->large->finds -= 1U;
    const blk_allocator allocator = find->allocator;
    bk_app_memory_release(&allocator, find, find->size_bytes);
    return BLK_OK;
}

// Where they are ----------------------------------------------------------------------------------

static uint32_t parts_start(const blk_large_find *find, uint32_t slot) {
    BK_ASSERT(slot <= find->count);
    uint32_t start = 0;
    for (uint32_t at = 0; at < slot; at += 1) start += find->pages[at].text_bytes;
    return start;
}

uint32_t bk_large_parts_bytes(const blk_large_find *find) {
    return parts_start(find, find->count);
}

uint32_t bk_large_parts_find(const blk_large_find *find, uint32_t index) {
    BK_ASSERT(find->count <= find->count_max);
    uint32_t slot = 0;
    while (slot < find->count && find->pages[slot].index != index) slot += 1;
    return slot;
}

bk_large_placed bk_large_parts_at(const blk_large_find *find, uint32_t slot) {
    BK_ASSERT(slot < find->count);
    return (bk_large_placed){
        .text = blk_document_text(find->document),
        .index = find->pages[slot].index,
        .start = parts_start(find, slot),
        .text_bytes = find->pages[slot].text_bytes,
    };
}

// Moving ------------------------------------------------------------------------------------------

static blk_result parts_edit(blk_large_find *find, uint32_t start, uint32_t end, blk_piece text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = text.text, .text_bytes = text.text_bytes};
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
    BK_ASSERT(start <= end);
    return blk_document_edit(find->document, &command, NULL);
}

// Only the pages from one slot to another stay.
static blk_result parts_keep(blk_large_find *find, uint32_t from, uint32_t to) {
    const blk_piece nothing = {.text = NULL};
    BK_ASSERT(from <= to);
    BK_ASSERT(to <= find->count);
    const uint32_t end = parts_start(find, to);
    if (to < find->count) {
        const blk_result result = parts_edit(find, end, parts_start(find, find->count), nothing);
        if (result != BLK_OK) return result;
        find->count = to;
    }
    if (from == 0) return BLK_OK;
    const blk_result result = parts_edit(find, 0, parts_start(find, from), nothing);
    if (result != BLK_OK) return result;
    find->count -= from;
    bk_memory_move(find->pages, &find->pages[from], (uint64_t)find->count * sizeof(find->pages[0]));
    return BLK_OK;
}

// Only what a page needs around it stays. Its text goes from one place to another, and both are the
// same for one that will enter there.
static blk_result parts_trim(
    blk_large_find *find, uint32_t start, uint32_t end, uint32_t after_bytes) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= bk_large_parts_bytes(find));
    uint32_t from = 0;
    uint32_t place = 0;
    while (from < find->count && place + find->pages[from].text_bytes + LETTER_BYTES_MAX <= start) {
        place += find->pages[from].text_bytes;
        from += 1;
    }
    uint32_t to = from;
    while (to < find->count && (place < end || place - end < after_bytes)) {
        place += find->pages[to].text_bytes;
        to += 1;
    }
    return parts_keep(find, from, to);
}

// One without text does not enter.
static blk_result parts_enter(blk_large_find *find, uint32_t index, bool is_end) {
    blk_large *large = find->large;
    const bool has_text = bk_large_page_is(
                              bk_large_pages_at(&large->pages, index), BK_LARGE_EDITED) ||
                          bk_large_window_find(large, index) < large->shown_count;
    blk_piece text = {.text = NULL};
    if (has_text) {
        text = bk_large_window_text(large, index);
    } else {
        const blk_result read = bk_large_page_text(large, index, &text);
        if (read != BLK_OK) return read;
    }
    if (text.text_bytes == 0) return BLK_OK;
    BK_ASSERT(find->count < find->count_max);
    const uint32_t at = is_end ? bk_large_parts_bytes(find) : 0;
    const blk_result result = parts_edit(find, at, at, text);
    if (result != BLK_OK) return result;
    const uint32_t slot = is_end ? find->count : 0;
    bk_memory_move(&find->pages[slot + 1U], &find->pages[slot],
        (uint64_t)(find->count - slot) * sizeof(find->pages[0]));
    find->pages[slot] = (bk_large_shown){.index = index, .text_bytes = (uint32_t)text.text_bytes};
    find->count += 1U;
    return BLK_OK;
}

// The page itself, next to the ones that are there if it goes there.
static blk_result parts_enter_page(blk_large_find *find, uint32_t index, uint32_t after_bytes) {
    const bk_large_pages *pages = &find->large->pages;
    if (bk_large_parts_find(find, index) < find->count) return BLK_OK;
    bool is_end = true;
    blk_result result = BLK_OK;
    if (find->count == 0) return parts_enter(find, index, true);
    const uint32_t end = bk_large_parts_bytes(find);
    if (bk_large_pages_live_from(pages, find->pages[find->count - 1U].index + 1U) == index) {
        result = parts_trim(find, end, end, after_bytes);
    } else if (bk_large_pages_live_before(pages, find->pages[0].index) == index) {
        is_end = false;
        result = parts_trim(find, 0, 0, after_bytes);
    } else {
        result = parts_keep(find, 0, 0);
    }
    return result == BLK_OK ? parts_enter(find, index, is_end) : result;
}

// What is still missing at both sides of a page.
static blk_result parts_widen(blk_large_find *find, uint32_t index, uint32_t after_bytes) {
    const bk_large_pages *pages = &find->large->pages;
    // Each one that is read has some text, or is not asked for again.
    while (true) {
        const uint32_t slot = bk_large_parts_find(find, index);
        BK_ASSERT(slot < find->count);
        const uint32_t start = parts_start(find, slot);
        const uint32_t end = start + find->pages[slot].text_bytes;
        const uint32_t last = find->pages[find->count - 1U].index;
        const uint32_t next = bk_large_pages_live_from(pages, last + 1U);
        const uint32_t before = bk_large_pages_live_before(pages, find->pages[0].index);
        const bool needs_next = next < pages->count &&
                                bk_large_parts_bytes(find) - end < after_bytes;
        const bool needs_before = before < pages->count && start < LETTER_BYTES_MAX;
        if (!needs_next && !needs_before) return BLK_OK;
        const blk_result result = parts_enter(find, needs_next ? next : before, needs_next);
        if (result != BLK_OK) return result;
    }
}

blk_result bk_large_parts_show(blk_large_find *find, uint32_t index, uint32_t after_bytes) {
    BK_ASSERT(after_bytes <= BK_LARGE_MATCH_MAX + LETTER_BYTES_MAX);
    const blk_large *large = find->large;
    if (find->edits != large->edits || find->file_age != large->file_age) {
        const blk_result result = parts_keep(find, 0, 0);
        if (result != BLK_OK) return result;
        find->edits = large->edits;
        find->file_age = large->file_age;
    }
    blk_result result = parts_enter_page(find, index, after_bytes);
    if (result != BLK_OK) return result;
    const uint32_t slot = bk_large_parts_find(find, index);
    if (slot == find->count) return BLK_OK;
    const uint32_t start = parts_start(find, slot);
    result = parts_trim(find, start, start + find->pages[slot].text_bytes, after_bytes);
    return result == BLK_OK ? parts_widen(find, index, after_bytes) : result;
}
