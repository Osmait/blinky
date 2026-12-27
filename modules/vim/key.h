// A key is one number: what it is, and the modifiers over it. `blinky_vim.h` has the same ones.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_VIM_CODE_BITS 21U
#define BK_VIM_CODE_MASK ((1U << BK_VIM_CODE_BITS) - 1U)

#define BK_VIM_SHIFT (1U << BK_VIM_CODE_BITS)
#define BK_VIM_CONTROL (2U << BK_VIM_CODE_BITS)
#define BK_VIM_ALT (4U << BK_VIM_CODE_BITS)
#define BK_VIM_SUPER (8U << BK_VIM_CODE_BITS)
#define BK_VIM_MODIFIERS (15U << BK_VIM_CODE_BITS)

/// The key of a letter with Control.
#define BK_VIM_CTRL(letter) ((uint32_t)(letter) | BK_VIM_CONTROL)

/// The keys that write nothing go after the last letter of Unicode.
enum {
    BK_VIM_KEY_FIRST = 0x110000,
    BK_VIM_KEY_ESCAPE = BK_VIM_KEY_FIRST,
    BK_VIM_KEY_ENTER,
    BK_VIM_KEY_TAB,
    BK_VIM_KEY_BACKSPACE,
    BK_VIM_KEY_DELETE,
    BK_VIM_KEY_INSERT,
    BK_VIM_KEY_HOME,
    BK_VIM_KEY_END,
    BK_VIM_KEY_PAGE_UP,
    BK_VIM_KEY_PAGE_DOWN,
    BK_VIM_KEY_LEFT,
    BK_VIM_KEY_RIGHT,
    BK_VIM_KEY_UP,
    BK_VIM_KEY_DOWN,
    BK_VIM_KEY_F1,
    BK_VIM_KEY_F12 = BK_VIM_KEY_F1 + 11,
    BK_VIM_KEY_NOTHING = 0x110100, // `<Nop>`, a mapping that does nothing.
    BK_VIM_KEY_IGNORE,
    // After the keys of a macro that CTRL-O did, to go on with the insert. Nobody types them.
    BK_VIM_KEY_INSERT_AGAIN,
    BK_VIM_KEY_REPLACE_AGAIN,
    // Around what an insert got from a register or from the app, where pairs close by themselves:
    // between them nothing does, also when `.`, a count or a macro types it again.
    BK_VIM_KEY_PASTE_START,
    BK_VIM_KEY_PASTE_END,
    BK_VIM_KEY_PLUG = 0x120000, // `<Plug>(name)`: this one and the place of its name.
    BK_VIM_KEY_LAST = 0x1FFFFF,
};

static inline uint32_t bk_vim_key_code(uint32_t key) {
    return key & BK_VIM_CODE_MASK;
}

/// Whether it writes a letter as it is.
static inline bool bk_vim_key_is_letter(uint32_t key) {
    return key < BK_VIM_KEY_FIRST;
}

static inline bool bk_vim_key_is_paste(uint32_t key) {
    return key == BK_VIM_KEY_PASTE_START || key == BK_VIM_KEY_PASTE_END;
}

static inline bool bk_vim_key_is_plug(uint32_t key) {
    return key >= BK_VIM_KEY_PLUG && key <= BK_VIM_KEY_LAST;
}
