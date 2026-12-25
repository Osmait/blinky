// What the text needs to know of UTF-8. Nothing here changes a letter.
//
// The functions that go over long text use vectors of 16 bytes, which gcc and clang make on any
// computer. Each one gives the same as a simple version in its test.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_UTF8_LETTER_BYTES_MAX 4U

/// Each letter counts where its first byte is, so cutting a text never counts one twice.
typedef struct bk_utf8_counts {
    uint32_t breaks; // `\n`
    uint32_t points;
    uint32_t units; // Of UTF-16.
} bk_utf8_counts;

/// `text` has to be valid, but it can start or end inside a letter.
bk_utf8_counts bk_utf8_count(const uint8_t *text, uint32_t size_bytes);

bool bk_utf8_is_valid(const uint8_t *text, uint64_t size_bytes);

/// Whether a byte is inside a letter, and not its first one.
bool bk_utf8_is_tail(uint8_t byte);

/// How many bytes the letter at `text` has, or 0 if it is not valid or does not fit in
/// `rest_bytes`.
uint32_t bk_utf8_letter_bytes(const uint8_t *text, uint64_t rest_bytes);

/// How many bytes to change for one U+FFFD where there is no valid letter: the longest start of a
/// letter that there is, as browsers do.
uint32_t bk_utf8_error_bytes(const uint8_t *text, uint64_t rest_bytes);

/// The code point of the letter at `text`, which has to be valid.
uint32_t bk_utf8_point(const uint8_t *text);

/// How many bytes a code point has as a letter, and the letter in `to`, which has room for
/// `BK_UTF8_LETTER_BYTES_MAX`. Half of a pair of UTF-16 has three bytes that no valid text has.
uint32_t bk_utf8_point_bytes(uint32_t point);
uint32_t bk_utf8_write(uint32_t point, uint8_t *to);

/// Where `byte` is for the first time, or `size_bytes`.
uint64_t bk_utf8_find_byte(const uint8_t *text, uint64_t size_bytes, uint8_t byte);

/// How many of the first bytes go from `lowest` to `~`: letters of ASCII that can be seen, and
/// spaces if `lowest` is one.
uint32_t bk_utf8_plain_bytes(const uint8_t *text, uint32_t size_bytes, uint8_t lowest);

/// How many of the first bytes are of letters whose first byte says that they go from left to right
/// and turn no other one. The byte after them starts a letter that may do it: from U+0580 to
/// U+0FFF, from U+2000 to U+2FFF, or from U+F000 on.
uint32_t bk_utf8_forward_bytes(const uint8_t *text, uint32_t size_bytes);
