#define BLK_UNSTABLE
#include "vim/typeahead.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/seen.h"
#include "base/utf8.h"

#include "vim/key.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

static bool typeahead_has_room(const bk_vim_typeahead *typeahead, uint32_t count) {
    BK_ASSERT(typeahead->keys != NULL);
    BK_ASSERT(typeahead->count <= typeahead->max);
    return count <= typeahead->max - typeahead->count;
}

bool bk_vim_type_first(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bk_vim_typed as) {
    bk_vim_typeahead *typeahead = &vim->typeahead;
    BK_ASSERT(keys != NULL || count == 0);
    if (!typeahead_has_room(typeahead, count)) return false;
    for (uint32_t index = count; index > 0; index -= 1) {
        bk_vim_typed *typed = &typeahead->keys[typeahead->count];
        *typed = as;
        typed->key = keys[index - 1U];
        typeahead->count += 1;
    }
    BK_ASSERT(typeahead->count <= typeahead->max);
    return true;
}

/// A number of keys that wait below others, if it has the ones that came or went: from `from` on.
static void typeahead_move(uint32_t *below, uint32_t from, uint32_t added, uint32_t removed) {
    if (*below < from || *below == UINT32_MAX) return; // That one is not a number of keys.
    BK_ASSERT(*below >= removed);
    BK_ASSERT(*below <= UINT32_MAX - added);
    *below = *below - removed + added;
}

/// Some keys come or go below others. What goes on now knows by a number which ones are its own:
/// the ones that are above so many (#780).
static void typeahead_moves(struct blk_vim *vim, uint32_t from, uint32_t added, uint32_t removed) {
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    BK_ASSERT(added == 0 || removed == 0);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        bk_vim_frame *frame = &vim->frames[index];
        typeahead_move(&frame->keys_below, from, added, removed);
        if (frame->one_command == 0) continue;
        typeahead_move(&frame->one_command_keys, from, added, removed);
    }
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_insert *insert = &vim->windows[index].insert;
        if (insert->one_command == 0) continue;
        typeahead_move(&insert->one_command_keys, from, added, removed);
    }
    if (vim->area_keys.is_repeated) typeahead_move(&vim->area_keys.below, from, added, removed);
}

/// How many keys wait below a command that is done again when the app answers: the ones that were
/// typed after it. Its own go first, and what is left of its frames and of its macro.
static uint32_t typeahead_below(const struct blk_vim *vim) {
    const bk_vim_blocked *blocked = &vim->blocked;
    const uint32_t own = !blocked->is_unit ? blocked->keys_again : vim->room.has_key ? 1U : 0U;
    BK_ASSERT(own <= vim->typeahead.count);
    uint32_t below = vim->typeahead.count - own;
    if (vim->frames_count > 0 && vim->frames[0].keys_below < below) {
        below = vim->frames[0].keys_below;
    }
    while (below > 0 && !vim->typeahead.keys[below - 1U].is_typed) below -= 1;
    BK_ASSERT(below <= vim->typeahead.count);
    return below;
}

bool bk_vim_type_next(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bk_vim_typed as) {
    bk_vim_typeahead *typeahead = &vim->typeahead;
    const bk_vim_blocked *blocked = &vim->blocked;
    BK_ASSERT(keys != NULL || count == 0);
    const bool is_again = blocked->number != 0 && (blocked->is_unit || blocked->keys_again > 0);
    if (!is_again) return bk_vim_type_first(vim, keys, count, as);
    if (!typeahead_has_room(typeahead, count)) return false;
    if (count > 0) BK_SEEN(VIM_KEYS_FIRST);
    const uint32_t below = typeahead_below(vim);
    bk_vim_typed *next = typeahead->keys + below;
    bk_memory_move(next + count, next, (uint64_t)(typeahead->count - below) * sizeof(bk_vim_typed));
    for (uint32_t index = 0; index < count; index += 1) {
        next[count - 1U - index] = as;
        next[count - 1U - index].key = keys[index];
    }
    typeahead->count += count;
    typeahead_moves(vim, below, count, 0);
    BK_ASSERT(typeahead->count <= typeahead->max);
    return true;
}

bool bk_vim_type_last(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bk_vim_typed as) {
    bk_vim_typeahead *typeahead = &vim->typeahead;
    BK_ASSERT(keys != NULL || count == 0);
    if (!typeahead_has_room(typeahead, count)) return false;
    bk_memory_move(typeahead->keys + count, typeahead->keys,
        (uint64_t)typeahead->count * sizeof(bk_vim_typed));
    for (uint32_t index = 0; index < count; index += 1) {
        bk_vim_typed *typed = &typeahead->keys[count - 1U - index];
        *typed = as;
        typed->key = keys[index];
    }
    typeahead->count += count;
    // They are for after the commands that go on now.
    typeahead_moves(vim, 0, count, 0);
    BK_ASSERT(typeahead->count <= typeahead->max);
    return true;
}

bool bk_vim_stuff(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bool can_map) {
    BK_ASSERT(vim->typeahead.count <= vim->typeahead.max);
    const bool is_done = bk_vim_type_first(vim, keys, count, (bk_vim_typed){.can_map = can_map});
    if (!is_done) vim->scratch.is_full = true;
    BK_ASSERT(is_done || vim->scratch.is_full);
    return is_done;
}

// Below the keys of a turn there are, from the top: a mark with how many turns are left, how many
// keys each one has, and those keys. A turn is over when its mark is the next key, and the last one
// takes the place of all of it. So a count costs nothing, and who drops the keys drops it too.
#define TURNS_PLACES 2U

bool bk_vim_type_times(struct blk_vim *vim, uint32_t first, uint32_t times) {
    bk_vim_typeahead *typeahead = &vim->typeahead;
    BK_ASSERT(first <= typeahead->count);
    BK_ASSERT(times > 0);
    const uint32_t size = typeahead->count - first;
    if (times == 1 || size == 0) return true;
    if (!typeahead_has_room(typeahead, size + TURNS_PLACES)) {
        vim->scratch.is_full = true;
        return false;
    }
    bk_vim_typed *keys = typeahead->keys + first;
    keys[size] = (bk_vim_typed){.key = size};
    keys[size + 1U] = (bk_vim_typed){.key = times - 1U, .is_turns = true};
    bk_memory_copy(keys + size + TURNS_PLACES, keys, (uint64_t)size * sizeof(bk_vim_typed));
    typeahead->count += size + TURNS_PLACES;
    return true;
}

bool bk_vim_type_turn(struct blk_vim *vim, uint32_t mark) {
    bk_vim_typeahead *typeahead = &vim->typeahead;
    BK_ASSERT(mark < typeahead->count);
    BK_ASSERT(typeahead->keys[mark].is_turns);
    bk_vim_typed *over = typeahead->keys + mark + 1U; // What still waits before the turn.
    const uint64_t over_bytes = (uint64_t)(typeahead->count - mark - 1U) * sizeof(bk_vim_typed);
    const uint32_t size = typeahead->keys[mark - 1U].key;
    const bool is_last = typeahead->keys[mark].key == 1U;
    BK_ASSERT(size > 0);
    BK_ASSERT(size + 1U <= mark);
    if (is_last) {
        bk_memory_move(over - TURNS_PLACES, over, over_bytes);
        typeahead->count -= TURNS_PLACES;
    } else {
        if (!typeahead_has_room(typeahead, size)) {
            vim->scratch.is_full = true;
            return false;
        }
        typeahead->keys[mark].key -= 1U;
        bk_memory_move(over + size, over, over_bytes);
        bk_memory_copy(over, over - TURNS_PLACES - size, (uint64_t)size * sizeof(bk_vim_typed));
        typeahead->count += size;
    }
    // One that asks takes its answers from the keys below it, which may be of a macro.
    if (is_last) typeahead_moves(vim, mark + 1U, 0, TURNS_PLACES);
    if (!is_last) typeahead_moves(vim, mark + 1U, size, 0);
    return true;
}

bool bk_vim_stuff_text(struct blk_vim *vim, bk_vim_text text) {
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size; at = bk_vim_step_after(text, at)) {
        const uint32_t letter = bk_vim_letter_in(text, at);
        // CTRL-V before the ones that would do something.
        if (letter < 0x20U || letter == 0x7FU) bk_vim_keys_add(&keys, BK_VIM_CTRL('v'));
        bk_vim_keys_add(&keys, letter);
    }
    BK_ASSERT(keys.count >= bk_vim_text_count(text, ' '));
    return !vim->scratch.is_full && bk_vim_stuff(vim, keys.all, keys.count, false);
}

bk_vim_typed bk_vim_type_take(struct blk_vim *vim) {
    BK_ASSERT(vim->typeahead.count > 0);
    vim->typeahead.count -= 1;
    const bk_vim_typed typed = vim->typeahead.keys[vim->typeahead.count];
    BK_ASSERT(!typed.is_turns);
    return typed;
}

bool bk_vim_type_is_quiet(const struct blk_vim *vim) {
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (vim->is_quiet) return true;
    return vim->frames_count > 0 && vim->frames[vim->frames_count - 1U].is_quiet;
}

void bk_vim_type_drop(struct blk_vim *vim) {
    bk_vim_typeahead *typeahead = &vim->typeahead;
    const uint32_t below = vim->frames_count == 0 ? 0
                                                  : vim->frames[vim->frames_count - 1U].keys_below;
    BK_ASSERT(below <= typeahead->count);
    uint32_t kept = below;
    for (uint32_t index = below; index < typeahead->count; index += 1) {
        if (!typeahead->keys[index].is_typed) continue;
        typeahead->keys[kept] = typeahead->keys[index];
        kept += 1;
    }
    typeahead->count = kept;
    BK_ASSERT(typeahead->count >= below);
}

void bk_vim_type_clear(struct blk_vim *vim) {
    BK_ASSERT(vim->typeahead.keys != NULL);
    vim->typeahead.count = 0;
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        vim->frames[index].keys_below = 0;
    }
    BK_ASSERT(vim->typeahead.count == 0);
}

void bk_vim_record_key(bk_vim_repeat *record, uint32_t key) {
    BK_ASSERT(record->keys != NULL);
    BK_ASSERT(record->count <= record->max);
    if (record->count == record->max) {
        record->is_full = true;
        return;
    }
    record->keys[record->count] = key;
    record->count += 1;
}

void bk_vim_record_text(bk_vim_repeat *record, bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    uint32_t at = 0;
    while (at < text.size) {
        const uint32_t point = bk_utf8_point(text.bytes + at);
        bk_vim_record_key(record, point);
        at += bk_utf8_point_bytes(point);
    }
    BK_ASSERT(at == text.size);
}

void bk_vim_record_literal(bk_vim_repeat *record, bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    uint32_t at = 0;
    while (at < text.size) {
        const uint32_t point = bk_utf8_point(text.bytes + at);
        if (point < 0x20U || point == 0x7FU) bk_vim_record_key(record, BK_VIM_CTRL('v'));
        // A line break without the indentation of an Enter.
        bk_vim_record_key(record, point == '\n' ? (uint32_t)'\r' : point);
        at += bk_utf8_point_bytes(point);
    }
    BK_ASSERT(at == text.size);
}

void bk_vim_record_line(bk_vim_repeat *record, bk_vim_text line) {
    uint32_t at = 0;
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    while (at < line.size) {
        const uint32_t point = bk_utf8_point(line.bytes + at);
        if (point < 0x20U || point == 0x7FU) bk_vim_record_key(record, BK_VIM_CTRL('v'));
        bk_vim_record_key(record, point);
        at += bk_utf8_point_bytes(point);
    }
    bk_vim_record_key(record, BK_VIM_KEY_ENTER);
    BK_ASSERT(at == line.size);
}

void bk_vim_record_count(bk_vim_repeat *record, uint32_t count) {
    uint32_t unit = 1;
    BK_ASSERT(record->keys != NULL);
    if (count == 0) return;
    while (count / unit >= 10U) unit *= 10U;
    while (unit > 0) {
        bk_vim_record_key(record, '0' + (count / unit % 10U));
        unit /= 10U;
    }
    BK_ASSERT(record->count > 0);
}

void bk_vim_record_register(bk_vim_repeat *record, uint32_t reg) {
    BK_ASSERT(record->keys != NULL);
    BK_ASSERT(record->count <= record->max);
    if (reg == 0) return;
    bk_vim_record_key(record, '"');
    bk_vim_record_key(record, reg);
}

void bk_vim_record_empty(bk_vim_repeat *record) {
    BK_ASSERT(record->keys != NULL);
    BK_ASSERT(record->max > 0);
    *record = (bk_vim_repeat){.keys = record->keys, .max = record->max};
}

bool bk_vim_repeat_is_of(const bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(window->id > 0);
    return window->vim->is_repeat_recording && window->vim->repeat_window == window->id;
}

/// What was recorded is what `.` does from now on.
static void typeahead_keep(struct blk_vim *vim) {
    BK_ASSERT(vim->is_repeat_recording);
    BK_ASSERT(vim->repeat_next.keys != vim->repeat.keys);
    const bk_vim_repeat old = vim->repeat;
    vim->repeat = vim->repeat_next;
    vim->repeat_next = old;
    bk_vim_record_empty(&vim->repeat_next);
    vim->is_repeat_recording = false;
}

void bk_vim_repeat_open(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->id > 0);
    if (vim->is_repeat_recording && vim->repeat_window != window->id) {
        bk_vim_record_key(&vim->repeat_next, BK_VIM_KEY_ESCAPE);
        typeahead_keep(vim);
    }
    bk_vim_record_empty(&vim->repeat_next);
    vim->is_repeat_recording = true;
    vim->repeat_window = window->id;
    BK_ASSERT(bk_vim_repeat_is_of(window));
}

void bk_vim_repeat_key(bk_vim_window *window, uint32_t key) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->repeat_next.keys != vim->repeat.keys);
    BK_ASSERT(vim->repeat_next.max == vim->repeat.max);
    if (bk_vim_repeat_is_of(window)) bk_vim_record_key(&vim->repeat_next, key);
}

void bk_vim_repeat_line(bk_vim_window *window, bk_vim_text line) {
    BK_ASSERT(bk_vim_repeat_is_of(window));
    BK_ASSERT(line.bytes != NULL);
    bk_vim_record_line(&window->vim->repeat_next, line);
}

void bk_vim_repeat_keep(bk_vim_window *window) {
    BK_ASSERT(window->vim->repeat_next.max == window->vim->repeat.max);
    BK_ASSERT(window->vim->repeat_next.keys != window->vim->repeat.keys);
    if (bk_vim_repeat_is_of(window)) typeahead_keep(window->vim);
}
