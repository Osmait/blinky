// The matches as a list that is gone over from one end to the other, as Monaco does.
#pragma once

#include "features/matches.h"
#include "text/search.h"

#include <stdint.h>

/// Compares everything that can be asked about a place and a range with the slow answer. The
/// list has the matches of now.
void matches_model_check(const bk_matches *matches, bk_match_place place, const bk_match *range);

/// Plays some bytes as matches and edits over a document, and checks all along.
void matches_model_play(const uint8_t *data, uint32_t size);
