// Any matches and any edits. They answer as a list.
#include "features/matches_model.h"

#include <stddef.h>
#include <stdint.h>

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > 512) return -1;
    matches_model_play(data, (uint32_t)size_bytes);
    return 0;
}
