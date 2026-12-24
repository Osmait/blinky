#include "base/stretches_model.h"

#include <stddef.h>
#include <stdint.h>

#define ACTION_COUNT_MAX 65536U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > ACTION_COUNT_MAX) return -1;
    stretches_model_run(data, (uint32_t)size_bytes);
    return 0;
}
