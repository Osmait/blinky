#define BLK_UNSTABLE
#include "vim/insert_places.h"

#include "base/assert.h"
#include "base/seen.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_BYTES 4U

bool bk_vim_places_are_open(const bk_vim_window *window) {
    if (window->mode != BK_VIM_INSERT && window->mode != BK_VIM_REPLACE) return false;
    blk_snippet_state state = {.size = sizeof(state)};
    BK_ASSERT(window->editor != NULL);
    if (blk_editor_snippet_state(window->editor, &state) != BLK_OK) return false;
    BK_ASSERT(state.is_open <= 1);
    return state.is_open != 0;
}

/// Whether the editor may write now. It does not know of a key that moved the cursor in this same
/// call, and Replace mode writes over the letters of one line.
static bool places_are_ready(const bk_vim_window *window) {
    blk_selection main = {0};
    BK_ASSERT(window->buffer != NULL);
    if (window->mode != BK_VIM_INSERT || window->insert.block_count > 0) return false;
    if (window->version != bk_vim_version(window) || !bk_vim_places_are_open(window)) return false;
    const uint32_t count = blk_editor_selections(window->editor, &main, 1);
    BK_ASSERT(count > 0);
    return main.cursor == window->cursor;
}

static bool places_do(bk_vim_window *window, const blk_editor_command *command) {
    blk_editor_answer said = {.size = sizeof(said)};
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(command->kind != 0);
    const blk_result done = blk_editor_do(window->editor, command, &said);
    bk_vim_letters_moved(window->vim); // Also if it is refused.
    const blk_answer answer = {.size = sizeof(answer),
        .is_almost_full = said.is_almost_full,
        .missing_bytes = said.missing_bytes};
    if (done != BLK_OK && done != BLK_NOTHING_TO_DO) {
        bk_vim_room_said(window, done, &answer);
        return false;
    }
    if (done == BLK_OK) bk_vim_room_said(window, done, &answer);
    BK_SEEN(VIM_PLACES);
    window->wrote_places = true;
    return true;
}

/// Without the pairs of the module, a bracket is only a letter.
static bool places_type(bk_vim_window *window, bk_vim_text text) {
    const bool is_break = text.size == 1 && text.bytes[0] == '\n';
    const bool is_smart = !window->insert.is_pasting && (is_break || window->vim->closes_pairs);
    BK_ASSERT(text.size > 0);
    BK_ASSERT(text.bytes != NULL);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = is_smart ? BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS : 0U,
        .text = text.bytes,
        .text_bytes = text.size};
    return places_do(window, &command);
}

/// The command of a key that writes no letter. False if it has none.
static bool places_command(const bk_vim_window *window, uint32_t key, blk_editor_command *command) {
    blk_snippet_state state = {.size = sizeof(state)};
    BK_ASSERT(window->editor != NULL);
    BK_ASSERT(!bk_vim_key_is_letter(key));
    if (blk_editor_snippet_state(window->editor, &state) != BLK_OK) return false;
    *command = (blk_editor_command){.size = sizeof(*command)};
    if (key == BK_VIM_KEY_BACKSPACE || key == BK_VIM_CTRL('h')) {
        command->kind = BLK_DO_DELETE_LEFT;
    } else if (key == BK_VIM_KEY_DELETE) {
        command->kind = BLK_DO_DELETE_RIGHT;
    } else if (key == BK_VIM_CTRL('w')) {
        command->kind = BLK_DO_WORD_DELETE_LEFT;
        command->way = BLK_WORD_START;
    } else if ((key == BK_VIM_KEY_TAB || key == BK_VIM_CTRL('i')) && state.has_next != 0) {
        command->kind = BLK_DO_SNIPPET_NEXT;
    } else if (key == (BK_VIM_SHIFT | (uint32_t)BK_VIM_KEY_TAB) && state.has_previous != 0) {
        command->kind = BLK_DO_SNIPPET_PREVIOUS;
    } else {
        return false;
    }
    return true;
}

/// The end of the insert is also the one of the snippet, so that a Tab of the next insert is a tab.
static void places_leave(bk_vim_window *window, uint32_t key) {
    const bool is_end = key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('[') ||
                        key == BK_VIM_CTRL('c');
    BK_ASSERT(window->editor != NULL);
    BK_ASSERT(window->change_depth > 0);
    if (!is_end || !bk_vim_places_are_open(window)) return;
    const blk_editor_command command = {.size = sizeof(command), .kind = BLK_DO_SNIPPET_LEAVE};
    (void)blk_editor_do(window->editor, &command, NULL); // It only moves cursors.
}

bool bk_vim_places_key(bk_vim_window *window, uint32_t key, bool *is_done) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    *is_done = false;
    if (key == BK_VIM_CTRL('r')) return true; // The name of the register comes after it.
    window->keeps_selections = false;         // For any other key, Vim has one cursor.
    places_leave(window, key);
    if (!places_are_ready(window)) return true;
    const bool is_break = key == BK_VIM_KEY_ENTER || key == BK_VIM_CTRL('m') ||
                          key == BK_VIM_CTRL('j');
    const bool is_tab = window->insert.is_pasting &&
                        (key == BK_VIM_KEY_TAB || key == BK_VIM_CTRL('i'));
    if (is_break || is_tab || bk_vim_key_is_letter(key)) {
        uint8_t bytes[LETTER_BYTES];
        const uint32_t letter = is_break ? '\n' : is_tab ? '\t' : key;
        const uint32_t size = bk_utf8_write(letter, bytes);
        *is_done = true;
        return places_type(window, (bk_vim_text){.bytes = bytes, .size = size});
    }
    blk_editor_command command = {0};
    if (!places_command(window, key, &command)) return true;
    *is_done = true;
    return places_do(window, &command);
}

bool bk_vim_places_text(bk_vim_window *window, bk_vim_text text, bool *is_done) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    *is_done = false;
    window->keeps_selections = false;
    if (text.size == 0 || !places_are_ready(window)) return true;
    *is_done = true;
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_TYPE, .text = text.bytes, .text_bytes = text.size};
    return places_do(window, &command);
}
