// Writes a text as a file has it: with its kind of line ending, and its byte order mark. It goes in
// parts, because a file may be larger than the memory that the app wants to use for it.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_saving {
    bk_byte at;    // What is before it was written.
    bool is_pair;  // Each line ends with `\r\n`.
    bool has_mark; // Still to be written.
    bool is_half;  // `\r` was written, and not its `\n`.
} bk_saving;

/// How many bytes the file will have.
uint64_t bk_saving_bytes(const bk_reader *reader, bool is_pair, bool has_mark);

/// Writes as much as fits, and answers how much. It may cut a letter. Zero only at the end, if
/// there is room for something.
uint64_t bk_saving_write(
    bk_saving *saving, const bk_reader *reader, uint8_t *to, uint64_t to_bytes);
