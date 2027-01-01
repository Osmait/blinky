// What the tests of the bridge share.
#pragma once

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdint.h>

blk_piece piece_of(const char *text);
/// Of this thread, and nobody is inside.
blk_bridge_document *document_of(const char *text, const char *language, uint32_t counts);
/// Of any thread, one at a time.
blk_bridge_document *shared_document_of(const char *text, const char *language, uint32_t counts);
/// Inside.
blk_bridge_editor *editor_of(blk_bridge_document *document);
/// 40 columns and 10 rows of a terminal. Inside.
blk_bridge_view *view_of(blk_bridge_editor *editor);

void enter(blk_bridge_document *document);
/// Inside.
void text_is(blk_bridge_document *document, const char *expected);
/// Inside.
blk_result run(blk_bridge_editor *editor, uint32_t kind, const char *text);
/// Inside. The only cursor, which selects nothing.
void cursor_is(blk_bridge_editor *editor, uint64_t place);

/// After everything was closed: all the memory is back, but the languages.
void memory_is_back(void);
