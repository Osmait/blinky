// Which letters are written from right to left.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// `containsRTL` of Monaco for one letter: its direction is `R` or `AL`.
bool bk_direction_is_right_to_left(uint32_t point);
