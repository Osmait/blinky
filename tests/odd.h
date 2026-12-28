// The strange things that every generator tries. `odd_texts.h` has them.
#pragma once

#include "test.h"

#include <stdint.h>

typedef struct odd_text {
    const char *name;
    const char *text;
    uint32_t bytes;
} odd_text;

extern const odd_text odd_texts[];
extern const uint32_t odd_texts_count;

/// One of the words of who asks, or an odd one. `choice` is any number.
const char *odd_word(const char *const *words, uint32_t count, uint32_t choice);

/// Some of them, one after another, as many as fit in `bytes_max`. No zero goes after them. Answers
/// how many bytes there are.
uint32_t odd_make(test_random *random, uint32_t pieces, uint8_t *text, uint32_t bytes_max);
