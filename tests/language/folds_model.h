// What Monaco writes for its folds, line by line and with every range in a list, against ours after
// each step. Bytes decide what happens.
#pragma once

#include <stdint.h>

void folds_model_run(const uint8_t *actions, uint32_t action_bytes);

/// Only two lists of ranges in one, also with some that are not in order.
void folds_model_merge(const uint8_t *actions, uint32_t action_bytes);

/// How many ranges the last run saw, so that a test knows that it compares something.
uint64_t folds_model_seen(void);
