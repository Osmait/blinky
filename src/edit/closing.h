// Pairs that close themselves while one types, as the interceptors of Monaco: closing a pair,
// typing over what the editor closed, and surrounding a selection. The editor remembers what it
// closed, as `AutoClosedAction`. `docs/budgets/edit.md` has its memory.
#pragma once

#include "base/arena.h"
#include "edit/cursor.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/anchors.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_editor bk_editor;
typedef struct bk_moves bk_moves;

/// `autoClosingBrackets`, `autoClosingQuotes` and `autoClosingComments`.
typedef enum bk_auto_close {
    BK_CLOSE_BY_LANGUAGE, // `languageDefined`: before the letters of `autoCloseBefore`.
    BK_CLOSE_ALWAYS,
    BK_CLOSE_BEFORE_WHITESPACE,
    BK_CLOSE_NEVER,
} bk_auto_close;

/// `autoClosingOvertype` and `autoClosingDelete`.
typedef enum bk_closed_edit {
    BK_CLOSED_AUTO, // Only what the editor closed.
    BK_CLOSED_ALWAYS,
    BK_CLOSED_NEVER,
} bk_closed_edit;

/// `autoSurround`.
typedef enum bk_auto_surround {
    BK_SURROUND_BY_LANGUAGE,
    BK_SURROUND_QUOTES,
    BK_SURROUND_BRACKETS,
    BK_SURROUND_NEVER,
} bk_auto_surround;

/// A character that the editor wrote to close a pair, and the pair around it. Each range never
/// grows when typing at its ends, and it ends where its start is when an edit takes it past it.
typedef struct bk_closed_one {
    bk_anchor enclosing; // Where the pair starts.
    bk_anchor character; // Where the character starts.
    bk_anchor end;       // Where both end.
    uint32_t group;      // Of the command that wrote it. They go together.
} bk_closed_one;

typedef struct bk_closed {
    bk_closed_one *ones; // The oldest group first, each one from its first range to its last.
    uint32_t count;
    uint32_t count_max;
    uint32_t group_next;
    bool is_last_new; // The next check leaves the last group alone.
} bk_closed;

bk_closed bk_closed_create(bk_arena *arena, uint32_t count_max);

/// `getAutoClosingPair`: the pair that typing a letter at every cursor closes, and how many bytes
/// of its closing text to write. False if none. `is_typed`: the letter is already before each
/// cursor, as when a composition ends.
typedef struct bk_closing {
    const bk_pair *pair;
    uint32_t close_bytes;
} bk_closing;

bool bk_closing_pair(
    bk_editor *editor, const bk_moves *moves, bk_name typed, bool is_typed, bk_closing *closing);

/// `autoClosingPairsOpenByEnd`: whether a pair opens with a text that ends with the letter.
bool bk_closing_opens_with(const bk_editor *editor, bk_name typed);

/// `isAutoClosingOvertype`: whether typing the letter goes over the one after each cursor.
bool bk_closing_overtypes(const bk_editor *editor, const bk_moves *moves, bk_name typed);

/// `shouldSurroundChar` and `surroundingPairs`: the text that closes what the letter opens, or
/// `BK_NAME_NONE`.
uint32_t bk_closing_surround_close(const bk_editor *editor, bk_name typed);

/// `_isSurroundSelectionType`: the text that closes what the letter opens around each selection,
/// or `BK_NAME_NONE`.
uint32_t bk_closing_surround(const bk_editor *editor, const bk_moves *moves, bk_name typed);

/// `isAutoClosingPairDelete`: every cursor is empty, between the two letters of a pair of one unit
/// of UTF-16 on each side, and the editor closed that pair if the setting asks.
bool bk_closing_deletes(const bk_editor *editor, const bk_moves *moves);

/// The same for one selection, as a word delete asks it.
bool bk_closing_deletes_one(const bk_editor *editor, const bk_moves *moves, bk_selection selection);

/// `_runAutoClosingPairDelete`: the letter before `place` and the one after, when
/// `bk_closing_deletes` said yes.
bk_selection bk_closing_delete_range(const bk_editor *editor, const bk_moves *moves, bk_spot place);

/// `autoClosingPairsCloseSingleChar`: what opens the only pair of one letter on each side that
/// closes with this one. False if there are none, or more.
bool bk_closing_open_of(const bk_editor *editor, bk_name typed, bk_name *open);

/// `_pushAutoClosedAction`: one group of closed characters, each one with `close_bytes` before
/// `ends[index]` and its pair with `opens[index]` more. It sorts both lists. Without room for it,
/// nothing is kept.
void bk_closed_add(bk_editor *editor, const bk_reader *reader, bk_spot *ends, uint32_t count,
    uint32_t *opens, uint32_t close_bytes);

/// `_validateAutoClosedActions`: the groups whose ranges no longer hold the selections go.
void bk_closed_check(bk_editor *editor);

/// Whether a character that the editor closed starts at a byte.
bool bk_closed_starts_at(const bk_editor *editor, uint64_t byte);

/// Forgets them all.
void bk_closed_clear(bk_editor *editor);
