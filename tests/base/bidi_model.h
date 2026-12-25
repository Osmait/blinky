// The order of a line against a slow and simple model: the rules of UAX #9 one after the other, as
// they are written there, with a list for each thing. The isolates of the parts are two letters
// more, as a person would write them. The bytes choose the letters, so the same model serves a
// random test and a fuzzer.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// The first byte says the direction of the line and how it is shown, and each one of the others is
/// a letter, or the start of a part.
void bidi_model_run(const uint8_t *actions, uint32_t action_count);

/// A line, for the models of who orders its rows.
typedef struct bidi_model_line {
    const uint32_t *points;
    const bool *cuts; // The letters where a part starts.
    uint32_t count;   // Up to `BIDI_MODEL_LETTERS_MAX`.
    uint32_t base;
    bool is_control_shown;
} bidi_model_line;

#define BIDI_MODEL_LETTERS_MAX 1024U

/// The level of each letter. What has none, as it is taken away, has the one of the letter before.
void bidi_model_levels(const bidi_model_line *line, uint32_t *levels);
