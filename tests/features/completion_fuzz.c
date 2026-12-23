#include "features/completion_slow.h"

#include <stddef.h>
#include <stdint.h>

#define ACTION_BYTES_MAX 1024U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > ACTION_BYTES_MAX) return -1;
    completion_slow_run(data, (uint32_t)size_bytes);
    return 0;
}
