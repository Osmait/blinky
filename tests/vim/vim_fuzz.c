#include "vim_random.h"

#include <stddef.h>
#include <stdint.h>

#define KEYS_BYTES_MAX 4096U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > KEYS_BYTES_MAX) return -1;
    vim_random_run(data, (uint32_t)size_bytes);
    return 0;
}
