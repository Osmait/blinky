// The brackets of a document against the parser of Monaco written in the simplest way: the text is
// read from its start each time, and each question looks at all of its brackets. Some bytes say
// which edits come and what is asked, so the same model serves a random test and a fuzzer.
#pragma once

#include <stdint.h>

void bracket_model_run(const uint8_t *bytes, uint32_t count);
