// The small grammars that the records have inside, already converted to numbers and text.
#pragma once

#include "blinky.h"

#include "json.h"

#include <stdint.h>

#define GRAMMAR_RECORDS 32U

/// Reads the one at that node. It stays until another one is read in the same place.
void grammar_record_read(const json *record, uint32_t node, uint32_t place, blk_grammar *grammar);
