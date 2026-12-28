#define BLK_UNSTABLE
#include "vim/pending.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/area_keys.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COUNT_MAX 99999999U

_Static_assert(BK_VIM_PENDING_KEYS <= 64U, "`repeats` has a bit for each key");

bool bk_vim_pending_add(bk_vim_window *window, uint32_t key, bool repeats) {
    bk_vim_pending *pending = &window->pending;
    BK_ASSERT(pending->keys_count <= BK_VIM_PENDING_KEYS);
    BK_ASSERT(window->vim != NULL);
    if (pending->keys_count == BK_VIM_PENDING_KEYS) return false;
    if (repeats) pending->repeats |= (uint64_t)1 << pending->keys_count;
    pending->keys[pending->keys_count] = key;
    pending->keys_count += 1;
    return true;
}

void bk_vim_pending_clear(bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    bk_memory_zero(&window->pending, sizeof(window->pending));
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
}

uint32_t bk_vim_count(const bk_vim_window *window) {
    const uint64_t first = window->pending.count_before;
    const uint64_t second = window->pending.count;
    BK_ASSERT(first <= COUNT_MAX);
    BK_ASSERT(second <= COUNT_MAX);
    const uint64_t count = (first == 0 ? 1 : first) * (second == 0 ? 1 : second);
    return count < COUNT_MAX ? (uint32_t)count : COUNT_MAX;
}

uint32_t bk_vim_count_typed(const bk_vim_window *window) {
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(count > 0);
    const bool is_typed = window->pending.count_before != 0 || window->pending.count != 0;
    BK_ASSERT(is_typed || count == 1);
    return is_typed ? count : 0;
}

void bk_vim_count_keep(bk_vim_window *window) {
    window->pending.count_before = bk_vim_count_typed(window);
    window->pending.count = 0;
    BK_ASSERT(window->pending.count_before <= COUNT_MAX);
    BK_ASSERT(bk_vim_count(window) > 0);
}

void bk_vim_pending_operator(bk_vim_window *window, bk_vim_operator op, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    BK_ASSERT(pending->op == BK_VIM_OP_NONE);
    BK_ASSERT(op != BK_VIM_OP_NONE);
    pending->op = op;
    pending->op_key = key;
    bk_vim_count_keep(window);
}

bool bk_vim_await_letter(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
    if (!bk_vim_pending_add(window, key, true)) return false;
    window->pending.await = BK_VIM_AWAIT_LETTER;
    window->pending.letter_for = key;
    BK_ASSERT(window->pending.keys_count > 0);
    return true;
}

void bk_vim_command_changed(bk_vim_window *window, const bk_vim_repeat *area) {
    struct blk_vim *vim = window->vim;
    const bk_vim_pending *pending = &window->pending;
    BK_ASSERT(pending->keys_count <= BK_VIM_PENDING_KEYS);
    bk_vim_repeat *next = &vim->repeat_next;
    bk_vim_record_empty(next);
    vim->is_repeat_recording = true;
    const bool is_selection = area != NULL && bk_vim_area_write(window, next);
    if (is_selection) {
        bk_vim_record_register(next, pending->reg);
        bk_vim_record_count(next, area->times);
    }
    const bool has_line = pending->line.bytes != NULL;
    BK_ASSERT(!has_line || pending->line_at <= pending->keys_count);
    for (uint32_t index = 0; index < pending->keys_count; index += 1) {
        if (has_line && index == pending->line_at) bk_vim_repeat_line(vim, pending->line);
        if ((pending->repeats >> index & 1U) == 0) continue;
        bk_vim_repeat_key(vim, pending->keys[index]);
    }
    if (has_line && pending->line_at == pending->keys_count) {
        bk_vim_repeat_line(vim, pending->line);
    }
    if (!is_selection) {
        next->reg = pending->reg;
        next->times = area != NULL ? area->times : bk_vim_count_typed(window);
    }
    if (area != NULL) {
        next->visual = area->visual;
        next->rows = area->rows;
        next->columns = area->columns;
        next->to_end = area->to_end;
    }
    bk_vim_pending_clear(window);
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    if (!inserts) bk_vim_repeat_keep(vim);
    BK_ASSERT(vim->is_repeat_recording == inserts);
}
