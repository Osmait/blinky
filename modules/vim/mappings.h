// `:map` and `:unmap`. The keys of all the mappings are in one room without holes, and the mappings
// go in the order in which they were made.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Makes a mapping in some modes, in the place of the one that was there. In its other modes that
/// one stays. False if there is no room, and then nothing changes.
bool bk_vim_map_add(bk_vim_mappings *mappings, const bk_vim_mapping *mapping, const uint32_t *from,
    const uint32_t *to);

/// False if there was none.
bool bk_vim_map_remove(
    bk_vim_mappings *mappings, uint32_t modes, const uint32_t *from, uint32_t count);
void bk_vim_map_clear(bk_vim_mappings *mappings, uint32_t modes);

/// A key that the engine has does nothing in some modes, or does it again.
bool bk_vim_map_forget(bk_vim_mappings *mappings, uint32_t modes, uint32_t key, bool is_forgotten);
bool bk_vim_map_is_forgotten(const bk_vim_mappings *mappings, uint32_t mode, uint32_t key);

/// What the keys that wait are.
typedef struct bk_vim_map_found {
    uint32_t place;     // Of the longest mapping that is complete, or BK_VIM_NOWHERE.
    uint32_t count;     // How many keys it takes.
    bool may_be_longer; // One more key could make another one.
    uint32_t turns_at;  // How many keys go before the next turn of a macro, if one more is needed
                        // and it is there. Or BK_VIM_NOWHERE.
} bk_vim_map_found;

/// The next key of the typeahead is the last of its array. Only keys that can be mapped count.
bk_vim_map_found bk_vim_map_find(
    const bk_vim_mappings *mappings, uint32_t mode, const bk_vim_typeahead *typeahead);
