// Every line wrapped again each time, with its hidden lines in an array, against the projection.
// Bytes decide what happens.
//
// After each step: the tree of spans is in order; every line is hidden or seen as in the array;
// what the long lines say that is right is so; and three places and three rows by chance are as
// when their line is wrapped from its start, also if they are a guess, and then only in what a
// guess promises. In about three of four steps every line has been measured: then the rows of all
// the lines are counted from nothing, and the numbers of those rows, the height of everything,
// every zone and some heights by chance have to be the same.
#pragma once

#include "view/model_counts.h"

#include <stdint.h>

void projection_model_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts);
