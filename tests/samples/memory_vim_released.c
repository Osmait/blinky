// Breaks a rule on purpose. `cmake/vim.cmake` checks that it is rejected.
// A text of the room of a key of Vim is read after the room was given back.
#include "vim/scratch.h"

#include <stdint.h>

int main(void) {
    static _Alignas(16) uint8_t bytes[64];
    bk_vim_scratch scratch = {.bytes = bytes, .size = sizeof(bytes)};
    const bk_vim_text kept = bk_vim_text_keep(&scratch, BK_VIM_TEXT("abcdefgh"));
    bk_vim_scratch_return(&scratch, 0);
    return kept.bytes[0];
}
