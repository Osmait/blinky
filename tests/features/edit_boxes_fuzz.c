// Any text, edits of it, folds and a screen. The boxes paint the same letters as going one by one.
#include "features/edit_boxes_model.h"

#include <stddef.h>
#include <stdint.h>

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > 400) return -1;
    edit_boxes_model_play(data, (uint32_t)size_bytes);
    return 0;
}
