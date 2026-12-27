// What was accepted before, to select it again: `suggestMemory.ts` of Monaco. An app has one for
// all its editors, and it may save it.
#pragma once

#include "base/arena.h"
#include "features/completion_model.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// `suggestSelection`.
typedef enum bk_completion_selection {
    BK_COMPLETION_SELECT_FIRST,
    BK_COMPLETION_SELECT_RECENT,           // `recentlyUsed`.
    BK_COMPLETION_SELECT_RECENT_BY_PREFIX, // `recentlyUsedByPrefix`.
} bk_completion_selection;

/// Something that was accepted, as it is saved.
typedef struct bk_completion_pick {
    bk_name key;    // Its language, `/`, and its label or the word that was written.
    bk_name insert; // What it inserts.
    uint32_t kind;  // `bk_completion_kind`.
} bk_completion_pick;

typedef struct bk_completion_kept_pick bk_completion_kept_pick;

typedef struct bk_completion_picks {
    bk_completion_kept_pick *picks; // From the oldest one to the last one.
    uint8_t *texts;                 // Of each one, in the same order.
    uint16_t *slots;                // Where each key is, or 0.
    uint32_t count;
    uint32_t count_max;
    uint32_t slots_count;
    uint32_t texts_used;
    uint32_t texts_max;
    uint32_t next; // The number of the next one that is accepted.
    bk_completion_selection selection;
} bk_completion_picks;

/// Up to 65,535 picks.
bk_completion_picks bk_completion_picks_create(
    bk_arena *arena, uint32_t count_max, uint32_t texts_max);

/// Another way to select forgets everything, as each one remembers another thing. Whoever saves
/// them does it before, and restores after it the ones that were saved with that way.
void bk_completion_picks_open(bk_completion_picks *picks, bk_completion_selection selection);

/// Where something is accepted or selected.
typedef struct bk_completion_pick_place {
    bk_name language;    // Its name.
    bk_name word;        // From its start to the cursor.
    bool is_after_blank; // By `bk_completion_picks_unit`.
} bk_completion_pick_place;

/// Remembers a proposal that was accepted. The oldest ones go if it does not fit, and one that is
/// larger than all the room is not remembered.
void bk_completion_picks_add(bk_completion_picks *picks, const bk_completion_pick_place *place,
    const bk_completion_list *list, uint32_t item);

/// Which one of the proposals that are seen is selected first.
uint32_t bk_completion_picks_select(const bk_completion_picks *picks,
    const bk_completion_pick_place *place, const bk_completion_model *model);

/// The unit of the line that says whether the cursor is after a blank, or BK_INDEX_NONE. It is
/// not the one before the cursor: Monaco takes a few letters of the line by other numbers than
/// the ones it wanted, and which one is selected depends on it.
uint32_t bk_completion_picks_unit(uint32_t column, uint32_t line_units);

/// One that is saved, from the oldest to the last one. The texts are valid until the next change.
bk_completion_pick bk_completion_picks_at(const bk_completion_picks *picks, uint32_t at);

/// Whether one has some text of these, which move when one changes its place.
bool bk_completion_picks_has(const bk_completion_picks *picks, const bk_completion_pick *pick);

/// Puts one that was saved, in the same order. They are older than whatever is accepted later. Its
/// texts are not of these.
void bk_completion_picks_restore(bk_completion_picks *picks, const bk_completion_pick *pick);
