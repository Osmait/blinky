// Replace mode: what its letters took away, for Backspace, CTRL-W and CTRL-U to give it back.
#define BLK_UNSTABLE
#include "vim/insert_parts.h"

#include "base/assert.h"

#include "vim/edits.h"
#include "vim/kept.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

void bk_vim_replaced_forget(bk_vim_insert *insert) {
    BK_ASSERT(insert->replaced_count <= insert->replaced_max);
    BK_ASSERT(insert->replaced_bytes <= insert->replaced_end);
    insert->replaced_count = 0;
    insert->replaced_text.size = 0;
    insert->replaced_bytes = 0;
    insert->replaced_end = 0;
}

bool bk_vim_replaced_fits(const bk_vim_insert *insert, uint32_t letters, uint32_t old_bytes) {
    BK_ASSERT(insert->replaced_count <= insert->replaced_max);
    BK_ASSERT(insert->replaced_text.size <= insert->replaced_text.room);
    if (letters > insert->replaced_max - insert->replaced_count) return false;
    return old_bytes <= insert->replaced_text.room - insert->replaced_text.size;
}

void bk_vim_replaced_add(bk_vim_window *window, uint32_t inserted_bytes, bk_vim_text old) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(inserted_bytes <= window->cursor);
    if (insert->replaced_end != window->cursor - inserted_bytes) bk_vim_replaced_forget(insert);
    insert->replaced[insert->replaced_count] = (bk_vim_replaced){.inserted_bytes = inserted_bytes,
        .old_first = insert->replaced_text.size,
        .old_bytes = old.size};
    const bool is_kept = bk_vim_kept_add(&insert->replaced_text, old);
    BK_ASSERT(is_kept); // `bk_vim_replaced_fits` said it.
    insert->replaced_count += 1;
    insert->replaced_bytes += inserted_bytes;
    insert->replaced_end = window->cursor;
}

void bk_vim_replaced_add_blanks(bk_vim_window *window, uint32_t count) {
    BK_ASSERT(count <= bk_vim_size(window) - window->cursor);
    BK_ASSERT(count <= window->insert.replaced_max - window->insert.replaced_count);
    for (uint32_t left = count; left > 0; left -= 1) {
        window->cursor += 1;
        bk_vim_replaced_add(window, 1, (bk_vim_text){0});
    }
}

void bk_vim_replaced_move(bk_vim_insert *insert, uint64_t start, uint64_t end, uint64_t size) {
    BK_ASSERT(start <= end);
    BK_ASSERT(insert->replaced_bytes <= insert->replaced_end);
    if (insert->replaced_count == 0 || start >= insert->replaced_end) return;
    if (end > insert->replaced_end - insert->replaced_bytes) {
        bk_vim_replaced_forget(insert);
        return;
    }
    insert->replaced_end = (uint32_t)(insert->replaced_end - (end - start) + size);
}

bool bk_vim_replaced_back(bk_vim_window *window, uint32_t start) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(window->mode == BK_VIM_REPLACE);
    BK_ASSERT(start <= window->cursor);
    if (insert->replaced_end != window->cursor) bk_vim_replaced_forget(insert);
    uint32_t count = insert->replaced_count;
    uint32_t place = window->cursor;
    while (count > 0 && place > start) {
        count -= 1;
        BK_ASSERT(insert->replaced[count].inserted_bytes <= place);
        place -= insert->replaced[count].inserted_bytes;
    }
    if (count < insert->replaced_count) {
        const uint32_t old_first = insert->replaced[count].old_first;
        const bk_vim_text old = bk_vim_text_part(
            bk_vim_kept_text(&insert->replaced_text), old_first, insert->replaced_text.size);
        if (!bk_vim_change(window, place, window->cursor, old)) return false;
        insert->replaced_bytes -= window->cursor - place;
        insert->replaced_end = place;
        insert->replaced_text.size = old_first;
        insert->replaced_count = count;
    }
    // Before the first one that was typed the cursor only goes back.
    window->cursor = place < start ? place : start;
    return true;
}
