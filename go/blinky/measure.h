// What C and Go ask each other for, to measure letters. `measure.go` has the rest.
#pragma once

#include <blinky.h>
#include <bridge/bridge.h>

#include <stdint.h>

/// Of Go. Writes the width of each letter, or answers 0.
uint8_t blinky_go_measure(uintptr_t view, blk_letter_width *letters, uint32_t count);

/// `view` is a number, which Go cannot keep in a pointer. Zero is a view where nobody measures.
blk_result blinky_go_view_open(blk_bridge_editor *editor, const blk_view_settings *settings,
    uintptr_t view, blk_bridge_view **opened);
