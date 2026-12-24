#include "bytes.h"

#include <stddef.h>
#include <stdint.h>

// With `-mbulk-memory` each one of these three is an instruction, `memory.copy` or `memory.fill`.
// If the compiler made a call, they would call themselves without an end, and no test of the module
// would pass.
void *web_bytes_copy(void *restrict to, const void *restrict from, size_t count) {
    __builtin_memcpy(to, from, count);
    return to;
}

void *web_bytes_move(void *to, const void *from, size_t count) {
    __builtin_memmove(to, from, count);
    return to;
}

void *web_bytes_set(void *to, int value, size_t count) {
    __builtin_memset(to, value, count);
    return to;
}

int web_bytes_compare(const void *first, const void *second, size_t count) {
    const uint8_t *a = first;
    const uint8_t *b = second;
    for (size_t at = 0; at < count; at += 1) {
        if (a[at] != b[at]) return a[at] < b[at] ? -1 : 1;
    }
    return 0;
}
