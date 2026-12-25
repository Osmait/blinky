// What is painted for a suggested edit in rows from right to left, against two answers that need no
// geometry: the same edit in letters from left to right, in a mirror, and the view of the text as
// it is when the edit is accepted.
#pragma once

#include <stdint.h>

/// Every letter goes from right to left, so all of it is a mirror.
void next_edit_mirror_run(const uint8_t *actions, uint32_t action_count);

/// Letters of both directions, whose places are the ones that they will have.
void next_edit_accepted_run(const uint8_t *actions, uint32_t action_count);
