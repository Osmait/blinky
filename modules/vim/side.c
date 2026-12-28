#define BLK_UNSTABLE
#include "vim/side.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// The key of the other side, or the same one if it has none.
static uint32_t side_other(uint32_t key, bool is_command) {
    const uint32_t code = bk_vim_key_code(key);
    const uint32_t with = key - code; // Shift, or another one.
    BK_ASSERT(with + code == key);
    if (code == BK_VIM_KEY_LEFT) return with + BK_VIM_KEY_RIGHT;
    if (code == BK_VIM_KEY_RIGHT) return with + BK_VIM_KEY_LEFT;
    if (is_command && key == 'h') return 'l';
    if (is_command && key == 'l') return 'h';
    return key;
}

/// Whether the key is a command, and not the letter that another one waits for.
static bool side_is_command(const bk_vim_window *window) {
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->buffer != NULL);
    if (window->mode == BK_VIM_COMMAND_LINE) return false; // Its line is of the app.
    const bk_vim_insert *insert = &window->insert;
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        return !insert->is_literal && insert->prefix == 0 && insert->paste == BK_VIM_PASTE_NONE;
    }
    return window->pending.await == BK_VIM_AWAIT_NONE;
}

uint32_t bk_vim_side_key(bk_vim_window *window, uint32_t key) {
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    const uint32_t other = side_other(key, !inserts);
    if (other == key || window->view == NULL || !side_is_command(window)) return key;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    blk_view_box box = {.size = sizeof(box)};
    // Without the widths of the letters it is not known where they are, and nobody sees them.
    if (blk_view_box_get(window->view, window->cursor, 0, &box) != BLK_OK) return key;
    return (box.flags & BLK_BOX_LINE_FROM_RIGHT) != 0 ? other : key;
}
