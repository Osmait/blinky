// Goes before every file of tree-sitter and of its grammars, with `-include`. Their code does not
// change: here their names get a prefix, their memory comes from a block, and what they ask about
// letters does not depend on the locale of the app.
#pragma once

// The headers of libc go first, because what follows changes some of their names.
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#ifdef BLK_TS_NAMES // Made by `names.cmake` from the objects without a prefix.
#include "names.h"
#endif

void *blk_ts_block_malloc(size_t size);
void *blk_ts_block_calloc(size_t count, size_t size);
void *blk_ts_block_realloc(void *memory, size_t size);
void blk_ts_block_free(void *memory);
void blk_ts_block_check_stack(void);
_Noreturn void blk_ts_block_broken(void);

#define ts_malloc blk_ts_block_malloc
#define ts_calloc blk_ts_block_calloc
#define ts_realloc blk_ts_block_realloc
#define ts_free blk_ts_block_free
// The scanner of Python calls these four by their names.
#define malloc blk_ts_block_malloc
#define calloc blk_ts_block_calloc
#define realloc blk_ts_block_realloc
#define free blk_ts_block_free

// By default a wrong tree ends the process. Here only its block is dropped.
#define TREE_SITTER_ASSERT_H_
#define ts_assert(condition) ((condition) ? (void)0 : blk_ts_block_broken())
// Two functions of tree-sitter call themselves. `private.patch` makes them look at the stack.
#define ts_check_stack() blk_ts_block_check_stack()

// The only four that the scanners ask. A grammar that asks more does not pass `symbols.cmake`.
int blk_ts_is_letter(wint_t point);
int blk_ts_is_digit(wint_t point);
int blk_ts_is_letter_or_digit(wint_t point);
int blk_ts_is_space(wint_t point);
#undef iswalpha
#undef iswdigit
#undef iswalnum
#undef iswspace
#define iswalpha blk_ts_is_letter
#define iswdigit blk_ts_is_digit
#define iswalnum blk_ts_is_letter_or_digit
#define iswspace blk_ts_is_space
