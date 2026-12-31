#define BLK_UNSTABLE
#include "vim/changes.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// How near two changes of a line are the same one, without `'textwidth'`.
#define NEAR_COLUMNS 79U
/// A message has room for some places only: the ones around the one of the window.
#define SHOWN_BEFORE 6U
#define SHOWN_BYTES 60U

static void changes_drop(bk_vim_window *window, uint32_t index) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(index < buffer->changes_count);
    BK_ASSERT(buffer->changes_count <= BK_VIM_CHANGES_MAX);
    bk_vim_mark_clear(window, &buffer->changes[index]);
    const uint32_t after = buffer->changes_count - index - 1U;
    bk_memory_move(&buffer->changes[index], &buffer->changes[index + 1U],
        (uint64_t)after * sizeof(bk_vim_mark));
    buffer->changes_count -= 1;
    for (uint32_t at = 0; at < vim->windows_max; at += 1) {
        bk_vim_window *other = &vim->windows[at];
        if (other->buffer == buffer && other->change_at > index) other->change_at -= 1;
    }
}

/// Whether a place is in the line of the last change, and not far from it.
static bool changes_is_near(const bk_vim_window *window, uint32_t place) {
    const bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer->changes_count > 0);
    BK_ASSERT(place <= bk_vim_size(window));
    const uint32_t before = bk_vim_mark_place(window, &buffer->changes[buffer->changes_count - 1U]);
    const uint32_t width = buffer->options.text_width;
    const uint32_t far = before < place ? place - before : before - place;
    if (far > (width > 0 ? width : NEAR_COLUMNS)) return false;
    return bk_vim_place_of(window, before).row == bk_vim_place_of(window, place).row;
}

void bk_vim_changes_add(bk_vim_window *window, uint32_t place, uint32_t tag) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer->changes_count <= BK_VIM_CHANGES_MAX);
    if (place == BK_VIM_NOWHERE) return;
    // A command that waits for room is thrown away and done again, and then it says it (#806).
    if (vim->room.is_open && vim->room.is_lacking) return;
    if (tag != 0 && tag != buffer->changes_tag) {
        buffer->changes_tag = tag;
        buffer->change_is_new = true;
    }
    const uint32_t size = bk_vim_size(window);
    const uint32_t there = place < size ? place : size;
    const bool adds = buffer->changes_count == 0 ||
                      (buffer->change_is_new && !changes_is_near(window, there));
    if (adds) {
        bk_vim_mark added = {.is_set = false};
        buffer->change_is_new = false;
        bk_vim_mark_set(window, &added, there);
        if (!added.is_set) return; // The document has no room for one more.
        if (buffer->changes_count == BK_VIM_CHANGES_MAX) changes_drop(window, 0);
        BK_ASSERT(buffer->changes_count < BK_VIM_CHANGES_MAX);
        // The windows that are after the last one stay there.
        for (uint32_t index = 0; index < vim->windows_max; index += 1) {
            bk_vim_window *other = &vim->windows[index];
            const bool is_last = other->change_at == buffer->changes_count;
            if (other->buffer == buffer && is_last) other->change_at += 1;
        }
        buffer->changes[buffer->changes_count] = added;
        buffer->changes_count += 1;
    } else {
        bk_vim_mark *last = &buffer->changes[buffer->changes_count - 1U];
        bk_vim_mark_set(window, last, there);
        if (!last->is_set) changes_drop(window, buffer->changes_count - 1U);
    }
    window->change_at = buffer->changes_count;
}

bool bk_vim_changes_go(bk_vim_window *window, uint32_t count, bool is_back, uint32_t *place) {
    const bk_vim_buffer *buffer = window->buffer;
    const uint32_t all = buffer->changes_count;
    BK_ASSERT(count > 0);
    BK_ASSERT(window->change_at <= all);
    if (all == 0) {
        bk_vim_fail(window, BK_VIM_TEXT("E664: Changelist is empty"), (bk_vim_text){0});
        return false;
    }
    if (is_back && window->change_at == 0) {
        bk_vim_fail(window, BK_VIM_TEXT("E662: At start of changelist"), (bk_vim_text){0});
        return false;
    }
    if (!is_back && window->change_at + 1U == all) {
        bk_vim_fail(window, BK_VIM_TEXT("E663: At end of changelist"), (bk_vim_text){0});
        return false;
    }
    if (is_back) {
        window->change_at -= count < window->change_at ? count : window->change_at;
    } else if (window->change_at < all && count < all - window->change_at) {
        window->change_at += count;
    } else { // Also after the last one, where a change leaves the window.
        window->change_at = all - 1U;
    }
    *place = bk_vim_mark_place(window, &buffer->changes[window->change_at]);
    return true;
}

/// The start of a line, cut at a letter.
static bk_vim_text changes_head(const bk_vim_window *window, uint32_t row) {
    const bk_vim_text line = bk_vim_text_trim_start(bk_vim_line_head(window, row));
    uint32_t size = line.size;
    BK_ASSERT(row <= bk_vim_row_last(window));
    if (size > SHOWN_BYTES) {
        size = SHOWN_BYTES;
        while (size > 0 && (line.bytes[size] & 0xC0U) == 0x80U) size -= 1;
    }
    BK_ASSERT(size <= line.size);
    return bk_vim_text_part(line, 0, size);
}

void bk_vim_changes_say(bk_vim_window *window) {
    const bk_vim_buffer *buffer = window->buffer;
    const uint32_t at = window->change_at;
    BK_ASSERT(at <= buffer->changes_count);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, BK_VIM_TEXT("change line  col text"));
    uint32_t index = at > SHOWN_BEFORE ? at - SHOWN_BEFORE : 0U;
    for (; index < buffer->changes_count && build.size < BK_VIM_LINE_BYTES; index += 1) {
        const uint32_t place = bk_vim_mark_place(window, &buffer->changes[index]);
        const bk_vim_place there = bk_vim_place_of(window, place);
        bk_vim_build_add(&build, index == at ? BK_VIM_TEXT("\n>") : BK_VIM_TEXT("\n "));
        bk_vim_ex_number(&build, index < at ? at - index : index - at, 4);
        bk_vim_ex_number(&build, there.row + 1U, 6);
        bk_vim_ex_number(&build, there.column, 5);
        bk_vim_build_fill(&build, ' ', 1);
        bk_vim_build_add(&build, changes_head(window, there.row));
    }
    if (at == buffer->changes_count) bk_vim_build_add(&build, BK_VIM_TEXT("\n>"));
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
    BK_ASSERT(window->message_level == BK_VIM_SAYS);
}

void bk_vim_changes_clear(bk_vim_window *window) {
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer != NULL);
    while (buffer->changes_count > 0) changes_drop(window, buffer->changes_count - 1U);
    buffer->changes_tag = 0;
    buffer->change_is_new = false;
    BK_ASSERT(window->change_at == 0);
}
