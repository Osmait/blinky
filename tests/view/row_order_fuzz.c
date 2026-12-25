#include "view/row_order_model.h"

#include <stddef.h>
#include <stdint.h>

#define ACTION_COUNT_MAX 400U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > ACTION_COUNT_MAX) return -1;
    row_order_counts counts = {.rows = 0};
    row_order_model_run(data, (uint32_t)size_bytes, &counts);
    return 0;
}
