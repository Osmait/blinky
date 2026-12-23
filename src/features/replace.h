// What find writes in the place of a match, as `ReplacePattern` of Monaco. `docs/budgets/find.md`.
#pragma once

#include "base/arena.h"
#include "base/units.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_REPLACE_LETTERS UINT32_MAX // The group of a piece that is text.
#define BK_REPLACE_FULL UINT32_MAX

/// Some letters, or a group of the match.
typedef struct bk_replace_piece {
    uint32_t start; // Of its letters in `text`, or of its changes of case in `changes`.
    uint32_t size;
    uint32_t group;
} bk_replace_piece;

/// Written with some text, for as many matches as there are.
typedef struct bk_replacement {
    bk_replace_piece *pieces; // `bytes_max` of them.
    uint8_t *text;
    uint8_t *changes; // One of `uUlL` for each change of case.
    uint32_t bytes_max;
    uint32_t pieces_count;
    uint32_t text_bytes;
    uint32_t changes_count;
    bool is_keeping_case; // Only if there are no groups, as in Monaco.
} bk_replacement;

/// For what somebody writes, of up to so many bytes. It takes 14 for each one.
bk_replacement bk_replacement_create(bk_arena *arena, uint32_t bytes_max);

// With `is_pattern`, `$1` is a group, `$0` and `$&` are the whole match, and `\n`, `\t`, `\\`,
// `\u`,
// `\U`, `\l` and `\L` mean something.

/// Reads what somebody wrote, which is UTF-8.
void bk_replacement_set(bk_replacement *self, const uint8_t *source, uint32_t source_bytes,
    bool is_pattern, bool is_keeping_case);

/// Writes what goes in the place of a match, and answers its size, or `BK_REPLACE_FULL` if it does
/// not fit. The first of the groups is the whole match, and one that did not take part starts
/// after its end.
uint32_t bk_replacement_write(const bk_replacement *self, const bk_reader *reader,
    const bk_match *groups, uint32_t groups_count, uint8_t *to, uint32_t to_bytes);
