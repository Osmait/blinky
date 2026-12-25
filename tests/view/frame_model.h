// Each frame of a view against the text read byte by byte, and against the same frame made from
// nothing. Bytes decide what happens.
//
// After each step, which is one to three changes: the frame that the app had did not change; the
// rows of the new one are the same as in a frame made from nothing, unless there was a limit of
// lines to colour, as it is one time of three; a row with the stamp of one of the frame before is
// equal to it; and the letters, colours, hints, decorations, selections, cursors and zones of every
// row on the screen are the ones found by going over the text byte by byte. If the frame made from
// nothing, or looking for a cursor, counts rows of a long line that were a guess, both are made
// again until it does not.
#pragma once

#include "view/model_counts.h"

#include <stdint.h>

/// The same with words from right to left, decorations that turn lines around, and a view that
/// orders them.
void frame_model_order_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts);
void frame_model_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts);
