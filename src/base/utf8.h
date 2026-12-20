// What the text needs to know of UTF-8. Nothing here changes a letter.
//
// The functions that go over long text use vectors of 16 bytes, which gcc and clang make on any
// computer. Each one gives the same as a simple version in its test.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define ED_UTF8_LETTER_BYTES_MAX 4U

/// Each letter counts where its first byte is, so cutting a text never counts one twice.
typedef struct ed_utf8_counts {
    uint32_t breaks; // `\n`
    uint32_t points;
    uint32_t units; // Of UTF-16.
} ed_utf8_counts;

/// `text` has to be valid, but it can start or end inside a letter.
ed_utf8_counts ed_utf8_count(const uint8_t *text, uint32_t size_bytes);

bool ed_utf8_is_valid(const uint8_t *text, uint64_t size_bytes);

/// Whether a byte is inside a letter, and not its first one.
bool ed_utf8_is_tail(uint8_t byte);

/// How many bytes the letter at `text` has, or 0 if it is not valid or does not fit in
/// `rest_bytes`.
uint32_t ed_utf8_letter_bytes(const uint8_t *text, uint64_t rest_bytes);

/// How many bytes to change for one U+FFFD where there is no valid letter: the longest start of a
/// letter that there is, as browsers do.
uint32_t ed_utf8_error_bytes(const uint8_t *text, uint64_t rest_bytes);

/// The code point of the letter at `text`, which has to be valid.
uint32_t ed_utf8_point(const uint8_t *text);

/// Where `byte` is for the first time, or `size_bytes`.
uint64_t ed_utf8_find_byte(const uint8_t *text, uint64_t size_bytes, uint8_t byte);
