// What any difference of two short texts has to be: true, in order, and as short as there is one.
#pragma once

#include "features/letter_diff.h"

#include <stdint.h>

#define LETTERS_MODEL_MAX 256U

/// Whether the changes make the second text from the first one, with something between them.
void letters_check(const bk_letter_diff *diff);

/// How many letters have to go out and in, by looking at every pair of letters.
uint32_t letters_fewest(const bk_letter_diff *diff);

/// How many letters the changes take out and put in.
uint32_t letters_changed(const bk_letter_diff *diff);

/// Two texts made from any bytes, with any memory for the rounds, and both ways to place them.
void letters_model_play(const uint8_t *data, uint32_t size_bytes);
