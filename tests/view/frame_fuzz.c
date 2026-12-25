#include "view/frame_model.h"

#include <stddef.h>
#include <stdint.h>

#define ACTION_BYTES_MAX 16384U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > ACTION_BYTES_MAX) return -1;
    // Its last byte says whether the view orders the rows in two directions.
    if (size_bytes > 0 && data[size_bytes - 1U] % 2U == 1U) {
        frame_model_order_run(data, (uint32_t)size_bytes, NULL);
        return 0;
    }
    frame_model_run(data, (uint32_t)size_bytes, NULL);
    return 0;
}
