// The four functions that the core needs from outside of it, which a page does not have. They have
// other names here, because the tools know the ones of libc as theirs.
#pragma once

#include <stddef.h>

void *web_bytes_copy(void *restrict to, const void *restrict from, size_t count) __asm__("memcpy");
void *web_bytes_move(void *to, const void *from, size_t count) __asm__("memmove");
void *web_bytes_set(void *to, int value, size_t count) __asm__("memset");
int web_bytes_compare(const void *first, const void *second, size_t count) __asm__("memcmp");
