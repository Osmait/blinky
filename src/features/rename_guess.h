// Whether an edit that a source suggests is really another name for something: then the app may ask
// a language server for the rename, which changes it everywhere. `RenameInferenceEngine` of Monaco.
#pragma once

#include "base/arena.h"
#include "base/units.h"
#include "edit/editor.h"
#include "features/letter_diff.h"
#include "features/suggestions.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// Of the lines of the edit, before and after. In longer ones no name is looked for.
#define BK_RENAME_GUESS_BYTES_MAX 5000U

typedef struct bk_rename_part {
    bk_suggestion_edit edit;
    bool is_name; // It writes the new name. Any other one is something else that the edit does.
} bk_rename_part;

typedef struct bk_rename_guess {
    bk_letter_diff diff;
    uint8_t *texts[BK_LETTER_DIFF_SIDES];
    uint32_t bytes[BK_LETTER_DIFF_SIDES];
    uint32_t *places[BK_LETTER_DIFF_SIDES]; // Where each letter starts, and where the text ends.
    // The answer. Its texts live until the next one.
    bk_rename_part *parts;
    uint32_t parts_count;
    bk_byte place; // Of the old name.
    bk_name name_old;
    bk_name name_new;
} bk_rename_guess;

bk_rename_guess bk_rename_guess_create(bk_arena *arena);

/// False if it is no rename. The editor is out of any command.
bool bk_rename_guess_run(bk_rename_guess *self, bk_editor *editor, const bk_suggestion_edit *edit);
