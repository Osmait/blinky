#include "api/next_edit_order_model.h"

#include <stddef.h>
#include <stdint.h>

#define ACTION_COUNT_MAX 256U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes < 2U || size_bytes > ACTION_COUNT_MAX) return -1;
    if (data[0] % 2U == 0) next_edit_mirror_run(&data[1], (uint32_t)size_bytes - 1U);
    if (data[0] % 2U == 1U) next_edit_accepted_run(&data[1], (uint32_t)size_bytes - 1U);
    return 0;
}
