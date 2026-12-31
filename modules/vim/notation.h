// Keys as text: the notation of Vim, `<C-r>`, and the bytes that a register has of a macro.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Some keys, in the room of the key that is being done.
typedef struct bk_vim_keys {
    bk_vim_scratch *scratch;
    uint32_t *all;
    uint32_t count;
    uint32_t room;
} bk_vim_keys;

bk_vim_keys bk_vim_keys_open(bk_vim_scratch *scratch);
void bk_vim_keys_add(bk_vim_keys *keys, uint32_t key);
void bk_vim_keys_number(bk_vim_keys *keys, uint32_t number);

/// Reads the notation. What is not a key between `<` and `>` is taken letter by letter. False for
/// what is not UTF-8, and for a `<Plug>` without a name.
bool bk_vim_notation_read(struct blk_vim *vim, bk_vim_text text, bk_vim_keys *keys);

/// The same for a side of a mapping, where a letter of control may be written as itself, as `^M` in
/// a `vimrc`, and what comes after a CTRL-V is only that letter.
bool bk_vim_notation_read_map(struct blk_vim *vim, bk_vim_text text, bk_vim_keys *keys);

/// The key of what is between `<` and `>`, or zero if it is none.
uint32_t bk_vim_notation_key(bk_vim_text inner);
void bk_vim_notation_write(const struct blk_vim *vim, bk_vim_build *build, uint32_t key);

/// What `getreg()` of Vim has for a key, and back: Control as a byte, and the keys that write
/// nothing as U+0080 and two letters. Vim has the byte 0x80 there, and then it is not UTF-8.
void bk_vim_raw_write(bk_vim_build *build, uint32_t key);
void bk_vim_raw_read(bk_vim_text text, bk_vim_keys *keys);

/// The keys of `".` without the two that are around a paste, which are of nobody but the engine.
bk_vim_text bk_vim_raw_unmarked(bk_vim_scratch *scratch, bk_vim_text text);

/// The same, and without the CTRL-V before what it wrote.
bk_vim_text bk_vim_raw_letters(bk_vim_scratch *scratch, bk_vim_text raw);

/// The place of a name in the actions of the engine, which is written there if it is new. It is
/// BK_VIM_NOWHERE if there is no room.
uint32_t bk_vim_action_place(struct blk_vim *vim, bk_vim_text name);

/// The name after a `<Plug>`.
bk_vim_text bk_vim_plug_name(const struct blk_vim *vim, uint32_t key);

/// The key of the app in the way that Vim has it: one for each thing.
uint32_t bk_vim_key_normal(uint32_t key);

/// Whether two texts are the same but for the case of ASCII.
bool bk_vim_text_is_like(bk_vim_text text, bk_vim_text other);
