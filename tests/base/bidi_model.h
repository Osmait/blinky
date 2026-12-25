// The order of a line against a slow and simple model: the rules of UAX #9 one after the other, as
// they are written there, with a list for each thing. The isolates of the parts are two letters
// more, as a person would write them. The bytes choose the letters, so the same model serves a
// random test and a fuzzer.
#pragma once

#include <stdint.h>

/// The first byte says the direction of the line and how it is shown, and each one of the others is
/// a letter, or the start of a part.
void bidi_model_run(const uint8_t *actions, uint32_t action_count);
