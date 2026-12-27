// `:earlier` and `:later`, which go to a moment. The undo of a document is one line and not a tree,
// so a moment is a number of steps, and they are undone or done again one by one.
#define BLK_UNSTABLE
#include "vim/ex_parts.h"

#include "base/assert.h"

#include "vim/events.h"
#include "vim/letters.h"
#include "vim/operators.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include "blinky.h"
#include "blinky_vim.h"

#include <stdbool.h>
#include <stdint.h>

/// How many seconds a unit has. Zero if it is none. `f` counts the times that the file was written,
/// and nobody tells them here: the app may write it without a `:w`, and not answer the ones that
/// there are.
static uint32_t undo_far_unit(uint8_t letter) {
    uint32_t seconds = 0;
    if (letter == 's') seconds = 1U;
    if (letter == 'm') seconds = 60U;
    if (letter == 'h') seconds = 60U * 60U;
    if (letter == 'd') seconds = 24U * 60U * 60U;
    BK_ASSERT(seconds <= 86400U);
    BK_ASSERT(seconds > 0 || letter != 's');
    return seconds;
}

/// How many steps there are up to the one that is nearest to a moment, `seconds` from now. The next
/// one is always taken. One of the app has no time, so it only goes with the one after it.
static uint32_t undo_far_steps(bk_vim_window *window, uint64_t seconds, bool is_redo) {
    const bk_vim_buffer *buffer = window->buffer;
    const int64_t now = buffer->undo_second;
    const int64_t wanted = is_redo ? now + (int64_t)seconds : now - (int64_t)seconds;
    int64_t nearest = INT64_MAX;
    int64_t last = now;
    uint32_t taken = 0;
    uint32_t place = 0;
    uint32_t tag = 0;
    BK_ASSERT(seconds <= INT64_MAX / 2);
    for (uint32_t steps = 1;; steps += 1) {
        if (blk_document_undo_step(buffer->document, is_redo ? 1U : 0U, &place, &tag) != BLK_OK) {
            break;
        }
        const bk_vim_undo_cursor *known = &buffer->undo_cursors[tag % BK_VIM_UNDO_CURSORS];
        const bool is_known = known->tag == tag && tag >= BLK_VIM_TAG_FIRST;
        if (!is_known && steps == 1) { // It was after all the ones that are known.
            taken = 1;
            nearest = (int64_t)seconds;
        }
        if (!is_known && tag < BLK_VIM_TAG_FIRST) continue;
        if (!is_known) { // Older than the ones that the ring has.
            bk_vim_say(window, BK_VIM_SAYS, BK_VIM_TEXT("The time of older changes is not known"));
            break;
        }
        const int64_t second = known->second;
        const int64_t distance = second < wanted ? wanted - second : second - wanted;
        // Of two that are as near, it goes to the text of the older one.
        if (distance > nearest || (is_redo && distance == nearest && second != last)) break;
        nearest = distance;
        last = second;
        taken = steps;
    }
    return taken;
}

bool bk_vim_ex_undo_far(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_text text = bk_vim_text_trim(command->argument);
    const bool is_redo = command->id == BK_VIM_EX_LATER;
    uint32_t at = 0;
    BK_ASSERT(is_redo || command->id == BK_VIM_EX_EARLIER);
    BK_ASSERT(text.size <= command->argument.size);
    uint32_t count = text.size == 0 ? 1U : bk_vim_number_read(text, &at);
    const uint32_t unit = at + 1U == text.size ? undo_far_unit(text.bytes[at]) : 0U;
    if (text.size > 0 && (at == 0 || (at < text.size && unit == 0))) {
        bk_vim_fail(window, BK_VIM_TEXT("E475: Invalid argument: "), text);
        return false;
    }
    if (unit > 0 && (count > 0 || is_redo)) {
        count = undo_far_steps(window, (uint64_t)count * unit, is_redo);
        if (count == 0) count = 1; // It says that there is none.
    }
    return count == 0 || bk_vim_undo(window, count, is_redo, false);
}
