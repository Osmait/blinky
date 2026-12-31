#define BLK_UNSTABLE
#include "vim/insert_places.h"

#include "base/assert.h"
#include "base/seen.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/follow.h"
#include "vim/insert.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/operators.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_BYTES 4U
#define PAIR_BYTES 2U // What a bracket or a quote may write besides itself.

/// Whether the editor has a snippet open, in any mode.
static bool places_has_snippet(const bk_vim_window *window) {
    blk_snippet_state state = {.size = sizeof(state)};
    BK_ASSERT(window->editor != NULL);
    if (blk_editor_snippet_state(window->editor, &state) != BLK_OK) return false;
    BK_ASSERT(state.is_open <= 1);
    return state.is_open != 0;
}

bool bk_vim_places_are_open(const bk_vim_window *window) {
    if (window->mode != BK_VIM_INSERT && window->mode != BK_VIM_REPLACE) return false;
    return places_has_snippet(window);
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

/// What comes next is another step of undo, and the editor would go on with the letters of before.
/// The edits of an app are a step, also if they write nothing, and they leave all the cursors where
/// they are.
static void places_step(bk_vim_window *window) {
    const blk_edit nothing = {.start = window->cursor, .end = window->cursor};
    BK_ASSERT(window->has_places_step);
    BK_SEEN(VIM_PLACES_STEP);
    const blk_result done = blk_editor_edit(window->editor, &nothing, 1, NULL);
    // What refuses it, as a paste that waits for colours, refuses the letter too.
    BK_ASSERT(done == BLK_NOTHING_TO_DO || done == BLK_BUSY);
    window->has_places_step = false;
    window->ends_places_step = false;
}

static bool places_do(bk_vim_window *window, const blk_editor_command *command) {
    blk_editor_answer said = {.size = sizeof(said)};
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(command->kind != 0);
    const bool moves = command->kind == BLK_DO_SNIPPET_NEXT ||
                       command->kind == BLK_DO_SNIPPET_PREVIOUS;
    if (!moves && !bk_vim_room_may_write(window)) return false;
    if (!moves && !window->insert.has_jumped) bk_vim_insert_go_on(window);
    if (!moves && window->ends_places_step) places_step(window);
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
    if (!moves) window->has_places_step = true;
    return true;
}

/// Whether the letters have room in all of the places. Who types waits for it, and then nothing was
/// done yet.
static bool places_fit(bk_vim_window *window, uint32_t text_bytes, bool is_break) {
    blk_selection main = {0};
    const uint64_t count = blk_editor_selections(window->editor, &main, 1);
    BK_ASSERT(count > 0);
    uint64_t bytes = (uint64_t)text_bytes + PAIR_BYTES;
    if (is_break) {
        // Two lines with the indentation of this one, and one more level.
        const uint32_t row = bk_vim_place_of(window, window->cursor).row;
        const uint32_t blanks = bk_vim_indent_in(window, row) + bk_vim_shift_width(window);
        bytes += 2U * ((uint64_t)blanks + 1U);
    }
    BK_ASSERT(bytes >= text_bytes);
    return bk_vim_room_ask(window, 2U * count, bytes * count);
}

/// Without the pairs of the module, a bracket is only a letter.
static bool places_type(bk_vim_window *window, bk_vim_text text) {
    const bool is_break = text.size == 1 && text.bytes[0] == '\n';
    const bool is_smart = !window->insert.is_pasting && (is_break || window->vim->closes_pairs);
    BK_ASSERT(text.size > 0);
    BK_ASSERT(text.bytes != NULL);
    if (!places_fit(window, text.size, is_break)) return false;
    blk_selection main = {0};
    const bool is_one = blk_editor_selections(window->editor, &main, 1) == 1;
    // With one cursor the blanks of an Enter go away as after any other. `bk_vim_follow` has the
    // row of the new line.
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    window->insert.indent_row = is_break && is_smart && is_one ? row : BK_VIM_NOWHERE;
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

/// The module writes by itself, and does not count its letters after the ones of the app.
static bool places_not_here(bk_vim_window *window) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    window->insert.apart = 0;
    window->insert.apart_after = 0;
    return true;
}

/// After a key that is not of the places the editor has the cursor of Vim, and that may close the
/// snippet. If this key comes in the same call, nobody has told it yet.
static void places_told(bk_vim_window *window) {
    BK_ASSERT(window->editor != NULL);
    if (window->keeps_selections || !bk_vim_places_are_open(window)) return;
    bk_vim_show(window);
    window->keeps_selections = bk_vim_places_are_open(window);
    BK_ASSERT(window->version == bk_vim_version(window));
}

void bk_vim_places_command(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    const uint32_t used = vim->scratch.used;
    BK_ASSERT(!vim->scratch.is_full);
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) return; // Its keys do it.
    if (!places_has_snippet(window)) return;
    BK_SEEN(VIM_PLACES_LEFT);
    bk_vim_show(window);
    bk_vim_scratch_return(&vim->scratch, used);
    vim->scratch.is_full = false; // It only shows less of a block then.
}

bool bk_vim_places_key(bk_vim_window *window, uint32_t key, bool *is_done) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    *is_done = false;
    places_told(window);
    if (key == BK_VIM_CTRL('r')) return true; // The name of the register comes after it.
    window->keeps_selections = false;         // For any other key, Vim has one cursor.
    places_leave(window, key);
    if (!places_are_ready(window)) return places_not_here(window);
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
    if (!places_command(window, key, &command)) return places_not_here(window);
    *is_done = true;
    const bool moves = command.kind == BLK_DO_SNIPPET_NEXT ||
                       command.kind == BLK_DO_SNIPPET_PREVIOUS;
    if (!moves && !places_fit(window, 0, false)) return false;
    window->insert.indent_row = BK_VIM_NOWHERE; // As without Vim, the blanks of an Enter stay.
    return places_do(window, &command);
}

bool bk_vim_places_text(bk_vim_window *window, bk_vim_text text, bool *is_done) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    *is_done = false;
    places_told(window);
    window->keeps_selections = false;
    if (text.size == 0 || !places_are_ready(window)) return places_not_here(window);
    *is_done = true;
    if (!places_fit(window, text.size, false)) return false;
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_TYPE, .text = text.bytes, .text_bytes = text.size};
    return places_do(window, &command);
}
