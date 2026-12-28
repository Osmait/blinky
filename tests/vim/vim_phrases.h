// Keys of Vim that make sense together. Keys at random seldom end a command: an operator needs its
// motion, a range its command, and a block its insert. Here each part is by chance, and the whole
// is something that a person types.
#pragma once

#include <stdint.h>

#define VIM_PHRASE_CHOICES 10U // How many bytes say which one it is.
#define VIM_PHRASE_KEYS 160U
#define VIM_PHRASE_STEPS 3U
#define VIM_PHRASE_ENTRIES 96U // At most, in each table of parts.

/// Between two steps something else may happen: the app edits, or somebody types in another window.
typedef struct vim_phrase {
    char steps[VIM_PHRASE_STEPS][VIM_PHRASE_KEYS];
    uint32_t count;
} vim_phrase;

void vim_phrase_make(const uint8_t choices[VIM_PHRASE_CHOICES], vim_phrase *phrase);
