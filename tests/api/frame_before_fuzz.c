#include "api/frame_before_model.h"

#include <stddef.h>
#include <stdint.h>

#define STEPS_MAX 12U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes < BEFORE_HEAD_BYTES + BEFORE_STEP_BYTES) return -1;
    if (size_bytes > BEFORE_HEAD_BYTES + (STEPS_MAX * BEFORE_STEP_BYTES)) return -1;
    frame_before_run(data, (uint32_t)size_bytes);
    return 0;
}
