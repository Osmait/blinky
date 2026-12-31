// Keys at random, in a document that has little room and in another with a lot of it.
#pragma once

#include "test.h"

#include <stdint.h>

/// The first byte of a run says its text. From these ones on it is another kind: many lines that
/// take several rows, and a line that does not fit in the room of a key, which costs nine times
/// more. So it is one run of 64.
#define VIM_RANDOM_ROWS 236U
#define VIM_RANDOM_LEAST 128U // From it to the odd ones, some limits are the least that there are.
#define VIM_RANDOM_ODD 160U   // From it to the rows, the text is made of `odd_texts.h`.
#define VIM_RANDOM_STARVED 252U
#define VIM_RANDOM_LATE 14U // The third byte, of 16: the answers of the app come late.

/// Each byte, or two, is one or more keys. After them both documents are the same, the cursor is on
/// a letter, and what is undone gives every text again. Ends the test if not.
void vim_random_run(const uint8_t *data, uint32_t size);

#define VIM_RANDOM_SESSION_BYTES 40U

/// The bytes of a run that makes sense, or that broke something once: where a fuzzer starts. Zero
/// after the last one.
uint32_t vim_random_session(uint32_t index, uint8_t *data, uint32_t size_max);

#define VIM_RANDOM_PHRASES_BYTES 120U

/// The bytes of a run that is nearly all phrases of `vim_phrases.h`. Answers how many there are.
uint32_t vim_random_phrases(test_random *random, uint8_t *data);

#define VIM_RANDOM_EACH 2U // How many runs one entry takes.

/// The same, where the phrases have the entry of each table that has that number, and the rest of
/// them is by chance. So every one is typed, and it does not depend on the ones that come later.
uint32_t vim_random_phrases_each(test_random *random, uint32_t entry, uint32_t half, uint8_t *data);
