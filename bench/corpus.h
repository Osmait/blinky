// The six kinds of text of the measurements. The same seed gives the same text.
#pragma once

#include <stdint.h>

typedef struct corpus {
    uint8_t *text;
    uint32_t size_bytes;
} corpus;

/// `code`, `cjk`, `emoji`, `crlf`, `huge_line` or `short_lines`. Ends the program for any other.
corpus corpus_create(const char *kind, uint32_t size_bytes);

/// The first bytes of a file, which has to have them, without half a letter at the end.
corpus corpus_read(const char *path, uint32_t size_bytes);

/// The start of the letter that has a byte.
uint32_t corpus_place(const corpus *self, uint32_t byte);
void corpus_destroy(corpus *self);
