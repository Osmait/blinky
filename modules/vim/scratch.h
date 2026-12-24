// The room of one key: what a command reads, builds and throws away. It is empty again before the
// next key.
//
// Who asks for more than there is gets NULL, or writes nothing, and `is_full` stays set. The
// document is not changed while it is (`edits.c`), so nobody has to look at each piece.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_vim_scratch {
    uint8_t *bytes;
    uint32_t size;
    uint32_t used;
    bool is_full;
} bk_vim_scratch;

/// Some letters, which belong to somebody else.
typedef struct bk_vim_text {
    const uint8_t *bytes;
    uint32_t size;
} bk_vim_text;

/// The letters of a string that is written in the code.
#define BK_VIM_TEXT(string)                                                                        \
    ((bk_vim_text){.bytes = (const uint8_t *)(string), .size = (uint32_t)(sizeof(string) - 1U)})

/// A piece with undefined contents, aligned to 8 bytes.
void *bk_vim_scratch_take(bk_vim_scratch *scratch, uint64_t size_bytes);

/// More bytes for a piece, with what it had. It stays in its place if it is the last one.
void *bk_vim_scratch_grow(
    bk_vim_scratch *scratch, void *piece, uint32_t size_bytes, uint64_t wanted_bytes);

/// A text that grows.
typedef struct bk_vim_build {
    bk_vim_scratch *scratch;
    uint8_t *bytes;
    uint32_t size;
    uint32_t room;
} bk_vim_build;

bk_vim_build bk_vim_build_open(bk_vim_scratch *scratch);
void bk_vim_build_add(bk_vim_build *build, bk_vim_text text);
void bk_vim_build_fill(bk_vim_build *build, uint8_t byte, uint32_t count);
void bk_vim_build_letter(bk_vim_build *build, uint32_t point);
void bk_vim_build_number(bk_vim_build *build, uint64_t number, uint32_t base);
bk_vim_text bk_vim_build_text(const bk_vim_build *build);

/// A copy that lives until the end of the key.
bk_vim_text bk_vim_text_keep(bk_vim_scratch *scratch, bk_vim_text text);

/// The bytes from `start` up to `end`, which may be past the end of the text.
bk_vim_text bk_vim_text_part(bk_vim_text text, uint32_t start, uint32_t end);
bool bk_vim_text_is(bk_vim_text text, bk_vim_text other);
bool bk_vim_text_starts(bk_vim_text text, bk_vim_text start);

/// Where a byte is, from a place on, or the size of the text.
uint32_t bk_vim_text_find(bk_vim_text text, uint32_t from, uint8_t byte);
uint32_t bk_vim_text_count(bk_vim_text text, uint8_t byte);
bk_vim_text bk_vim_text_trim_start(bk_vim_text text);
bk_vim_text bk_vim_text_trim(bk_vim_text text);
