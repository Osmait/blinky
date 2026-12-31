// Ranges that have the same text, as the two names of an HTML tag, and that change together: what
// is written in the one of the cursor goes to the others. `LinkedEditingContribution` of Monaco.
//
// The app asks its language server for them and gives them here. They follow the text as anchors of
// the document. `docs/budgets/edit.md` has their memory.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "text/anchors.h"
#include "text/room.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_editor bk_editor;

/// How many bytes the first word of a text has, wherever it is, or zero: `wordPattern` of the
/// answer of the server.
typedef uint64_t (*bk_first_word)(void *context, const uint8_t *text, uint64_t text_bytes);

/// A part of the text, in bytes.
typedef struct bk_link {
    uint64_t start;
    uint64_t end;
} bk_link;

typedef struct bk_links {
    bk_anchor *anchors; // Two for each range, the one of the cursor first.
    uint32_t ranges_max;
    uint32_t count;
    bk_first_word first_word; // NULL for the words of the language.
    void *context;
    bool is_due; // Something was written in the first one, and the others do not have it yet.
} bk_links;

bk_links bk_links_create(bk_arena *arena, uint32_t ranges_max);

/// `updateRanges`, once the answer is here: these ranges, which are places of the text, instead of
/// the ones before. BK_NOTHING_TO_DO, and there are none, if the only cursor is not in one of them.
/// BK_LIMIT_REACHED, and there are none, without room here or in the document.
bk_result bk_links_set(bk_editor *editor, const bk_link *ranges, uint32_t count,
    bk_first_word first_word, void *context);

/// `clearRanges`.
void bk_links_end(bk_editor *editor);

/// After each edit of the document by this editor: whether all of it was in the first range. If
/// not, it checks them.
void bk_links_look(bk_editor *editor);

/// Ends the ranges if they do not have the same text any more, as after an edit of others in one of
/// them: what is written next in the first one would put all of it in the others.
void bk_links_check(bk_editor *editor);

/// After an undo or a redo by this editor, which writes nothing: what it changed in the first one
/// does not go to the others, or there would be a new step, and nothing to redo (#803).
void bk_links_undone(bk_editor *editor);

/// `_syncRanges`, after a command: the others get the text of the first one, in the same group of
/// undo. They all go if that is not a word any more, if there is no room to write it, or if the
/// cursor is not there. True if it edited, so the cursors have to settle. `answer`, of the command,
/// also says then what the document forgot.
bool bk_links_follow(bk_editor *editor, bk_answer *answer);

/// Range `index` as it is now.
bk_link bk_links_range(const bk_editor *editor, uint32_t index);
