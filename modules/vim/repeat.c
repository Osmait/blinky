#define BLK_UNSTABLE
#include "vim/repeat.h"

#include "base/assert.h"

#include "vim/ex.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/notation.h"
#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void repeat_number(bk_vim_keys *keys, uint32_t number) {
    BK_ASSERT(number > 0);
    bk_vim_build build = bk_vim_build_open(keys->scratch);
    bk_vim_build_number(&build, number, 10);
    const bk_vim_text text = bk_vim_build_text(&build);
    BK_ASSERT(text.size <= 10U);
    // The keys grow at the end of the room, so these go after the digits.
    for (uint32_t at = 0; at < text.size; at += 1) bk_vim_keys_add(keys, text.bytes[at]);
}

bool bk_vim_repeat_again(bk_vim_window *window, uint32_t count, uint32_t reg) {
    struct blk_vim *vim = window->vim;
    bk_vim_repeat *repeat = &vim->repeat;
    BK_ASSERT(repeat->count <= repeat->max);
    if (repeat->count == 0 || repeat->is_full) return false;
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    // After `"1p`, each `.` puts the next one.
    if (repeat->reg >= '1' && repeat->reg < '9') repeat->reg += 1;
    const uint32_t name = repeat->reg != 0 ? repeat->reg : reg;
    if (name != 0) {
        bk_vim_keys_add(&keys, '"');
        bk_vim_keys_add(&keys, name);
    }
    // Over an area it is the change of before, whatever the count is.
    const bool is_area = repeat->visual != BK_VIM_NORMAL;
    const uint32_t times = count > 0 && !is_area ? count : repeat->times;
    if (is_area) bk_vim_visual_repeat(window, repeat);
    if (times > 0) repeat_number(&keys, times);
    for (uint32_t index = 0; index < repeat->count; index += 1) {
        bk_vim_keys_add(&keys, repeat->keys[index]);
    }
    if (vim->scratch.is_full) return false;
    BK_ASSERT(keys.count > 0);
    // After CTRL-O these are all of one command.
    if (window->insert.one_command != 0) window->insert.one_command_keys = vim->typeahead.count;
    return bk_vim_stuff(vim, keys.all, keys.count, false);
}

bool bk_vim_macro_start(bk_vim_window *window, uint32_t reg) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->recorded.keys != NULL);
    BK_ASSERT(window->buffer != NULL);
    // Another window may have started one after the `q` of this one.
    if (vim->recording != 0) return false;
    if (!bk_vim_is_alpha(reg) && !bk_vim_is_digit(reg) && reg != '"') return false;
    vim->recording = reg;
    vim->recorded_last = 0;
    bk_vim_record_empty(&vim->recorded);
    return true;
}

bool bk_vim_macro_end(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    bk_vim_repeat *recorded = &vim->recorded;
    const uint32_t reg = vim->recording;
    BK_ASSERT(reg != 0);
    vim->recording = 0;
    // The `q` that ends it was typed too, or the keys of a mapping to it. A macro that did not fit
    // is not kept.
    const uint32_t last = vim->recorded_last;
    recorded->count = last < recorded->count ? recorded->count - last : 0;
    bk_vim_build build = bk_vim_build_open(&vim->scratch);
    for (uint32_t index = 0; index < recorded->count; index += 1) {
        bk_vim_raw_write(&build, recorded->keys[index]);
    }
    const bool is_full = recorded->is_full;
    bk_vim_record_empty(recorded);
    if (is_full || vim->scratch.is_full) return false;
    const bk_vim_register_text text = {.text = bk_vim_build_text(&build), .kind = BK_VIM_CHARS};
    const bool is_kept = bk_vim_register_write(&vim->registers, reg, &text);
    if (!is_kept) vim->scratch.is_full = true;
    BK_ASSERT(vim->recording == 0);
    return is_kept;
}

/// After CTRL-O, all the keys of a macro are commands, and so is the line of `@:`. The insert goes
/// on after them, with a key that waits below, so one that fails takes it away too.
static void repeat_leave_insert(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->one_command <= 2);
    // One of a `:normal` is all inside of the command of CTRL-O.
    if (insert->one_command == 0) return;
    if (window->vim->frames_count > insert->one_command_frames) return;
    const uint32_t back = insert->one_command_replaces ? BK_VIM_KEY_REPLACE_AGAIN
                                                       : BK_VIM_KEY_INSERT_AGAIN;
    (void)bk_vim_stuff(window->vim, &back, 1, false);
    insert->one_command = 0;
    window->is_one_command = false;
    BK_ASSERT(window->mode != BK_VIM_INSERT);
}

bool bk_vim_macro_type(bk_vim_window *window, uint32_t reg, uint32_t count) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(count > 0);
    const uint32_t name = reg == '@' ? vim->macro_last : bk_vim_lower(reg);
    if (name == 0) return false;
    if (name == ':') {
        if (vim->command_last.size == 0) return false;
        vim->macro_last = ':';
        repeat_leave_insert(window);
        return bk_vim_ex_repeat(window, count);
    }
    bk_vim_register_text text = {0};
    if (!bk_vim_register_is_name(name)) return false;
    if (!bk_vim_register_read(&vim->registers, name, &text)) return false;
    vim->macro_last = name;
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    bk_vim_raw_read(text.text, &keys);
    repeat_leave_insert(window);
    for (uint32_t time = 0; time < count && !vim->scratch.is_full; time += 1) {
        (void)bk_vim_stuff(vim, keys.all, keys.count, true);
    }
    BK_ASSERT(vim->macro_last != 0);
    return !vim->scratch.is_full;
}
