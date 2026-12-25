// The room of one key: what a command reads, builds and throws away. It is empty again before the
// next key.
//
// Who asks for more than there is gets NULL, or writes nothing, and `is_full` stays set. The
// document is not changed while it is (`edits.c`), so nobody has to look at each piece.
//
// It also knows the last lines that were copied to it, so that each one is copied once.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_VIM_COPIES 8U

/// Some bytes of a version of a document that are in the room.
typedef struct bk_vim_copied {
    const void *document; // NULL if there is no copy.
    uint64_t version;
    uint32_t start; // In the document.
    uint32_t size;
    uint32_t at; // In the room.
} bk_vim_copied;

typedef struct bk_vim_scratch {
    uint8_t *bytes;
    uint32_t size;
    uint32_t used;
    bool is_full;
    uint32_t copy_next; // The place of `copies` for the next one.
    bk_vim_copied copies[BK_VIM_COPIES];
} bk_vim_scratch;

/// Some letters, which belong to somebody else.
typedef struct bk_vim_text {
    const uint8_t *bytes;
    uint32_t size;
    bool is_cut; // A line that did not fit in the room: it has no letters here, and it does there.
} bk_vim_text;

/// The letters of a string that is written in the code.
#define BK_VIM_TEXT(string)                                                                        \
    ((bk_vim_text){.bytes = (const uint8_t *)(string), .size = (uint32_t)(sizeof(string) - 1U)})

/// A piece with undefined contents, aligned to 8 bytes.
void *bk_vim_scratch_take(bk_vim_scratch *scratch, uint64_t size_bytes);

/// To how many bytes a piece can grow.
uint32_t bk_vim_scratch_most(const bk_vim_scratch *scratch, const void *piece, uint32_t size_bytes);

/// Gives back all that was taken since `used` was what it says, with the copies of lines there.
void bk_vim_scratch_return(bk_vim_scratch *scratch, uint32_t used);

/// Forgets the copies: the document of one may go away.
void bk_vim_scratch_forget(bk_vim_scratch *scratch);

/// The copy of some bytes, or NULL. `wanted` has all but the place.
const uint8_t *bk_vim_scratch_copy(const bk_vim_scratch *scratch, const bk_vim_copied *wanted);
void bk_vim_scratch_copied(
    bk_vim_scratch *scratch, const bk_vim_copied *copied, const uint8_t *bytes);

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

/// The same, and nothing else is added. All the room that was taken since `used`, which is what the
/// scratch had before the build, goes back but for the text.
bk_vim_text bk_vim_build_close(const bk_vim_build *build, uint32_t used);

/// A copy that lives until the end of the key.
bk_vim_text bk_vim_text_keep(bk_vim_scratch *scratch, bk_vim_text text);

// The text with its line breaks as the document writes them, so that its size is the one that goes
// in: each `\r\n` is one `\n`, and with `alone` a `\r` without it is another one. It is the same
// text if it has none.
bk_vim_text bk_vim_text_breaks(bk_vim_scratch *scratch, bk_vim_text text, bool alone);

/// The bytes from `start` up to `end`, which may be past the end of the text.
bk_vim_text bk_vim_text_part(bk_vim_text text, uint32_t start, uint32_t end);
bool bk_vim_text_is(bk_vim_text text, bk_vim_text other);
bool bk_vim_text_starts(bk_vim_text text, bk_vim_text start);

/// Where a byte is, from a place on, or the size of the text.
uint32_t bk_vim_text_find(bk_vim_text text, uint32_t from, uint8_t byte);
uint32_t bk_vim_text_count(bk_vim_text text, uint8_t byte);
bk_vim_text bk_vim_text_trim_start(bk_vim_text text);
bk_vim_text bk_vim_text_trim(bk_vim_text text);
