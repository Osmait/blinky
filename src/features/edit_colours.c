#include "features/edit_colours.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/units.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "features/edit_lines.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_edit_colours bk_edit_colours_create(bk_arena *arena, uint32_t max, uint32_t lines_max) {
    BK_ASSERT(lines_max > 0);
    BK_ASSERT(max >= lines_max);
    return (bk_edit_colours){.colours = bk_arena_take(arena, (uint64_t)max * sizeof(bk_edit_colour),
                                 alignof(bk_edit_colour)),
        .starts = bk_arena_take(
            arena, ((uint64_t)lines_max + 1U) * sizeof(uint32_t), alignof(uint32_t)),
        .max = max,
        .lines_max = lines_max};
}

// One line, from the colour number `count` on. How many there are after it.
static uint32_t colours_line_add(bk_edit_colours *self, const bk_token *tokens,
    uint32_t tokens_count, bk_edit_span bytes, uint32_t count) {
    BK_ASSERT(tokens_count > 0);
    BK_ASSERT(count < self->max);
    uint32_t own = count;
    for (uint32_t index = 0; index < tokens_count; index += 1) {
        const bool is_last = index + 1U == tokens_count;
        const uint32_t next = is_last ? bytes.end : bytes.start + tokens[index + 1U].start;
        const uint32_t end = next < bytes.end ? next : bytes.end;
        const uint32_t type = tokens[index].type;
        if (own > count && self->colours[own - 1U].type == type) {
            self->colours[own - 1U].end = end;
            continue;
        }
        if (own == self->max) {
            self->colours[own - 1U].end = bytes.end;
            return own;
        }
        self->colours[own] = (bk_edit_colour){.end = end, .type = type};
        own += 1U;
    }
    return own;
}

bool bk_edit_colours_before(const bk_edit_before *before, uint32_t *state) {
    const uint32_t lines = bk_reader_end(before->reader).of[BK_SUM_BREAKS] + 1U;
    BK_ASSERT(before->line <= lines);
    BK_ASSERT(before->room != NULL);
    if (before->line < lines) {
        return bk_colours_state(before->colours, before->line, state) != BK_COLOURS_UNKNOWN;
    }
    // The state after the last line is only known by colouring it.
    const uint32_t last = lines - 1U;
    if (bk_colours_state(before->colours, last, state) == BK_COLOURS_UNKNOWN) return false;
    const bk_line_bytes bytes = bk_reader_line(before->reader, (bk_line){last});
    const uint32_t size = bytes.end - bytes.start;
    if (size > before->room_bytes) return false;
    const uint64_t copied = bk_reader_copy(
        before->reader, (bk_byte){bytes.start}, before->room, size);
    BK_ASSERT(copied == size);
    const bk_token *tokens = NULL;
    const bk_name text = {.text = before->room, .size = size};
    (void)bk_colours_loose(before->colours, state, text, &tokens);
    return true;
}

bool bk_edit_colours_set(
    bk_edit_colours *self, bk_colours *colours, const bk_edit_lines *lines, uint32_t state) {
    BK_ASSERT(lines->new_count <= self->lines_max);
    self->lines = 0;
    uint32_t count = 0;
    for (uint32_t index = 0; index < lines->new_count; index += 1) {
        const bk_name text = bk_edit_lines_get(lines, index);
        const bk_token *tokens = NULL;
        const uint32_t tokens_count = bk_colours_loose(colours, &state, text, &tokens);
        const bk_edit_span bytes = {lines->starts[index], lines->starts[index] + text.size};
        self->starts[index] = count;
        // Each line has one at least, so the ones that are left need as many.
        if (count == self->max) return false;
        count = colours_line_add(self, tokens, tokens_count, bytes, count);
    }
    self->starts[lines->new_count] = count;
    self->lines = lines->new_count;
    BK_ASSERT(count <= self->max);
    return true;
}

bk_edit_span bk_edit_colours_get(
    const bk_edit_colours *self, const bk_edit_lines *lines, uint32_t start, uint32_t end) {
    uint32_t low = 0;
    uint32_t high = self->lines;
    BK_ASSERT(start < end);
    BK_ASSERT(self->lines == 0 || self->lines == lines->new_count);
    if (self->lines == 0) return (bk_edit_span){0, 0};
    // The last line that starts there or before.
    while (high - low > 1U) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (lines->starts[middle] <= start) {
            low = middle;
        } else {
            high = middle;
        }
    }
    uint32_t first = self->starts[low];
    while (first < self->starts[high] && self->colours[first].end <= start) first += 1U;
    uint32_t last = first;
    while (last < self->starts[high] && self->colours[last].end < end) last += 1U;
    const uint32_t after = last < self->starts[high] ? last + 1U : last;
    return (bk_edit_span){first, after};
}
