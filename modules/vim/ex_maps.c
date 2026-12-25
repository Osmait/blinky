// `:map`, `:unmap` and `:mapclear`, and the calls of the app that do the same.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "blinky.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/ex_parts.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/mappings.h"
#include "vim/notation.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

blk_result bk_vim_map_text(
    struct blk_vim *vim, uint32_t modes, bool can_map, bk_vim_text from, bk_vim_text to) {
    bk_vim_keys left = bk_vim_keys_open(&vim->scratch);
    bk_vim_keys right = bk_vim_keys_open(&vim->scratch);
    if (!bk_vim_notation_read(vim, from, &left) || left.count == 0) return BLK_INVALID;
    if (!bk_vim_notation_read(vim, to, &right)) return BLK_INVALID;
    if (vim->scratch.is_full) return BLK_LIMIT_REACHED;
    uint32_t nothing = BK_VIM_KEY_NOTHING;
    const bk_vim_mapping mapping = {.modes = modes,
        .from_count = left.count,
        .to_count = right.count == 0 ? 1U : right.count,
        .can_map = can_map};
    BK_ASSERT(modes != 0);
    BK_ASSERT(mapping.to_count > 0);
    const uint32_t *keys = right.count == 0 ? &nothing : right.all;
    return bk_vim_map_add(&vim->mappings, &mapping, left.all, keys) ? BLK_OK : BLK_LIMIT_REACHED;
}

blk_result bk_vim_unmap_text(struct blk_vim *vim, uint32_t modes, bk_vim_text from, bool is_own) {
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    BK_ASSERT(modes != 0);
    if (!bk_vim_notation_read(vim, from, &keys) || keys.count == 0) return BLK_INVALID;
    if (vim->scratch.is_full) return BLK_LIMIT_REACHED;
    BK_ASSERT(keys.all != NULL);
    if (!is_own) {
        return bk_vim_map_remove(&vim->mappings, modes, keys.all, keys.count) ? BLK_OK
                                                                              : BLK_NOTHING_TO_DO;
    }
    if (keys.count != 1) return BLK_INVALID;
    const bool is_forgotten = bk_vim_map_forget(&vim->mappings, modes, keys.all[0], true);
    return is_forgotten ? BLK_OK : BLK_LIMIT_REACHED;
}

/// `:map!` is for the modes that write.
static uint32_t ex_maps_modes(const bk_vim_ex_command *command) {
    BK_ASSERT(command->modes != 0);
    BK_ASSERT(command->id >= BK_VIM_EX_MAP);
    if (!command->has_bang || command->modes != BK_VIM_MAP_USUAL) return command->modes;
    return BK_VIM_MAP_INSERT | BK_VIM_MAP_LINE;
}

/// Takes `<silent>` and the others out. Nothing of them has a meaning here.
static bk_vim_text ex_maps_skip(bk_vim_text argument) {
    static const char words[][10] = {
        "<silent>", "<buffer>", "<nowait>", "<unique>", "<special>", "<script>"};
    bk_vim_text rest = argument;
    bool goes_on = true;
    BK_ASSERT(argument.bytes != NULL || argument.size == 0);
    while (goes_on) {
        goes_on = false;
        const uint32_t close = bk_vim_text_find(rest, 0, '>');
        for (uint32_t index = 0; index < sizeof(words) / sizeof(words[0]); index += 1) {
            uint32_t size = 0;
            while (size < sizeof(words[0]) && words[index][size] != 0) size += 1;
            const bk_vim_text word = {.bytes = (const uint8_t *)words[index], .size = size};
            if (!bk_vim_text_is_like(bk_vim_text_part(rest, 0, close + 1U), word)) continue;
            rest = bk_vim_text_trim_start(bk_vim_text_part(rest, size, rest.size));
            goes_on = true;
            break;
        }
    }
    BK_ASSERT(rest.size <= argument.size);
    return rest;
}

static bool ex_maps_list(bk_vim_window *window, uint32_t modes) {
    const struct blk_vim *vim = window->vim;
    const bk_vim_mappings *mappings = &vim->mappings;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(modes != 0);
    for (uint32_t index = 0; index < mappings->count && build.size < BK_VIM_LINE_BYTES;
        index += 1) {
        const bk_vim_mapping *mapping = &mappings->all[index];
        if (mapping->is_forgotten || (mapping->modes & modes) == 0) continue;
        if (build.size > 0) bk_vim_build_fill(&build, '\n', 1);
        const uint8_t mode = mapping->modes == BK_VIM_MAP_USUAL            ? ' '
                             : (mapping->modes & BK_VIM_MAP_NORMAL) != 0   ? 'n'
                             : (mapping->modes & BK_VIM_MAP_VISUAL) != 0   ? 'x'
                             : (mapping->modes & BK_VIM_MAP_OPERATOR) != 0 ? 'o'
                             : (mapping->modes & BK_VIM_MAP_INSERT) != 0   ? 'i'
                                                                           : 'c';
        bk_vim_build_fill(&build, mode, 1);
        bk_vim_build_fill(&build, ' ', 2);
        for (uint32_t key = 0; key < mapping->from_count; key += 1) {
            bk_vim_notation_write(vim, &build, mappings->keys[mapping->from_first + key]);
        }
        bk_vim_build_add(&build, mapping->can_map ? BK_VIM_TEXT("    ") : BK_VIM_TEXT("  * "));
        for (uint32_t key = 0; key < mapping->to_count; key += 1) {
            bk_vim_notation_write(vim, &build, mappings->keys[mapping->to_first + key]);
        }
    }
    if (build.size == 0) bk_vim_build_add(&build, BK_VIM_TEXT("No mapping found"));
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
    BK_ASSERT(window->message_level == BK_VIM_SAYS);
    return true;
}

/// Whether the right side is a line of `:` without its Enter, as other editors take it.
static bool ex_maps_lacks_enter(bk_vim_text to) {
    static const char names[][9] = {"<cr>", "<enter>", "<return>"};
    BK_ASSERT(to.bytes != NULL || to.size == 0);
    if (to.size < 2 || to.bytes[0] != ':') return false;
    for (uint32_t at = 0; at < to.size; at += 1) {
        for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
            uint32_t size = 0;
            while (size < sizeof(names[0]) && names[index][size] != 0) size += 1;
            const bk_vim_text name = {.bytes = (const uint8_t *)names[index], .size = size};
            BK_ASSERT(size > 0);
            if (bk_vim_text_is_like(bk_vim_text_part(to, at, at + size), name)) return false;
        }
    }
    return true;
}

/// Turns the answer of a mapping into the one of a command.
static bool ex_maps_done(bk_vim_window *window, blk_result result) {
    BK_ASSERT(result != BLK_BUSY);
    BK_ASSERT(window->vim != NULL);
    if (result == BLK_LIMIT_REACHED) window->vim->scratch.is_full = true;
    if (result == BLK_INVALID) {
        bk_vim_fail(window, BK_VIM_TEXT("E474: Invalid argument"), (bk_vim_text){0});
    }
    if (result == BLK_NOTHING_TO_DO) {
        bk_vim_fail(window, BK_VIM_TEXT("E31: No such mapping"), (bk_vim_text){0});
    }
    return result == BLK_OK;
}

static bool ex_maps_add(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_text argument = ex_maps_skip(command->argument);
    const uint32_t modes = ex_maps_modes(command);
    uint32_t end = 0;
    BK_ASSERT(modes != 0);
    // A blank of the left side has a CTRL-V before.
    while (end < argument.size && !bk_vim_is_blank_at(argument, end)) {
        end += argument.bytes[end] == 0x16U && end + 1U < argument.size ? 2U : 1U;
    }
    const bk_vim_text from = bk_vim_text_part(argument, 0, end);
    bk_vim_text to = bk_vim_text_trim_start(bk_vim_text_part(argument, end, argument.size));
    if (to.size == 0) return ex_maps_list(window, modes);
    if (ex_maps_lacks_enter(to)) {
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_add(&build, to);
        bk_vim_build_add(&build, BK_VIM_TEXT("<CR>"));
        to = bk_vim_build_text(&build);
    }
    BK_ASSERT(from.size > 0);
    const bool can_map = command->id == BK_VIM_EX_MAP;
    return ex_maps_done(window, bk_vim_map_text(window->vim, modes, can_map, from, to));
}

bool bk_vim_ex_map(bk_vim_window *window, const bk_vim_ex_command *command) {
    const uint32_t modes = ex_maps_modes(command);
    BK_ASSERT(command->id >= BK_VIM_EX_MAP);
    BK_ASSERT(modes != 0);
    if (command->id == BK_VIM_EX_MAP_CLEAR) {
        if (ex_maps_skip(command->argument).size > 0) return ex_maps_done(window, BLK_INVALID);
        bk_vim_map_clear(&window->vim->mappings, modes);
        return true;
    }
    if (command->id != BK_VIM_EX_UNMAP) return ex_maps_add(window, command);
    blk_result done = bk_vim_unmap_text(window->vim, modes, command->argument, false);
    if (done == BLK_NOTHING_TO_DO) {
        // Nobody mapped it: if it is one key, the one of Vim itself goes.
        done = bk_vim_unmap_text(window->vim, modes, command->argument, true);
        if (done == BLK_INVALID) done = BLK_NOTHING_TO_DO;
    }
    return ex_maps_done(window, done);
}
