// Any text and any edits of it. The lines that change are the same ones as cutting it line by line.
#include "features/edit_lines_model.h"

#include <stddef.h>
#include <stdint.h>

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > 400) return -1;
    edit_lines_model_play(data, (uint32_t)size_bytes);
    return 0;
}
