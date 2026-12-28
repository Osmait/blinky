#define BLK_UNSTABLE
#include "vim/mappings.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

static bool mappings_is(const bk_vim_mappings *mappings, const bk_vim_mapping *mapping,
    const uint32_t *from, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(mapping->from_first + mapping->from_count <= mappings->keys_count);
    return mapping->from_count == count && bk_memory_is_equal(mappings->keys + mapping->from_first,
                                               from, (uint64_t)count * sizeof(uint32_t));
}

/// Takes one out, with its keys, and moves the ones after it.
static void mappings_drop(bk_vim_mappings *mappings, uint32_t place) {
    BK_ASSERT(place < mappings->count);
    const bk_vim_mapping gone = mappings->all[place];
    const uint32_t keys = gone.from_count + gone.to_count;
    BK_ASSERT(gone.to_first == gone.from_first + gone.from_count);
    const uint32_t after = mappings->keys_count - gone.from_first - keys;
    bk_memory_move(mappings->keys + gone.from_first, mappings->keys + gone.from_first + keys,
        after * sizeof(uint32_t));
    mappings->keys_count -= keys;
    mappings->count -= 1;
    for (uint32_t index = place; index < mappings->count; index += 1) {
        mappings->all[index] = mappings->all[index + 1U];
        mappings->all[index].from_first -= keys;
        mappings->all[index].to_first -= keys;
    }
}

static bool mappings_remove(bk_vim_mappings *mappings, uint32_t modes, const uint32_t *from,
    uint32_t count, bool is_forgotten) {
    bool is_removed = false;
    uint32_t place = 0;
    BK_ASSERT((modes & ~BK_VIM_MAP_ALL) == 0);
    while (place < mappings->count) {
        bk_vim_mapping *mapping = &mappings->all[place];
        const bool is_it = mapping->is_forgotten == is_forgotten && (mapping->modes & modes) != 0 &&
                           (from == NULL || mappings_is(mappings, mapping, from, count));
        if (is_it) {
            is_removed = true;
            mapping->modes &= ~modes;
        }
        if (mapping->modes == 0) {
            mappings_drop(mappings, place);
        } else {
            place += 1;
        }
    }
    BK_ASSERT(place == mappings->count);
    return is_removed;
}

bool bk_vim_map_add(bk_vim_mappings *mappings, const bk_vim_mapping *mapping, const uint32_t *from,
    const uint32_t *to) {
    const uint64_t keys = (uint64_t)mapping->from_count + mapping->to_count;
    BK_ASSERT(mapping->from_count > 0);
    BK_ASSERT(mapping->modes != 0);
    // It has to fit with the one that it takes the place of.
    if (mappings->count == mappings->max) return false;
    if (keys > mappings->keys_max - mappings->keys_count) return false;
    (void)mappings_remove(
        mappings, mapping->modes, from, mapping->from_count, mapping->is_forgotten);
    bk_vim_mapping *own = &mappings->all[mappings->count];
    *own = *mapping;
    own->from_first = mappings->keys_count;
    own->to_first = own->from_first + own->from_count;
    bk_memory_copy(mappings->keys + own->from_first, from, own->from_count * sizeof(uint32_t));
    if (own->to_count > 0) {
        bk_memory_copy(mappings->keys + own->to_first, to, own->to_count * sizeof(uint32_t));
    }
    mappings->keys_count += (uint32_t)keys;
    mappings->count += 1;
    return true;
}

bool bk_vim_map_remove(
    bk_vim_mappings *mappings, uint32_t modes, const uint32_t *from, uint32_t count) {
    BK_ASSERT(from != NULL);
    BK_ASSERT(count > 0);
    return mappings_remove(mappings, modes, from, count, false);
}

void bk_vim_map_clear(bk_vim_mappings *mappings, uint32_t modes) {
    BK_ASSERT(modes != 0);
    BK_ASSERT(mappings->count <= mappings->max);
    (void)mappings_remove(mappings, modes, NULL, 0, false);
}

bool bk_vim_map_forget(bk_vim_mappings *mappings, uint32_t modes, uint32_t key, bool is_forgotten) {
    BK_ASSERT(modes != 0);
    BK_ASSERT((modes & ~BK_VIM_MAP_ALL) == 0);
    if (!is_forgotten) {
        (void)mappings_remove(mappings, modes, &key, 1, true);
        return true;
    }
    const bk_vim_mapping mapping = {.modes = modes, .from_count = 1, .is_forgotten = true};
    return bk_vim_map_add(mappings, &mapping, &key, NULL);
}

bool bk_vim_map_is_forgotten(const bk_vim_mappings *mappings, uint32_t mode, uint32_t key) {
    BK_ASSERT(mappings->count <= mappings->max);
    for (uint32_t index = 0; index < mappings->count; index += 1) {
        const bk_vim_mapping *mapping = &mappings->all[index];
        BK_ASSERT(mapping->modes != 0);
        if (mapping->is_forgotten && (mapping->modes & mode) != 0 &&
            mappings->keys[mapping->from_first] == key) {
            return true;
        }
    }
    return false;
}

bk_vim_map_found bk_vim_map_find(
    const bk_vim_mappings *mappings, uint32_t mode, const bk_vim_typeahead *typeahead) {
    bk_vim_map_found found = {.place = BK_VIM_NOWHERE, .turns_at = BK_VIM_NOWHERE};
    BK_ASSERT(typeahead->count > 0);
    for (uint32_t index = 0; index < mappings->count; index += 1) {
        const bk_vim_mapping *mapping = &mappings->all[index];
        if (mapping->is_forgotten || (mapping->modes & mode) == 0) continue;
        uint32_t same = 0;
        bool is_same = true;
        while (is_same && same < mapping->from_count && same < typeahead->count) {
            const bk_vim_typed *typed = &typeahead->keys[typeahead->count - 1U - same];
            if (typed->is_turns) found.turns_at = same;
            // Only the first key says whether they are mapped, as in Vim.
            if (typed->is_turns || (same == 0 && !typed->can_map)) break;
            is_same = typed->key == mappings->keys[mapping->from_first + same];
            if (is_same) same += 1;
        }
        if (!is_same || same == 0) continue;
        if (same < mapping->from_count) {
            found.may_be_longer = true;
        } else if (same > found.count) {
            found.place = index;
            found.count = same;
        }
    }
    BK_ASSERT(found.count <= typeahead->count);
    return found;
}
