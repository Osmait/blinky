// `:set`: what each option is called, and how its value is read and written.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The values that all of them start with.
void bk_vim_options_usual(struct blk_vim *vim);

/// The value of an option as text, in `option_value`. Without a window, the one for the next ones.
/// False if there is no such option.
bool bk_vim_option_read(struct blk_vim *vim, const bk_vim_window *window, bk_vim_text name);

typedef enum bk_vim_option_kind {
    BK_VIM_OPTION_IS, // It is on or off.
    BK_VIM_OPTION_NUMBER,
    BK_VIM_OPTION_TEXT,
} bk_vim_option_kind;

/// An option, by its place in the table of `options.c`.
typedef struct bk_vim_option {
    uint32_t place;
    bk_vim_option_kind kind;
    bk_vim_text name; // The long one.
} bk_vim_option;

#define BK_VIM_OPTIONS_COUNT 47U
#define BK_VIM_TAB_SIZE_MAX 9999U // As in Vim.

bk_vim_option bk_vim_option_at(uint32_t place);

/// By its long name or its short one.
bool bk_vim_option_find(bk_vim_text name, bk_vim_option *option);

/// Where `:set`, `:setlocal` and `:setglobal` write.
typedef enum bk_vim_option_scope {
    BK_VIM_SCOPE_BOTH,
    BK_VIM_SCOPE_LOCAL,
    BK_VIM_SCOPE_GLOBAL,
} bk_vim_option_scope;

/// The value as text, in the room of the key: `1` and `0` if it is on or off.
bk_vim_text bk_vim_option_value(
    bk_vim_window *window, const bk_vim_option *option, bk_vim_option_scope scope);

/// The value that it starts with.
bk_vim_text bk_vim_option_first(bk_vim_window *window, const bk_vim_option *option);

/// Whether it is only of a window, or of its text.
bool bk_vim_option_is_local(const bk_vim_option *option);

/// Whether the letters may go to other columns of the screen with it: then `j` measures again.
bool bk_vim_option_is_measured(const bk_vim_option *option);

/// Whether the value that it has now is one of Vim that does nothing here.
bool bk_vim_option_is_idle(const bk_vim_window *window, const bk_vim_option *option);

/// Whether `'formatoptions'` has a letter.
bool bk_vim_option_formats(const bk_vim_window *window, char letter);

/// Whether the value is letters one after another, without commas, as the one of `'formatoptions'`.
bool bk_vim_option_is_letters(const bk_vim_option *option);

/// False if the value makes no sense, and the message says why.
bool bk_vim_option_write(bk_vim_window *window, const bk_vim_option *option, bk_vim_text value,
    bk_vim_option_scope scope);

/// The arguments of `:set`, one after another.
bool bk_vim_options_set(bk_vim_window *window, bk_vim_text items, bk_vim_option_scope scope);
