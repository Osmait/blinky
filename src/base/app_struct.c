#include "base/app_struct.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SIZE_BYTES ((uint32_t)sizeof(uint32_t))

static uint32_t struct_size(const void *given) {
    BK_ASSERT(given != NULL);
    BK_ASSERT((uintptr_t)given % sizeof(uint32_t) == 0);
    uint32_t size = 0;
    bk_memory_copy(&size, given, sizeof(size));
    return size;
}

bool bk_app_struct_fits(const void *given, uint32_t first_bytes, uint32_t now_bytes) {
    BK_ASSERT(first_bytes >= SIZE_BYTES);
    BK_ASSERT(first_bytes <= now_bytes);
    const uint32_t size = struct_size(given);
    return size >= first_bytes && size <= now_bytes;
}

bool bk_app_struct_read(void *own, const void *given, uint32_t first_bytes, uint32_t now_bytes) {
    BK_ASSERT(own != NULL);
    BK_ASSERT(own != given);
    const bool fits = bk_app_struct_fits(given, first_bytes, now_bytes);
    const uint32_t size = fits ? struct_size(given) : 0;
    bk_memory_copy(own, given, size);
    if (size < now_bytes) bk_memory_zero((uint8_t *)own + size, now_bytes - size);
    return fits;
}

void bk_app_struct_write(void *answer, const void *own, uint32_t now_bytes) {
    const uint32_t size = struct_size(answer);
    BK_ASSERT(size >= SIZE_BYTES);
    BK_ASSERT(size <= now_bytes);
    bk_memory_copy(
        (uint8_t *)answer + SIZE_BYTES, (const uint8_t *)own + SIZE_BYTES, size - SIZE_BYTES);
}
