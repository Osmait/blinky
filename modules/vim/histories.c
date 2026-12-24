#define BLK_UNSTABLE
#include "vim/histories.h"

#include "base/assert.h"

#include "vim/kept.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HEAD_BYTES 2U // The size of each line goes before it.

/// The line that starts at a byte of the room.
static bk_vim_text histories_at(const bk_vim_history *history, uint32_t at) {
    const bk_vim_kept *text = &history->text;
    BK_ASSERT(at + HEAD_BYTES <= text->size);
    const uint32_t size = text->bytes[at] | ((uint32_t)text->bytes[at + 1U] << 8U);
    BK_ASSERT(at + HEAD_BYTES + size <= text->size);
    return (bk_vim_text){.bytes = text->bytes + at + HEAD_BYTES, .size = size};
}

bk_vim_text bk_vim_history_line(const bk_vim_history *history, uint32_t index) {
    uint32_t at = 0;
    BK_ASSERT(index < history->count);
    for (uint32_t passed = 0; passed < index; passed += 1) {
        at += HEAD_BYTES + histories_at(history, at).size;
    }
    BK_ASSERT(at < history->text.size);
    return histories_at(history, at);
}

static void histories_remove(bk_vim_history *history, uint32_t at) {
    const uint32_t end = at + HEAD_BYTES + histories_at(history, at).size;
    BK_ASSERT(history->count > 0);
    const bool is_changed = bk_vim_kept_change(&history->text, at, end, (bk_vim_text){0});
    BK_ASSERT(is_changed);
    history->count -= is_changed ? 1U : 0U;
}

void bk_vim_history_add(bk_vim_history *history, bk_vim_text line, uint32_t lines_max) {
    const uint32_t needed = HEAD_BYTES + line.size;
    BK_ASSERT(line.size <= BK_VIM_LINE_BYTES);
    BK_ASSERT(needed <= history->text.room);
    if (line.size == 0) return;
    uint32_t at = 0;
    while (at < history->text.size) {
        const bk_vim_text old = histories_at(history, at);
        if (bk_vim_text_is(old, line)) {
            histories_remove(history, at);
        } else {
            at += HEAD_BYTES + old.size;
        }
    }
    while (history->count > 0 &&
           (history->count >= lines_max || needed > history->text.room - history->text.size)) {
        histories_remove(history, 0);
    }
    if (lines_max == 0) return;
    const uint8_t head[HEAD_BYTES] = {(uint8_t)(line.size & 0xFFU), (uint8_t)(line.size >> 8U)};
    const bool is_added = bk_vim_kept_add(
                              &history->text, (bk_vim_text){.bytes = head, .size = HEAD_BYTES}) &&
                          bk_vim_kept_add(&history->text, line);
    BK_ASSERT(is_added);
    history->count += is_added ? 1U : 0U;
}
