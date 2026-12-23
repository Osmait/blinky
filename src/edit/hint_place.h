// What a hint of a language server is tied to, so it goes with it when the text changes.
#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"

#include <stdbool.h>
#include <stdint.h>

/// Bytes of a line. The hint goes after them, or before them.
typedef struct bk_hint_home {
    uint32_t start;
    uint32_t end;
    bool is_after;
} bk_hint_home;

/// The part before a place of its word, or the rest of the word if it starts there. Without a word,
/// of its token, as the tokens that are ready say. `InlayHintAnchor` of Monaco. In a line longer
/// than `line_bytes_max` it is only the place.
bk_hint_home bk_hint_home_at(bk_editor *editor, bk_spot spot);
