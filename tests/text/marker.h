// Where Monaco leaves a marker after an edit. Written from its code, and not from ours.
#pragma once

#include "text/anchors.h"
#include "text/change.h"

#include <stdbool.h>
#include <stdint.h>

/// `nodeAcceptEdit` of Monaco, for one end. Everything is in UTF-16.
uint32_t marker_move(uint32_t marker, bk_side side, const bk_change *change, bool moves_all);
