// `gw`: the lines of each paragraph are joined, and broken again where `'textwidth'` says. A
// comment is a paragraph of its own, and each of its lines gets the sign.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>

/// The rows of a region, as one change. The cursor stays on its letter. For who has a
/// `'textwidth'`.
bool bk_vim_wrap(bk_vim_window *window, const bk_vim_region *region);
