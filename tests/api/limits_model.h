// An app that believes `limit_full`: it makes only that limit larger and runs the command again. It
// is done then, or it is another one that refuses it. And with every limit large but that one, it
// is still the one that refuses. Whatever is refused between two letters leaves undo and redo as if
// nobody had asked for it.
#pragma once

#include <stdint.h>

/// Builds a text and a command from some bytes, and runs it until no limit refuses it. The answer
/// has a bit for each BLK_FULL_ that was seen.
uint32_t limits_model_run(const uint8_t *data, uint32_t size_bytes);
