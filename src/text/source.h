// Text that comes from outside, on its way to a document. Inside there is only `\n`, and only valid
// letters: here `\r\n` and `\r` become `\n`, and what is not UTF-8 becomes U+FFFD.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_source {
    const uint8_t *text; // Borrowed until all of it is written.
    uint64_t size_bytes;
    uint64_t at;
    uint64_t return_at; // The next `\r`.
    uint64_t returns;   // How many were alone until now.
    uint64_t pairs;     // How many `\r\n`.
    bool is_valid;
} bk_source;

bk_source bk_source_open(const uint8_t *text, uint64_t size_bytes);

/// Writes as many whole letters as fit, and answers how many bytes. Zero if the next letter does
/// not fit, or at the end. With `to` NULL it only counts.
uint32_t bk_source_write(bk_source *source, uint8_t *to, uint32_t to_bytes);

bool bk_source_is_done(const bk_source *source);

/// How many bytes all of it will take inside.
uint64_t bk_source_count(const bk_source *source);
