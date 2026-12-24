#include "features/diff_model.h"
#include "features/walk_model.h"

#include <stddef.h>
#include <stdint.h>

#define ACTION_BYTES_MAX 2048U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > ACTION_BYTES_MAX) return -1;
    diff_model_run(data, (uint32_t)size_bytes);
    walk_model_run(data, (uint32_t)size_bytes);
    return 0;
}
